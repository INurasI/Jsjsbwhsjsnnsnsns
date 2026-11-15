#include "installshield_reader.h"
#include "libunshield.h"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>

namespace tmnt::resources {
namespace {
std::string safeField(const char* raw) {
    if (!raw) return "<unnamed>";
    std::string out;
    out.reserve(128);
    for (const unsigned char c : std::string(raw)) {
        if (c == '\n' || c == '\r' || c == '\t' || c == '|') out.push_back(' ');
        else if (c >= 0x20) out.push_back(static_cast<char>(c));
        if (out.size() >= 512) break;
    }
    return out;
}
std::string extensionOf(const std::string& path) {
    const auto slash = path.find_last_of("/\\");
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash) || dot + 1 >= path.size()) return "<none>";
    std::string ext = path.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}
bool isGameCandidate(const std::string& ext) {
    return ext == "exe" || ext == "dll" || ext == "big" || ext == "fat" || ext == "bf" ||
           ext == "virtus" || ext == "jade" || ext == "bik" || ext == "dat" || ext == "bin";
}
}

std::string inspectInstallShieldSet(const std::string& headerPath, size_t maxEntries) {
    if (headerPath.empty()) return "InstallShield inspection failed: empty data1.hdr path.";
    Unshield* archive = unshield_open(headerPath.c_str());
    if (!archive) {
        return "InstallShield open failed. Select the original data1.hdr together with data1.cab and all dataN.cab volumes in one folder. The set may be unsupported or incomplete.";
    }

    const int total = std::max(0, unshield_file_count(archive));
    const size_t count = std::min(static_cast<size_t>(total), maxEntries);
    size_t candidateCount = 0;
    size_t invalidCount = 0;
    std::ostringstream candidates;
    std::ostringstream inventory;
    for (size_t i = 0; i < count; ++i) {
        const int index = static_cast<int>(i);
        const std::string name = safeField(unshield_file_name(archive, index));
        const int dirIndex = unshield_file_directory(archive, index);
        const std::string directory = dirIndex >= 0
            ? safeField(unshield_directory_name(archive, dirIndex)) : std::string{};
        std::string path = directory.empty() ? name : directory + "/" + name;
        std::replace(path.begin(), path.end(), '\\', '/');
        const size_t bytes = unshield_file_size(archive, index);
        const bool valid = unshield_file_is_valid(archive, index);
        if (!valid) ++invalidCount;
        const std::string ext = extensionOf(path);
        inventory << i << "\t" << (valid ? "ok" : "invalid") << "\t" << bytes << "\t" << path << "\n";
        if (isGameCandidate(ext)) {
            ++candidateCount;
            candidates << i << "\t" << bytes << "\t" << path << "\n";
        }
    }
    const int dirCount = std::max(0, unshield_directory_count(archive));
    const int groupCount = std::max(0, unshield_file_group_count(archive));
    std::ostringstream report;
    report << "InstallShield set opened (read-only listing)\n"
           << "files=" << total << " directories=" << dirCount << " file_groups=" << groupCount
           << " invalid_entries=" << invalidCount << "\n"
           << "game_candidate_entries=" << candidateCount << "\n";
    if (count < static_cast<size_t>(total)) report << "listing_truncated=true listed=" << count << "\n";
    report << "\nCANDIDATE FILES (not extracted)\n" << candidates.str()
           << "\nFULL INDEX (index, status, expanded_bytes, path)\n" << inventory.str();
    unshield_close(archive);
    return report.str();
}
} // namespace tmnt::resources
