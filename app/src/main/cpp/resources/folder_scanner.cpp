#include "resources/folder_scanner.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace tmnt::resources {

std::string FolderScanner::probeMagic(const std::string& path) {
    // Read first 2 bytes — PE archives start with "MZ"
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return "unreadable";
    char head[2] = {0, 0};
    size_t n = fread(head, 1, 2, f);
    fclose(f);
    if (n < 2) return "empty";
    if (head[0] == 'M' && head[1] == 'Z') return "PE MZ";
    return "raw";
}

std::string ScanReport::summary() const {
    std::ostringstream oss;
    oss << "exe=" << exeCount << " virtus=" << virtusCount << " archive=" << archiveCount << " bf=" << bfCount
        << " big=" << bigCount << " fat=" << fatCount
        << " jade=" << jadeCount
        << " paired_audio=" << (hasPairedAudio() ? "yes" : "no");
    return oss.str();
}

static std::string lowerExt(const std::string& name) {
    size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return "";
    std::string ext = name.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return ext;
}

// Shared classification — used by scan() (filesystem) and scanEntries() (SAF list)
static void classify(const std::string& name, uint64_t size, ScannedFile& sf, ScanReport& out) {
    sf.name = name;
    sf.size = size;
    std::string ext = lowerExt(name);

    if (ext == "exe" || ext == "dll") {
        sf.kind = "exe";
        sf.detail = "size-only";
        ++out.exeCount;
    } else if (ext == "rar" || ext == "iso" || ext == "zip") {
        sf.kind = "archive";
        sf.detail = "size-only";
        ++out.archiveCount;
    } else if (ext == "bf") {
        sf.kind = "bf";
        sf.detail = "size-only";
        ++out.bfCount;
    } else if (ext == "big") {
        sf.kind = "big";
        sf.detail = "size-only";
        ++out.bigCount;
    } else if (ext == "fat") {
        sf.kind = "fat";
        sf.detail = "size-only";
        ++out.fatCount;
    } else if (ext == "jade" || name.rfind("jade", 0) == 0) {
        sf.kind = "jade";
        sf.detail = "size-only";
        ++out.jadeCount;
    } else if (name == "data.virtus" || ext == "virtus") {
        sf.kind = "virtus";
        sf.detail = "size-only";
        ++out.virtusCount;
    } else {
        sf.kind = "unknown";
        sf.detail = "skipped";
    }
}

bool FolderScanner::scan(const std::string& dirPath, ScanReport& out, std::string& error) {
    out = ScanReport{};
    DIR* d = opendir(dirPath.c_str());
    if (!d) { error = "cannot open directory: " + dirPath; return false; }

    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        std::string name = e->d_name;
        if (name == "." || name == "..") continue;

        std::string full = dirPath + "/" + name;
        struct stat st{};
        if (stat(full.c_str(), &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            // Recurse into subfolders (game installs have Sound/, splash/, video/...)
            ScanReport sub;
            std::string serr;
            if (scan(full, sub, serr)) {
                for (const auto& f : sub.files) {
                    ScannedFile sf = f;
                    sf.name = name + "/" + f.name;
                    out.files.push_back(sf);
                }
                out.exeCount += sub.exeCount;
                out.virtusCount += sub.virtusCount;
                out.archiveCount += sub.archiveCount;
                out.bfCount += sub.bfCount;
                out.bigCount += sub.bigCount;
                out.fatCount += sub.fatCount;
                out.jadeCount += sub.jadeCount;
            }
            continue;
        }
        if (!S_ISREG(st.st_mode)) continue;

        ScannedFile sf;
        classify(name, (uint64_t)st.st_size, sf, out);
        if (sf.kind != "unknown") {
            sf.detail = probeMagic(full); // real filesystem: probe magic
            out.files.push_back(sf);
        } else {
            out.files.push_back(sf);
        }
    }
    closedir(d);
    std::sort(out.files.begin(), out.files.end(),
              [](const ScannedFile& a, const ScannedFile& b) { return a.name < b.name; });
    return true;
}

bool FolderScanner::scanEntries(const std::vector<std::pair<std::string, uint64_t>>& entries,
                                ScanReport& out, std::string& error) {
    // Android SAF content:// URIs cannot be opened with opendir/fopen —
    // caller enumerates files via DocumentFile and passes name+size pairs.
    out = ScanReport{};
    (void)error; // scanEntries never fails on a provided list
    for (const auto& [path, size] : entries) {
        std::string name = path;
        size_t slash = name.find_last_of('/');
        if (slash != std::string::npos) name = name.substr(slash + 1);

        ScannedFile sf;
        classify(name, size, sf, out);
        sf.name = path; // keep relative path for logging
        out.files.push_back(sf);
    }
    std::sort(out.files.begin(), out.files.end(),
              [](const ScannedFile& a, const ScannedFile& b) { return a.name < b.name; });
    return true;
}

} // namespace tmnt::resources
