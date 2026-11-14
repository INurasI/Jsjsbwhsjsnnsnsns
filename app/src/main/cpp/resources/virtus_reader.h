#pragma once
// Stage 5 — Virtus data container reader (skeleton).
// data.virtus is the real TMNT 2007 PC archive (Virtus engine). No public
// format spec exists — the format must be reverse-engineered from the real
// file. This reader provides diagnostic-only probing: size, magic scan,
// signature candidates and header hex dump. It NEVER invents entries/names.
//
// Status: probe-only. Real parsing is added after the user supplies data.virtus
// and the container layout is confirmed (verified / probable / unknown marks).

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

// Confidence marker — every probe finding carries one of these.
enum class Confidence { Verified, Probable, Unknown };

struct VirtusProbe {
    std::string field;          // e.g. "magic", "size", "signature"
    std::string value;          // human-readable value
    Confidence conf = Confidence::Unknown;
};

struct VirtusHeader {
    uint64_t fileSize = 0;
    uint32_t headerMagic = 0;   // first 4 bytes (LE) — diagnostic only
    std::string magicHex;       // first 8 bytes hex
    std::vector<VirtusProbe> probes;   // signature candidates + observations
    bool hasKnownSignature = false;    // true if any built-in signature matched
};

struct VirtusDiagnostics {
    std::vector<std::string> errors;
    std::vector<std::string> notes;    // RE observations, not assumptions
};

class VirtusReader {
public:
    VirtusReader() = default;
    ~VirtusReader() = default;

    // POSIX path (host test). On Android, caller passes FD + size via SAF.
    bool open(const std::string& path, std::string& error);
    bool openFd(int fd, uint64_t sizeHint, std::string& error);
    // Probe the container: size, magic scan, known-signature candidates.
    // Purely diagnostic — no structural claims without the real file.
    bool probeHeader(VirtusHeader& out, VirtusDiagnostics& diag);

    // Reverse-engineering helpers (diagnostic only).
    static std::string hexDump(const uint8_t* data, size_t size, size_t maxBytes = 256);
    static Confidence confFromStr(const std::string& s);

private:
    std::string path_;
    std::vector<uint8_t> headBuf_; // first 4KB for signature scanning
    uint64_t fileSize_ = 0;
    bool opened_ = false;
};

} // namespace tmnt::resources
