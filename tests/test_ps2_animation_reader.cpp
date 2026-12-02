#include "resources/ps2_animation_reader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {
constexpr uint32_t kMagic=0xeeffc099u;
constexpr uint32_t kKit=0x90000001u;
constexpr uint32_t kAction=0x90000002u;
constexpr uint32_t kList=0x90000003u;

void putU16(std::vector<uint8_t>& out,uint16_t value){out.push_back(value);out.push_back(value>>8);}
void putU32(std::vector<uint8_t>& out,uint32_t value){for(unsigned i=0;i<4;++i)out.push_back(static_cast<uint8_t>(value>>(8*i)));}
void putF32(std::vector<uint8_t>& out,float value){uint32_t bits;std::memcpy(&bits,&value,4);putU32(out,bits);}
void appendEntry(std::vector<uint8_t>& stream,uint32_t key,const std::vector<uint8_t>& payload){
    putU32(stream,static_cast<uint32_t>(payload.size()));putU32(stream,kMagic);putU32(stream,key);
    stream.insert(stream.end(),payload.begin(),payload.end());
}
size_t findPayloadOffset(const std::vector<uint8_t>& stream,uint32_t key){
    size_t offset=0;
    while(offset+12<=stream.size()){
        const uint32_t size=uint32_t(stream[offset])|(uint32_t(stream[offset+1])<<8)|
            (uint32_t(stream[offset+2])<<16)|(uint32_t(stream[offset+3])<<24);
        const uint32_t recordKey=uint32_t(stream[offset+8])|(uint32_t(stream[offset+9])<<8)|
            (uint32_t(stream[offset+10])<<16)|(uint32_t(stream[offset+11])<<24);
        if(size>stream.size()-offset-12)return stream.size();
        if(recordKey==key)return offset+12;
        offset+=12+size;
    }
    return stream.size();
}
void appendTrackHeader(std::vector<uint8_t>& list,uint16_t gizmo){
    putU16(list,0x8000);putU16(list,gizmo);putU32(list,0);putU32(list,0);putU32(list,1);
}
std::vector<uint8_t> makeSyntheticStream(){
    std::vector<uint8_t> kit;putU32(kit,kAction);
    std::vector<uint8_t> action(52,0);action[0]=1;
    action[2]=static_cast<uint8_t>(kList);action[3]=static_cast<uint8_t>(kList>>8);
    action[4]=static_cast<uint8_t>(kList>>16);action[5]=static_cast<uint8_t>(kList>>24);
    std::vector<uint8_t> list;putU32(list,0);putU16(list,2);putU16(list,0);
    appendTrackHeader(list,0);
    putU16(list,1);putU16(list,2u<<6);putU16(list,0);putU16(list,0x4010);putU32(list,0xe0080200u);
    appendTrackHeader(list,0);
    putU16(list,1);putU16(list,2u<<6);putU16(list,0);putU16(list,0x0001);
    putF32(list,0.25f);putF32(list,-0.5f);putF32(list,1.5f);
    std::vector<uint8_t> stream;
    appendEntry(stream,kKit,kit);appendEntry(stream,kAction,action);appendEntry(stream,kList,list);
    return stream;
}

bool runOriginalSample(const char* path){
    std::ifstream file(path,std::ios::binary);
    std::vector<uint8_t> decoded((std::istreambuf_iterator<char>(file)),{});
    tmnt::resources::ObjMesh mesh;
    tmnt::resources::Ps2AnimationLoadReport report;
    std::string error;
    tmnt::resources::Ps2AnimationReader reader;
    if(!reader.decodeActionKit(decoded.data(),decoded.size(),
                               tmnt::resources::Ps2AnimationReader::kBlackGatorActionKitKey,
                               mesh,report,error)){
        std::cerr << "original EVE action-kit parse failed: " << error << '\n';return false;
    }
    if(report.clips!=33 || mesh.animations.size()!=33 || report.uniqueTrackLists!=31 ||
       report.uniqueTracks!=1207 || report.uniqueKeys!=11455 || report.unresolvedActions!=0) return false;
    const auto& gizmoZero = report.candidateGizmoProfiles[0];
    const auto& gizmoSkeletonRoot = report.candidateGizmoProfiles[1];
    const auto& gizmoActor = report.candidateGizmoProfiles[2];
    if(gizmoZero.gizmo!=0 || gizmoZero.translationTracks!=33 || gizmoZero.translationKeys!=389 ||
       gizmoZero.rotationTracks!=33 || gizmoZero.rotationKeys!=404 ||
       gizmoSkeletonRoot.gizmo!=33 || gizmoSkeletonRoot.translationTracks!=33 ||
       gizmoSkeletonRoot.translationKeys!=74 || gizmoSkeletonRoot.rotationTracks!=33 ||
       gizmoSkeletonRoot.rotationKeys!=113 || gizmoSkeletonRoot.nearIdentityRotationKeys!=68 ||
       gizmoActor.gizmo!=0xffff || gizmoActor.translationTracks!=33 ||
       gizmoActor.translationKeys!=175 || gizmoActor.rotationTracks!=33 ||
       gizmoActor.rotationKeys!=66 || gizmoActor.nearIdentityRotationKeys!=66) return false;
    for(const auto& clip:mesh.animations){
        if(clip.tracks.empty() || clip.durationFrames==0)return false;
        for(const auto& track:clip.tracks){
            if(track.gizmo!=0xffff && track.gizmo>33)return false;
            uint32_t previous=0;bool first=true;
            for(const auto& key:track.keys){
                if(!first && key.frame<previous)return false;
                first=false;previous=key.frame;
                for(size_t i=0;i<key.componentCount;++i)if(!std::isfinite(key.value[i]))return false;
            }
        }
    }
    std::cout << "Original Black Gator ACT/EVE decoded: " << report.clips << " clips, "
              << report.uniqueTrackLists << " unique lists / " << report.uniqueTracks
              << " unique tracks / " << report.uniqueKeys << " unique keys; per-action references: "
              << report.tracks << " tracks, " << report.keys << " keys, unresolved="
              << report.unresolvedActions << '\n';
    return true;
}
}

int main(int argc,char** argv){
    const auto stream=makeSyntheticStream();
    tmnt::resources::ObjMesh mesh;
    tmnt::resources::Ps2AnimationLoadReport report;
    std::string error;
    tmnt::resources::Ps2AnimationReader reader;
    if(!reader.decodeActionKit(stream.data(),stream.size(),kKit,mesh,report,error)){
        std::cerr << "synthetic ACT/EVE decode failed: " << error << '\n';return 1;
    }
    if(report.clips!=1 || report.tracks!=2 || report.keys!=2 || mesh.animations.size()!=1 ||
       mesh.animations[0].durationFrames!=1)return 2;
    const auto& gizmoZeroProfile = report.candidateGizmoProfiles[0];
    if(gizmoZeroProfile.gizmo!=0 || gizmoZeroProfile.actionsWithRotation!=1 ||
       gizmoZeroProfile.rotationTracks!=1 || gizmoZeroProfile.rotationKeys!=1 ||
       gizmoZeroProfile.nearIdentityRotationKeys!=1 || gizmoZeroProfile.actionsWithTranslation!=1 ||
       gizmoZeroProfile.translationTracks!=1 || gizmoZeroProfile.translationKeys!=1)return 11;
    if(report.candidateGizmoProfiles[1].gizmo!=33 || report.candidateGizmoProfiles[2].gizmo!=0xffff)return 12;
    bool foundRotation=false,foundTranslation=false;
    for(const auto& track:mesh.animations[0].tracks){
        if(track.interpolationType==0x4010){
            foundRotation=true;
            if(track.keys.size()!=1 || std::fabs(track.keys[0].value[3]-1.0f)>0.002f)return 3;
        } else if(track.interpolationType==1){
            foundTranslation=true;
            if(track.keys.size()!=1 || std::fabs(track.keys[0].value[1]+0.5f)>1e-6f)return 4;
        }
    }
    if(!foundRotation || !foundTranslation)return 5;

    auto truncated=stream;
    truncated.pop_back();
    if(reader.decodeActionKit(truncated.data(),truncated.size(),kKit,mesh,report,error) || error.empty())return 7;

    auto excessiveTracks=stream;
    const size_t listPayload=findPayloadOffset(excessiveTracks,kList);
    if(listPayload+6>excessiveTracks.size())return 8;
    excessiveTracks[listPayload+4]=0x01;
    excessiveTracks[listPayload+5]=0x10; // 4097 tracks, above the decoder budget.
    if(reader.decodeActionKit(excessiveTracks.data(),excessiveTracks.size(),kKit,mesh,report,error) || error.empty())return 9;

    // quaternion10 boundary: three fields at 931 quantise to components near 0.5799, whose squares sum to about 1.009.
    // A valid key can exceed one by a few thousandths after quantisation, so it must decode and be renormalised.
    {
        std::array<float,4> q{};
        const uint32_t nearOne=(931u<<20)|(931u<<10)|931u; // omitted component 0
        if(!tmnt::resources::decodeQuaternion10(nearOne,q))return 10;
        float len2=0.0f;
        for(float v:q)len2+=v*v;
        if(std::fabs(len2-1.0f)>1e-4f)return 11;
        if(std::fabs(q[0])>1e-3f)return 12;
        // identity-like word: omitted component 3 (w), the others near zero
        const uint32_t identity=(3u<<30)|(512u<<20)|(512u<<10)|512u;
        if(!tmnt::resources::decodeQuaternion10(identity,q))return 13;
        if(q[3]<0.99f)return 14;
        // genuinely invalid: three fields at the maximum give a squared sum of 1.5
        const uint32_t invalid=(1023u<<20)|(1023u<<10)|1023u;
        if(tmnt::resources::decodeQuaternion10(invalid,q))return 15;
    }

    std::cout << "Synthetic ACT/EVE action-kit, quaternion10 and float3 tests passed\n";
    if(argc==2 && !runOriginalSample(argv[1]))return 6;
    return 0;
}
