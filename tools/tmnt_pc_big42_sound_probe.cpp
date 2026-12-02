// Measures the sound records of the PC archive: which of them are RIFF/WAVE-shaped, and what their formats are.
//
// Ray1Map reads Jade sound waves as a 4-byte magic, a 4-byte original size, a 4-byte file type (WAVE), then a
// chunk list (fmt, data, cue, LIST, labl, ltxt, ...). The probe asks the same question of every record of the real
// archive: the first four bytes and the bytes at offset 8, the chunk ids of the records that carry WAVE at offset 8,
// the format tag, channels, sample rate and bit depth of their fmt chunk, and whether their data chunk fits the
// record. Only counts and resource names are written; no payload byte is printed.
//
// Build: the CI build command for the action probe with this file as the main source.
// Run: probe <turtles.bf> [--out file.json] [--source-sha256 H] [--source-bytes N] | probe --self-test

#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace tmnt::resources;

namespace {

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint16_t le16(const uint8_t* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }

// A four-character code as text. Only letters, digits, space and underscore are kept; every other byte is shown as
// '.', so the names stay printable and cannot break the JSON that carries them.
std::string fourcc(const uint8_t* p) {
    std::string s(4, '.');
    for (int i = 0; i < 4; ++i) {
        const uint8_t c = p[i];
        const bool plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == ' ' || c == '_';
        if (plain) s[i] = char(c);
    }
    return s;
}

struct WaveSummary {
    std::vector<std::string> chunkIds;
    bool hasFormat = false;
    bool dataFits = false;
    uint32_t formatTag = 0, channels = 0, sampleRate = 0, bits = 0;
};

// Walks the RIFF-style chunk list after the 12-byte header. Stops at the first chunk that does not fit.
WaveSummary summariseWave(const uint8_t* p, size_t size) {
    WaveSummary w;
    size_t at = 12;
    while (at + 8 <= size && w.chunkIds.size() < 64) {
        const std::string id = fourcc(p + at);
        const uint32_t chunkSize = le32(p + at + 4);
        w.chunkIds.push_back(id);
        const size_t body = at + 8;
        if (uint64_t(body) + chunkSize > size) break;
        if (id == "fmt " && chunkSize >= 16) {
            w.hasFormat = true;
            w.formatTag = le16(p + body);
            w.channels = le16(p + body + 2);
            w.sampleRate = le32(p + body + 4);
            w.bits = le16(p + body + 14);
        }
        if (id == "data") w.dataFits = true;
        at = body + chunkSize + (chunkSize & 1u);
    }
    return w;
}

// Jade sound banks in the binary files: a list of references, each a 4-byte key and a 4-byte file type, the type
// being the extension text (".wav", ".wad", ...). Ray1Map reads a count word first in binary data; a bank without
// it is the same list with no header. Both shapes are measured.
const std::set<std::string>& soundExtensions() {
    static const std::set<std::string> exts = {".wav", ".wad", ".wac", ".wam", ".waa", ".snk", ".msk", ".smd"};
    return exts;
}

bool entriesAreSoundReferences(const uint8_t* p, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (!soundExtensions().count(fourcc(p + i * 8 + 4))) return false;
    }
    return count > 0;
}

std::string hexHead(const uint8_t* p, size_t size) {
    std::string out;
    const size_t n = std::min<size_t>(size, 4);
    static const char* digits = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        out.push_back(digits[p[i] >> 4]);
        out.push_back(digits[p[i] & 15]);
    }
    return out;
}

struct KeyInfo {
    uint64_t size = 0;
    std::string head;
};

struct BankEntry {
    uint32_t key;
    std::string ext;
};

// Byte-level occurrences of each sound extension inside the decoded resources, not only at aligned record heads.
// A bank or a sound file that names its extension inside a payload would show here even off the 8-byte grid.
uint64_t countOccurrences(const std::vector<uint8_t>& data, const std::string& needle) {
    uint64_t count = 0;
    auto it = data.begin();
    while (true) {
        it = std::search(it, data.end(), needle.begin(), needle.end());
        if (it == data.end()) break;
        ++count;
        ++it;
    }
    return count;
}

struct SoundStats {
    uint64_t banksPrefixed = 0;
    uint64_t banksBare = 0;
    uint64_t bankEntries = 0;
    uint64_t bankEntriesResolved = 0;
    std::map<std::string, uint64_t> bankEntryExts;
    // Discovery: records of 8-byte (key, four-character) entries whose second words are all printable text.
    std::map<std::string, uint64_t> printableBankFirstText;
    uint64_t printableBanks = 0;
    std::map<std::string, uint64_t> resolvedWavHeads;  // first four bytes of resolved .wav targets, hex
    std::map<std::string, uint64_t> resolvedWavSizes;  // size buckets of resolved .wav targets
    uint64_t resourcesDecoded = 0;
    uint64_t records = 0;
    uint64_t sndResources = 0;
    uint64_t sndResourceRecords = 0;
    uint64_t waveRecords = 0;
    uint64_t waveRecordsInSndResources = 0;
    uint64_t waveWithFormat = 0;
    uint64_t waveDataFits = 0;
    std::map<std::string, uint64_t> headAt8;      // "head|at8" pairs over all records, where both fit
    std::map<std::string, uint64_t> sndHeadAt8;   // the same, restricted to records of _SND_ resources
    std::map<std::string, uint64_t> chunkIds;     // chunk ids of WAVE records
    std::map<std::string, uint64_t> soundExtBytes; // occurrences of each sound extension in decoded resources
    std::map<std::string, uint64_t> formats;      // "tag ch rate bits" of WAVE records
};

int runSelfTest() {
    int failures = 0;
    // A 12-byte header, a fmt chunk (PCM, 1 channel, 22050 Hz, 16 bits) and a data chunk of two bytes.
    std::vector<uint8_t> wave = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E',
                                 'f', 'm', 't', ' ', 16, 0, 0, 0,
                                 1, 0, 1, 0, 0x22, 0x56, 0, 0, 0x44, 0xac, 0, 0, 2, 0, 16, 0,
                                 'd', 'a', 't', 'a', 2, 0, 0, 0, 7, 9};
    const WaveSummary w = summariseWave(wave.data(), wave.size());
    if (!w.hasFormat || w.formatTag != 1 || w.channels != 1 || w.sampleRate != 22050 || w.bits != 16) {
        ++failures;
        std::cerr << "fmt chunk misread\n";
    }
    if (!w.dataFits) { ++failures; std::cerr << "data chunk not found\n"; }
    if (w.chunkIds.size() != 2 || w.chunkIds[0] != "fmt " || w.chunkIds[1] != "data") {
        ++failures;
        std::cerr << "chunk list misread\n";
    }
    // A data chunk that runs past the record must not count as fitting.
    std::vector<uint8_t> cut = wave;
    cut.resize(cut.size() - 1);
    if (summariseWave(cut.data(), cut.size()).dataFits) { ++failures; std::cerr << "truncated data counted\n"; }
    if (fourcc(reinterpret_cast<const uint8_t*>("\x01\x02" "ab")) != "..ab") { ++failures; std::cerr << "fourcc\n"; }
    if (failures == 0) std::cout << "self-test ok\n";
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    bool selfTest = false;
    std::string archive, outPath, sourceSha = "not supplied", sourceBytes = "0";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--self-test") selfTest = true;
        else if (a == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (a == "--source-sha256" && i + 1 < argc) sourceSha = argv[++i];
        else if (a == "--source-bytes" && i + 1 < argc) sourceBytes = argv[++i];
        else if (archive.empty()) archive = a;
    }
    if (selfTest) return runSelfTest();
    if (archive.empty()) { std::cerr << "usage: probe <turtles.bf> [--out f] | --self-test\n"; return 2; }

    const int fd = ::open(archive.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) { std::cerr << "cannot open archive\n"; return 2; }
    TmntBig42Reader reader;
    std::string error;
    const bool opened = reader.openFd(fd, UINT64_MAX, error);
    ::close(fd);
    if (!opened) { std::cerr << "archive rejected: " << error << "\n"; return 2; }
    TmntBig42Index index;
    if (!reader.readIndex(index, error)) { std::cerr << "index rejected: " << error << "\n"; return 2; }

    SoundStats stats;
    std::unordered_map<uint32_t, KeyInfo> keyInfo;
    std::vector<BankEntry> banks;
    for (const auto& entry : index.entries) {
        if (!entry.dataRangeValid) continue;
        std::vector<uint8_t> stored, decoded, opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::vector<TmntPcFileEntry> records;
        if (!reader.readPayload(entry, stored, error)) continue;
        if (!TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error)) continue;
        if (!TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, error)) continue;
        ++stats.resourcesDecoded;
        for (const auto& ext : soundExtensions()) {
            const uint64_t n = countOccurrences(decoded, ext);
            if (n) stats.soundExtBytes[ext] += n;
        }
        const std::string name = entry.name.empty() ? entry.path : entry.name;
        const bool sndResource = name.find("_SND_") != std::string::npos;
        for (const auto& record : records) {
            if (record.payloadSize == 0 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* p = decoded.data() + record.payloadOffset;
            KeyInfo info;
            info.size = record.payloadSize;
            info.head = hexHead(p, record.payloadSize);
            keyInfo.emplace(record.key, info);
            // A bank with a count word: 4 + 8 * count bytes; a bare bank: 8 * count bytes.
            if (record.payloadSize >= 12) {
                const uint32_t count = le32(p);
                if (count > 0 && count <= 65536 && record.payloadSize == 4 + size_t(count) * 8 &&
                    entriesAreSoundReferences(p + 4, count)) {
                    ++stats.banksPrefixed;
                    for (uint32_t i = 0; i < count; ++i)
                        banks.push_back({le32(p + 4 + size_t(i) * 8), fourcc(p + 4 + size_t(i) * 8 + 4)});
                }
            }
            if (record.payloadSize % 8 == 0 && record.payloadSize >= 8 && record.payloadSize / 8 <= 4096) {
                bool printable = true;
                for (size_t i = 0; i < record.payloadSize / 8 && printable; ++i)
                    for (size_t c = 0; c < 4; ++c) {
                        const uint8_t b = p[i * 8 + 4 + c];
                        if (b < 0x20 || b > 0x7e) { printable = false; break; }
                    }
                if (printable) {
                    ++stats.printableBanks;
                    ++stats.printableBankFirstText[fourcc(p + 4)];
                }
            }
            if (record.payloadSize % 8 == 0 && record.payloadSize >= 8 && record.payloadSize / 8 <= 65536 &&
                entriesAreSoundReferences(p, record.payloadSize / 8)) {
                ++stats.banksBare;
                for (size_t i = 0; i < record.payloadSize / 8; ++i)
                    banks.push_back({le32(p + i * 8), fourcc(p + i * 8 + 4)});
            }
        }
        if (sndResource) ++stats.sndResources;
        for (const auto& record : records) {
            ++stats.records;
            if (sndResource) ++stats.sndResourceRecords;
            if (record.payloadSize < 12 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* p = decoded.data() + record.payloadOffset;
            const std::string pair = fourcc(p) + "|" + fourcc(p + 8);
            ++stats.headAt8[pair];
            if (sndResource) ++stats.sndHeadAt8[pair];
            if (std::memcmp(p + 8, "WAVE", 4) != 0) continue;
            ++stats.waveRecords;
            if (sndResource) ++stats.waveRecordsInSndResources;
            const WaveSummary w = summariseWave(p, record.payloadSize);
            if (w.hasFormat) {
                ++stats.waveWithFormat;
                ++stats.formats[std::to_string(w.formatTag) + " ch" + std::to_string(w.channels) + " " +
                                std::to_string(w.sampleRate) + "Hz " + std::to_string(w.bits) + "bit"];
            }
            if (w.dataFits) ++stats.waveDataFits;
            for (const auto& id : w.chunkIds) ++stats.chunkIds[id];
        }
    }

    for (const auto& b : banks) {
        ++stats.bankEntries;
        ++stats.bankEntryExts[b.ext];
        const auto it = keyInfo.find(b.key);
        if (it == keyInfo.end()) continue;
        ++stats.bankEntriesResolved;
        if (b.ext != ".wav") continue;
        ++stats.resolvedWavHeads[it->second.head];
        const uint64_t size = it->second.size;
        const std::string bucket = size < 1024 ? "<1KiB" : size < 16384 ? "<16KiB" : size < 262144 ? "<256KiB" : ">=256KiB";
        ++stats.resolvedWavSizes[bucket];
    }

    auto top = [](const std::map<std::string, uint64_t>& m, size_t limit) {
        std::vector<std::pair<uint64_t, std::string>> rows;
        for (const auto& [k, v] : m) rows.push_back({v, k});
        std::sort(rows.rbegin(), rows.rend());
        if (rows.size() > limit) rows.resize(limit);
        return rows;
    };
    auto emit = [](std::ostringstream& out, const char* key, const std::vector<std::pair<uint64_t, std::string>>& rows) {
        out << ",\n  \"" << key << "\": [";
        for (size_t i = 0; i < rows.size(); ++i)
            out << (i ? "," : "") << "\n    {\"kind\": \"" << rows[i].second << "\", \"records\": " << rows[i].first << "}";
        out << "\n  ]";
    };

    std::ostringstream out;
    out << "{\n  \"schema\": 1,\n  \"source_sha256\": \"" << sourceSha << "\",\n  \"source_bytes\": " << sourceBytes
        << ",\n  \"entries_listed\": " << index.entries.size()
        << ",\n  \"resources_decoded\": " << stats.resourcesDecoded
        << ",\n  \"records\": " << stats.records
        << ",\n  \"snd_resources\": " << stats.sndResources
        << ",\n  \"snd_resource_records\": " << stats.sndResourceRecords
        << ",\n  \"wave_records\": " << stats.waveRecords
        << ",\n  \"wave_records_in_snd_resources\": " << stats.waveRecordsInSndResources
        << ",\n  \"wave_with_format\": " << stats.waveWithFormat
        << ",\n  \"wave_data_fits\": " << stats.waveDataFits;
    emit(out, "head_at8", top(stats.headAt8, 40));
    emit(out, "snd_head_at8", top(stats.sndHeadAt8, 40));
    out << ",\n  \"banks_prefixed\": " << stats.banksPrefixed
        << ",\n  \"banks_bare\": " << stats.banksBare
        << ",\n  \"bank_entries\": " << stats.bankEntries
        << ",\n  \"bank_entries_resolved\": " << stats.bankEntriesResolved;
    emit(out, "bank_entry_types", top(stats.bankEntryExts, 20));
    out << ",\n  \"printable_banks\": " << stats.printableBanks;
    emit(out, "printable_bank_first_text", top(stats.printableBankFirstText, 30));
    emit(out, "resolved_wav_heads", top(stats.resolvedWavHeads, 40));
    emit(out, "resolved_wav_sizes", top(stats.resolvedWavSizes, 10));
    out << ",\n  \"sound_ext_occurrences\": {";
    bool firstExt = true;
    for (const auto& ext : soundExtensions()) {
        const auto it = stats.soundExtBytes.find(ext);
        out << (firstExt ? "" : ",") << "\n    \"" << ext << "\": " << (it == stats.soundExtBytes.end() ? 0 : it->second);
        firstExt = false;
    }
    out << "\n  }";
    emit(out, "wave_chunk_ids", top(stats.chunkIds, 40));
    emit(out, "wave_formats", top(stats.formats, 40));
    out << "\n}\n";

    std::cout << out.str();
    if (!outPath.empty()) {
        std::ofstream file(outPath);
        file << out.str();
    }
    return 0;
}
