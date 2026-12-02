#include "resources/virtus_reader.h"

#include <cctype>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

namespace tmnt::resources {

namespace {

// Known container signatures — checked only as *candidates*.
// A match is a diagnostic hint, never a verified container layout.
struct Sig {
    const char* name;
    std::string bytes;
};

const Sig kSignatures[] = {
    {"PE MZ",        "MZ"},
    {"BIG\\0 family candidate", "BIG\0"},
    {"ZLIB stream",  "\x78\x9c"},
    {"ZLIB best",    "\x78\xda"},
    {"RDA (Ubi)",    "Resource File V1.0"},
    {"FORGE/scimitar", "scimitar\0"},
    {"Jade marker",  "jade"},
    {"VIRTUS","VIRTUS"},
};

bool startsWith(const uint8_t* data, size_t size, const std::string& sig) {
    if (sig.size() > size) return false;
    return memcmp(data, sig.data(), sig.size()) == 0;
}

} // namespace

std::string VirtusReader::hexDump(const uint8_t* data, size_t size, size_t maxBytes) {
    std::string out;
    size_t n = size < maxBytes ? size : maxBytes;
    for (size_t i = 0; i < n; ++i) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%02X", data[i]);
        out += buf;
        if ((i & 15) == 15) out += " ";
    }
    if (size > maxBytes) out += "...";
    return out;
}

Confidence VirtusReader::confFromStr(const std::string& s) {
    if (s == "verified") return Confidence::Verified;
    if (s == "probable") return Confidence::Probable;
    return Confidence::Unknown;
}

bool VirtusReader::open(const std::string& path, std::string& error) {
    path_ = path;
    opened_ = false;
    headBuf_.clear();
    fileSize_ = 0;

    FILE* f = fopen(path_.c_str(), "rb");
    if (!f) { error = "cannot open: " + path_; return false; }

    // Header buffer — first 4KB is enough for signature scanning
    headBuf_.resize(4096);
    size_t n = fread(headBuf_.data(), 1, headBuf_.size(), f);
    headBuf_.resize(n);

    if (fseek(f, 0, SEEK_END) == 0) {
        long end = ftell(f);
        if (end > 0) fileSize_ = (uint64_t)end;
    }
    fclose(f);
    opened_ = true;
    return true;
}

bool VirtusReader::openFd(int fd, uint64_t sizeHint, std::string& error) {
    opened_ = false; headBuf_.clear(); fileSize_ = 0;
    if (fd < 0) { error = "invalid file descriptor"; return false; }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || st.st_size < 0) { error = "cannot stat file descriptor"; return false; }
    const uint64_t actual = static_cast<uint64_t>(st.st_size);
    if (sizeHint != UINT64_MAX && actual != 0 && sizeHint != actual) {
        error = "file size hint mismatch"; return false;
    }
    fileSize_ = sizeHint == UINT64_MAX ? actual : sizeHint;
    const size_t wanted = static_cast<size_t>(std::min<uint64_t>(fileSize_, 4096));
    headBuf_.resize(wanted);
    size_t done = 0;
    while (done < wanted) {
        const ssize_t n = ::pread(fd, headBuf_.data() + done, wanted - done, static_cast<off_t>(done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { headBuf_.resize(done); error = "short read from file descriptor"; return false; }
        done += static_cast<size_t>(n);
    }
    opened_ = true; return true;
}

bool VirtusReader::probeHeader(VirtusHeader& out, VirtusDiagnostics& diag) {
    if (!opened_) { diag.errors.push_back("not opened"); return false; }

    out = VirtusHeader{};
    out.fileSize = fileSize_;
    out.magicHex = hexDump(headBuf_.data(), headBuf_.size(), 16);

    if (headBuf_.size() >= 4) {
        out.headerMagic = (uint32_t)headBuf_[0]
                        | ((uint32_t)headBuf_[1] << 8)
                        | ((uint32_t)headBuf_[2] << 16)
                        | ((uint32_t)headBuf_[3] << 24);
    }

    // Signature candidates — all diagnostic, no layout assumptions
    for (const auto& sig : kSignatures) {
        if (startsWith(headBuf_.data(), headBuf_.size(), sig.bytes)) {
            out.probes.push_back({"signature", sig.name, Confidence::Probable});
            out.hasKnownSignature = true;
        }
    }

    // Container observations (verified vs unknown)
    if (out.hasKnownSignature) {
        diag.notes.push_back("header matches known signature candidate; layout still unconfirmed");
    } else {
        out.probes.push_back({"signature", "none-matched", Confidence::Unknown});
        diag.notes.push_back("no known container signature at offset 0; Virtus format unknown");
    }

    out.probes.push_back({"file_size", std::to_string(out.fileSize),
                          out.fileSize > 0 ? Confidence::Verified : Confidence::Unknown});
    out.probes.push_back({"header_hex", out.magicHex, Confidence::Verified});

    if (headBuf_.empty()) {
        diag.errors.push_back("empty file");
        return false;
    }
    return true;
}

} // namespace tmnt::resources
