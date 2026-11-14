#pragma once
// Stage 5.2 + 9 — sound.big + sound.fat paired reader (metadata-only, no decode)
// По ResHax: sound.big — data blob, sound.fat — index. Select sound.big, .fat auto.
// Ubisoft layered *\_L# tracks need DecUbiSndGui — not yet decoded, only index.

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::audio {

struct SoundEntry {
    uint32_t offset = 0;     // into sound.big
    uint32_t size = 0;
    uint32_t codec = 0;      // unknown, diagnostic
    std::string nameHint;    // if FAT contains name (rare), else empty
};

struct SoundFatHeader {
    uint32_t entryCount = 0;
    uint32_t entrySize = 0; // 16/24/32 variant guess
    bool littleEndian = true;
};

struct SoundDiagnostics {
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
    bool ok = false;
};

class SoundReader {
public:
    bool openPair(const std::string& bigPath, const std::string& fatPath, std::string& error);
    bool parseFatHeader(SoundFatHeader& out, SoundDiagnostics& diag);
    bool listEntries(std::vector<SoundEntry>& out, size_t maxEntries, SoundDiagnostics& diag);
    // Probe one offset into .big to validate (reads first bytes)
    bool probeBig(uint32_t offset, uint32_t size, std::string& hexHead, SoundDiagnostics& diag);

private:
    std::string bigPath_, fatPath_;
    uint64_t bigSize_ = 0, fatSize_ = 0;
    bool opened_ = false;
};

} // namespace tmnt::audio
