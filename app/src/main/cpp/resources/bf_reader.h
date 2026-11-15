#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {
enum class BfType { Unknown, BigV37, BgeBf, BugVariant };
struct BfHeader {
    BfType type = BfType::Unknown;
    uint32_t version = 0, entryCount = 0, capacity = 0, w36 = 0, indexOffset = 0;
    uint64_t fileSize = 0, indexEnd = 0, metadataBase = 0, metadataEnd = 0;
    std::string magicHex;
};
struct BfEntry {
    uint32_t blockOffset = 0;
    uint32_t offset = 0; // payload offset = blockOffset + 4
    uint32_t id = 0, storedSize = 0, rawSizeMeta = 0;
    bool highBitSet = false, hasName = false;
    std::vector<uint32_t> metadataWords;
    std::string name, diagnostic;
};
struct BfDiagnostics {
    bool headerOk = false;
    std::vector<std::string> warnings, errors;
};
class BfReader {
public:
    BfReader() = default;
    ~BfReader();
    BfReader(const BfReader&) = delete;
    BfReader& operator=(const BfReader&) = delete;
    BfReader(BfReader&& other) noexcept;
    BfReader& operator=(BfReader&& other) noexcept;
    bool open(const std::string& path, std::string& error);
    bool openFd(int fd, uint64_t sizeHint, std::string& error);
    bool openFdRange(int fd, uint64_t offset, uint64_t length, std::string& error);
    bool parseHeader(BfHeader& out, BfDiagnostics& diag);
    bool listEntries(std::vector<BfEntry>& out, size_t maxEntries, BfDiagnostics& diag);
    bool readMetadata(std::vector<BfEntry>& entries, BfDiagnostics& diag);
    static BfType detectType(const uint8_t* data, size_t size);
    static std::string typeName(BfType type);
private:
    bool readAt(uint64_t offset, void* destination, size_t length) const;
    int fd_ = -1;
    uint64_t fileSize_ = 0;
    uint64_t baseOffset_ = 0;
    bool opened_ = false;
};
} // namespace tmnt::resources
