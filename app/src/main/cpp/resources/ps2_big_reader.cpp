#include "ps2_big_reader.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace tmnt::resources {
namespace {
bool readExactAt(int fd, uint64_t base, uint64_t offset, void* destination, size_t bytes) {
    if (base > UINT64_MAX - offset) return false;
    const uint64_t absolute = base + offset;
    if (absolute > static_cast<uint64_t>(INT64_MAX) || bytes > static_cast<uint64_t>(INT64_MAX) - absolute) return false;
    auto* out = static_cast<uint8_t*>(destination);
    size_t done = 0;
    while (done < bytes) {
        const ssize_t n = ::pread(fd, out + done, bytes - done, static_cast<off_t>(absolute + done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
std::string formatHex(uint64_t value) {
    std::ostringstream out;
    out << "0x" << std::hex << value;
    return out.str();
}
std::string bytesHex(const uint8_t* bytes, size_t length) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (size_t i = 0; i < length; ++i) {
        if (i) out << ' ';
        out << std::setw(2) << static_cast<unsigned>(bytes[i]);
    }
    return out.str();
}
bool looksLikePath(const std::string& value) {
    if (value.empty()) return false;
    bool hasAlphaNumeric = false;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            hasAlphaNumeric = true;
        } else if (c != '_' && c != '-' && c != '.' && c != '/') {
            return false;
        }
    }
    return hasAlphaNumeric;
}
}

bool Ps2BigReader::inspectFdRange(int fd, uint64_t baseOffset, uint64_t archiveBytes,
                                  Ps2BigReport& out, std::string& error) const {
    out = Ps2BigReport{};
    out.archiveBytes = archiveBytes;
    if (fd < 0) { error = "Неверный файловый дескриптор BF."; return false; }
    if (archiveBytes < kNamesTable) { error = "TURTLES.BF короче таблиц заголовка."; return false; }
    if (baseOffset > UINT64_MAX - archiveBytes) { error = "Диапазон TURTLES.BF переполняет смещение."; return false; }
    struct stat st{};
    if (::fstat(fd, &st) == 0 && st.st_size > 0) {
        const uint64_t imageBytes = static_cast<uint64_t>(st.st_size);
        if (baseOffset > imageBytes || archiveBytes > imageBytes - baseOffset) {
            error = "Диапазон TURTLES.BF выходит за границы ISO."; return false;
        }
    }

    uint8_t header[12]{};
    if (!readExactAt(fd, baseOffset, 0, header, sizeof(header))) { error = "Не удалось прочитать заголовок TURTLES.BF."; return false; }
    if (std::memcmp(header, "BIG\0", 4) != 0) { error = "Сигнатура TURTLES.BF не равна BIG\\0."; return false; }
    out.opaqueHeaderWord = le32(header + 4);
    if (out.opaqueHeaderWord != 0x2a) {
        error = "Неподдерживаемый параметр PS2 BIG (ожидался Jade BIG 0x2a, получено " +
                formatHex(out.opaqueHeaderWord) + ").";
        return false;
    }
    out.entryCount = le32(header + 8);
    if (out.entryCount == 0 || out.entryCount > kMaxEntries) {
        error = "Число ресурсов TURTLES.BF равно нулю или превышает безопасный лимит."; return false;
    }
    const uint64_t offsetsEnd = kOffsetTable + uint64_t(out.entryCount) * 8;
    const uint64_t namesEnd = kNamesTable + uint64_t(out.entryCount) * kNameRecordBytes;
    if (offsetsEnd > kNamesTable || namesEnd > archiveBytes) {
        error = "Таблица смещений или таблица имён TURTLES.BF выходит за допустимые границы."; return false;
    }
    out.offsetsTableEnd = offsetsEnd;
    out.namesTableEnd = namesEnd;

    const size_t offsetTableBytes = static_cast<size_t>(uint64_t(out.entryCount) * 8);
    std::vector<uint8_t> offsetTable(offsetTableBytes);
    if (!readExactAt(fd, baseOffset, kOffsetTable, offsetTable.data(), offsetTable.size())) {
        error = "Не удалось прочитать таблицу смещений TURTLES.BF."; return false;
    }
    uint64_t currentOffset = le32(offsetTable.data());
    if (currentOffset < namesEnd || currentOffset > archiveBytes) {
        error = "Первый блок TURTLES.BF перекрывает метаданные или выходит за границы архива."; return false;
    }

    const size_t listed = std::min<size_t>(out.entryCount, kMaxListedEntries);
    out.entries.reserve(listed);
    std::vector<uint8_t> namesBlock(listed * kNameRecordBytes);
    if (!namesBlock.empty() && !readExactAt(fd, baseOffset, kNamesTable, namesBlock.data(), namesBlock.size())) {
        error = "Не удалось прочитать таблицу имён TURTLES.BF."; return false;
    }
    for (uint32_t i = 0; i < out.entryCount; ++i) {
        const uint64_t nextOffset = i + 1 < out.entryCount
            ? le32(offsetTable.data() + size_t(i + 1) * 8) : archiveBytes;
        if (nextOffset < currentOffset || nextOffset > archiveBytes ||
            nextOffset - currentOffset > UINT32_MAX || currentOffset > UINT32_MAX) {
            error = "Смещения ресурсов TURTLES.BF не возрастают или выходят за границы формата."; return false;
        }

        if (i < listed) {
            const uint8_t* metadata = namesBlock.data() + size_t(i) * kNameRecordBytes;
            const uint8_t* rawName = metadata + kNameFieldOffset;
            size_t nameLength = 0;
            while (nameLength < kNameFieldBytes && rawName[nameLength] != 0) ++nameLength;
            while (nameLength && (rawName[nameLength - 1] == ' ')) --nameLength;
            std::string name(reinterpret_cast<const char*>(rawName), nameLength);
            if (!looksLikePath(name)) name.clear();
            uint8_t payloadPrefix[16]{};
            const uint64_t payloadBytes = nextOffset - currentOffset;
            const size_t prefixBytes = static_cast<size_t>(std::min<uint64_t>(payloadBytes, sizeof(payloadPrefix)));
            if (prefixBytes && !readExactAt(fd, baseOffset, currentOffset, payloadPrefix, prefixBytes)) {
                error = "Не удалось прочитать сигнатуру ресурса TURTLES.BF."; return false;
            }
            uint8_t rawHash[32]{};
            std::memcpy(rawHash, metadata + kHashFieldOffset, sizeof(rawHash));
            const uint32_t lengthField = prefixBytes >= 4 ? le32(payloadPrefix) : 0;
            std::array<uint32_t, 5> opaqueFields{};
            for (size_t field = 0; field < opaqueFields.size(); ++field)
                opaqueFields[field] = le32(metadata + field * 4);
            out.entries.push_back({static_cast<uint32_t>(currentOffset),
                                   static_cast<uint32_t>(payloadBytes),
                                   std::move(name), bytesHex(payloadPrefix, prefixBytes),
                                   lengthField, payloadBytes >= 4 && uint64_t(lengthField) + 4 == payloadBytes,
                                   opaqueFields, bytesHex(rawHash, sizeof(rawHash))});
        }
        currentOffset = nextOffset;
    }
    out.truncatedListing = out.entryCount > listed;
    return true;
}

std::string Ps2BigReader::formatReport(const Ps2BigReport& report) {
    const size_t named = static_cast<size_t>(std::count_if(report.entries.begin(), report.entries.end(),
        [](const Ps2BigEntry& entry) { return !entry.name.empty(); }));
    const size_t lengthMatches = static_cast<size_t>(std::count_if(report.entries.begin(), report.entries.end(),
        [](const Ps2BigEntry& entry) { return entry.payloadLengthMatches; }));
    std::ostringstream out;
    out << "TURTLES.BF (индекс PS2 BIG)\n"
        << "Размер: " << report.archiveBytes << " байт; ресурсов: " << report.entryCount << "\n"
        << "Параметр Jade BIG: " << formatHex(report.opaqueHeaderWord)
        << "; таблица имён/записей заканчивается на " << formatHex(report.namesTableEnd) << "\n"
        << "Проверка префиксов: поле длины + 4 совпало с размером у " << lengthMatches
        << " из " << report.entries.size() << " прочитанных блоков. Это наблюдение, не подтверждённый тип/кодек.\n"
        << "Имя из поля записи: правдоподобных ASCII-идентификаторов " << named
        << "; также показаны 5 неизвестных u32-полей и 32-байтовое hash-поле.\n"
        << "Для BIG parameter 0x2a generic Jade layout задаёт имя на +20, hash на +88, stride 124; смещения диапазонов относительные к TURTLES.BF.\n"
        << "Сами блоки не распаковывались. Поля метаданных не интерпретируются как пути без подтверждения.\n"
        << "Формат: индекс | смещение | байты | id/имя | len32 | len+4? | первые байты | meta[0..4] | hash32\n";
    for (size_t i = 0; i < report.entries.size(); ++i) {
        const auto& entry = report.entries[i];
        out << i << " | " << entry.offset << " | " << entry.size << " | ";
        if (!entry.name.empty()) out << entry.name;
        out << " | " << formatHex(entry.payloadLengthField) << " | "
            << (entry.payloadLengthMatches ? "да" : "нет") << " | "
            << entry.prefixHex << " | ";
        for (size_t field = 0; field < entry.recordFields.size(); ++field) {
            if (field) out << ',';
            out << formatHex(entry.recordFields[field]);
        }
        out << " | " << entry.metadataHashHex << "\n";
    }
    if (report.truncatedListing) out << "ПРЕДУПРЕЖДЕНИЕ: список ограничен безопасным лимитом; не показано "
        << (report.entryCount - report.entries.size()) << " записей.\n";
    return out.str();
}
} // namespace tmnt::resources
