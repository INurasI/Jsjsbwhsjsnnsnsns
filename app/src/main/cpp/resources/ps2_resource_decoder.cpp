#include "ps2_resource_decoder.h"
#include "lzokay.hpp"
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <map>
#include <new>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace tmnt::resources {
namespace {
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
bool isZeroPadding(const uint8_t* p, size_t size) {
    return std::all_of(p, p + size, [](uint8_t value) { return value == 0; });
}
std::string typeName(uint32_t type) {
    char text[5]{};
    for (size_t i = 0; i < 4; ++i) {
        const uint8_t c = static_cast<uint8_t>(type >> (i * 8));
        if (c < 0x20 || c > 0x7e) return "0x" + [&] {
            std::ostringstream out; out << std::hex << std::setfill('0') << std::setw(8) << type; return out.str();
        }();
        text[i] = static_cast<char>(c);
    }
    return std::string("'") + text + "'";
}
}

bool Ps2ResourceDecoder::decodePopLzo(const uint8_t* input, size_t inputBytes,
                                      std::vector<uint8_t>& output, PopLzoStats& stats,
                                      std::string& error, size_t maxDecodedBytes) const {
    output.clear();
    stats = PopLzoStats{};
    if (!input || inputBytes < 12) { error = "Ресурс слишком короткий для LZO-контейнера."; return false; }
    stats.storedLength = le32(input);
    if (stats.storedLength != inputBytes - 4) {
        error = "Внутреннее поле размера не совпадает с длиной выбранного ресурса."; return false;
    }
    maxDecodedBytes = std::min(maxDecodedBytes, kMaxDecodedBytes);

    size_t pos = 4;
    bool sawFinalChunk = false;
    while (pos + 8 <= inputBytes) {
        const uint32_t decodedBytes = le32(input + pos);
        const uint32_t encodedBytes = le32(input + pos + 4);
        pos += 8;
        if (decodedBytes == 0 || encodedBytes == 0) {
            if (!isZeroPadding(input + pos - 8, inputBytes - (pos - 8))) {
                error = "После терминатора LZO найдены неожиданные данные."; return false;
            }
            stats.trailingPaddingBytes = inputBytes - (pos - 8);
            sawFinalChunk = true;
            break;
        }
        if (decodedBytes > kChunkBytes || encodedBytes > inputBytes - pos) {
            error = "Размер LZO-блока выходит за границы чанка или ресурса."; return false;
        }
        if (decodedBytes > maxDecodedBytes || stats.decodedBytes > maxDecodedBytes - decodedBytes) {
            error = "Распакованный ресурс превышает установленный лимит памяти."; return false;
        }

        const size_t outputStart = output.size();
        output.resize(outputStart + decodedBytes);
        if (decodedBytes == encodedBytes) {
            std::memcpy(output.data() + outputStart, input + pos, encodedBytes);
        } else {
            size_t actual = 0;
            const auto result = lzokay::decompress(input + pos, encodedBytes,
                                                    output.data() + outputStart, decodedBytes, actual);
            if (result < lzokay::EResult::Success || actual != decodedBytes) {
                output.resize(outputStart);
                error = "Декодер LZO1X отклонил сжатый блок (код " +
                        std::to_string(static_cast<int>(result)) + ").";
                return false;
            }
        }
        pos += encodedBytes;
        stats.decodedBytes += decodedBytes;
        ++stats.chunkCount;
        if (decodedBytes < kChunkBytes) { sawFinalChunk = true; break; }
    }
    if (!sawFinalChunk) {
        error = "Поток LZO не завершился коротким последним блоком или явным терминатором.";
        output.clear(); return false;
    }
    if (pos < inputBytes) {
        if (!isZeroPadding(input + pos, inputBytes - pos)) {
            error = "После последнего блока LZO найдены неожиданные байты.";
            output.clear(); return false;
        }
        stats.trailingPaddingBytes = inputBytes - pos;
    }
    if (stats.chunkCount == 0 || output.size() != stats.decodedBytes) {
        error = "Поток LZO не содержит распакованных данных.";
        output.clear(); return false;
    }
    return true;
}

bool Ps2ResourceDecoder::inspectFileEntries(const uint8_t* data, size_t dataBytes,
                                           JadeFileEntryReport& report, std::string& error) const {
    report = JadeFileEntryReport{};
    if (!data || dataBytes < 12) { error = "Распакованный ресурс короче заголовка FileEntry."; return false; }
    std::map<uint32_t, size_t> counts;
    size_t pos = 0;
    while (pos < dataBytes) {
        if (report.entryCount >= kMaxFileEntries) {
            error = "FileEntry-поток превышает безопасный предел 250000 записей."; return false;
        }
        const size_t recordOffset = pos;
        const size_t fileEntryIndex = report.entryCount;
        const size_t remaining = dataBytes - pos;
        if (remaining < 12) {
            if (isZeroPadding(data + pos, remaining)) { pos = dataBytes; break; }
            error = "В конце FileEntry-потока остался неполный заголовок."; return false;
        }
        const uint32_t payloadBytes = le32(data + pos);
        const uint32_t magic = le32(data + pos + 4);
        if (magic != kFileEntryMagic) {
            if (isZeroPadding(data + pos, remaining)) { pos = dataBytes; break; }
            error = "Маркер FileEntry не совпал с наблюдаемым 0xEEFFC099 на смещении 0x";
            std::ostringstream where; where << std::hex << pos; error += where.str();
            return false;
        }
        if (payloadBytes > remaining - 12) {
            error = "Размер FileEntry выходит за границы распакованного ресурса."; return false;
        }
        const size_t payloadOffset = pos + 12;
        const uint32_t type = payloadBytes >= 4 ? le32(data + payloadOffset) : 0;
        const uint32_t recordKey = le32(data + recordOffset + 8);
        report.records.push_back({fileEntryIndex, recordKey, type, payloadBytes, recordOffset, payloadOffset});
        ++counts[type];

        if (type == 0x6f61672e && payloadBytes >= 20) { // '.gao'
            const uint32_t nameBytes = le32(data + payloadOffset + 16);
            if (nameBytes > 0 && nameBytes <= 4096 && nameBytes <= payloadBytes - 20) {
                const uint8_t* name = data + payloadOffset + 20;
                bool printable = true;
                for (uint32_t i = 0; i < nameBytes; ++i) {
                    if (name[i] == 0 && i + 1 == nameBytes) continue;
                    if (name[i] < 0x20 || name[i] > 0x7e) { printable = false; break; }
                }
                if (printable) {
                    std::string value(reinterpret_cast<const char*>(name), nameBytes);
                    while (!value.empty() && value.back() == '\0') value.pop_back();
                    if (!value.empty()) {
                        uint32_t referenceA = 0, referenceB = 0;
                        bool hasReferencePair = false;
                        if (payloadBytes >= 20 && le32(data + payloadOffset + 4) == 13 &&
                            (le32(data + payloadOffset + 12) & 0x5000U) == 0x5000U) {
                            // For the observed binary v13 layout, the visual's
                            // first two Jade references follow the 68-byte matrix
                            // and one 24-byte AABB: geometry then material. An
                            // optional OBBox contributes another 24-byte box.
                            const uint32_t identity = le32(data + payloadOffset + 12);
                            const size_t linkOffset = size_t(nameBytes) + 122 +
                                ((identity & 0x00080000U) != 0 ? 24U : 0U);
                            if (linkOffset <= payloadBytes && payloadBytes - linkOffset >= 8) {
                                referenceA = le32(data + payloadOffset + linkOffset);
                                referenceB = le32(data + payloadOffset + linkOffset + 4);
                                hasReferencePair = true;
                            }
                        }
                        report.gameObjects.push_back({fileEntryIndex, recordOffset, payloadOffset,
                                                      payloadBytes, referenceA, referenceB,
                                                      hasReferencePair, std::move(value)});
                    }
                }
            }
        }
        pos += 12 + payloadBytes;
        ++report.entryCount;
    }
    report.consumedBytes = pos;
    report.types.reserve(counts.size());
    for (const auto& pair : counts) report.types.push_back({pair.first, pair.second});
    return report.entryCount > 0;
}

bool Ps2ResourceDecoder::extractGameObjectRecord(const uint8_t* data, size_t dataBytes,
                                                 size_t gameObjectIndex,
                                                 std::vector<uint8_t>& record,
                                                 std::string& error) const {
    record.clear();
    JadeFileEntryReport entries;
    if (!inspectFileEntries(data, dataBytes, entries, error)) return false;
    if (gameObjectIndex >= entries.gameObjects.size()) {
        error = "Индекс .gao-записи вне диапазона распознанного списка."; return false;
    }
    const JadeGameObjectEntry& item = entries.gameObjects[gameObjectIndex];
    const size_t recordBytes = size_t(item.payloadBytes) + 12;
    if (item.recordOffset > dataBytes || recordBytes > dataBytes - item.recordOffset ||
        item.payloadOffset != item.recordOffset + 12) {
        error = "Диапазон выбранной FileEntry-записи выходит за границы распакованного ресурса.";
        return false;
    }
    try {
        record.resize(recordBytes);
    } catch (const std::bad_alloc&) {
        error = "Недостаточно памяти для копии выбранной .gao FileEntry."; return false;
    }
    std::memcpy(record.data(), data + item.recordOffset, recordBytes);
    error.clear();
    return true;
}

bool Ps2ResourceDecoder::extractFileEntryPayloadByKey(const uint8_t* data, size_t dataBytes,
                                                        uint32_t key, std::vector<uint8_t>& payload,
                                                        std::string& error) const {
    payload.clear();
    JadeFileEntryReport entries;
    if (!inspectFileEntries(data, dataBytes, entries, error)) return false;
    const JadeFileEntryRecord* match = nullptr;
    for (const auto& record : entries.records) {
        if (record.key != key) continue;
        if (match) { error = "Selected FileEntry key is ambiguous (duplicate key)."; return false; }
        match = &record;
    }
    if (!match) { error = "Selected FileEntry key was not found in the decoded resource."; return false; }
    if (match->payloadOffset > dataBytes || match->payloadBytes > dataBytes - match->payloadOffset) {
        error = "Selected FileEntry payload range exceeds the decoded resource."; return false;
    }
    try {
        payload.assign(data + match->payloadOffset, data + match->payloadOffset + match->payloadBytes);
    } catch (const std::bad_alloc&) {
        error = "Insufficient memory for the selected FileEntry payload."; return false;
    }
    error.clear();
    return true;
}

std::string Ps2ResourceDecoder::formatReport(const PopLzoStats& stats,
                                            const JadeFileEntryReport& entries) {
    std::ostringstream out;
    out << "PS2 Jade resource probe\n"
        << "LZO1X chunks: " << stats.chunkCount << "; encoded bytes: " << stats.storedLength
        << "; decoded bytes: " << stats.decodedBytes
        << "; zero padding: " << stats.trailingPaddingBytes << "\n"
        << "Jade FileEntry records: " << entries.entryCount
        << "; parsed bytes: " << entries.consumedBytes << "\n"
        << "Types (little-endian u32):\n";
    for (const auto& item : entries.types)
        out << "  " << typeName(item.type) << " : " << item.count << "\n";
    std::unordered_map<uint32_t, std::vector<const JadeFileEntryRecord*>> recordsByKey;
    recordsByKey.reserve(entries.records.size());
    for (const auto& record : entries.records) recordsByKey[record.key].push_back(&record);
    auto printReference = [&out, &recordsByKey](const char* label, uint32_t key) {
        out << label << "=0x" << std::hex << std::setw(8) << std::setfill('0') << key << std::dec;
        const auto found = recordsByKey.find(key);
        if (found == recordsByKey.end()) { out << " (no sibling key match)"; return; }
        const auto& matches = found->second;
        out << " (" << matches.size() << " sibling match" << (matches.size() == 1 ? "" : "es") << ":";
        const size_t listed = std::min<size_t>(matches.size(), 8);
        for (size_t i = 0; i < listed; ++i) {
            const auto* match = matches[i];
            out << " FileEntry#" << match->fileEntryIndex << "/type=" << typeName(match->type);
        }
        if (listed < matches.size()) out << " ...";
        out << ')';
    };
    out << "Named .gao FileEntry records (index is zero-based for export):\n";
    const size_t shown = std::min<size_t>(entries.gameObjects.size(), 256);
    for (size_t i = 0; i < shown; ++i) {
        const auto& item = entries.gameObjects[i];
        out << "  .gao #" << i << " (FileEntry #" << item.fileEntryIndex
            << ", " << item.payloadBytes << " payload bytes): " << item.name;
        if (item.hasReferencePair) {
            out << "; candidate direct keys: ";
            printReference("A", item.referenceA); out << "; ";
            printReference("B", item.referenceB);
        }
        out << "\n";
    }
    if (shown < entries.gameObjects.size())
        out << "  ... " << (entries.gameObjects.size() - shown) << " additional .gao records not listed\n";
    out << "Where present, direct keys are a candidate Jade convention (not semantic proof).\n"
        << "Export writes the exact FileEntry record, including its 12-byte wrapper.\n";
    out << "This is an experimental Jade-format interpretation; it does not yet decode meshes, textures, animation, or gameplay.\n";
    return out.str();
}

} // namespace tmnt::resources
