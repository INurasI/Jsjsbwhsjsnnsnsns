#include "tmnt_pc_material_reader.h"


namespace tmnt::resources {
namespace {
uint32_t readU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) |
           (static_cast<uint32_t>(p[3]) << 24U);
}
} // namespace

bool TmntPcMaterialReader::parseMaterialPack(const uint8_t* payload, size_t size,
                                              std::vector<uint32_t>& keys,
                                              std::string& error) const {
    keys.clear();
    if (payload == nullptr || size < 12) {
        error = "material pack is shorter than its observed header";
        return false;
    }
    if (readU32(payload) != kMaterialPackType || readU32(payload + 4) != 0) {
        error = "material pack does not match the supported type-4/zero-word subset";
        return false;
    }
    const uint32_t count = readU32(payload + 8);
    if (count > kMaxMaterialKeys ||
        static_cast<uint64_t>(count) * 4U + 12U != size) {
        error = "material pack key-array extent or count is unsupported";
        return false;
    }
    keys.reserve(count);
    for (uint32_t i = 0; i < count; ++i) keys.push_back(readU32(payload + 12U + i * 4U));
    error.clear();
    return true;
}

bool TmntPcMaterialReader::parseMaterialRecord(const uint8_t* payload, size_t size,
                                                TmntPcMaterialRecord& out,
                                                std::string& error) const {
    if (payload == nullptr || size != kMaterialRecordBytes ||
        readU32(payload) != kMaterialRecordType ||
        readU32(payload + 4) != kObservedMaterialVersion) {
        error = "material record is outside the observed type-5/version-9/71-byte subset";
        return false;
    }
    TmntPcMaterialRecord parsed;
    parsed.version = readU32(payload + 4);
    // The corpus-linked candidate is the unaligned trailing word at byte 67.
    parsed.observedReferenceKey = readU32(payload + 67);
    for (size_t i = 0; i < parsed.opaquePayload.size(); ++i)
        parsed.opaquePayload[i] = payload[i];
    out = parsed;
    error.clear();
    return true;
}

bool TmntPcMaterialReader::parseTextureDefinition(const uint8_t* payload, size_t size,
                                                   uint32_t expectedKey,
                                                   TmntPcTextureDefinitionCandidate& out,
                                                   std::string& error) const {
    if (payload == nullptr || size != kTextureDefinitionBytes ||
        readU32(payload) != expectedKey) {
        error = "texture definition does not match the bounded self-keyed 60-byte subset";
        return false;
    }
    TmntPcTextureDefinitionCandidate parsed;
    parsed.key = expectedKey;
    for (size_t i = 0; i < parsed.words.size(); ++i)
        parsed.words[i] = readU32(payload + i * 4U);
    parsed.trailingReferenceKey = parsed.words[14];
    out = parsed;
    error.clear();
    return true;
}

} // namespace tmnt::resources
