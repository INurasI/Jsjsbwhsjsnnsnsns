#include "resources/tmnt_pc_material_reader.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {
void put32(std::vector<uint8_t>& b, size_t p, uint32_t v) {
    b[p] = static_cast<uint8_t>(v);
    b[p + 1] = static_cast<uint8_t>(v >> 8U);
    b[p + 2] = static_cast<uint8_t>(v >> 16U);
    b[p + 3] = static_cast<uint8_t>(v >> 24U);
}
}

int main() {
    tmnt::resources::TmntPcMaterialReader reader;
    std::string error;
    std::vector<uint32_t> keys;

    std::vector<uint8_t> pack(20, 0);
    put32(pack, 0, 4);
    put32(pack, 4, 0);
    put32(pack, 8, 2);
    put32(pack, 12, 0x12345678);
    put32(pack, 16, 0xabcdef01);
    assert(reader.parseMaterialPack(pack.data(), pack.size(), keys, error));
    assert(keys.size() == 2 && keys[0] == 0x12345678 && keys[1] == 0xabcdef01);
    assert(!reader.parseMaterialPack(pack.data(), pack.size() - 1, keys, error));
    put32(pack, 4, 0x50);
    assert(!reader.parseMaterialPack(pack.data(), pack.size(), keys, error));
    put32(pack, 4, 0);
    put32(pack, 8, 0xffffffffU);
    assert(!reader.parseMaterialPack(pack.data(), pack.size(), keys, error));

    std::vector<uint8_t> material(71, 0);
    put32(material, 0, 5);
    put32(material, 4, 9);
    for (size_t i = 12; i < material.size(); ++i) material[i] = static_cast<uint8_t>(i * 7U);
    put32(material, 67, 0x10203040);
    tmnt::resources::TmntPcMaterialRecord record;
    assert(reader.parseMaterialRecord(material.data(), material.size(), record, error));
    assert(record.version == 9 && record.observedReferenceKey == 0x10203040);
    assert(record.opaquePayload.front() == 5 && record.opaquePayload.back() == material.back());
    assert(!reader.parseMaterialRecord(material.data(), material.size() - 1, record, error));
    put32(material, 4, 8);
    assert(!reader.parseMaterialRecord(material.data(), material.size(), record, error));

    std::vector<uint8_t> definition(60, 0);
    put32(definition, 0, 0x55667788);
    put32(definition, 56, 0x99887766);
    tmnt::resources::TmntPcLinked60ByteCandidate candidate;
    assert(reader.parseLinked60ByteCandidate(definition.data(), definition.size(),
                                         0x55667788, candidate, error));
    assert(candidate.key == 0x55667788 && candidate.trailingReferenceKey == 0x99887766);
    assert(!reader.parseLinked60ByteCandidate(definition.data(), definition.size(),
                                          0x55667789, candidate, error));
    assert(!reader.parseLinked60ByteCandidate(definition.data(), definition.size() - 1,
                                          0x55667788, candidate, error));

    std::cout << "TMNT PC material-reference reader tests passed\n";
}
