#include "ps2_fat_reader.h"
#include <algorithm>
#include <cerrno>
#include <sstream>
#include <sys/stat.h>
#include <utility>
#include <unistd.h>

namespace tmnt::resources {
namespace {
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
bool readExactAt(int fd, uint64_t offset, void* target, size_t bytes) {
    auto* out = static_cast<uint8_t*>(target);
    size_t done = 0;
    while (done < bytes) {
        const ssize_t count = ::pread(fd, out + done, bytes - done, static_cast<off_t>(offset + done));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        done += static_cast<size_t>(count);
    }
    return true;
}
bool readExactAtRange(int fd, uint64_t baseOffset, uint64_t offset, void* target, size_t bytes) {
    if (baseOffset > UINT64_MAX - offset) return false;
    return readExactAt(fd, baseOffset + offset, target, bytes);
}
bool safeRelativePath(const std::string& path) {
    if (path.empty() || path.front() == '/' || path.front() == '\\') return false;
    if (path.size() >= 2 && path[1] == ':') return false;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find_first_of("/\\", start);
        const std::string part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}
}

bool Ps2FatReader::parseFd(int fd, uint64_t tableSize, Ps2FatReport& out, std::string& error) const {
    return parseFdRange(fd, 0, tableSize, out, error);
}

bool Ps2FatReader::parseFdRange(int fd, uint64_t baseOffset, uint64_t tableSize,
                                Ps2FatReport& out, std::string& error) const {
    out = Ps2FatReport{};
    out.tableBytes = tableSize;
    if (fd < 0) { error = "Неверный файловый дескриптор SOUNDPS2.FAT."; return false; }
    if (baseOffset > UINT64_MAX - tableSize) { error = "Диапазон SOUNDPS2.FAT переполняет смещение."; return false; }
    if (tableSize < 20) { error = "Файл SOUNDPS2.FAT короче одной записи."; return false; }
    if (tableSize > kMaxTableBytes) { error = "SOUNDPS2.FAT превышает лимит разбора 64 МиБ."; return false; }
    struct stat st{};
    if (::fstat(fd, &st) == 0 && st.st_size > 0 && baseOffset + tableSize > static_cast<uint64_t>(st.st_size)) {
        error = "Диапазон SOUNDPS2.FAT выходит за границы файла."; return false;
    }

    uint64_t position = 0;
    while (position < tableSize) {
        if (out.entries.size() >= kMaxEntries) {
            error = "SOUNDPS2.FAT превышает лимит в 100000 записей.";
            return false;
        }
        if (tableSize - position < 20) {
            error = "Обрезан заголовок записи SOUNDPS2.FAT по смещению " + std::to_string(position) + ".";
            return false;
        }
        uint8_t header[20]{};
        if (!readExactAtRange(fd, baseOffset, position, header, sizeof(header))) {
            error = "Не удалось прочитать заголовок FAT по смещению " + std::to_string(position) + ".";
            return false;
        }
        const uint32_t recordOffset = le32(header);
        const uint32_t dataOffset = le32(header + 4);
        const uint32_t dataSize = le32(header + 8);
        const uint32_t flags = le32(header + 12);
        const uint32_t nameBytes = le32(header + 16);
        if (recordOffset != position) {
            error = "Смещение записи FAT не совпадает с её позицией в таблице.";
            return false;
        }
        if (nameBytes == 0 || nameBytes > 4096 || nameBytes > tableSize - position - 20) {
            error = "Некорректная длина имени в записи FAT.";
            return false;
        }
        std::string name(nameBytes, '\0');
        if (!readExactAtRange(fd, baseOffset, position + 20, name.data(), nameBytes)) {
            error = "Не удалось прочитать путь из записи FAT.";
            return false;
        }
        if (name.back() != '\0' || name.find('\0') != name.size() - 1) {
            error = "Путь FAT не завершается единственным нулевым байтом.";
            return false;
        }
        name.pop_back();
        if (!safeRelativePath(name)) {
            error = "В FAT найден абсолютный путь или переход на родительский каталог.";
            return false;
        }
        if (uint64_t(dataOffset) + uint64_t(dataSize) > UINT32_MAX + uint64_t(1)) {
            error = "Диапазон данных FAT переполняет 32-битное смещение.";
            return false;
        }
        Ps2FatEntry entry;
        entry.recordOffset = recordOffset;
        entry.dataOffset = dataOffset;
        entry.dataSize = dataSize;
        entry.flags = flags;
        entry.path = std::move(name);
        out.requiredBigBytes = std::max(out.requiredBigBytes, uint64_t(dataOffset) + dataSize);
        out.entries.push_back(std::move(entry));
        position += 20 + nameBytes;
    }
    out.entriesParsed = out.entries.size();
    return true;
}

std::string Ps2FatReader::formatReport(const Ps2FatReport& report, uint64_t bigSize,
                                       size_t maxVisibleEntries) {
    std::ostringstream out;
    out << "Индекс звука PS2: SOUNDPS2.FAT\n"
        << "Размер таблицы: " << report.tableBytes << " байт; записей: " << report.entriesParsed
        << "; минимальный размер BIG: " << report.requiredBigBytes << " байт\n";
    if (bigSize == UINT64_MAX) out << "SOUNDPS2.BIG: не найден\n";
    else out << "Размер SOUNDPS2.BIG: " << bigSize << " байт\n"
             << "Проверка диапазонов FAT: " << (bigSize >= report.requiredBigBytes ? "пройдена" : "ОШИБКА: BIG короче указанных диапазонов") << "\n";
    out << "№\tсмещение данных\tбайт\tфлаги\tпуть\n";
    const size_t visible = std::min(report.entries.size(), maxVisibleEntries);
    for (size_t i = 0; i < visible; ++i) {
        const auto& e = report.entries[i];
        std::string path = e.path;
        std::replace(path.begin(), path.end(), '\n', ' ');
        std::replace(path.begin(), path.end(), '\r', ' ');
        out << i << '\t' << e.dataOffset << '\t' << e.dataSize << '\t' << e.flags << '\t' << path << '\n';
    }
    if (visible < report.entries.size()) out << "… пропущено записей: " << (report.entries.size() - visible) << "\n";
    return out.str();
}
} // namespace tmnt::resources
