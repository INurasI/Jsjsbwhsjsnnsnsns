#include "resources/tmnt_pc_world_reader.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace tmnt::resources;

static void put32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
    b.at(at) = uint8_t(v);
    b.at(at + 1) = uint8_t(v >> 8);
    b.at(at + 2) = uint8_t(v >> 16);
    b.at(at + 3) = uint8_t(v >> 24);
}
static void putFloat(std::vector<uint8_t>& b, size_t at, float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    put32(b, at, bits);
}
static std::vector<uint8_t> makeWow(uint32_t version = 3) {
    std::vector<uint8_t> b(TmntPcWorldReader::kHeaderBytes, 0);
    b[0] = '.'; b[1] = 'w'; b[2] = 'o'; b[3] = 'w';
    put32(b, 4, version);
    put32(b, 8, 0x1234);
    put32(b, 12, 0xff102030);
    std::memcpy(b.data() + 16, "0708_Jungle", 11);
    for (size_t i = 0; i < 16; ++i) putFloat(b, 76 + i * 4, (i % 5) == 0 ? 1.0f : 0.0f);
    put32(b, 140, 2);
    putFloat(b, 148, 0.82f);
    put32(b, 152, 0xff010203);
    put32(b, 156, 0xffaabbcc);
    put32(b, 160, 3);
    put32(b, 164, 0x10000001);
    put32(b, 168, 0x10000002);
    put32(b, 172, 0x10000003);
    put32(b, 176, 0x10000004);
    put32(b, 180, 0x10000005);
    return b;
}

int main() {
    std::string error;
    TmntPcWowHeader out;
    {
        const auto bytes = makeWow();
        assert(TmntPcWorldReader::parseWowHeader(bytes.data(), bytes.size(), out, error));
        assert(out.version == 3 && out.name == "0708_Jungle");
        assert(out.stateFlags == 0x1234 && out.ambientColor == 0xff102030);
        assert(std::abs(out.fov - 0.82f) < 0.0001f);
        assert(out.worldGrid1Key == 0x10000001 && out.gameObjectGroupKey == 0x10000003);
        assert(out.worldTextKey == 0x10000005 && out.transform[0] == 1.0f && out.transform[1] == 0.0f);
    }
    {
        auto bytes = makeWow();
        bytes[0] = 'x';
        assert(!TmntPcWorldReader::parseWowHeader(bytes.data(), bytes.size(), out, error));
        assert(error == "WOW magic mismatch");
    }
    {
        auto bytes = makeWow();
        assert(!TmntPcWorldReader::parseWowHeader(bytes.data(), bytes.size() - 1, out, error));
        assert(error.find("truncated") != std::string::npos);
    }
    {
        const auto bytes = makeWow(4);
        assert(!TmntPcWorldReader::parseWowHeader(bytes.data(), bytes.size(), out, error));
        assert(error.find("unsupported") != std::string::npos);
    }
    {
        auto bytes = makeWow();
        putFloat(bytes, 76, std::numeric_limits<float>::quiet_NaN());
        assert(!TmntPcWorldReader::parseWowHeader(bytes.data(), bytes.size(), out, error));
        assert(error.find("non-finite") != std::string::npos);
    }
    std::cout << "TMNT PC WOW v3 candidate header tests: 5/5 passed\n";
}
