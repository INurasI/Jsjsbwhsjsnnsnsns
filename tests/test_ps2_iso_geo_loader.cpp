#include "resources/ps2_iso_geo_loader.h"
#include "resources/ps2_big_reader.h"
#include "resources/ps2_iso_reader.h"
#include "resources/ps2_iso_bulk_scanner.h"
#include "resources/ps2_resource_decoder.h"
#include "lzokay.hpp"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
constexpr size_t kBlock=2048;
constexpr uint32_t kBfLba=32;
constexpr uint32_t kGeoKey=0x8100020f;
constexpr uint32_t kModelKey=0x81000001;
constexpr uint32_t kBoneKeyBase=0x81001000;
constexpr uint32_t kActionKitKey=0x90000010;
constexpr uint32_t kActionKey=0x90000011;
constexpr uint32_t kTrackListKey=0x90000012;
constexpr size_t kBoneRefsOffset=0x40;

void putU16(std::vector<uint8_t>& out,uint16_t v){out.push_back(v);out.push_back(v>>8);}
void putU32(std::vector<uint8_t>& out,uint32_t v){for(unsigned i=0;i<4;++i)out.push_back(v>>(8*i));}
void patch32(uint8_t* p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=static_cast<uint8_t>(v>>(8*i));}
void patchF32(uint8_t* p,float v){uint32_t bits;std::memcpy(&bits,&v,4);patch32(p,bits);}
void putF32(std::vector<uint8_t>& out,float v){uint32_t bits;std::memcpy(&bits,&v,4);putU32(out,bits);}
void command(std::vector<uint8_t>& out,uint8_t code,uint8_t count,uint16_t imm){putU32(out,(uint32_t(code)<<24)|(uint32_t(count)<<16)|imm);}

std::vector<uint8_t> makeGeo(){
    std::vector<uint8_t> geo(0x1c,0); geo[0x18]=33; geo.resize(0x1c+33*72,0);
    for(uint32_t bone=0;bone<33;++bone){const size_t off=0x1c+bone*72;patch32(geo.data()+off,bone);patchF32(geo.data()+off+4,1.0f);patchF32(geo.data()+off+4+20,1.0f);patchF32(geo.data()+off+4+40,1.0f);patchF32(geo.data()+off+4+60,1.0f);}
    const size_t bufferStart=geo.size(); putU32(geo,0); putU32(geo,0xF0CEFACEu); putU32(geo,1);
    const float bounds[8]={0,0,0,1,1,1,1,1}; for(float v:bounds)putF32(geo,v);
    putU32(geo,1); putU32(geo,2); geo.push_back(1); geo.push_back(2);
    std::vector<uint8_t> vif; putU32(vif,0); putU32(vif,0);
    command(vif,0x6c,3,0x8000); for(int i=0;i<12;++i)putF32(vif,0); vif[44]=3;
    command(vif,0x6c,3,0x8003);
    for(int i=0;i<3;++i){putU32(vif,4);putU32(vif,8);putU32(vif,0);putU32(vif,0);}
    command(vif,0x6c,3,0x802b);
    for(int i=0;i<3;++i){putF32(vif,0.75f);putF32(vif,0.25f);putF32(vif,0);putF32(vif,0);}
    command(vif,0x6c,3,0x8053); const float p[12]={0,0,0,1,1,0,0,1,0,0,1,1}; for(float v:p)putF32(vif,v);
    command(vif,0x69,3,0x807b); const int16_t uv[9]={0,0,1,512,0,1,0,512,0};
    for (int16_t v : uv) putU16(vif, static_cast<uint16_t>(v));
    while (vif.size() % 4) vif.push_back(0);
    command(vif,0x6e,3,0x80a3); const int8_t n[12]={0,0,127,0,0,0,127,0,0,0,127,0};
    for (int8_t v : n) vif.push_back(static_cast<uint8_t>(v));
    command(vif,0x17,0,0);
    putU32(vif,0); putU32(vif,0); putU32(vif,0);
    while (vif.size() >= 8 && (vif.size()-8)%16) putU32(vif,0);
    std::vector<uint8_t> stream(vif.begin()+8,vif.end());
    putU32(geo,1); putU32(geo,17); putU32(geo,static_cast<uint32_t>(stream.size())); geo.insert(geo.end(),stream.begin(),stream.end());
    putU32(geo,1); putU32(geo,1); putU32(geo,16);
    const uint64_t tag=uint64_t(stream.size()/16)|(uint64_t(3)<<28)|(uint64_t(17u<<24)<<32);
    for(unsigned i=0;i<8;++i)geo.push_back(static_cast<uint8_t>(tag>>(8*i)));
    geo.insert(geo.end(),vif.begin(),vif.begin()+8); putU32(geo,0xDEADBEEFu);
    patch32(geo.data()+bufferStart,static_cast<uint32_t>(geo.size()-bufferStart)); return geo;
}

void appendFileEntry(std::vector<uint8_t>& stream,uint32_t key,const std::vector<uint8_t>& payload){
    putU32(stream,static_cast<uint32_t>(payload.size()));
    putU32(stream,tmnt::resources::Ps2ResourceDecoder::kFileEntryMagic); putU32(stream,key);
    stream.insert(stream.end(),payload.begin(),payload.end());
}
void appendEveTrackHeader(std::vector<uint8_t>& list,uint16_t gizmo){
    putU16(list,0x8000);putU16(list,gizmo);putU32(list,0);putU32(list,0);putU32(list,1);
}
std::vector<uint8_t> makeCompressedEntry(const std::vector<uint8_t>& geo){
    std::vector<uint8_t> decoded;
    std::vector<uint8_t> type1Geo=geo;
    patch32(type1Geo.data(),1);
    appendFileEntry(decoded,kGeoKey,type1Geo);
    std::vector<uint32_t> keys(33);
    for(uint32_t i=0;i<33;++i)keys[i]=kBoneKeyBase+i;
    std::vector<uint8_t> model(kBoneRefsOffset+33*8,0); std::memcpy(model.data(),".gao",4);
    for(uint32_t i=0;i<33;++i){patch32(model.data()+kBoneRefsOffset+i*8,keys[i]);patch32(model.data()+kBoneRefsOffset+i*8+4,i);}
    appendFileEntry(decoded,kModelKey,model);
    for(uint32_t i=0;i<33;++i){
        const size_t parentOffset=i==0?0:0x40;
        const size_t matrixOffset=i==0?0x3c:0x44;
        std::vector<uint8_t> bone(matrixOffset+64,0); std::memcpy(bone.data(),".gao",4);
        if(i>0)patch32(bone.data()+parentOffset,keys[i-1]);
        for(size_t j=0;j<16;++j)patchF32(bone.data()+matrixOffset+j*4,(j%5)==0?1.0f:0.0f);
        appendFileEntry(decoded,keys[i],bone);
    }
    std::vector<uint8_t> kit;putU32(kit,kActionKey);appendFileEntry(decoded,kActionKitKey,kit);
    std::vector<uint8_t> action(52,0);action[0]=1;patch32(action.data()+2,kTrackListKey);
    appendFileEntry(decoded,kActionKey,action);
    std::vector<uint8_t> eve;putU32(eve,0);putU16(eve,2);putU16(eve,0);
    appendEveTrackHeader(eve,0);putU16(eve,1);putU16(eve,2u<<6);putU16(eve,0);putU16(eve,0x4010);putU32(eve,0xe0080200u);
    appendEveTrackHeader(eve,0);putU16(eve,1);putU16(eve,2u<<6);putU16(eve,0);putU16(eve,1);
    putF32(eve,0.25f);putF32(eve,-0.5f);putF32(eve,1.5f);
    appendFileEntry(decoded,kTrackListKey,eve);
    std::vector<uint8_t> comp(lzokay::compress_worst_size(decoded.size())); size_t compSize=comp.size(); lzokay::Dict<> dict;
    const auto result=lzokay::compress(decoded.data(),decoded.size(),comp.data(),comp.size(),compSize,dict);
    assert(result>=lzokay::EResult::Success); comp.resize(compSize);
    std::vector<uint8_t> raw(4,0); putU32(raw,static_cast<uint32_t>(decoded.size()));
    putU32(raw,static_cast<uint32_t>(comp.size())); raw.insert(raw.end(),comp.begin(),comp.end());
    patch32(raw.data(),static_cast<uint32_t>(raw.size()-4)); return raw;
}

void putBoth32(uint8_t* p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;p[4]=v>>24;p[5]=v>>16;p[6]=v>>8;p[7]=v;}
void putBoth16(uint8_t* p,uint16_t v){p[0]=v;p[1]=v>>8;p[2]=v>>8;p[3]=v;}
size_t dirRecord(uint8_t* p,uint32_t lba,uint32_t bytes,uint8_t flags,const std::string& name){
    const size_t padding=name.size()%2==0?1:0, n=33+name.size()+padding; std::memset(p,0,n);
    p[0]=static_cast<uint8_t>(n); putBoth32(p+2,lba); putBoth32(p+10,bytes); p[25]=flags; putBoth16(p+28,1);
    p[32]=static_cast<uint8_t>(name.size()); std::memcpy(p+33,name.data(),name.size()); return n;
}
std::vector<uint8_t> makeIso(const std::vector<std::vector<uint8_t>>& compressedEntries){
    const uint64_t namesEnd=tmnt::resources::Ps2BigReader::kNamesTable+
        uint64_t(compressedEntries.size())*tmnt::resources::Ps2BigReader::kNameRecordBytes;
    size_t packedBytes=0; for(const auto& entry:compressedEntries)packedBytes+=entry.size();
    std::vector<uint8_t> big(static_cast<size_t>(namesEnd)+packedBytes,0);
    std::memcpy(big.data(),"BIG\0",4); patch32(big.data()+4,0x2a);
    patch32(big.data()+8,static_cast<uint32_t>(compressedEntries.size()));
    uint64_t cursor=namesEnd;
    for(size_t i=0;i<compressedEntries.size();++i){
        patch32(big.data()+tmnt::resources::Ps2BigReader::kOffsetTable+i*8,static_cast<uint32_t>(cursor));
        const size_t metadata=static_cast<size_t>(tmnt::resources::Ps2BigReader::kNamesTable+
            i*tmnt::resources::Ps2BigReader::kNameRecordBytes);
        const std::string name="fixture_"+std::to_string(i)+".bin";
        std::memcpy(big.data()+metadata+tmnt::resources::Ps2BigReader::kStoredNameOffset,name.data(),name.size());
        std::memcpy(big.data()+cursor,compressedEntries[i].data(),compressedEntries[i].size());
        cursor+=compressedEntries[i].size();
    }
    const uint32_t blocks=static_cast<uint32_t>((uint64_t(kBfLba)*kBlock+big.size()+kBlock-1)/kBlock);
    std::vector<uint8_t> iso(static_cast<size_t>(blocks)*kBlock,0);
    uint8_t* pvd=iso.data()+16*kBlock; pvd[0]=1; std::memcpy(pvd+1,"CD001",5); pvd[6]=1;
    std::memcpy(pvd+40,"TMNT_DIRECT_GEO",15); putBoth32(pvd+80,blocks); putBoth16(pvd+128,kBlock);
    (void)dirRecord(pvd+156,20,kBlock,2,std::string(1,'\0'));
    uint8_t* term=iso.data()+17*kBlock; term[0]=255; std::memcpy(term+1,"CD001",5); term[6]=1;
    uint8_t* root=iso.data()+20*kBlock; size_t pos=0;
    pos+=dirRecord(root+pos,20,kBlock,2,std::string(1,'\0'));
    pos+=dirRecord(root+pos,20,kBlock,2,std::string(1,'\1'));
    pos+=dirRecord(root+pos,21,kBlock,2,"DATA");
    uint8_t* data=iso.data()+21*kBlock; pos=0;
    pos+=dirRecord(data+pos,21,kBlock,2,std::string(1,'\0'));
    pos+=dirRecord(data+pos,20,kBlock,2,std::string(1,'\1'));
    pos+=dirRecord(data+pos,kBfLba,static_cast<uint32_t>(big.size()),0,"TURTLES.BF;1");
    std::memcpy(iso.data()+uint64_t(kBfLba)*kBlock,big.data(),big.size());
    return iso;
}
}

int main(){
    const auto packed=makeCompressedEntry(makeGeo());
    const std::vector<uint8_t> brokenResource={0,0,0,0};
    const auto iso=makeIso({packed,packed,brokenResource});
    char path[]="/tmp/tmnt-iso-geo-XXXXXX"; const int fd=mkstemp(path); assert(fd>=0);
    size_t written=0; while(written<iso.size()){const ssize_t n=write(fd,iso.data()+written,iso.size()-written);assert(n>0);written+=static_cast<size_t>(n);}
    assert(lseek(fd,37,SEEK_SET)==37);
    tmnt::resources::Ps2IsoGeoLoader loader; tmnt::resources::ObjMesh mesh;
    tmnt::resources::Ps2IsoGeoLoadReport report; std::string error;
    assert(loader.load(fd,iso.size(),0,kGeoKey,mesh,report,error,kModelKey,kBoneRefsOffset,kActionKitKey));
    assert(lseek(fd,0,SEEK_CUR)==37); // ISO is consumed through positional reads in place.
    assert(mesh.sourceVertexCount==3 && mesh.triangleCount==2);
    assert(mesh.boneIndices.size()==6 && mesh.boneWeights.size()==6);
    assert(mesh.boneIndices[0][0]==1 && mesh.boneIndices[0][1]==2);
    assert(report.skeletonBoneCount==33 && mesh.skeleton.size()==33);
    assert(mesh.skeleton[0].parentIndex==-1 && mesh.skeleton[1].parentIndex==0 &&
           mesh.skeleton[32].parentIndex==31);
    assert(report.animationClipCount==1 && report.animationTrackCount==2 &&
           report.animationKeyCount==2 && mesh.animations.size()==1);
    assert(report.resourceIndex==0 && report.geoKey==kGeoKey && report.geoPayloadBytes>0);
    tmnt::resources::Ps2IsoBulkScanner bulkScanner;
    tmnt::resources::Ps2IsoBulkScanSummary bulkSummary;
    std::string bulkReport;
    assert(bulkScanner.scanFd(fd,iso.size(),bulkReport,bulkSummary,error));
    assert(bulkSummary.indexedResources==3 && bulkSummary.resourcesRead==3 &&
           bulkSummary.resourcesDecoded==2 && bulkSummary.fileEntryStreamsParsed==2 &&
           bulkSummary.resourcesWithErrors==1 && bulkSummary.geoCandidates==2 &&
           bulkSummary.geoDecoded==2 && bulkSummary.geoVertices==6 && bulkSummary.geoTriangles==2 &&
           bulkSummary.omittedReportLines==0);
    assert(bulkReport.find("RESOURCE\t1\tfixture_1.bin")!=std::string::npos);
    assert(bulkReport.find("GEO\t1\t0\t0x8100020f\tOK")!=std::string::npos);
    assert(bulkReport.find("RESOURCE\t2\tfixture_2.bin\t4\tLZO_ERROR")!=std::string::npos);
    assert(bulkReport.find("TMNT PS2 full ISO / TURTLES.BF inventory v2")!=std::string::npos);
    assert(bulkReport.find("omitted_report_lines=0")!=std::string::npos);
    assert(bulkReport.find("ALL FILEENTRY RECORDS")!=std::string::npos);
    assert(lseek(fd,0,SEEK_CUR)==37); // Full inventory also uses positional reads only.
    assert(!loader.load(fd,iso.size(),0,0xdeadbeef,mesh,report,error));
    assert(mesh.vertices.empty());
    close(fd); unlink(path);
    std::puts("PS2 ISO→BIG→LZO→FileEntry→GEO direct-FD integration test passed");
    return 0;
}
