#include "ps2_big_reader.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iomanip>
#include <new>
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
std::string readAsciiField(const uint8_t* bytes, size_t capacity) {
    size_t length = 0;
    while (length < capacity && bytes[length] != 0) {
        if (bytes[length] < 0x20 || bytes[length] > 0x7e || bytes[length] == '|') return {};
        ++length;
    }
    while (length && bytes[length - 1] == ' ') --length;
    return std::string(reinterpret_cast<const char*>(bytes), length);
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
            const std::string resourceId = readAsciiField(metadata + kIdTailOffset, kIdTailBytes);
            const std::string storedName = readAsciiField(metadata + kStoredNameOffset, kStoredNameBytes);
            uint8_t payloadPrefix[16]{};
            const uint64_t payloadBytes = nextOffset - currentOffset;
            const size_t prefixBytes = static_cast<size_t>(std::min<uint64_t>(payloadBytes, sizeof(payloadPrefix)));
            if (prefixBytes && !readExactAt(fd, baseOffset, currentOffset, payloadPrefix, prefixBytes)) {
                error = "Не удалось прочитать сигнатуру ресурса TURTLES.BF."; return false;
            }
            const uint32_t lengthField = prefixBytes >= 4 ? le32(payloadPrefix) : 0;
            std::array<uint32_t, 5> prefixWords{};
            for (size_t field = 0; field < prefixWords.size(); ++field)
                prefixWords[field] = le32(metadata + field * 4);
            out.entries.push_back({static_cast<uint32_t>(currentOffset),
                                   static_cast<uint32_t>(payloadBytes),
                                   resourceId, storedName, bytesHex(payloadPrefix, prefixBytes),
                                   lengthField, payloadBytes >= 4 && uint64_t(lengthField) + 4 == payloadBytes,
                                   prefixWords, le32(metadata + kRecordWord84Offset)});
        }
        currentOffset = nextOffset;
    }
    out.truncatedListing = out.entryCount > listed;
    return true;
}

bool Ps2BigReader::readEntryFdRange(int sourceFd, uint64_t baseOffset, uint64_t archiveBytes,
                                    uint32_t entryIndex, std::vector<uint8_t>& bytes,
                                    std::string& error) const {
    bytes.clear();
    Ps2BigReport report;
    if (!inspectFdRange(sourceFd, baseOffset, archiveBytes, report, error)) return false;
    if (entryIndex >= report.entries.size()) {
        error = "Номер ресурса отсутствует в ограниченном индексе TURTLES.BF."; return false;
    }
    const Ps2BigEntry& entry = report.entries[entryIndex];
    return readRangeFdRange(sourceFd, baseOffset, archiveBytes, entry.offset, entry.size, bytes, error);
}

bool Ps2BigReader::readRangeFdRange(int sourceFd, uint64_t baseOffset, uint64_t archiveBytes,
                                    uint64_t resourceOffset, uint32_t resourceBytes,
                                    std::vector<uint8_t>& bytes, std::string& error) const {
    bytes.clear();
    if (sourceFd < 0 || baseOffset > UINT64_MAX - archiveBytes ||
        resourceOffset > archiveBytes || resourceBytes > archiveBytes - resourceOffset) {
        error = "Диапазон выбранного ресурса выходит за допустимые границы.";
        return false;
    }
    struct stat st{};
    if (::fstat(sourceFd, &st) == 0 && st.st_size > 0) {
        const uint64_t imageBytes = static_cast<uint64_t>(st.st_size);
        if (baseOffset > imageBytes || archiveBytes > imageBytes - baseOffset) {
            error = "Диапазон TURTLES.BF выходит за границы ISO.";
            return false;
        }
    }
    try {
        bytes.resize(resourceBytes);
    } catch (const std::bad_alloc&) {
        error = "Недостаточно памяти для анализа выбранного сырого ресурса.";
        return false;
    }
    if (!bytes.empty() && !readExactAt(sourceFd, baseOffset, resourceOffset, bytes.data(), bytes.size())) {
        bytes.clear();
        error = "Не удалось полностью прочитать выбранный ресурс.";
        return false;
    }
    error.clear();
    return true;
}

bool Ps2BigReader::copyEntryFdRange(int sourceFd, uint64_t baseOffset, uint64_t archiveBytes,
                                    uint32_t entryIndex, int outputFd, uint32_t& bytesCopied,
                                    std::string& error) const {
    bytesCopied = 0;
    if (sourceFd < 0 || outputFd < 0) { error = "Неверный файловый дескриптор источника или назначения."; return false; }
    if (archiveBytes < kNamesTable || baseOffset > UINT64_MAX - archiveBytes) {
        error = "Диапазон TURTLES.BF слишком мал или переполняет смещение."; return false;
    }
    struct stat st{};
    if (::fstat(sourceFd, &st) == 0 && st.st_size > 0) {
        const uint64_t imageBytes = static_cast<uint64_t>(st.st_size);
        if (baseOffset > imageBytes || archiveBytes > imageBytes - baseOffset) {
            error = "Диапазон TURTLES.BF выходит за границы ISO."; return false;
        }
    }
    uint8_t header[12]{};
    if (!readExactAt(sourceFd, baseOffset, 0, header, sizeof(header)) || std::memcmp(header, "BIG\0", 4) != 0) {
        error = "Не удалось прочитать заголовок TURTLES.BF или сигнатура BIG неверна."; return false;
    }
    if (le32(header + 4) != 0x2a) { error = "Поддерживается только PS2 Jade BIG с параметром 0x2a."; return false; }
    const uint32_t entryCount = le32(header + 8);
    if (entryCount == 0 || entryCount > kMaxEntries || entryIndex >= entryCount) {
        error = "Номер ресурса вне диапазона таблицы TURTLES.BF."; return false;
    }
    const uint64_t offsetsEnd = kOffsetTable + uint64_t(entryCount) * 8;
    const uint64_t namesEnd = kNamesTable + uint64_t(entryCount) * kNameRecordBytes;
    if (offsetsEnd > kNamesTable || namesEnd > archiveBytes) {
        error = "Таблица ресурсов TURTLES.BF повреждена или выходит за границы."; return false;
    }
    uint8_t startBytes[4]{};
    if (!readExactAt(sourceFd, baseOffset, kOffsetTable + uint64_t(entryIndex) * 8, startBytes, sizeof(startBytes))) {
        error = "Не удалось прочитать начальное смещение выбранного ресурса."; return false;
    }
    const uint64_t start = le32(startBytes);
    uint64_t end = archiveBytes;
    if (entryIndex + 1 < entryCount) {
        uint8_t nextBytes[4]{};
        if (!readExactAt(sourceFd, baseOffset, kOffsetTable + uint64_t(entryIndex + 1) * 8,
                         nextBytes, sizeof(nextBytes))) {
            error = "Не удалось прочитать смещение следующего ресурса."; return false;
        }
        end = le32(nextBytes);
    }
    if (start < namesEnd || end < start || end > archiveBytes || end - start > UINT32_MAX) {
        error = "Диапазон выбранного ресурса недопустим или превышает возможности формата."; return false;
    }
    uint64_t remaining = end - start;
    std::array<uint8_t, 64 * 1024> buffer{};
    uint64_t cursor = start;
    while (remaining) {
        const size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
        if (!readExactAt(sourceFd, baseOffset, cursor, buffer.data(), chunk)) {
            error = "Не удалось полностью прочитать выбранный ресурс."; return false;
        }
        size_t written = 0;
        while (written < chunk) {
            const ssize_t n = ::write(outputFd, buffer.data() + written, chunk - written);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { error = "Не удалось записать выбранный ресурс в файл назначения."; return false; }
            written += static_cast<size_t>(n);
        }
        cursor += chunk;
        remaining -= chunk;
        bytesCopied += static_cast<uint32_t>(chunk);
    }
    return true;
}

std::string Ps2BigReader::formatReport(const Ps2BigReport& report) {
    const size_t named = static_cast<size_t>(std::count_if(report.entries.begin(), report.entries.end(),
        [](const Ps2BigEntry& entry) { return !entry.storedName.empty(); }));
    const size_t identified = static_cast<size_t>(std::count_if(report.entries.begin(), report.entries.end(),
        [](const Ps2BigEntry& entry) { return !entry.resourceId.empty(); }));
    const size_t lengthMatches = static_cast<size_t>(std::count_if(report.entries.begin(), report.entries.end(),
        [](const Ps2BigEntry& entry) { return entry.payloadLengthMatches; }));
    std::ostringstream out;
    out << "TURTLES.BF (индекс PS2 BIG)\n"
        << "Размер: " << report.archiveBytes << " байт; ресурсов: " << report.entryCount << "\n"
        << "Параметр Jade BIG: " << formatHex(report.opaqueHeaderWord)
        << "; таблица имён/записей заканчивается на " << formatHex(report.namesTableEnd) << "\n"
        << "Проверка префиксов: поле длины + 4 совпало с размером у " << lengthMatches
        << " из " << report.entries.size() << " прочитанных блоков. Это наблюдение, не подтверждённый тип/кодек.\n"
        << "Записи: непустых печатных строк в поле +20: " << identified
        << "; в поле +88: " << named << ". Это значения из индекса, семантика не подтверждена.\n"
        << "Фактические данные этого диска показывают hex-подобные строки на +20 и имена/фрагменты имён на +88; прежняя трактовка их как имени и hash была неверной. Stride: 124 байта.\n"
        << "Сами блоки не распаковывались. Идентификаторы и строки не считаются путями/хэшами без подтверждения.\n"
        << "Формат: индекс | смещение | байты | +20 строка | len32 | len+4? | первые байты | первые u32 | +84 | +88 строка\n";
    for (size_t i = 0; i < report.entries.size(); ++i) {
        const auto& entry = report.entries[i];
        out << i << " | " << entry.offset << " | " << entry.size << " | ";
        out << entry.resourceId << " | " << formatHex(entry.payloadLengthField) << " | "
            << (entry.payloadLengthMatches ? "да" : "нет") << " | "
            << entry.prefixHex << " | ";
        for (size_t field = 0; field < entry.recordPrefixWords.size(); ++field) {
            if (field) out << ',';
            out << formatHex(entry.recordPrefixWords[field]);
        }
        out << " | " << formatHex(entry.recordWord84) << " | " << entry.storedName << "\n";
    }
    if (report.truncatedListing) out << "ПРЕДУПРЕЖДЕНИЕ: список ограничен безопасным лимитом; не показано "
        << (report.entryCount - report.entries.size()) << " записей.\n";
    return out.str();
}
} // namespace tmnt::resources
