#include "../app/src/main/cpp/resources/tmnt_pc_file_entry_reader.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using tmnt::resources::TmntPcFileEntry;
using tmnt::resources::TmntPcFileEntryReader;

namespace {
void put32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value >> 16));
    out.push_back(static_cast<uint8_t>(value >> 24));
}
void record(std::vector<uint8_t>& out, uint32_t key, const std::vector<uint8_t>& payload) {
    put32(out, static_cast<uint32_t>(payload.size()));
    put32(out, TmntPcFileEntryReader::kObservedMagic);
    put32(out, key);
    out.insert(out.end(), payload.begin(), payload.end());
}
bool reject(const std::vector<uint8_t>& data, std::string& error, size_t maxEntries = TmntPcFileEntryReader::kMaxEntries) {
    TmntPcFileEntryReader reader;
    std::vector<TmntPcFileEntry> entries(1);
    return !reader.read(data.data(), data.size(), entries, error, maxEntries) &&
           entries.empty() && !error.empty();
}
}

int main() {
    TmntPcFileEntryReader reader;
    std::string error;
    std::vector<uint8_t> bytes;
    record(bytes, 0x12345678, {'.', 'w', 'o', 'w', 1, 2, 3});
    record(bytes, 0x9abcdef0, {});
    std::vector<TmntPcFileEntry> entries;
    assert(reader.read(bytes.data(), bytes.size(), entries, error));
    assert(entries.size() == 2);
    assert(entries[0].index == 0 && entries[0].key == 0x12345678);
    assert(entries[0].type == 0x776f772e && entries[0].payloadSize == 7);
    assert(entries[0].recordOffset == 0 && entries[0].payloadOffset == 12);
    assert(entries[1].index == 1 && entries[1].key == 0x9abcdef0);
    assert(entries[1].type == 0 && entries[1].payloadSize == 0);
    assert(entries[1].recordOffset == 19 && entries[1].payloadOffset == 31);

    std::vector<uint8_t> bad{1, 2, 3};
    assert(reject(bad, error));
    bad.clear(); put32(bad, 0); put32(bad, 0); put32(bad, 0);
    assert(reject(bad, error));
    bad.clear(); put32(bad, 5); put32(bad, TmntPcFileEntryReader::kObservedMagic); put32(bad, 1); bad.push_back(0);
    assert(reject(bad, error));
    bad.clear(); record(bad, 1, {}); bad.push_back(0);
    assert(reject(bad, error));
    assert(reject(bytes, error, 1));
    assert(reject({}, error));

    std::cout << "TMNT PC FileEntry reader tests passed\n";
    return 0;
}
