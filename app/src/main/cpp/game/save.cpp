#include "game/save.h"
#include <fstream>
#include <cstring>

namespace tmnt::game {

uint32_t SaveSystem::checksum(const SaveData& d){
    uint32_t h=2166136261u;
    for(char c: d.levelId) h = (h*16777619u) ^ (uint8_t)c;
    for(int i=0;i<3;i++){ uint32_t v; memcpy(&v,&d.pos[i],4); h ^= v; h*=16777619u; }
    h ^= (uint32_t)d.turtle; h*=16777619u;
    return h;
}
bool SaveSystem::save(const std::string& path, const SaveData& d, std::string& err){
    SaveData copy=d; copy.checksum=checksum(d);
    std::ofstream f(path, std::ios::binary);
    if(!f){ err="cannot open for write"; return false; }
    uint32_t len=(uint32_t)copy.levelId.size();
    f.write((char*)&len,4); f.write(copy.levelId.c_str(),len);
    f.write((char*)copy.pos, sizeof(copy.pos));
    f.write((char*)&copy.turtle,4);
    f.write((char*)&copy.checksum,4);
    return f.good();
}
bool SaveSystem::load(const std::string& path, SaveData& out, std::string& err){
    std::ifstream f(path, std::ios::binary);
    if(!f){ err="cannot open"; return false; }
    uint32_t len; f.read((char*)&len,4);
    if(len>1024){ err="bad len"; return false; }
    out.levelId.resize(len); f.read(out.levelId.data(),len);
    f.read((char*)out.pos, sizeof(out.pos));
    f.read((char*)&out.turtle,4);
    f.read((char*)&out.checksum,4);
    uint32_t cs=checksum(out);
    if(cs!=out.checksum){ err="checksum mismatch"; return false; }
    return true;
}

} // namespace tmnt::game
