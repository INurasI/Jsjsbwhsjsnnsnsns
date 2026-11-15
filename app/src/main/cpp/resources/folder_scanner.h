#pragma once
// Read-only inventory of user-supplied install folders. SAF entries are passed
// as validated relative paths + sizes; file contents are never opened by that path.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tmnt::resources {

struct ScannedFile {
    std::string path;       // relative path for SAF, relative filesystem path otherwise
    std::string name;       // basename
    std::string extension;  // normalized lowercase extension, without dot
    int64_t size = -1;      // -1 means provider could not report size
    std::string kind;       // candidate / installer_cab / installer_metadata / other
    std::string detail;     // metadata only; SAF never probes/opens the file
};

struct ScanReport {
    std::vector<ScannedFile> files;
    std::vector<std::string> issues;
    uint32_t exeCount = 0, virtusCount = 0, archiveCount = 0, bfCount = 0;
    uint32_t bigCount = 0, fatCount = 0, jadeCount = 0, installerCount = 0;
    bool hasPairedAudio() const { return bigCount > 0 && fatCount > 0; }
    std::string summary() const;
};

class FolderScanner {
public:
    // Local filesystem helper. Does not follow symlinks; bounded to 32 levels.
    bool scan(const std::string& dirPath, ScanReport& out, std::string& error);

    // SAF mode: caller enumerates metadata via DocumentFile and passes relative paths.
    // Invalid/duplicate rows are recorded as issues and skipped, not fatal to the batch.
    bool scanEntries(const std::vector<std::pair<std::string, int64_t>>& entries,
                     ScanReport& out, std::string& error);

    static bool isSafeRelativePath(const std::string& path);

private:
    static std::string probeMagic(const std::string& path);
};

} // namespace tmnt::resources
