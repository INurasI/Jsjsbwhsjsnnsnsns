#include "ps2_resource_decoder.h"
#include "lzokay.hpp"
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <map>
#include <sstream>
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
                                      std::string& error) const {
    output.clear();
    stats = PopLzoStats{};
    if (!input || inputBytes < 12) { error = "Ресурс слишком короткий для LZO-контейнера."; return false; }
    stats.storedLength = le32(input);
    if (stats.storedLength != inputBytes - 4) {
        error = "Внутреннее поле размера не совпадает с длиной выбранного ресурса."; return false;
    }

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
        if (stats.decodedBytes > kMaxDecodedBytes - decodedBytes) {
            error = "Распакованный ресурс превышает безопасный лимит 512 МиБ."; return false;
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
                    if (!value.empty() && report.gameObjectNames.size() < 128)
                        report.gameObjectNames.push_back(std::move(value));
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
    out << "GameObject .gao names (up to 128):\n";
    for (const auto& name : entries.gameObjectNames) out << "  " << name << "\n";
    out << "This is an experimental Jade-format interpretation; it does not yet decode meshes, textures, animation, or gameplay.\n";
    return out.str();
}

} // namespace tmnt::resources
