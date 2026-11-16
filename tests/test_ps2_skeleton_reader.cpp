#include "resources/ps2_skeleton_reader.h"
#include "resources/ps2_geo_mesh_reader.h"
#include "resources/ps2_skinning.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <iostream>
#include <string>
#include <vector>

namespace {
constexpr uint32_t kMagic = 0xeeffc099u;
constexpr uint32_t kModel = 0x90000001u;
constexpr uint32_t kBone0 = 0x90000010u;
constexpr uint32_t kBone1 = 0x90000011u;
constexpr uint32_t kBone2 = 0x90000012u;
constexpr size_t kRefs = 0x40;

void putU32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned i=0;i<4;++i) out.push_back(static_cast<uint8_t>(value>>(8*i)));
}
void patchU32(std::vector<uint8_t>& out, size_t offset, uint32_t value) {
    for (unsigned i=0;i<4;++i) out[offset+i]=static_cast<uint8_t>(value>>(8*i));
}
void patchF32(std::vector<uint8_t>& out, size_t offset, float value) {
    uint32_t bits; std::memcpy(&bits,&value,sizeof(bits)); patchU32(out,offset,bits);
}
void identityAt(std::vector<uint8_t>& out, size_t offset) {
    for (size_t i=0;i<16;++i) patchF32(out,offset+i*4,(i%5)==0?1.0f:0.0f);
}
void appendRecord(std::vector<uint8_t>& stream, uint32_t key,
                  const std::vector<uint8_t>& payload) {
    putU32(stream,static_cast<uint32_t>(payload.size()));
    putU32(stream,kMagic); putU32(stream,key);
    stream.insert(stream.end(),payload.begin(),payload.end());
}

std::vector<uint8_t> makeStream() {
    std::vector<uint8_t> model(kRefs+3*8,0);
    std::memcpy(model.data(),".gao",4);
    const uint32_t keys[3]={kBone0,kBone1,kBone2};
    for(size_t i=0;i<3;++i){patchU32(model,kRefs+i*8,keys[i]);patchU32(model,kRefs+i*8+4,static_cast<uint32_t>(i));}
    std::vector<uint8_t> root(0x3c+64,0); std::memcpy(root.data(),".gao",4); identityAt(root,0x3c);
    std::vector<uint8_t> child1(0x44+64,0); std::memcpy(child1.data(),".gao",4);
    patchU32(child1,0x40,kBone0); identityAt(child1,0x44);
    std::vector<uint8_t> child2(0x54+64,0); std::memcpy(child2.data(),".gao",4);
    patchU32(child2,0x50,kBone1); identityAt(child2,0x54);
    std::vector<uint8_t> stream;
    appendRecord(stream,kModel,model); appendRecord(stream,kBone0,root);
    appendRecord(stream,kBone1,child1); appendRecord(stream,kBone2,child2);
    return stream;
}
}

int main(int argc, char** argv) {
    tmnt::resources::ObjMesh mesh;
    mesh.skeleton.resize(3);
    for(auto& bone:mesh.skeleton)
        for(size_t i=0;i<16;++i) bone.inverseGlobalBindMatrix[i]=(i%5)==0?1.0f:0.0f;
    const auto stream=makeStream();
    std::string error;
    tmnt::resources::Ps2SkeletonReader reader;
    if(!reader.decodeModel(stream.data(),stream.size(),kModel,kRefs,mesh,error)){
        std::cerr << "synthetic skeleton decode failed: " << error << '\n'; return 1;
    }
    if(mesh.skeleton[0].fileEntryKey!=kBone0 || mesh.skeleton[0].parentIndex!=-1 ||
       mesh.skeleton[1].fileEntryKey!=kBone1 || mesh.skeleton[1].parentIndex!=0 ||
       mesh.skeleton[2].fileEntryKey!=kBone2 || mesh.skeleton[2].parentIndex!=1) return 2;
    for(const auto& bone:mesh.skeleton)
        for(size_t i=0;i<16;++i)
            if(std::fabs(bone.localBindMatrix[i]-((i%5)==0?1.0f:0.0f))>1e-6f) return 3;
    std::cout << "PS2 GAO skeleton reference/hierarchy tests passed\n";
    if (argc == 3) {
        std::ifstream streamFile(argv[1],std::ios::binary), geoFile(argv[2],std::ios::binary);
        std::vector<uint8_t> decoded((std::istreambuf_iterator<char>(streamFile)),{});
        std::vector<uint8_t> geo((std::istreambuf_iterator<char>(geoFile)),{});
        tmnt::resources::ObjMesh recovered;
        tmnt::resources::Ps2GeoMeshReader geoReader;
        if (!geoReader.decode(geo.data(),geo.size(),recovered,error)) {
            std::cerr << "original GEO decode failed: " << error << '\n'; return 4;
        }
        if (!reader.decodeModel(decoded.data(),decoded.size(),
                                tmnt::resources::Ps2SkeletonReader::kBlackGatorModelKey,
                                tmnt::resources::Ps2SkeletonReader::kBlackGatorBoneReferencesOffset,
                                recovered,error)) {
            std::cerr << "original GAO skeleton decode failed: " << error << '\n'; return 5;
        }
        if (recovered.skeleton.size()!=33 || recovered.skeleton[0].parentIndex!=-1 ||
            recovered.skeleton[1].parentIndex!=0 || recovered.skeleton[32].parentIndex!=31) return 6;
        std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> localPose;
        for(const auto& bone:recovered.skeleton)localPose.push_back(bone.localBindMatrix);
        std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> skinMatrices;
        tmnt::resources::Ps2CpuSkinner skinner;
        if(!skinner.buildSkinMatrices(recovered.skeleton,localPose,skinMatrices,error) || skinMatrices.size()!=33) return 7;
        for(const auto& matrix:skinMatrices)
            for(size_t i=0;i<16;++i)
                if(std::fabs(matrix[i]-((i%5)==0?1.0f:0.0f))>5e-4f) return 8;
        tmnt::resources::ObjMesh rebound;
        if(!skinner.apply(recovered,skinMatrices,rebound,error) ||
           rebound.vertices.size()!=recovered.vertices.size()) return 9;
        for(size_t i=0;i<recovered.vertices.size();++i)
            if(std::fabs(rebound.vertices[i]-recovered.vertices[i])>1e-4f) return 10;
        std::cout << "Original Black Gator GAO/GEO bind hierarchy and inverse-bind skin matrices validated: 33 bones\n";
    }
    return 0;
}
