#include "resources/folder_scanner.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <functional>
#include <set>
#include <sstream>

namespace tmnt::resources {
namespace {
constexpr size_t kMaxPathBytes = 2048;
constexpr size_t kMaxEntries = 20000;
constexpr size_t kMaxDirectories = 4096;
constexpr unsigned kMaxDepth = 32;

std::string lowerExtension(const std::string& name) {
    const size_t dot = name.find_last_of('.');
    if (dot == std::string::npos || dot + 1 == name.size()) return "";
    std::string ext = name.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::string basenameOf(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

ScannedFile classify(const std::string& path, int64_t size, ScanReport& report,
                     const std::string& detail) {
    ScannedFile file;
    file.path = path;
    file.name = basenameOf(path);
    file.extension = lowerExtension(file.name);
    file.size = size;
    file.detail = detail;

    const std::string lowerName = [&]() {
        std::string value = file.name;
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }();

    if (file.extension == "cab") {
        file.kind = "installer_cab";
        ++report.installerCount;
    } else if (file.extension == "hdr" || file.extension == "inx" ||
               file.extension == "isn" || file.extension == "ini") {
        file.kind = "installer_metadata";
        ++report.installerCount;
    } else if (file.extension == "exe") {
        if (lowerName == "setup.exe" || lowerName == "launch.exe" || lowerName.rfind("unins", 0) == 0) {
            file.kind = "installer_executable";
            ++report.installerCount;
        } else {
            file.kind = "executable_candidate";
            ++report.exeCount;
        }
    } else if (file.extension == "dll") {
        if (lowerName == "setup.dll" || lowerName == "issetup.dll") {
            file.kind = "installer_component";
            ++report.installerCount;
        } else {
            file.kind = "library_candidate";
            ++report.exeCount;
        }
    } else if (file.extension == "rar" || file.extension == "iso" || file.extension == "zip") {
        file.kind = "installer_archive_candidate";
        ++report.archiveCount;
        ++report.installerCount;
    } else if (file.extension == "bf") {
        file.kind = "bf_candidate";
        ++report.bfCount;
    } else if (file.extension == "big") {
        file.kind = "big_candidate";
        ++report.bigCount;
    } else if (file.extension == "fat") {
        file.kind = "fat_candidate";
        ++report.fatCount;
    } else if (file.extension == "virtus") {
        file.kind = "virtus_candidate";
        ++report.virtusCount;
    } else if (file.extension == "jade" || lowerName.rfind("jade", 0) == 0) {
        file.kind = "jade_candidate";
        ++report.jadeCount;
    } else if (file.extension == "bin") {
        file.kind = "installer_or_data_binary";
        ++report.installerCount;
    } else {
        file.kind = "other";
    }
    return file;
}

void addIssue(ScanReport& out, const std::string& path, const char* operation, const char* message) {
    out.issues.push_back(std::string(operation) + " " + path + ": " + message);
}
} // namespace

std::string FolderScanner::probeMagic(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return "unreadable";
    unsigned char head[2] = {0, 0};
    const size_t n = std::fread(head, 1, sizeof(head), f);
    std::fclose(f);
    if (n < sizeof(head)) return "short-read";
    return head[0] == 'M' && head[1] == 'Z' ? "PE MZ" : "raw";
}

std::string ScanReport::summary() const {
    std::ostringstream out;
    out << "exe_or_dll=" << exeCount << " virtus=" << virtusCount << " archive=" << archiveCount
        << " bf=" << bfCount << " big=" << bigCount << " fat=" << fatCount
        << " jade=" << jadeCount << " installer=" << installerCount
        << " paired_audio=" << (hasPairedAudio() ? "yes" : "no")
        << " issues=" << issues.size();
    return out.str();
}

bool FolderScanner::isSafeRelativePath(const std::string& path) {
    if (path.empty() || path.size() > kMaxPathBytes || path[0] == '/' || path[0] == '\\') return false;
    if (path.find("://") != std::string::npos || path.find('\0') != std::string::npos) return false;
    for (unsigned char c : path) {
        if (c < 0x20 || c == 0x7f) return false;
    }
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (part.find('\\') != std::string::npos) return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

bool FolderScanner::scanEntries(const std::vector<std::pair<std::string, int64_t>>& entries,
                                ScanReport& out, std::string& error) {
    out = ScanReport{};
    error.clear();
    std::set<std::string> seen;
    const size_t count = std::min(entries.size(), kMaxEntries);
    if (entries.size() > kMaxEntries) out.issues.push_back("entry limit reached; remaining entries omitted");
    out.files.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const auto& entry = entries[i];
        if (!isSafeRelativePath(entry.first)) {
            out.issues.push_back("entry[" + std::to_string(i) + "] rejected: unsafe or overlong relative path");
            continue;
        }
        if (!seen.insert(entry.first).second) {
            out.issues.push_back("entry[" + std::to_string(i) + "] duplicate path skipped: " + entry.first);
            continue;
        }
        out.files.push_back(classify(entry.first, entry.second, out, "metadata-only"));
    }
    return true;
}

bool FolderScanner::scan(const std::string& dirPath, ScanReport& out, std::string& error) {
    out = ScanReport{};
    error.clear();
    if (dirPath.empty()) { error = "empty directory path"; return false; }

    size_t directoryCount = 0;
    std::set<std::string> visited;
    std::function<void(const std::string&, const std::string&, unsigned)> walk;
    walk = [&](const std::string& absolute, const std::string& relative, unsigned depth) {
        if (depth > kMaxDepth) {
            addIssue(out, relative, "depth", "maximum depth reached");
            return;
        }
        if (directoryCount >= kMaxDirectories) {
            addIssue(out, relative, "limit", "maximum directory count reached");
            return;
        }
        if (!visited.insert(absolute).second) {
            addIssue(out, relative, "duplicate", "directory already visited");
            return;
        }
        ++directoryCount;
        DIR* dir = opendir(absolute.c_str());
        if (!dir) { addIssue(out, relative, "opendir", "permission denied or directory unavailable"); return; }
        for (;;) {
            errno = 0;
            dirent* item = readdir(dir);
            if (item == nullptr) {
                if (errno != 0) addIssue(out, relative, "readdir", "directory listing ended with an error");
                break;
            }
            const std::string name(item->d_name);
            if (name == "." || name == "..") continue;
            const std::string childAbs = absolute + "/" + name;
            const std::string childRel = relative.empty() ? name : relative + "/" + name;
            struct stat st{};
            if (lstat(childAbs.c_str(), &st) != 0) {
                addIssue(out, childRel, "stat", "entry unavailable");
                continue;
            }
            if (S_ISLNK(st.st_mode)) {
                addIssue(out, childRel, "symlink", "not followed");
                continue;
            }
            if (S_ISDIR(st.st_mode)) {
                walk(childAbs, childRel, depth + 1);
                continue;
            }
            if (!S_ISREG(st.st_mode)) continue;
            if (out.files.size() >= kMaxEntries) {
                addIssue(out, childRel, "limit", "maximum file count reached");
                break;
            }
            ScannedFile file = classify(childRel, static_cast<int64_t>(st.st_size), out, "metadata-only");
            if (file.extension == "exe" || file.extension == "dll") file.detail = probeMagic(childAbs);
            out.files.push_back(std::move(file));
        }
        closedir(dir);
    };

    walk(dirPath, "", 0);
    if (!out.issues.empty() && out.files.empty()) {
        error = out.issues.front();
        return false;
    }
    std::sort(out.files.begin(), out.files.end(),
              [](const ScannedFile& a, const ScannedFile& b) { return a.path < b.path; });
    return true;
}

} // namespace tmnt::resources
