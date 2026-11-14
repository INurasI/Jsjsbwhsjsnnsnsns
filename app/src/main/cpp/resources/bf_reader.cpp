#include "bf_reader.h"
#include <fstream>
#include <cstring>
#include <cstdio>
#include <iomanip>
#include <sstream>

#ifdef __ANDROID__
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "TMNT2007-Resources", __VA_ARGS__)
#else
#define LOGI(...) do{ printf(__VA_ARGS__); printf("\n"); }while(0)
#endif

namespace tmnt::resources {

static inline uint32_t readLE32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}

BfType BfReader::detectType(const uint8_t* data, size_t size) {
    if (size < 4) return BfType::Unknown;
    if (memcmp(data, "BIG\0", 4) != 0) {
        // Check BUG variant (sally_bf.bms)
        if (size >= 4 && memcmp(data, "BUG\0", 4) == 0) return BfType::BugVariant;
        if (size >= 3 && memcmp(data, "BIG", 3) == 0) return BfType::BugVariant;
        return BfType::Unknown;
    }
    if (size < 12) return BfType::Unknown;
    uint32_t v = readLE32(data+4);
    if (v == 37) return BfType::BigV37;
    if (v == 0x22) return BfType::BgeBf; // panzi header second word
    // Fallback: try BGEBF layout second field 0x22
    return BfType::BgeBf;
}

std::string BfReader::typeName(BfType t) {
    switch(t){
        case BfType::BigV37: return "BIG v37 (DarkArshyn/PoP SoT GOG)";
        case BfType::BgeBf: return "BGEBF BIG\\0 0x22 (panzi/bgebf)";
        case BfType::BugVariant: return "BUG/variant (sally_bf.bms 0x24/0x2a/0x2b)";
        default: return "Unknown";
    }
}

bool BfReader::open(const std::string& path, std::string& error) {
    path_ = path;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) { error = "cannot open: " + path; return false; }
    fileSize_ = (uint64_t)f.tellg();
    f.seekg(0);
    size_t toRead = (size_t)std::min<uint64_t>(fileSize_, 4096);
    headerBuf_.resize(toRead);
    f.read((char*)headerBuf_.data(), toRead);
    if ((size_t)f.gcount() != toRead) { error = "short read header"; return false; }
    opened_ = true;
    LOGI("BfReader open %s size=%llu",  path.c_str(), (unsigned long long)fileSize_);
    return true;
}

bool BfReader::parseHeader(BfHeader& out, BfDiagnostics& diag) {
    if (!opened_ || headerBuf_.size() < 4) { diag.errors.push_back("not opened or too small"); return false; }
    out.fileSize = fileSize_;
    char hex[9]; snprintf(hex, sizeof(hex), "%02x%02x%02x%02x", headerBuf_[0], headerBuf_[1], headerBuf_[2], headerBuf_[3]);
    out.magicHex = hex;

    out.type = detectType(headerBuf_.data(), headerBuf_.size());
    if (out.type == BfType::Unknown) {
        diag.warnings.push_back("Unknown magic — not BIG\\0 nor BUG; TMNT variant may differ");
        return false;
    }
    if (out.type == BfType::BigV37) {
        if (headerBuf_.size() < 68) { diag.errors.push_back("BIG v37 header needs 68 bytes"); return false; }
        out.version = readLE32(headerBuf_.data()+4);
        out.entryCount = readLE32(headerBuf_.data()+8);
        out.capacity = readLE32(headerBuf_.data()+32);
        out.w36 = readLE32(headerBuf_.data()+36);
        out.indexOffset = readLE32(headerBuf_.data()+52);
        if (out.w36 != 1) diag.warnings.push_back("BIG v37 w36 !=1 (expected 1)");
        if (out.indexOffset != 68) diag.warnings.push_back("BIG v37 indexOffset !=68 (expected 68)");
        if (out.entryCount > out.capacity) diag.errors.push_back("entryCount > capacity");
        diag.headerOk = diag.errors.empty();
        return diag.headerOk || !diag.errors.empty(); // still report
    }
    if (out.type == BfType::BgeBf) {
        if (headerBuf_.size() < 68) { diag.errors.push_back("BGEBF header needs 68 bytes"); return false; }
        out.version = readLE32(headerBuf_.data()+32); // capacity reuse
        out.capacity = readLE32(headerBuf_.data()+32);
        out.entryCount = readLE32(headerBuf_.data()+8);
        out.w36 = readLE32(headerBuf_.data()+36);
        out.indexOffset = readLE32(headerBuf_.data()+52);
        diag.headerOk = true;
        return true;
    }
    diag.warnings.push_back("BugVariant — encrypted or split BF, needs sally_bf decrypt path (not implemented yet)");
    return false;
}

bool BfReader::listEntries(std::vector<BfEntry>& out, size_t maxEntries, BfDiagnostics& diag) {
    out.clear();
    if (!opened_ || headerBuf_.size() < 68) { diag.errors.push_back("no header"); return false; }
    BfHeader hdr; BfDiagnostics hd; parseHeader(hdr, hd);
    if (hdr.type != BfType::BigV37 && hdr.type != BfType::BgeBf) {
        diag.warnings.push_back("listEntries supports only BIG v37 / BGEBF for now");
        return false;
    }
    std::ifstream f(path_, std::ios::binary);
    if (!f) { diag.errors.push_back("cannot reopen for index"); return false; }
    uint64_t indexOff = 68;
    size_t count = std::min<size_t>(hdr.entryCount, maxEntries);
    for (size_t i=0;i<count;i++) {
        uint64_t pos = indexOff + i*8;
        if (pos+8 > fileSize_) { diag.warnings.push_back("index beyond EOF"); break; }
        f.seekg((std::streamoff)pos);
        uint8_t buf[8]; f.read((char*)buf,8);
        if (f.gcount()!=8) break;
        BfEntry e;
        e.offset = readLE32(buf);
        e.id = readLE32(buf+4);
        if ((uint64_t)e.offset+4 <= fileSize_) {
            f.seekg((std::streamoff)e.offset);
            uint8_t szbuf[4]; f.read((char*)szbuf,4);
            if (f.gcount()==4) e.storedSize = readLE32(szbuf);
        }
        out.push_back(e);
    }
    for (size_t i=1;i<out.size();i++) {
        if (out[i].offset < out[i-1].offset + out[i-1].storedSize && out[i-1].storedSize!=0) {
            diag.warnings.push_back("overlap detected at index " + std::to_string(i));
        }
    }
    return true;
}

bool BfReader::readMetadata(std::vector<BfEntry>& entries, BfDiagnostics& diag) {
    if (entries.empty()) return true;
    BfHeader hdr; BfDiagnostics hd; parseHeader(hdr, hd);
    if (hdr.type != BfType::BigV37 && hdr.type != BfType::BgeBf) {
        diag.warnings.push_back("readMetadata supports only BIG v37/BGEBF");
        return false;
    }
    if (hdr.capacity == 0 || hdr.capacity > 500000) {
        diag.warnings.push_back("capacity suspicious: " + std::to_string(hdr.capacity));
        return false;
    }
    uint64_t metaBase = 68 + (uint64_t)hdr.capacity * 8;
    if (metaBase >= fileSize_) {
        diag.warnings.push_back("metadata table beyond EOF (no names)");
        return true; // not fatal — header/index still valid
    }
    std::ifstream f(path_, std::ios::binary);
    if (!f) { diag.errors.push_back("cannot reopen for metadata"); return false; }
    for (size_t i=0;i<entries.size();i++) {
        uint64_t recOff = metaBase + (uint64_t)i * 84;
        if (recOff + 84 > fileSize_) {
            diag.warnings.push_back("metadata entry " + std::to_string(i) + " beyond EOF");
            break;
        }
        f.seekg((std::streamoff)recOff);
        uint8_t rec[84]; f.read((char*)rec,84);
        if (f.gcount()!=84) break;
        uint32_t rawSize = readLE32(rec+0);
        entries[i].rawSizeMeta = rawSize & 0x7FFFFFFF;
        bool highBit = (rawSize & 0x80000000) != 0;
        if (highBit) entries[i].diagnostic = "high-bit set (not proof of compression)";
        // 20..83 is 64-byte name slot per DarkArshyn spec
        const uint8_t* namePtr = rec + 20;
        // Find NUL
        size_t namelen = 0;
        while (namelen < 64 && namePtr[namelen] != 0) namelen++;
        if (namelen == 0 || namelen == 64) {
            // invalid — keep hex diagnostic
            std::ostringstream oss;
            oss << "invalid name (empty or no NUL) raw=";
            for(int k=0;k<64;k++) oss<< std::hex<< std::setw(2)<< std::setfill('0')<<(int)namePtr[k];
            entries[i].hasName = false;
            entries[i].name = "";
            if (!entries[i].diagnostic.empty()) entries[i].diagnostic += "; ";
            entries[i].diagnostic += oss.str();
            diag.warnings.push_back("entry " + std::to_string(i) + " invalid name");
            continue;
        }
        // Validate printable ASCII
        bool printable = true;
        for(size_t k=0;k<namelen;k++){
            uint8_t c = namePtr[k];
            if (c < 32 || c > 126) { printable=false; break; }
        }
        if (!printable) {
            std::ostringstream oss;
            oss << "non-printable name raw=";
            for(size_t k=0;k<namelen;k++) oss<< std::hex<< std::setw(2)<< std::setfill('0')<<(int)namePtr[k];
            entries[i].hasName = false;
            entries[i].name = "";
            if (!entries[i].diagnostic.empty()) entries[i].diagnostic += "; ";
            entries[i].diagnostic += oss.str();
            diag.warnings.push_back("entry " + std::to_string(i) + " non-printable name");
            continue;
        }
        entries[i].name.assign((const char*)namePtr, namelen);
        entries[i].hasName = true;
        // Verify rawSize low 31 bits vs storedSize prefix if available
        if (entries[i].storedSize != 0 && entries[i].rawSizeMeta != entries[i].storedSize) {
            if (!entries[i].diagnostic.empty()) entries[i].diagnostic += "; ";
            entries[i].diagnostic += "rawSizeMeta != storedSize";
            diag.warnings.push_back("entry " + std::to_string(i) + " size mismatch");
        }
    }
    return true;
}

} // namespace tmnt::resources
