#include "resources/ps2_geo_mesh_reader.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {
void putU16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value)); out.push_back(static_cast<uint8_t>(value >> 8));
}
void putU32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned i=0;i<4;++i) out.push_back(static_cast<uint8_t>(value >> (8*i)));
}
void putI32(std::vector<uint8_t>& out, int32_t value) { putU32(out, static_cast<uint32_t>(value)); }
void putF32(std::vector<uint8_t>& out, float value) {
    uint32_t bits; std::memcpy(&bits,&value,sizeof(bits)); putU32(out,bits);
}
void command(std::vector<uint8_t>& out, uint8_t code, uint8_t count, uint16_t immediate) {
    putU32(out,(uint32_t(code)<<24)|(uint32_t(count)<<16)|immediate);
}

std::vector<uint8_t> makeSyntheticGeo(bool skinned=true, bool alternate=false) {
    std::vector<uint8_t> geo(0x1c,0);
    geo[0x18]=static_cast<uint8_t>(alternate ? 1 : (skinned ? 33 : 0));
    if (skinned && !alternate) geo.resize(0x1c+33*72,0);
    else if (alternate) geo.resize(0x20,0);
    const size_t bufferStart=geo.size();
    putU32(geo,0); // exact element-data buffer size, patched below
    putU32(geo,0xF0CEFACEu);
    putU32(geo,1); // one mesh element
    const float bounds[8]={0,0,0,1,1,1,1,1};
    for (float v:bounds) putF32(geo,v);
    putU32(geo,1); // one source strip triangle
    putU32(geo,skinned?2:0);
    if (skinned) { geo.push_back(1); geo.push_back(2); }

    std::vector<uint8_t> vif;
    putU32(vif,0); putU32(vif,0); // inline NOPs in the DMA REF tag
    command(vif,0x6c,3,0x8000); // three-qword GIF header at VU 0; NLOOP lives at byte 32
    for (int i=0;i<12;++i) putF32(vif,0);
    vif[8+4+32]=3;
    const uint16_t positionAddress=static_cast<uint16_t>(skinned?0x8053:0x8003);
    const uint16_t uvAddress=static_cast<uint16_t>(skinned?0x807b:0x8043);
    const uint16_t normalAddress=static_cast<uint16_t>(skinned?0x80a3:0x8083);
    command(vif,0x6c,3,positionAddress);
    const float positions[12]={0,0,0,1, 1,0,0,1, 0,0,1,1};
    for (float v:positions) putF32(vif,v);
    command(vif,0x69,3,uvAddress);
    const int16_t uv[9]={0,0,1, 512,0,1, 0,512,0};
    for (int16_t v:uv) putU16(vif,static_cast<uint16_t>(v));
    while (vif.size()%4) vif.push_back(0);
    command(vif,0x6e,3,normalAddress);
    const int8_t normals[12]={0,0,127,0, 0,0,127,0, 0,0,127,0};
    for (int8_t v:normals) vif.push_back(static_cast<uint8_t>(v));
    command(vif,0x17,0,0);
    putU32(vif,0); putU32(vif,0); putU32(vif,0); // three legal NOPs for REF alignment
    if (vif.size()<8 || (vif.size()-8)%16) return {};
    const std::vector<uint8_t> vifStream(vif.begin()+8,vif.end());
    putU32(geo,1);
    putI32(geo,17); putU32(geo,static_cast<uint32_t>(vifStream.size()));
    geo.insert(geo.end(),vifStream.begin(),vifStream.end());
    putU32(geo,1);
    putI32(geo,1); putU32(geo,16);
    const uint64_t tag=uint64_t((vifStream.size()/16)&0xffffu) |
                       (uint64_t(3)<<28) | (uint64_t(17u<<24)<<32);
    for (unsigned i=0;i<8;++i) geo.push_back(static_cast<uint8_t>(tag>>(8*i)));
    geo.insert(geo.end(),vif.begin(),vif.begin()+8);
    putU32(geo,0xDEADBEEFu);
    if (alternate) { putU32(geo,0xF0CEFACEu); putU32(geo,0x12345678u); }
    const uint32_t bufferSize=static_cast<uint32_t>(geo.size()-bufferStart);
    for (unsigned i=0;i<4;++i) geo[bufferStart+i]=static_cast<uint8_t>(bufferSize>>(8*i));
    return geo;
}
}

int main(int argc,char** argv) {
    tmnt::resources::Ps2GeoMeshReader reader;
    tmnt::resources::ObjMesh mesh;
    std::string error;
    const auto fixture=makeSyntheticGeo();
    if (fixture.empty() || !reader.decode(fixture.data(),fixture.size(),mesh,error)) {
        std::cerr << "synthetic GEO decode failed: " << error << '\n'; return 1;
    }
    if (mesh.sourceVertexCount!=3 || mesh.triangleCount!=2 || mesh.vertices.size()!=36 ||
        mesh.boundsMax[0]!=1.0f || mesh.boundsMax[2]!=1.0f) return 2;
    const auto unskinned=makeSyntheticGeo(false,false);
    if (!reader.decode(unskinned.data(),unskinned.size(),mesh,error) || mesh.sourceVertexCount!=3) return 6;
    const auto alternate=makeSyntheticGeo(false,true);
    if (!reader.decode(alternate.data(),alternate.size(),mesh,error) || mesh.sourceVertexCount!=3) return 7;

    std::vector<uint8_t> wrapped;
    putU32(wrapped,static_cast<uint32_t>(fixture.size())); putU32(wrapped,0xEEFFC099u); putU32(wrapped,0x12345678u);
    wrapped.insert(wrapped.end(),fixture.begin(),fixture.end());
    if (!reader.decode(wrapped.data(),wrapped.size(),mesh,error) || mesh.sourceVertexCount!=3) return 3;

    const struct { const char* suffix; uint64_t vertices; uint64_t stripTriangles; } known[] = {
        {"BlackGator.geo",1669,1181}, {"rod.geo",404,226}, {"weapon.geo",224,156},
        {"fins.geo",49,33}, {"clown.geo",74,50}, {"slipper.geo",96,70},
    };
    for (int arg=1;arg<argc;++arg) {
        std::ifstream file(argv[arg],std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)),{});
        if (!reader.decode(bytes.data(),bytes.size(),mesh,error)) {
            std::cerr << "Recovered GEO decode failed for " << argv[arg] << ": " << error << '\n'; return 4;
        }
        const std::string path=argv[arg];
        for (const auto& item:known) if (path.size()>=std::strlen(item.suffix) &&
            path.compare(path.size()-std::strlen(item.suffix),std::strlen(item.suffix),item.suffix)==0) {
            if (mesh.sourceVertexCount!=item.vertices || mesh.triangleCount/2!=item.stripTriangles) {
                std::cerr << "unexpected GEO counts for " << argv[arg] << ": vertices=" << mesh.sourceVertexCount
                          << " triangles=" << mesh.triangleCount/2 << '\n'; return 5;
            }
        }
    }
    std::cout << "PS2 GEO reader tests passed: bounded VIF decode, strip topology, wrapped records\n";
    return 0;
}
