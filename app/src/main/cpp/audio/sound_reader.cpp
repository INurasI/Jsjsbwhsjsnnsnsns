#include "sound_reader.h"
#include <fstream>
#include <cstring>
#include <iomanip>
#include <sstream>

#ifdef __ANDROID__
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "TMNT2007-Audio", __VA_ARGS__)
#else
#define LOGI(...) do{ printf(__VA_ARGS__); printf("\n"); }while(0)
#endif

namespace tmnt::audio {

static inline uint32_t readLE32(const uint8_t* p){ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static inline uint32_t readBE32(const uint8_t* p){ return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|(uint32_t)p[3]; }

bool SoundReader::openPair(const std::string& bigPath, const std::string& fatPath, std::string& error){
    bigPath_=bigPath; fatPath_=fatPath;
    std::ifstream bf(bigPath, std::ios::binary|std::ios::ate);
    std::ifstream ff(fatPath, std::ios::binary|std::ios::ate);
    if(!bf){ error="cannot open big: "+bigPath; return false;}
    if(!ff){ error="cannot open fat: "+fatPath; return false;}
    bigSize_=bf.tellg(); fatSize_=ff.tellg();
    opened_=true;
    LOGI("SoundReader open big %s %llu fat %s %llu", bigPath.c_str(), (unsigned long long)bigSize_, fatPath.c_str(), (unsigned long long)fatSize_);
    return true;
}

bool SoundReader::parseFatHeader(SoundFatHeader& out, SoundDiagnostics& diag){
    if(!opened_){ diag.errors.push_back("not opened"); return false; }
    if(fatSize_ < 4){ diag.errors.push_back("fat too small"); return false; }
    std::ifstream f(fatPath_, std::ios::binary);
    uint8_t h[4]; f.read((char*)h,4);
    // Heuristic: try LE entry count vs BE; FAT often starts with LE count, but we validate by size
    uint32_t le = readLE32(h);
    uint32_t be = readBE32(h);
    // Estimate entrySize by fatSize / count candidates
    auto plausible = [&](uint32_t cnt){
        if(cnt==0 || cnt>50000) return false;
        // entry sizes observed in Ubisoft: 16,24,32
        for(uint32_t es: {16u,24u,32u}){
            if((uint64_t)cnt*es == fatSize_) return true;
            if((uint64_t)cnt*es +4 == fatSize_) return true; // header 4-byte count
        }
        return false;
    };
    if(plausible(le)){
        out.entryCount=le; out.littleEndian=true;
        // infer entrySize
        for(uint32_t es:{16u,24u,32u}) if((uint64_t)le*es==fatSize_ || (uint64_t)le*es+4==fatSize_) { out.entrySize=es; break; }
        diag.ok=true; return true;
    }
    if(plausible(be)){
        out.entryCount=be; out.littleEndian=false;
        for(uint32_t es:{16u,24u,32u}) if((uint64_t)be*es==fatSize_ || (uint64_t)be*es+4==fatSize_) { out.entrySize=es; break; }
        diag.ok=true; diag.warnings.push_back("FAT appears BE (rare for PC)");
        return true;
    }
    // Fallback: guess entrySize 32, count = fatSize/32
    out.entrySize=32; out.entryCount=(uint32_t)(fatSize_/32);
    diag.warnings.push_back("FAT header heuristic failed — guessed entryCount="+std::to_string(out.entryCount)+" entrySize=32 (needs local file validation)");
    diag.ok=false;
    return false;
}

bool SoundReader::listEntries(std::vector<SoundEntry>& out, size_t maxEntries, SoundDiagnostics& diag){
    out.clear();
    SoundFatHeader hdr; SoundDiagnostics hd;
    if(!parseFatHeader(hdr,hd)) diag.warnings.insert(diag.warnings.end(), hd.warnings.begin(), hd.warnings.end());
    if(hdr.entryCount==0){ diag.errors.push_back("no entries"); return false; }
    size_t cnt = std::min<size_t>(hdr.entryCount, maxEntries);
    size_t headerSkip = (fatSize_ == (uint64_t)hdr.entryCount*hdr.entrySize+4) ? 4 : 0;
    std::ifstream f(fatPath_, std::ios::binary);
    f.seekg((std::streamoff)headerSkip);
    for(size_t i=0;i<cnt;i++){
        uint8_t rec[32]={0};
        f.read((char*)rec, hdr.entrySize);
        if(f.gcount()!=(std::streamsize)hdr.entrySize) break;
        SoundEntry e;
        if(hdr.littleEndian){
            e.offset = readLE32(rec+0);
            e.size   = readLE32(rec+4);
            if(hdr.entrySize>=12) e.codec = readLE32(rec+8);
        } else {
            e.offset = readBE32(rec+0);
            e.size   = readBE32(rec+4);
        }
        if(e.offset + e.size > bigSize_) diag.warnings.push_back("entry "+std::to_string(i)+" offset+size beyond big");
        out.push_back(e);
    }
    diag.ok=true;
    return true;
}

bool SoundReader::probeBig(uint32_t offset, uint32_t size, std::string& hexHead, SoundDiagnostics& diag){
    if(offset+4>bigSize_){ diag.errors.push_back("probe beyond big"); return false; }
    std::ifstream f(bigPath_, std::ios::binary);
    f.seekg(offset);
    uint8_t head[16]={0}; f.read((char*)head, std::min<uint32_t>(size,16));
    std::ostringstream oss;
    for(int i=0;i<f.gcount();i++) oss<< std::hex<< std::setw(2)<< std::setfill('0')<<(int)head[i];
    hexHead=oss.str();
    if(!f){ diag.warnings.push_back("probe short read");}
    return true;
}

} // namespace tmnt::audio
