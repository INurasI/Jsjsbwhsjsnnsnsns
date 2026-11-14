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
        if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;

        ScannedFile sf;
        sf.name = name;
        sf.size = (uint64_t)st.st_size;
        std::string ext = lowerExt(name);

        if (ext == "exe" || ext == "dll") {
            sf.kind = "exe";
            sf.detail = probeMagic(full);
            ++out.exeCount;
        } else if (ext == "bf") {
            sf.kind = "bf";
            sf.detail = probeMagic(full);   // BIG archives are not PE; probe is diagnostic
            ++out.bfCount;
        } else if (ext == "big") {
            sf.kind = "big";
            sf.detail = probeMagic(full);
            ++out.bigCount;
        } else if (ext == "fat") {
            sf.kind = "fat";
            sf.detail = probeMagic(full);
            ++out.fatCount;
        } else if (ext == "jade" || name.rfind("jade", 0) == 0) {
            sf.kind = "jade";
            sf.detail = probeMagic(full);
            ++out.jadeCount;
        } else if (ext == "rar" || ext == "iso" || ext == "zip") {
            // Game archives — user's own legal game files; scanner only lists them
            sf.kind = "archive";
            sf.detail = probeMagic(full);
            ++out.archiveCount;
        } else if (name == "data.virtus" || ext == "virtus") {
            // Real TMNT 2007 PC archive — Virtus engine data container
            sf.kind = "virtus";
            sf.detail = probeMagic(full);
            ++out.virtusCount;
        } else {
            sf.kind = "unknown";
            sf.detail = "skipped";
            out.files.push_back(sf);
            continue;
        }
        out.files.push_back(sf);
    }
    closedir(d);
    std::sort(out.files.begin(), out.files.end(),
              [](const ScannedFile& a, const ScannedFile& b) { return a.name < b.name; });
    return true;
}

} // namespace tmnt::resources
