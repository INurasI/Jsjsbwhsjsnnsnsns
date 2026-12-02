#include "resources/ps2_geo_mesh_reader.h"
#include "resources/ps2_skinning.h"

#include <cmath>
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
void patchU32(std::vector<uint8_t>& out, size_t offset, uint32_t value) {
    for (unsigned i=0;i<4;++i) out[offset+i]=static_cast<uint8_t>(value>>(8*i));
}
void patchF32(std::vector<uint8_t>& out, size_t offset, float value) {
    uint32_t bits; std::memcpy(&bits,&value,sizeof(bits)); patchU32(out,offset,bits);
}
void command(std::vector<uint8_t>& out, uint8_t code, uint8_t count, uint16_t immediate) {
    putU32(out,(uint32_t(code)<<24)|(uint32_t(count)<<16)|immediate);
}

std::vector<uint8_t> makeSyntheticGeo(bool skinned=true, bool alternate=false,
                                      uint32_t dmaPrograms=1, uint32_t dmaId=1,
                                      bool maskedPosition=false,
                                      bool emptySecondElement=false,
                                      bool topRelativePosition=false,
                                      bool v45Upload=false,
                                      bool maskedV45=false,
                                      bool opaqueTrailing=false,
                                      bool fourVertexStrip=false,
                                      uint8_t gifPrimitiveType=4) {
    const uint32_t vertexCount = fourVertexStrip ? 4u : 3u;
    const bool hasUvs = dmaId==0 || dmaId==1 || dmaId==3;
    const bool hasNormals = dmaId==1 || dmaId==2;
    const bool hasColors = dmaId==0 || dmaId==2 || dmaId==0xffffffffu;
    const uint32_t slots = skinned ? 40u : 64u;
    const uint16_t attributeQword = static_cast<uint16_t>(skinned ? 0x7bu : 0x43u);
    const uint16_t uvQword = attributeQword;
    const uint16_t normalQword = static_cast<uint16_t>(attributeQword + (hasUvs ? slots : 0));
    const uint16_t colorQword = static_cast<uint16_t>(attributeQword + slots);
    std::vector<uint8_t> geo(0x1c,0);
    geo[0x18]=static_cast<uint8_t>(alternate ? 1 : (skinned ? 3 : 0));
    if (skinned && !alternate) {
        geo.resize(0x1c+3*72,0);
        for (uint32_t bone=0;bone<3;++bone) {
            const size_t offset=0x1c+bone*72;
            patchU32(geo,offset,bone);
            patchF32(geo,offset+4,1.0f); patchF32(geo,offset+4+5*4,1.0f);
            patchF32(geo,offset+4+10*4,1.0f); patchF32(geo,offset+4+15*4,1.0f);
        }
    } else if (alternate) geo.resize(0x20,0);
    const size_t bufferStart=geo.size();
    putU32(geo,0); // exact element-data buffer size, patched below
    putU32(geo,0xF0CEFACEu);
    putU32(geo,emptySecondElement?2u:1u); // mesh element count
    const float bounds[8]={0,0,0,1,1,1,1,1};
    for (float v:bounds) putF32(geo,v);
    putU32(geo,dmaPrograms); // legacy triangle-count field (not enforced by the Jade serializer)
    putU32(geo,skinned?2:0);
    if (skinned) { geo.push_back(1); geo.push_back(2); }

    std::vector<uint8_t> vif;
    putU32(vif,0); putU32(vif,0); // inline NOPs in the DMA REF tag
    if (topRelativePosition) {
        command(vif,0x03,0,0x0010); // BASE=0x10
        command(vif,0x02,0,0x0030); // OFFSET=0x30
        command(vif,0x17,0,0);      // TOPS becomes BASE+OFFSET before any VU data upload
    }
    command(vif,0x6c,3,topRelativePosition?0x0000:0x8000); // GIF header at VU 0
    for (int i=0;i<12;++i) putF32(vif,0);
    const size_t gifTagOffset=8+(topRelativePosition?12:0)+4+32;
    const uint64_t gifTag=uint64_t(vertexCount) | (uint64_t{1}<<46) |
                          (uint64_t(gifPrimitiveType&7u)<<47);
    for (unsigned byte=0;byte<8;++byte)
        vif[gifTagOffset+byte]=static_cast<uint8_t>(gifTag>>(byte*8));
    if (skinned) {
        command(vif,0x6c,static_cast<uint8_t>(vertexCount),topRelativePosition?0x0003:0x8003);
        for (uint32_t i=0;i<vertexCount;++i) { putI32(vif,4); putI32(vif,8); putI32(vif,0); putI32(vif,0); }
        command(vif,0x6c,static_cast<uint8_t>(vertexCount),topRelativePosition?0x002b:0x802b);
        for (uint32_t i=0;i<vertexCount;++i) { putF32(vif,0.75f); putF32(vif,0.25f); putF32(vif,0); putF32(vif,0); }
    }
    if (v45Upload) {
        if (maskedV45) { command(vif,0x20,0,0); putU32(vif,0x04); } // lanes X/Z/W use packed source; Y uses ROW
        command(vif,maskedV45?0x7f:0x6f,3,0x80f0); // 3 V4_5 vectors in a scratch VU region
        putU16(vif,0x7fff); putU16(vif,0x03e0); putU16(vif,0x801f);
        while (vif.size()%4) vif.push_back(0); // VIF source data aligns to four bytes
    }
    const uint16_t positionAddress=static_cast<uint16_t>(topRelativePosition ? 0x8013 : (skinned?0x8053:0x8003));
    const uint16_t uvAddress=static_cast<uint16_t>(topRelativePosition ? uvQword : (uvQword|0x8000u));
    const uint16_t normalAddress=static_cast<uint16_t>(topRelativePosition ? normalQword : (normalQword|0x8000u));
    if (maskedPosition) {
        command(vif,0x20,0,0); putU32(vif,0xc0); // preserve the masked W lane
        command(vif,0x7c,static_cast<uint8_t>(vertexCount),positionAddress);
        const float positions[12]={0,0,0, 1,0,0, 0,0,1, 1,0,1};
        for (uint32_t i=0;i<vertexCount*3;++i) putF32(vif,positions[i]);
    } else {
        command(vif,0x6c,static_cast<uint8_t>(vertexCount),positionAddress);
        const float positions[16]={0,0,0,1, 1,0,0,1, 0,0,1,1, 1,0,1,1};
        for (uint32_t i=0;i<vertexCount*4;++i) putF32(vif,positions[i]);
    }
    if (hasUvs) {
        command(vif,0x69,static_cast<uint8_t>(vertexCount),uvAddress);
        const int16_t uv[12]={0,0,1, 512,0,1, 0,512,0, 512,512,0};
        for (uint32_t i=0;i<vertexCount*3;++i) putU16(vif,static_cast<uint16_t>(uv[i]));
        while (vif.size()%4) vif.push_back(0);
    }
    if (hasNormals) {
        command(vif,0x6e,static_cast<uint8_t>(vertexCount),normalAddress);
        const int8_t normals[16]={0,0,127,1, 0,0,127,1, 0,0,127,0, 0,0,127,0};
        for (uint32_t i=0;i<vertexCount*4;++i) vif.push_back(static_cast<uint8_t>(normals[i]));
    }
    if (hasColors) {
        const uint16_t address = static_cast<uint16_t>(topRelativePosition ? colorQword : (colorQword | 0x8000u));
        command(vif,0x6c,static_cast<uint8_t>(vertexCount),address);
        const uint8_t rgba[4][4]={{255,64,16,255},{8,192,32,255},{24,48,224,128},{128,128,128,255}};
        for (uint32_t i=0;i<vertexCount;++i)
            for (uint32_t channel=0;channel<4;++channel) putU32(vif,rgba[i][channel]);
    }
    command(vif,0x17,0,0);
    putU32(vif,0); putU32(vif,0); putU32(vif,0); // three legal NOPs for REF alignment
    while (vif.size() >= 8 && (vif.size()-8)%16) putU32(vif,0); // align REF QWC
    if (vif.size()<8 || (vif.size()-8)%16) return {};
    const std::vector<uint8_t> vifStream(vif.begin()+8,vif.end());
    putU32(geo,1);
    putI32(geo,17); putU32(geo,static_cast<uint32_t>(vifStream.size()));
    geo.insert(geo.end(),vifStream.begin(),vifStream.end());
    putU32(geo,dmaPrograms);
    for (uint32_t dma=0;dma<dmaPrograms;++dma) {
        putI32(geo,static_cast<int32_t>(dmaId)); putU32(geo,16);
        const uint64_t tag=uint64_t((vifStream.size()/16)&0xffffu) |
                           (uint64_t(3)<<28) | (uint64_t(17u<<24)<<32);
        for (unsigned i=0;i<8;++i) geo.push_back(static_cast<uint8_t>(tag>>(8*i)));
        geo.insert(geo.end(),vif.begin(),vif.begin()+8);
    }
    if (emptySecondElement) {
        const float emptyBounds[8]={0,0,0,1,1,1,1,1};
        for (float v:emptyBounds) putF32(geo,v);
        putU32(geo,777); // serializer marks this legacy triangle count as unused
        putU32(geo,0);   // no local bone palette
        putU32(geo,0);   // no VIF streams
        putU32(geo,0);   // zero DMA programs is legal for an empty element
    }
    putU32(geo,0xDEADBEEFu);
    if (alternate) { putU32(geo,0xF0CEFACEu); putU32(geo,0x12345678u); }
    else if (opaqueTrailing) {
        for (uint32_t i=0;i<45;++i) geo.push_back(static_cast<uint8_t>(i*37u+11u));
    }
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
    if (std::fabs(mesh.vertices[5]-1.0f)>1e-6f ||
        std::fabs(mesh.vertices[23]+1.0f)>1e-6f) {
        std::cerr << "GEO unpacked vertex normals were not preserved on both faces\n";
        return 27;
    }
    for (uint32_t dmaId=0;dmaId<=3;++dmaId) {
        const auto layoutFixture=makeSyntheticGeo(true,false,1,dmaId);
        if (!reader.decode(layoutFixture.data(),layoutFixture.size(),mesh,error) ||
            mesh.sourceVertexCount!=3 || mesh.triangleCount!=2) {
            std::cerr << "observed DMA-ID " << dmaId << " staging layout failed: " << error << '\n';
            return 32;
        }
        if ((dmaId==0 || dmaId==3) && std::fabs(mesh.vertices[4]+1.0f)>1e-6f) {
            std::cerr << "DMA-ID " << dmaId << " without normal lanes did not use geometric fallback\n";
            return 34;
        }
        if (dmaId==2 && std::fabs(mesh.vertices[5]-1.0f)>1e-6f) {
            std::cerr << "DMA-ID 2 normal lanes were not decoded from their compact attribute offset\n";
            return 35;
        }
        if ((dmaId==0 || dmaId==2) &&
            (!mesh.hasVertexColors || mesh.colors.size()!=mesh.vertices.size()/6 ||
             std::fabs(mesh.colors[0][0]-1.0f)>1e-6f ||
             std::fabs(mesh.colors[0][1]-128.0f/255.0f)>1e-6f)) {
            std::cerr << "DMA-ID " << dmaId << " packed vertex colors were not decoded\n";
            return 38;
        }
        if ((dmaId==1 || dmaId==3) && (mesh.hasVertexColors || !mesh.colors.empty())) {
            std::cerr << "DMA-ID " << dmaId << " unexpectedly acquired a color stream\n";
            return 39;
        }
    }
    const auto fourVertexStrip=makeSyntheticGeo(true,false,1,1,false,false,false,false,false,false,true);
    if (!reader.decode(fourVertexStrip.data(),fourVertexStrip.size(),mesh,error) ||
        mesh.sourceVertexCount!=4 || mesh.triangleCount!=4 || mesh.vertices.size()!=72 ||
        mesh.vertices[36]!=0.0f || mesh.vertices[38]!=1.0f ||
        mesh.vertices[42]!=1.0f || mesh.vertices[44]!=0.0f ||
        mesh.vertices[48]!=1.0f || mesh.vertices[50]!=1.0f) {
        std::cerr << "alternating triangle-strip winding fixture failed: " << error << '\n';
        return 28;
    }
    const auto triangleList=makeSyntheticGeo(true,false,1,1,false,false,false,false,false,false,false,3);
    if (!reader.decode(triangleList.data(),triangleList.size(),mesh,error) ||
        mesh.sourceVertexCount!=3 || mesh.triangleCount!=2 || mesh.vertices.size()!=36) {
        std::cerr << "GIF triangle-list topology fixture failed: " << error << '\n';
        return 29;
    }
    const auto fourVertexFan=makeSyntheticGeo(true,false,1,1,false,false,false,false,false,false,true,5);
    if (!reader.decode(fourVertexFan.data(),fourVertexFan.size(),mesh,error) ||
        mesh.sourceVertexCount!=4 || mesh.triangleCount!=4 || mesh.vertices.size()!=72 ||
        mesh.vertices[36]!=0.0f || mesh.vertices[38]!=0.0f ||
        mesh.vertices[42]!=0.0f || mesh.vertices[44]!=1.0f ||
        mesh.vertices[48]!=1.0f || mesh.vertices[50]!=1.0f) {
        std::cerr << "GIF triangle-fan topology fixture failed: " << error << '\n';
        return 30;
    }
    const auto unsupportedPrimitive=makeSyntheticGeo(true,false,1,1,false,false,false,false,false,false,false,0);
    if (reader.decode(unsupportedPrimitive.data(),unsupportedPrimitive.size(),mesh,error) ||
        error.find("unsupported primitive type 0")==std::string::npos) {
        std::cerr << "non-triangle GIF PRIM should be rejected explicitly: " << error << '\n';
        return 31;
    }
    const auto maskedFixture=makeSyntheticGeo(true,false,1,1,true);
    if (!reader.decode(maskedFixture.data(),maskedFixture.size(),mesh,error) ||
        mesh.sourceVertexCount!=3 || mesh.triangleCount!=2 || mesh.boundsMax[2]!=1.0f) {
        std::cerr << "masked VIF UNPACK fixture failed: " << error << '\n'; return 20;
    }
    const auto emptyElementFixture=makeSyntheticGeo(true,false,1,1,false,true);
    if (!reader.decode(emptyElementFixture.data(),emptyElementFixture.size(),mesh,error) ||
        mesh.sourceVertexCount!=3 || mesh.triangleCount!=2) {
        std::cerr << "zero-DMA empty GEO element fixture failed: " << error << '\n'; return 22;
    }
    const auto noMeshFixture=makeSyntheticGeo(true,false,0);
    if (reader.decode(noMeshFixture.data(),noMeshFixture.size(),mesh,error) ||
        error.find("no renderable VIF/DMA mesh batches")==std::string::npos) {
        std::cerr << "all-empty GEO should fail with an explicit no-mesh diagnostic: " << error << '\n'; return 24;
    }
    const auto topRelativeFixture=makeSyntheticGeo(true,false,1,1,false,false,true);
    if (!reader.decode(topRelativeFixture.data(),topRelativeFixture.size(),mesh,error) ||
        mesh.sourceVertexCount!=3 || mesh.triangleCount!=2 || mesh.boundsMax[2]!=1.0f) {
        std::cerr << "TOPS-relative VIF UNPACK fixture failed: " << error << '\n'; return 23;
    }
    for (bool maskedV45 : {false,true}) {
        const auto v45Fixture=makeSyntheticGeo(true,false,1,1,false,false,false,true,maskedV45);
        if (!reader.decode(v45Fixture.data(),v45Fixture.size(),mesh,error) ||
            mesh.sourceVertexCount!=3 || mesh.triangleCount!=2) {
            std::cerr << "V4_5 " << (maskedV45?"masked":"unmasked")
                      << " UNPACK fixture failed: " << error << '\n'; return 26;
        }
    }
    if (mesh.boneIndices.size()!=6 || mesh.boneWeights.size()!=6 ||
        mesh.boneIndices[0][0]!=1 || mesh.boneIndices[0][1]!=2 ||
        std::fabs(mesh.boneWeights[0][0]-0.75f)>1e-6f ||
        std::fabs(mesh.boneWeights[0][1]-0.25f)>1e-6f) return 8;
    tmnt::resources::Ps2CpuSkinner skinner;
    // Verify hierarchical global-pose composition and inverse-bind cancellation
    // independently of the sample rig: bind child is at x=1, posed root moves +2.
    std::vector<tmnt::resources::ObjMesh::Bone> testRig(2);
    std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> localBind(2), localPose(2), skinMatrices;
    for (auto& matrix:localBind) { matrix.fill(0.0f); matrix[0]=matrix[5]=matrix[10]=matrix[15]=1.0f; }
    for (auto& matrix:localPose) { matrix.fill(0.0f); matrix[0]=matrix[5]=matrix[10]=matrix[15]=1.0f; }
    testRig[0].parentIndex=-1;
    testRig[0].inverseGlobalBindMatrix=localBind[0];
    testRig[1].parentIndex=0;
    localBind[1][12]=1.0f;
    testRig[1].inverseGlobalBindMatrix[0]=testRig[1].inverseGlobalBindMatrix[5]=
        testRig[1].inverseGlobalBindMatrix[10]=testRig[1].inverseGlobalBindMatrix[15]=1.0f;
    testRig[1].inverseGlobalBindMatrix[12]=-1.0f;
    localPose[0][12]=2.0f;
    localPose[1][12]=1.0f;
    if (!skinner.buildSkinMatrices(testRig,localBind,skinMatrices,error) ||
        std::fabs(skinMatrices[1][12])>1e-6f) return 15;
    if (!skinner.buildSkinMatrices(testRig,localPose,skinMatrices,error) ||
        std::fabs(skinMatrices[1][12]-2.0f)>1e-6f) return 16;
    testRig[1].parentIndex=1;
    if (skinner.buildSkinMatrices(testRig,localPose,skinMatrices,error) || !skinMatrices.empty()) return 17;
    std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> pose(3);
    for (auto& matrix:pose) { matrix.fill(0.0f); matrix[0]=matrix[5]=matrix[10]=matrix[15]=1.0f; }
    pose[1][12]=1.0f; pose[2][13]=2.0f;
    mesh.hasVertexColors = true;
    mesh.colors.resize(mesh.vertices.size()/6, {0.2f, 0.4f, 0.6f, 1.0f});
    tmnt::resources::ObjMesh posed;
    if (!skinner.apply(mesh,pose,posed,error) || !posed.hasVertexColors ||
        posed.colors.size()!=mesh.colors.size() || std::fabs(posed.colors[0][1]-0.4f)>1e-6f ||
        std::fabs(posed.vertices[0]-0.75f)>1e-6f ||
        std::fabs(posed.vertices[1]-0.5f)>1e-6f ||
        std::fabs(posed.vertices[2])>1e-6f) {
        std::cerr << "CPU skinning fixture failed: " << error << '\n'; return 9;
    }
    const auto unskinned=makeSyntheticGeo(false,false);
    if (!reader.decode(unskinned.data(),unskinned.size(),mesh,error) || mesh.sourceVertexCount!=3) return 6;
    const auto opaqueTail=makeSyntheticGeo(false,false,1,1,false,false,false,false,false,true);
    if (!reader.decode(opaqueTail.data(),opaqueTail.size(),mesh,error) || mesh.sourceVertexCount!=3) {
        std::cerr << "bounded 45-byte opaque GEO tail fixture failed: " << error << '\n'; return 27;
    }
    const auto alternate=makeSyntheticGeo(false,true);
    if (!reader.decode(alternate.data(),alternate.size(),mesh,error) || mesh.sourceVertexCount!=3) return 7;
    const auto multipleDma=makeSyntheticGeo(true,false,2);
    if (!reader.decode(multipleDma.data(),multipleDma.size(),mesh,error) ||
        mesh.sourceVertexCount!=6 || mesh.triangleCount!=4) {
        std::cerr << "multiple GEO DMA chains failed: " << error << '\n'; return 18;
    }
    const auto manyDma=makeSyntheticGeo(true,false,65);
    if (!reader.decode(manyDma.data(),manyDma.size(),mesh,error) ||
        mesh.sourceVertexCount!=195 || mesh.triangleCount!=130) {
        std::cerr << "GEO DMA chain regression above old 64-chain limit failed: " << error << '\n'; return 21;
    }
    const auto excessiveDma=makeSyntheticGeo(true,false,4097);
    if (reader.decode(excessiveDma.data(),excessiveDma.size(),mesh,error) ||
        error.find("exceeds the bounded 4096 limit")==std::string::npos) {
        std::cerr << "GEO DMA chain safety cap failed: " << error << '\n'; return 25;
    }
    const auto colorOnlyDmaLayout=makeSyntheticGeo(true,false,1,0xffffffffu);
    if (!reader.decode(colorOnlyDmaLayout.data(),colorOnlyDmaLayout.size(),mesh,error) ||
        mesh.sourceVertexCount!=3 || mesh.triangleCount!=2 ||
        std::fabs(mesh.vertices[4]+1.0f)>1e-6f || !mesh.hasVertexColors ||
        mesh.colors.size()!=mesh.vertices.size()/6 ||
        std::fabs(mesh.colors[0][0]-1.0f)>1e-6f ||
        std::fabs(mesh.colors[0][1]-128.0f/255.0f)>1e-6f) {
        std::cerr << "DMA-ID -1 color/padding decoding failed: " << error << '\n';
        return 36;
    }
    const auto unobservedDmaLayout=makeSyntheticGeo(false,false,1,7);
    if (reader.decode(unobservedDmaLayout.data(),unobservedDmaLayout.size(),mesh,error) ||
        error.find("no verified VU staging attribute layout")==std::string::npos) {
        std::cerr << "unobserved DMA staging layout was not rejected explicitly: " << error << '\n';
        return 19;
    }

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
            if (std::string(item.suffix)=="BlackGator.geo") {
                if (mesh.boneIndices.size()!=mesh.vertices.size()/6 ||
                    mesh.boneWeights.size()!=mesh.vertices.size()/6) return 10;
                for (size_t vertex=0;vertex<mesh.boneWeights.size();++vertex) {
                    float sum=0.0f;
                    for (size_t influence=0;influence<4;++influence) {
                        const float weight=mesh.boneWeights[vertex][influence];
                        sum+=weight;
                        if (weight>1e-7f && mesh.boneIndices[vertex][influence]>=33) return 11;
                    }
                    if (std::fabs(sum-1.0f)>0.01f) return 12;
                }
                std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> bindPose(33);
                for (auto& matrix:bindPose) { matrix.fill(0.0f); matrix[0]=matrix[5]=matrix[10]=matrix[15]=1.0f; }
                tmnt::resources::ObjMesh rebound;
                if (!skinner.apply(mesh,bindPose,rebound,error) || rebound.vertices.size()!=mesh.vertices.size()) return 13;
                for (size_t i=0;i<mesh.vertices.size();++i)
                    if (std::fabs(rebound.vertices[i]-mesh.vertices[i])>1e-5f) return 14;
            }
        }
    }
    std::cout << "PS2 GEO reader tests passed: bounded VIF decode, strip topology, wrapped records\n";
    return 0;
}
