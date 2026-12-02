// The cross-resource linker is the answer to a measured fact: 284 levels name a geometry key their own
// resource does not contain. So this test has to prove both directions — that a key found nowhere else is
// resolved out of the archive, and that the resolver refuses rather than guesses. The archive side runs on a
// synthetic BIG v42 file, so no game data is needed.

#include "resources/tmnt_pc_cross_resource_linker.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_geometry_reader.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

using namespace tmnt::resources;
namespace fs = std::filesystem;

namespace {

void put32(std::vector<uint8_t>& out, size_t at, uint32_t value) {
    for (size_t i = 0; i < 4; ++i) out.at(at + i) = uint8_t(value >> (8 * i));
}

void append32(std::vector<uint8_t>& out, uint32_t value) {
    for (size_t i = 0; i < 4; ++i) out.push_back(uint8_t(value >> (8 * i)));
}

constexpr uint32_t kGeometryType = TmntPcGeometryReader::kPayloadType;
constexpr uint32_t kOtherType = 9;

// A FileEntry stream of the given (key, type, body) records, in the framing the resource decoder hands to
// the record reader.
std::vector<uint8_t> fileEntryStream(std::vector<std::tuple<uint32_t, uint32_t, size_t>> records) {
    std::vector<uint8_t> out;
    for (const auto& record : records) {
        const uint32_t key = std::get<0>(record);
        const uint32_t type = std::get<1>(record);
        const size_t bodyBytes = std::get<2>(record);
        append32(out, static_cast<uint32_t>(4 + bodyBytes));
        append32(out, TmntPcFileEntryReader::kObservedMagic);
        append32(out, key);
        append32(out, type);
        out.insert(out.end(), bodyBytes, 0x5a);
    }
    return out;
}

// One verbatim block: [stored size][decoded size][bytes], the framing the resource decoder accepts when a
// resource is small enough that it never needed compressing.
std::vector<uint8_t> wrapResource(const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    append32(out, static_cast<uint32_t>(payload.size()));
    append32(out, static_cast<uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

// A fetcher whose answers are given per key, so the linker's policy can be tested without an archive.
class FakeFetcher final : public TmntPcResourceFetcher {
public:
    std::map<uint32_t, std::vector<uint8_t>> stored;
    std::map<uint32_t, TmntPcFetchStatus> status;
    std::string reason = "the fake fetcher was told not to read this key";
    size_t calls = 0;

    TmntPcFetchStatus fetch(uint32_t key, std::vector<uint8_t>& out, std::string& error) override {
        ++calls;
        const auto state = status.find(key);
        if (state != status.end() && state->second != TmntPcFetchStatus::kOk) {
            error = reason;
            return state->second;
        }
        const auto found = stored.find(key);
        if (found == stored.end()) {
            error = reason;
            return TmntPcFetchStatus::kKeyAbsent;
        }
        out = found->second;
        return TmntPcFetchStatus::kOk;
    }
};

// A BIG v42 archive whose file records carry the given keys, each followed by a resource block of the given
// stored bytes. Built to the layout the real index reader expects.
fs::path makeArchive(const fs::path& dir, const std::string& name,
                     const std::vector<std::pair<uint32_t, std::vector<uint8_t>>>& resources) {
    const uint32_t fileCount = static_cast<uint32_t>(resources.size());
    constexpr uint32_t dirs = 1, listOffset = 68, skipCount = 4, recordSize = 0x7c;
    constexpr uint64_t firstDataOffset = 4096;
    const uint64_t fileTable = uint64_t(listOffset) + uint64_t(skipCount) * 8;
    const uint64_t dirTable = fileTable + uint64_t(fileCount) * recordSize;

    std::vector<uint64_t> offsets(resources.size());
    uint64_t cursor = firstDataOffset;
    for (size_t i = 0; i < resources.size(); ++i) {
        offsets[i] = cursor;
        cursor += 4 + resources[i].second.size();
    }
    std::vector<uint8_t> b(static_cast<size_t>(std::max(cursor, dirTable + recordSize + 32)), 0);
    b[0] = 'B'; b[1] = 'I'; b[2] = 'G';
    put32(b, 4, 42);
    put32(b, 8, fileCount);
    put32(b, 12, dirs);
    put32(b, 32, skipCount);
    put32(b, 36, 1);
    put32(b, 40, 0xcc00008e);
    put32(b, 44, fileCount);
    put32(b, 48, dirs);
    put32(b, 52, listOffset);
    put32(b, 56, 0xffffffff);
    for (size_t i = 0; i < resources.size(); ++i) {
        put32(b, listOffset + i * 8, static_cast<uint32_t>(offsets[i]));
        put32(b, listOffset + i * 8 + 4, resources[i].first);
        put32(b, fileTable + i * recordSize, static_cast<uint32_t>(4 + resources[i].second.size()));
        // Named .bin, because that is the only name whose resource carries a FileEntry stream, and the
        // record-key scan filters on it the way the walk does.
        std::memcpy(b.data() + fileTable + i * recordSize + 20, "level.bin", 9);
        put32(b, static_cast<size_t>(offsets[i]), static_cast<uint32_t>(resources[i].second.size()));
        std::memcpy(b.data() + offsets[i] + 4, resources[i].second.data(), resources[i].second.size());
    }
    put32(b, dirTable + 16, 0xffffffff);
    std::memcpy(b.data() + dirTable + 20, "Levels", 6);

    const fs::path path = dir / name;
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    return path;
}

} // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / "tmnt_pc_cross_resource_linker_tests";
    fs::create_directories(dir);

    // A level's GAO names geometry key 0x3000, which lives in another resource. Resolving that link out of
    // the archive is the whole feature; everything after it is what must still be refused.
    {
        FakeFetcher fetcher;
        const std::vector<uint8_t> records =
            fileEntryStream({{0x3000, kGeometryType, 64}, {0x3000, kOtherType, 8}});
        fetcher.stored[0x3000] = wrapResource(records);
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint8_t> payload;
        std::string error;
        assert(linker.findRecord(0x3000, kGeometryType, payload, error));
        // The record's payload starts with the type DWORD, which is 4 of its bytes.
        assert(payload.size() == 4 + 64);
        assert(!payload.empty() && payload[0] == uint8_t(kGeometryType));
        assert(linker.stats().resourcesRead == 1);
        // The budget is spent on what was decoded, not on the framing around it.
        assert(linker.stats().decodedBytes == records.size());

        // The same key asked for a second time must not read the archive again.
        assert(linker.findRecord(0x3000, kOtherType, payload, error));
        assert(payload.size() == 4 + 8);
        assert(linker.stats().resourcesRead == 1);
        assert(linker.stats().lookedUp == 2);
    }

    {
        // The map decides which resource answers for a key. Built from the index it answers for the keys the
        // archive's file records carry; built from records it also answers for keys held inside a resource,
        // which is the shape a GAO's geometry link has when its own file does not contain it.
        TmntBig42Index index;
        index.entries.push_back(TmntBig42Entry{0, 0x2000, 0x800, 100, 96, 0xffffffffu, true, "level.wow", "Levels", {}});
        {
            TmntPcRecordKeyMap map;
            map.buildFromIndex(index);
            assert(map.keyCount() == 1);
            size_t entryIndex = 0;
            size_t candidates = 0;
            assert(map.find(0x2000, entryIndex, candidates));
            assert(entryIndex == 0 && candidates == 1);
            assert(!map.find(0x2001, entryIndex, candidates));
            assert(candidates == 0);
            // Two file records under one key is an ambiguity the map reports instead of choosing in.
            TmntBig42Index doubled = index;
            doubled.entries.push_back(TmntBig42Entry{1, 0x2000, 0x900, 100, 96, 0xffffffffu, true, "level2.wow", "Levels", {}});
            TmntPcRecordKeyMap ambiguousMap;
            ambiguousMap.buildFromIndex(doubled);
            assert(ambiguousMap.ambiguousKeyCount() == 1);
            assert(ambiguousMap.find(0x2000, entryIndex, candidates));
            assert(candidates == 2);
        }
    }

    {
        // A key that is not a resource in the archive at all: the refusal says so, and counts as its own
        // fact, because that is what would prove the key space is not the archive either.
        FakeFetcher fetcher;
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint8_t> payload;
        std::string error;
        assert(!linker.findRecord(0x9999, kGeometryType, payload, error));
        // The reason is the fetcher's, so what the linker guarantees is that it is carried and that the
        // absence is counted as its own fact rather than folded into "no geometry".
        assert(error == "the fake fetcher was told not to read this key");
        assert(linker.stats().missingIndexKey == 1);
        assert(linker.stats().resourcesRead == 1);
        // A repeated ask reports the same reason without reading again.
        assert(!linker.findRecord(0x9999, kGeometryType, payload, error));
        assert(linker.stats().resourcesRead == 1);
    }

    {
        // Two records of the asked-for type under one key is the same ambiguity the local resolver refuses.
        FakeFetcher fetcher;
        fetcher.stored[0x4000] =
            wrapResource(fileEntryStream({{0x4000, kGeometryType, 4}, {0x4000, kGeometryType, 9}}));
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint8_t> payload;
        std::string error;
        assert(!linker.findRecord(0x4000, kGeometryType, payload, error));
        assert(error.find("2 record(s) of type 1") != std::string::npos);
        assert(linker.stats().ambiguousRecord == 1);
    }

    {
        // The budget is checked before the read, so crossing the cap costs one refusal rather than a
        // sixty-fifth resource.
        // Derived from the constant rather than from a literal, so the test still says something when the cap
        // is retuned: the resource cap is the one a level can reach by linking objects, and the byte cap shares
        // the same two lines of code, with the archive walk's `cap_refusals` as the falsifier for both.
        const size_t budget = TmntPcCrossResourceLinker::kMaxResourcesPerLevel;
        FakeFetcher fetcher;
        for (uint32_t key = 0x5000; key < 0x5000 + budget + 8; ++key) {
            fetcher.stored[key] = wrapResource(fileEntryStream({{key, kGeometryType, 4}}));
        }
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint8_t> payload;
        std::string error;
        size_t resolved = 0;
        std::string refusal;
        for (uint32_t key = 0x5000; key < 0x5000 + budget + 8; ++key) {
            if (linker.findRecord(key, kGeometryType, payload, error)) {
                ++resolved;
            } else {
                refusal = error;
                break;
            }
        }
        assert(refusal.find("limit for one level") != std::string::npos);
        assert(resolved == TmntPcCrossResourceLinker::kMaxResourcesPerLevel);
        assert(linker.stats().resourcesRead == TmntPcCrossResourceLinker::kMaxResourcesPerLevel);
        assert(linker.stats().capRefusals == 1);
        assert(fetcher.calls == TmntPcCrossResourceLinker::kMaxResourcesPerLevel);
    }

    {
        // beginLevel is what keeps a long session from reading the whole archive into memory: the next level
        // gets an empty cache and fresh counters.
        FakeFetcher fetcher;
        fetcher.stored[0x6000] = wrapResource(fileEntryStream({{0x6000, kGeometryType, 4}}));
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint8_t> payload;
        std::string error;
        assert(linker.findRecord(0x6000, kGeometryType, payload, error));
        assert(!linker.findRecord(0x6001, kGeometryType, payload, error));
        const size_t reads = linker.stats().resourcesRead;
        linker.beginLevel();
        assert(linker.stats().resourcesRead == 0);
        assert(linker.stats().decodedBytes == 0);
        assert(linker.stats().missingIndexKey == 0);
        assert(reads == 2);
        assert(linker.findRecord(0x6000, kGeometryType, payload, error));
    }

    // The archive-backed fetcher, on a real BIG v42 file: the index is what turns a key into a resource.
    {
        const std::vector<uint8_t> first =
            wrapResource(fileEntryStream({{0x2001, kGeometryType, 12}}));
        const std::vector<uint8_t> second =
            wrapResource(fileEntryStream({{0x4000, kGeometryType, 40}, {0x4001, kOtherType, 8}}));
        const fs::path archive = makeArchive(dir, "cross-resource.bf", {{0x2000, first}, {0x3000, second}});
        std::string error;
        const int fd = ::open(archive.c_str(), O_RDONLY | O_CLOEXEC);
        assert(fd >= 0);
        TmntBig42Reader reader;
        assert(reader.openFd(fd, UINT64_MAX, error));
        ::close(fd);
        TmntBig42Index index;
        assert(reader.readIndex(index, error));
        assert(index.entries.size() == 2);

        // Keyed by the file records alone, the archive answers for 0x2000 and 0x3000 and for nothing inside
        // them: a record key that only exists within a resource stays unresolved.
        TmntPcRecordKeyMap indexKeys;
        indexKeys.buildFromIndex(index);
        TmntBig42ResourceFetcher indexFetcher(reader, index, &indexKeys);
        TmntPcCrossResourceLinker indexLinker(indexFetcher);
        std::vector<uint8_t> payload;
        assert(!indexLinker.findRecord(0x4000, kGeometryType, payload, error));
        assert(error.find("no resource in this archive holds a record keyed 0x00004000") != std::string::npos);

        // Keyed by the records themselves, which costs a pass over the archive, the same key resolves — and
        // resolves to the bytes of the second resource's record.
        TmntPcRecordKeyMap recordKeys;
        std::string scanError;
        // Every .bin resource in the index, so all three record keys are found: the file keys themselves are
        // not records and are not added by this pass.
        assert(recordKeys.buildFromRecords(reader, index, index.entries.size(), scanError) == 0);
        assert(recordKeys.keyCount() == 3);
        assert(recordKeys.ambiguousKeyCount() == 0);
        TmntBig42ResourceFetcher recordFetcher(reader, index, &recordKeys);
        TmntPcCrossResourceLinker recordLinker(recordFetcher);
        assert(recordLinker.findRecord(0x4000, kGeometryType, payload, error));
        assert(payload.size() == 4 + 40);
        // The right resource with the wrong type is still a refusal, not a near miss.
        assert(!recordLinker.findRecord(0x4000, kOtherType, payload, error));
        assert(error.find("0 record(s) of type 9") != std::string::npos);
        // A key the archive does not have at all is reported as absent rather than resolved to nothing.
        assert(!recordLinker.findRecord(0x7777, kGeometryType, payload, error));
        assert(error.find("no resource in this archive holds a record keyed 0x00007777") != std::string::npos);
        assert(recordLinker.stats().missingIndexKey == 1);
        // And a resource is readable through the same path the level's own resource used.
        std::vector<uint8_t> stored;
        assert(recordFetcher.fetch(0x2000, stored, error) == TmntPcFetchStatus::kKeyAbsent);
        assert(recordFetcher.fetch(0x2001, stored, error) == TmntPcFetchStatus::kOk);
        assert(stored == first);
        std::remove(archive.c_str());
    }

    {
        // A record of the asked key and type with no bytes behind it is refused as its own fact. The FileEntry
        // reader gives a zero-length payload type 0, so this is reachable only for a type-0 ask — which is
        // exactly why the counter exists rather than an assumption: on the real archive it says whether 0-byte
        // records account for the refusals the previous run could not classify.
        FakeFetcher fetcher;
        std::vector<uint8_t> bare;
        append32(bare, 0);  // payloadSize 0
        append32(bare, TmntPcFileEntryReader::kObservedMagic);
        append32(bare, 0x7000);
        fetcher.stored[0x7000] = wrapResource(bare);
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint8_t> payload;
        std::string error;
        assert(!linker.findRecord(0x7000, 0, payload, error));
        assert(error.find("with no bytes in it") != std::string::npos);
        assert(linker.stats().emptyRecord == 1);
    }

    {
        // A dead key asked twice is refused twice and read once, which is the accounting the report checker
        // uses to tie the refused count to the classes.
        FakeFetcher fetcher;
        fetcher.status[0x8000] = TmntPcFetchStatus::kResourceUnusable;
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint8_t> payload;
        std::string error;
        assert(!linker.findRecord(0x8000, kGeometryType, payload, error));
        assert(!linker.findRecord(0x8000, kGeometryType, payload, error));
        assert(linker.stats().unreadable == 1);
        assert(linker.stats().refusalsFromCache == 1);
        assert(linker.stats().resourcesRead == 1);
    }

    {
        // A key held by a PAG (type 11) and nothing else names a non-geometry object: the linker says which types the
        // archive holds under it, and the scene reader skips such a link instead of refusing it. A key that also has
        // a geometry record under it reports both types, so it is not skipped.
        TmntPcRecordKeyMap types;
        types.addRecord(0x9000, 0, 11);
        types.addRecord(0x9001, 0, 11);
        types.addRecord(0x9001, 1, kGeometryType);
        assert(types.typesOf(0x9000) != nullptr);
        assert(types.typesOf(0x9000)->size() == 1 && *types.typesOf(0x9000)->begin() == 11u);
        assert(types.typesOf(0x9001) != nullptr && types.typesOf(0x9001)->count(kGeometryType) == 1);
        assert(types.typesOf(0x9002) == nullptr);
        FakeFetcher fetcher;
        TmntPcCrossResourceLinker linker(fetcher);
        std::vector<uint32_t> held;
        assert(!linker.typesHeldBy(0x9000, held));  // no table attached: nothing is answered
        linker.setRecordTypes(&types);
        assert(linker.typesHeldBy(0x9000, held) && held.size() == 1 && held[0] == 11u);
        assert(linker.typesHeldBy(0x9001, held) && held.size() == 2);
        assert(!linker.typesHeldBy(0x9002, held) && held.empty());
    }

    std::cout << "TMNT PC cross-resource linker tests passed\n";
}
