#pragma once
// Stage 5 — Resource loader. Metadata-only, no game data bundled.
// Follows DarkArshyn BIG v37 + panzi/bgebf specs, with diagnostics (no invented names).
// TMNT PC variant unknown — parser reports type & diagnostics, does not assume.

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

enum class BfType {
    Unknown,
    BigV37,   // DarkArshyn: BIG\0 ver37, index 68, 84-byte metadata
    BgeBf,    // panzi: BIG\0 0x22 ... 0x71003FF9
    BugVariant // sally_bf.bms BUG / 0x24/0x2a/0x2b variants (encrypted)
};

struct BfHeader {
    BfType type = BfType::Unknown;
    uint32_t version = 0;      // for v37
    uint32_t entryCount = 0;   // active entries
    uint32_t capacity = 0;     // table size at 32
    uint32_t w36 = 0;          // must be 1 for v37
    uint32_t indexOffset = 0;  // must be 68 for v37
    uint64_t fileSize = 0;
    std::string magicHex; // first 4 bytes hex
};

struct BfEntry {
    uint32_t offset = 0;      // PayloadOffset = BlockOffset+4
    uint32_t id = 0;          // numeric ID (v37) or file index
    uint32_t storedSize = 0;  // size prefix at block
    uint32_t rawSizeMeta = 0; // metadata[0] raw size (high bit separate)
    std::string name;         // only if valid ASCII NUL-terminated, else hex diagnostic
    bool hasName = false;
    std::string diagnostic;   // e.g., overlap, invalid name, high-bit
};

struct BfDiagnostics {
    bool headerOk = false;
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
};

class BfReader {
public:
    BfReader() = default;
    ~BfReader() = default;

    // POSIX path (host test). On Android, caller passes FD + size via SAF.
    bool open(const std::string& path, std::string& error);
    bool parseHeader(BfHeader& out, BfDiagnostics& diag);
    bool listEntries(std::vector<BfEntry>& out, size_t maxEntries, BfDiagnostics& diag);
    // 5.1: 84-byte metadata table — only if capacity valid; names validated per DarkArshyn contract
    bool readMetadata(std::vector<BfEntry>& entries, BfDiagnostics& diag);

    // Helpers
    static BfType detectType(const uint8_t* data, size_t size);
    static std::string typeName(BfType t);

private:
    std::string path_;
    std::vector<uint8_t> headerBuf_; // first 4KB
    uint64_t fileSize_ = 0;
    bool opened_ = false;
};

} // namespace tmnt::resources
