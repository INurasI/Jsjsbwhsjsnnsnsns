#pragma once
// Install-folder scanner — detects candidate TMNT PC files in a user-picked
// directory. Lists name + size only. NEVER copies or embeds game files;
// the user supplies their own legal PC install.
//
// Detected by extension + magic probe:
//   .exe / PE  → TMNT2007.exe / setup.exe (PE executable)
//   data.virtus → Virtus engine data container (real TMNT 2007 PC archive)
//   .bf        → turtles.bf (BIG/BF archive, alternate)
//   .big/.fat  → sound.big / sound.fat (paired audio)
//   .rar/.iso/.zip → game archives (user's legal game files)
//   .jade*     → Jade engine data
// Unknown files are skipped silently (diagnostic count only).

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct ScannedFile {
    std::string name;        // basename
    uint64_t size = 0;
    std::string kind;        // "exe" | "virtus" | "archive" | "bf" | "big" | "fat" | "jade" | "unknown"
    std::string detail;      // magic probe result, e.g. "PE MZ" or "raw"
};

struct ScanReport {
    std::vector<ScannedFile> files;
    uint32_t exeCount = 0, virtusCount = 0, archiveCount = 0, bfCount = 0, bigCount = 0, fatCount = 0, jadeCount = 0;
    bool hasPairedAudio() const { return bigCount > 0 && fatCount > 0; }
    std::string summary() const;
};

class FolderScanner {
public:
    // Scan a directory (non-recursive). Returns false only on unreadable dir.
    bool scan(const std::string& dirPath, ScanReport& out, std::string& error);
    // Scan from an explicit name+size list (Android SAF content:// URIs cannot
    // be opened with opendir/fopen — caller enumerates via DocumentFile).
    bool scanEntries(const std::vector<std::pair<std::string, uint64_t>>& entries,
                     ScanReport& out, std::string& error);

private:
    // Probe first 2 bytes for PE MZ magic; returns "PE" or "raw"
    static std::string probeMagic(const std::string& path);
};

} // namespace tmnt::resources
