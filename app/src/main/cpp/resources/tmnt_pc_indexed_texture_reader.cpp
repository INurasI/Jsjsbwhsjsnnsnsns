#include "tmnt_pc_indexed_texture_reader.h"

#include "tmnt_pc_file_entry_reader.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <unordered_map>

namespace tmnt::resources {
namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) |
           (static_cast<uint32_t>(p[3]) << 24U);
}
} // namespace

bool TmntPcIndexedTextureReader::parse(const uint8_t* decodedEntries, size_t decodedBytes,
                                       uint32_t textureKey, TmntPcIndexedTexture& out,
                                       std::string& error) const {
    out = TmntPcIndexedTexture{};
    error.clear();
    const auto fail = [&](const char* message) {
        out = TmntPcIndexedTexture{};
        error = message;
        return false;
    };
    if (decodedEntries == nullptr || decodedBytes == 0)
        return fail("decoded PC resource is empty");

    try {
        std::vector<TmntPcFileEntry> entries;
        TmntPcFileEntryReader entryReader;
        if (!entryReader.read(decodedEntries, decodedBytes, entries, error)) return false;

        std::unordered_map<uint32_t, std::vector<const TmntPcFileEntry*>> byKey;
        byKey.reserve(entries.size());
        for (const auto& entry : entries) byKey[entry.key].push_back(&entry);
        const auto found = byKey.find(textureKey);
        if (found == byKey.end()) return fail("texture key is absent from this resource");

        const TmntPcFileEntry* descriptorEntry = nullptr;
        size_t descriptors = 0;
        for (const TmntPcFileEntry* entry : found->second) {
            if (entry->type != textureKey || entry->payloadSize != kDescriptorBytes) continue;
            const uint8_t* payload = decodedEntries + entry->payloadOffset;
            if (readLe32(payload) != textureKey) continue;
            descriptorEntry = entry;
            ++descriptors;
        }
        if (descriptors != 1)
            return fail(descriptors == 0 ? "no supported 60-byte texture descriptor" :
                                          "texture descriptor key is ambiguous");

        const uint8_t* descriptor = decodedEntries + descriptorEntry->payloadOffset;
        const uint32_t width = readLe32(descriptor + 44);
        const uint32_t height = readLe32(descriptor + 48);
        const uint32_t maxMipLevel = readLe32(descriptor + 52);
        const uint32_t paletteKey = readLe32(descriptor + 56);
        if (width == 0 || height == 0 || width > kMaxDimension || height > kMaxDimension ||
            maxMipLevel > kMaxMipLevel)
            return fail("texture dimensions or mip level exceed the supported subset");

        std::vector<TmntPcIndexedMip> mipLevels;
        mipLevels.reserve(static_cast<size_t>(maxMipLevel) + 1);
        uint64_t totalIndices = 0;
        for (uint32_t level = 0; level <= maxMipLevel; ++level) {
            const uint32_t mipWidth = std::max(1u, width >> level);
            const uint32_t mipHeight = std::max(1u, height >> level);
            const uint64_t mipBytes = static_cast<uint64_t>(mipWidth) * mipHeight;
            if (mipBytes > kMaxIndexBytes || totalIndices > kMaxIndexBytes - mipBytes)
                return fail("indexed texture mip chain exceeds the byte limit");
            mipLevels.push_back({mipWidth, mipHeight, static_cast<size_t>(totalIndices),
                                 static_cast<size_t>(mipBytes)});
            totalIndices += mipBytes;
        }
        if (totalIndices > std::numeric_limits<size_t>::max() - kDescriptorBytes)
            return fail("indexed texture extent overflows the host size type");
        const size_t expectedPayloadBytes = kDescriptorBytes + static_cast<size_t>(totalIndices);

        const TmntPcFileEntry* pixelEntry = nullptr;
        size_t pixelEntries = 0;
        for (const TmntPcFileEntry* entry : found->second) {
            if (entry->type != textureKey || entry->payloadSize != expectedPayloadBytes) continue;
            const uint8_t* payload = decodedEntries + entry->payloadOffset;
            if (std::memcmp(payload, descriptor, kDescriptorBytes) != 0) continue;
            pixelEntry = entry;
            ++pixelEntries;
        }
        if (pixelEntries != 1)
            return fail(pixelEntries == 0 ? "no same-key pixel record matches the exact mip extent" :
                                           "same-key pixel record is ambiguous");

        const TmntPcFileEntry* paletteEntry = nullptr;
        size_t palettes = 0;
        const auto paletteRecords = byKey.find(paletteKey);
        if (paletteRecords != byKey.end()) {
            for (const TmntPcFileEntry* entry : paletteRecords->second) {
                if (entry->type != paletteKey || entry->payloadSize != kPaletteRecordBytes) continue;
                const uint8_t* payload = decodedEntries + entry->payloadOffset;
                if (readLe32(payload) != paletteKey) continue;
                paletteEntry = entry;
                ++palettes;
            }
        }
        if (palettes != 1)
            return fail(palettes == 0 ? "no supported 1,028-byte palette candidate" :
                                        "palette key is ambiguous in this resource");

        TmntPcIndexedTexture parsed;
        parsed.key = textureKey;
        parsed.paletteKey = paletteKey;
        parsed.width = width;
        parsed.height = height;
        parsed.maxMipLevel = maxMipLevel;
        parsed.mipLevels = std::move(mipLevels);
        const uint8_t* palette = decodedEntries + paletteEntry->payloadOffset;
        std::copy_n(palette + 4, kPaletteBodyBytes, parsed.paletteBytes.begin());
        const uint8_t* pixelPayload = decodedEntries + pixelEntry->payloadOffset;
        parsed.indices.assign(pixelPayload + kDescriptorBytes,
                              pixelPayload + expectedPayloadBytes);
        out = std::move(parsed);
        error.clear();
        return true;
    } catch (const std::bad_alloc&) {
        return fail("indexed texture allocation failed");
    } catch (...) {
        return fail("indexed texture parsing failed unexpectedly");
    }
}

} // namespace tmnt::resources
