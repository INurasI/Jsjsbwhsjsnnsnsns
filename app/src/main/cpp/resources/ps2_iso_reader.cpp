#include "ps2_iso_reader.h"
#include "bf_reader.h"
#include "ps2_fat_reader.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <cstring>
#include <deque>
#include <set>
#include <sstream>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace tmnt::resources {
namespace {
constexpr uint64_t kSector = Ps2IsoReader::kExpectedBlockBytes;
struct DirNode { uint32_t lba; uint32_t bytes; size_t depth; std::string path; };

bool readExactAt(int fd, uint64_t offset, void* target, size_t bytes) {
    if (offset > static_cast<uint64_t>(INT64_MAX) || bytes > static_cast<uint64_t>(INT64_MAX) - offset) return false;
    auto* out = static_cast<uint8_t*>(target);
    size_t done = 0;
    while (done < bytes) {
        const ssize_t n = ::pread(fd, out + done, bytes - done, static_cast<off_t>(offset + done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}
uint16_t le16(const uint8_t* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint32_t be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
bool both32(const uint8_t* p, uint32_t& value) {
    value = le32(p);
    return value == be32(p + 4);
}
std::string trimIsoField(const uint8_t* p, size_t n) {
    while (n && (p[n - 1] == ' ' || p[n - 1] == '\0')) --n;
    size_t start = 0;
    while (start < n && p[start] == ' ') ++start;
    return std::string(reinterpret_cast<const char*>(p + start), n - start);
}
std::string leafName(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
std::string normalizeName(std::string name) {
    for (char& c : name) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    const size_t version = name.rfind(';');
    if (version != std::string::npos && version + 1 < name.size() &&
        std::all_of(name.begin() + static_cast<ptrdiff_t>(version + 1), name.end(),
                    [](unsigned char c) { return std::isdigit(c) != 0; })) name.resize(version);
    if (!name.empty() && name.back() == '.') name.pop_back();
    return name;
}
bool isWanted(const std::string& path) {
    const std::string upper = normalizeName(path);
    return upper == "SYSTEM.CNF" || upper.find("SLUS_") != std::string::npos ||
           upper == "SOUNDPS2.FAT" || upper == "SOUNDPS2.BIG" ||
           upper == "TURTLES.BF" || upper == "DATA" || upper == "MODULES" || upper == "VIDEO";
}
bool parseDirRecord(const uint8_t* p, size_t available, Ps2IsoFile& entry, size_t& recordBytes,
                    uint8_t& nameLength, std::string& name) {
    recordBytes = p[0];
    if (recordBytes < 34 || recordBytes > available) return false;
    const uint8_t extAttr = p[1];
    uint32_t extent = 0, dataBytes = 0;
    if (!both32(p + 2, extent) || !both32(p + 10, dataBytes)) return false;
    const uint8_t flags = p[25];
    nameLength = p[32];
    const size_t nameOffset = 33;
    if (nameLength == 0 || nameOffset + nameLength > recordBytes) return false;
    const uint8_t* raw = p + nameOffset;
    if (uint64_t(extent) + extAttr > UINT32_MAX) return false;
    entry.extentLba = extent + extAttr;
    entry.sizeBytes = dataBytes;
    entry.flags = flags;
    entry.directory = (flags & 0x02) != 0;
    if (nameLength == 1 && (raw[0] == 0 || raw[0] == 1)) { name.clear(); return true; }
    // TMNT's PS2 disc uses the ISO9660 ASCII namespace. Refuse control chars and separators.
    name.assign(reinterpret_cast<const char*>(raw), nameLength);
    for (unsigned char c : name) if (c < 0x20 || c > 0x7e || c == '/' || c == '\\') return false;
    return true;
}
std::string printable(std::string value) {
    for (char& c : value) if (c == '\r' || c == '\n' || c == '\t') c = ' ';
    return value;
}
void parseBootCnf(const std::vector<uint8_t>& data, Ps2IsoReport& out) {
    std::string text(data.begin(), data.end());
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        const size_t equal = line.find('=');
        if (equal == std::string::npos) continue;
        std::string key = line.substr(0, equal), value = line.substr(equal + 1);
        auto trim = [](std::string& s) {
            const size_t first = s.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) { s.clear(); return; }
            const size_t last = s.find_last_not_of(" \t\r\n");
            s = s.substr(first, last - first + 1);
        };
        trim(key); trim(value);
        for (char& c : key) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (key == "BOOT2") out.boot2 = printable(value);
        if (key == "VER") out.version = printable(value);
    }
}
}

bool Ps2IsoReader::inspectFd(int fd, uint64_t imageBytes, Ps2IsoReport& out, std::string& error) const {
    out = Ps2IsoReport{};
    if (fd < 0) { error = "Не удалось открыть ISO-файл."; return false; }
    if (imageBytes == 0) {
        struct stat st{};
        if (::fstat(fd, &st) != 0 || st.st_size <= 0) { error = "Не удалось определить размер ISO-файла."; return false; }
        imageBytes = static_cast<uint64_t>(st.st_size);
    }
    out.imageBytes = imageBytes;
    if (imageBytes < 17 * kSector) { error = "Файл слишком мал для образа ISO9660."; return false; }

    std::array<uint8_t, kSector> descriptor{};
    bool foundPvd = false;
    for (uint32_t lba = 16; lba < 80; ++lba) {
        const uint64_t offset = uint64_t(lba) * kSector;
        if (offset + kSector > imageBytes || !readExactAt(fd, offset, descriptor.data(), descriptor.size())) {
            error = "Не удалось прочитать каталог тома ISO9660."; return false;
        }
        if (std::memcmp(descriptor.data() + 1, "CD001", 5) != 0 || descriptor[6] != 1) {
            error = "В секторе 16 не найден корректный дескриптор ISO9660."; return false;
        }
        if (descriptor[0] == 1) { foundPvd = true; break; }
        if (descriptor[0] == 255) break;
    }
    if (!foundPvd) { error = "В образе нет основного дескриптора ISO9660."; return false; }

    uint32_t volumeBlocks = 0;
    if (!both32(descriptor.data() + 80, volumeBlocks) || volumeBlocks == 0) {
        error = "В ISO9660 повреждён размер тома."; return false;
    }
    const uint16_t blockLe = le16(descriptor.data() + 128);
    const uint16_t blockBe = uint16_t(descriptor[130] << 8) | descriptor[131];
    if (blockLe != blockBe || blockLe != kExpectedBlockBytes) {
        error = "Поддерживаются ISO-образы с блоком ISO9660 ровно 2048 байт (не raw BIN/2352)."; return false;
    }
    if (uint64_t(volumeBlocks) * blockLe > imageBytes) {
        error = "Размер тома ISO9660 выходит за фактический размер файла."; return false;
    }
    out.volumeBlocks = volumeBlocks;
    out.logicalBlockBytes = blockLe;
    out.volumeId = trimIsoField(descriptor.data() + 40, 32);

    const uint8_t* rootRec = descriptor.data() + 156;
    Ps2IsoFile root{};
    size_t rootRecLength = 0;
    uint8_t rootNameLength = 0;
    std::string rootName;
    const bool rootParsed = parseDirRecord(rootRec, kSector - 156, root, rootRecLength, rootNameLength, rootName);
    if (!rootParsed || !root.directory || root.sizeBytes == 0) {
        error = "Корневой каталог ISO9660 повреждён или отсутствует.";
        return false;
    }

    std::deque<DirNode> pending;
    pending.push_back({root.extentLba, root.sizeBytes, 0, ""});
    std::set<std::pair<uint64_t, uint64_t>> visitedExtents;
    const uint64_t volumeBytes = uint64_t(volumeBlocks) * blockLe;
    while (!pending.empty()) {
        if (out.directoriesVisited >= kMaxDirectories || out.filesVisited >= kMaxFiles ||
            out.directoryBytesRead >= kMaxTotalDirectoryBytes) { out.scanLimited = true; break; }
        DirNode dir = std::move(pending.front()); pending.pop_front();
        const uint64_t offset = uint64_t(dir.lba) * blockLe;
        if (dir.bytes == 0 || dir.bytes > kMaxDirectoryBytes || offset > imageBytes || dir.bytes > imageBytes - offset) {
            error = "Размер или смещение каталога выходит за допустимые границы."; return false;
        }
        const auto extentKey = std::make_pair(offset, uint64_t(dir.bytes));
        if (!visitedExtents.insert(extentKey).second) continue;
        if (out.directoryBytesRead + dir.bytes > kMaxTotalDirectoryBytes) { out.scanLimited = true; break; }
        std::vector<uint8_t> bytes(dir.bytes);
        if (!readExactAt(fd, offset, bytes.data(), bytes.size())) { error = "Не удалось прочитать запись каталога ISO9660."; return false; }
        ++out.directoriesVisited;
        out.directoryBytesRead += dir.bytes;
        size_t pos = 0;
        while (pos < bytes.size()) {
            const uint8_t recLen = bytes[pos];
            if (recLen == 0) {
                pos = ((pos / blockLe) + 1) * blockLe;
                continue;
            }
            const size_t sectorRemaining = blockLe - (pos % blockLe);
            if (recLen < 34 || recLen > bytes.size() - pos || recLen > sectorRemaining) {
                error = "Повреждена запись в каталоге ISO9660."; return false;
            }
            Ps2IsoFile entry{};
            size_t parsedLen = 0;
            uint8_t nameLen = 0;
            std::string name;
            if (!parseDirRecord(bytes.data() + pos, bytes.size() - pos, entry, parsedLen, nameLen, name) || parsedLen != recLen) {
                error = "Некорректная запись файла в каталоге ISO9660."; return false;
            }
            if (!name.empty()) {
                ++out.filesVisited;
                entry.path = dir.path.empty() ? name : dir.path + "/" + name;
                if (entry.path.size() > 4096) { error = "Путь в ISO9660 превышает допустимую длину."; return false; }
                const uint64_t fileOffset = uint64_t(entry.extentLba) * blockLe;
                if (fileOffset > volumeBytes || entry.sizeBytes > volumeBytes - fileOffset ||
                    fileOffset > imageBytes || entry.sizeBytes > imageBytes - fileOffset) {
                    error = "Файл в каталоге ISO9660 указывает за пределы образа."; return false;
                }
                const std::string normalized = normalizeName(name);
                if (isWanted(name) || normalized == "DATA" || normalized == "MODULES" || normalized == "VIDEO") {
                    if (out.recognized.size() < 512) out.recognized.push_back(entry);
                    else out.scanLimited = true;
                }
                if (entry.directory && dir.depth < kMaxDepth)
                    pending.push_back({entry.extentLba, entry.sizeBytes, dir.depth + 1, entry.path});
                else if (entry.directory) out.scanLimited = true;
                if (out.filesVisited >= kMaxFiles) { out.scanLimited = true; break; }
            }
            pos += recLen;
        }
    }

    const auto cnf = std::find_if(out.recognized.begin(), out.recognized.end(), [](const Ps2IsoFile& f) {
        return !f.directory && normalizeName(leafName(f.path)) == "SYSTEM.CNF";
    });
    const auto soundFat = std::find_if(out.recognized.begin(), out.recognized.end(), [](const Ps2IsoFile& f) {
        return !f.directory && normalizeName(leafName(f.path)) == "SOUNDPS2.FAT";
    });
    const auto soundBig = std::find_if(out.recognized.begin(), out.recognized.end(), [](const Ps2IsoFile& f) {
        return !f.directory && normalizeName(leafName(f.path)) == "SOUNDPS2.BIG";
    });
    if (soundFat != out.recognized.end()) {
        const uint64_t offset = uint64_t(soundFat->extentLba) * blockLe;
        Ps2FatReader fatReader;
        Ps2FatReport fatReport;
        std::string fatError;
        if (fatReader.parseFdRange(fd, offset, soundFat->sizeBytes, fatReport, fatError)) {
            const uint64_t bigBytes = soundBig == out.recognized.end() ? UINT64_MAX : soundBig->sizeBytes;
            out.soundIndexReport = Ps2FatReader::formatReport(fatReport, bigBytes, 24);
        } else {
            out.soundIndexReport = "Индекс звука SOUNDPS2.FAT не разобран: " + fatError + "\n";
        }
    }
    const auto turtlesBf = std::find_if(out.recognized.begin(), out.recognized.end(), [](const Ps2IsoFile& f) {
        return !f.directory && normalizeName(leafName(f.path)) == "TURTLES.BF";
    });
    if (turtlesBf != out.recognized.end()) {
        const uint64_t offset = uint64_t(turtlesBf->extentLba) * blockLe;
        BfReader archive;
        std::string openError;
        if (!archive.openFdRange(fd, offset, turtlesBf->sizeBytes, openError)) {
            out.turtlesBfReport = "TURTLES.BF: не удалось открыть диапазон внутри ISO: " + openError + "\n";
        } else {
            BfHeader header;
            BfDiagnostics diagnostics;
            if (!archive.parseHeader(header, diagnostics)) {
                out.turtlesBfReport = "TURTLES.BF: формат не распознан поддерживаемым парсером (сигнатура " + header.magicHex +
                    ", версия " + std::to_string(header.version) + "). Заголовок не интерпретирован.\n";
            } else {
                std::vector<BfEntry> entries;
                if (!archive.listEntries(entries, 24, diagnostics)) {
                    out.turtlesBfReport = "TURTLES.BF: заголовок BIG v37 распознан, но индекс не прочитан.\n";
                } else {
                    BfDiagnostics metadataDiagnostics;
                    archive.readMetadata(entries, metadataDiagnostics);
                    std::ostringstream details;
                    details << "TURTLES.BF: кандидат BIG v" << header.version << "; ресурсов в индексе: "
                            << header.entryCount << "; показаны первые " << entries.size() << " записей:\n";
                    for (const auto& entry : entries) {
                        details << "  ID=" << entry.id << " смещение=" << entry.offset << " размер=" << entry.storedSize;
                        if (entry.hasName) details << " имя=" << entry.name;
                        if (!entry.diagnostic.empty()) details << " [" << entry.diagnostic << "]";
                        details << "\n";
                    }
                    out.turtlesBfReport = details.str();
                }
            }
        }
    }
    if (cnf != out.recognized.end() && cnf->sizeBytes <= 4096) {
        std::vector<uint8_t> data(cnf->sizeBytes);
        const uint64_t offset = uint64_t(cnf->extentLba) * blockLe;
        if (!data.empty() && readExactAt(fd, offset, data.data(), data.size())) parseBootCnf(data, out);
    }
    return true;
}

std::string Ps2IsoReader::formatReport(const Ps2IsoReport& report) {
    std::ostringstream out;
    out << "Образ PS2: ISO9660, 2048 байт на сектор\n"
        << "Размер файла: " << report.imageBytes << " байт\n"
        << "Метка диска: " << (report.volumeId.empty() ? "(нет)" : printable(report.volumeId)) << "\n"
        << "Том: " << report.volumeBlocks << " секторов; просмотрено каталогов: " << report.directoriesVisited
        << ", записей файлов: " << report.filesVisited << "\n";
    if (!report.boot2.empty()) out << "BOOT2 из SYSTEM.CNF: " << report.boot2 << "\n";
    if (!report.version.empty()) out << "Версия игры: " << report.version << "\n";
    out << "\nНайденные игровые файлы и каталоги:\n";
    if (report.recognized.empty()) out << "  Подходящих записей не найдено.\n";
    for (const auto& file : report.recognized) {
        out << "  " << file.path << (file.directory ? "/  [каталог]" : "  [" + std::to_string(file.sizeBytes) + " байт]");
        if (file.flags & 0x80) out << "  [многочастный файл: пока не поддержан]";
        out << "\n";
    }
    if (!report.soundIndexReport.empty()) out << "\n" << report.soundIndexReport;
    if (!report.turtlesBfReport.empty()) out << "\n" << report.turtlesBfReport;
    if (report.scanLimited) out << "\nДостигнут лимит безопасного обхода; часть содержимого могла остаться непроверенной.\n";
    out << "\nФайлы не распаковывались. Считаны только метаданные FAT/BF и SYSTEM.CNF; ELF PS2 не запускался.\n";
    return out.str();
}
} // namespace tmnt::resources
