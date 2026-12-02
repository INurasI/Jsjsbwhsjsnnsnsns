#include "resources/tmnt_pc_indexed_texture_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {
void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1] = static_cast<uint8_t>(value >> 8U);
    bytes[offset + 2] = static_cast<uint8_t>(value >> 16U);
    bytes[offset + 3] = static_cast<uint8_t>(value >> 24U);
}
void appendEntry(std::vector<uint8_t>& stream, uint32_t key,
                 const std::vector<uint8_t>& payload) {
    const size_t header = stream.size();
    stream.resize(header + 12);
    put32(stream, header, static_cast<uint32_t>(payload.size()));
    put32(stream, header + 4, tmnt::resources::TmntPcFileEntryReader::kObservedMagic);
    put32(stream, header + 8, key);
    stream.insert(stream.end(), payload.begin(), payload.end());
}
std::vector<uint8_t> makeDescriptor(uint32_t textureKey, uint32_t paletteKey,
                                    uint32_t width = 16, uint32_t height = 8,
                                    uint32_t maxMip = 2) {
    std::vector<uint8_t> descriptor(60, 0);
    put32(descriptor, 0, textureKey);
    put32(descriptor, 4, 0xffffffffU);
    put32(descriptor, 8, 0x400a000bU);
    put32(descriptor, 44, width);
    put32(descriptor, 48, height);
    put32(descriptor, 52, maxMip);
    put32(descriptor, 56, paletteKey);
    return descriptor;
}
std::vector<uint8_t> makePalette(uint32_t paletteKey) {
    std::vector<uint8_t> palette(1028, 0);
    put32(palette, 0, paletteKey);
    for (size_t i = 4; i < palette.size(); ++i)
        palette[i] = static_cast<uint8_t>((i * 37U) & 0xffU);
    return palette;
}
std::vector<uint8_t> makePixels(const std::vector<uint8_t>& descriptor, size_t indexBytes) {
    std::vector<uint8_t> pixels = descriptor;
    for (size_t i = 0; i < indexBytes; ++i)
        pixels.push_back(static_cast<uint8_t>(i & 0xffU));
    return pixels;
}
std::vector<uint8_t> makeStream(const std::vector<uint8_t>& descriptor,
                                const std::vector<uint8_t>& pixels,
                                const std::vector<uint8_t>& palette) {
    std::vector<uint8_t> stream;
    appendEntry(stream, 0x12345678, descriptor);
    appendEntry(stream, 0x12345678, pixels);
    appendEntry(stream, 0x87654321, palette);
    return stream;
}
}

int main() {
    constexpr uint32_t kTextureKey = 0x12345678;
    constexpr uint32_t kPaletteKey = 0x87654321;
    const auto descriptor = makeDescriptor(kTextureKey, kPaletteKey);
    const auto pixels = makePixels(descriptor, 168); // 16x8 + 8x4 + 4x2
    const auto palette = makePalette(kPaletteKey);
    auto stream = makeStream(descriptor, pixels, palette);

    tmnt::resources::TmntPcIndexedTextureReader reader;
    tmnt::resources::TmntPcIndexedTexture texture;
    std::string error;
    assert(reader.parse(stream.data(), stream.size(), kTextureKey, texture, error));
    assert(texture.key == kTextureKey && texture.paletteKey == kPaletteKey);
    assert(texture.width == 16 && texture.height == 8 && texture.maxMipLevel == 2);
    assert(texture.mipLevels.size() == 3);
    assert(texture.mipLevels[0].width == 16 && texture.mipLevels[0].height == 8);
    assert(texture.mipLevels[0].byteOffset == 0 && texture.mipLevels[0].byteCount == 128);
    assert(texture.mipLevels[1].width == 8 && texture.mipLevels[1].height == 4);
    assert(texture.mipLevels[1].byteOffset == 128 && texture.mipLevels[1].byteCount == 32);
    assert(texture.mipLevels[2].width == 4 && texture.mipLevels[2].height == 2);
    assert(texture.mipLevels[2].byteOffset == 160 && texture.mipLevels[2].byteCount == 8);
    assert(texture.indices.size() == 168 && texture.indices[0] == 0 && texture.indices[167] == 167);
    assert(texture.paletteBytes[0] == palette[4] && texture.paletteBytes[1023] == palette.back());

    auto truncated = stream;
    truncated.pop_back();
    assert(!reader.parse(truncated.data(), truncated.size(), kTextureKey, texture, error));

    auto mismatchedHeader = pixels;
    mismatchedHeader[12] ^= 1;
    auto badHeaderStream = makeStream(descriptor, mismatchedHeader, palette);
    assert(!reader.parse(badHeaderStream.data(), badHeaderStream.size(), kTextureKey,
                         texture, error));

    auto duplicateDescriptor = stream;
    appendEntry(duplicateDescriptor, kTextureKey, descriptor);
    assert(!reader.parse(duplicateDescriptor.data(), duplicateDescriptor.size(), kTextureKey,
                         texture, error));

    auto duplicatePixels = stream;
    appendEntry(duplicatePixels, kTextureKey, pixels);
    assert(!reader.parse(duplicatePixels.data(), duplicatePixels.size(), kTextureKey,
                         texture, error));

    auto duplicatePalette = stream;
    appendEntry(duplicatePalette, kPaletteKey, palette);
    assert(!reader.parse(duplicatePalette.data(), duplicatePalette.size(), kTextureKey,
                         texture, error));

    auto oversizedDescriptor = makeDescriptor(kTextureKey, kPaletteKey, 8192, 8192, 13);
    std::vector<uint8_t> oversizedStream;
    appendEntry(oversizedStream, kTextureKey, oversizedDescriptor);
    assert(!reader.parse(oversizedStream.data(), oversizedStream.size(), kTextureKey,
                         texture, error));

    std::cout << "TMNT PC indexed-texture reader tests passed\n";
}
