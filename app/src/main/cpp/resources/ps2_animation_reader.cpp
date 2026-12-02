#include "resources/ps2_animation_reader.h"

#include "resources/ps2_resource_decoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace tmnt::resources {
namespace {
constexpr uint16_t kNullRef16 = 0xffff;
constexpr uint32_t kNullRef32 = 0xffffffffu;
constexpr size_t kMaxActionKeys = 4096;
constexpr size_t kMaxListRefsPerAction = 128;
constexpr size_t kMaxTracksPerList = 4096;
constexpr size_t kMaxTracksPerClip = 100000;
constexpr size_t kMaxKeysPerClip = 250000;
constexpr size_t kMaxKeysPerActionKit = 500000;
constexpr size_t kMaxOutputClips = 512;
constexpr uint32_t kMaxEventsPerTrack = 65536;
constexpr unsigned kMaxNestedLists = 8;

bool readU16(const uint8_t* data, size_t bytes, size_t& pos, uint16_t& value) {
    if (pos > bytes || bytes - pos < 2) return false;
    value = uint16_t(data[pos]) | (uint16_t(data[pos + 1]) << 8);
    pos += 2;
    return true;
}

bool readU32(const uint8_t* data, size_t bytes, size_t& pos, uint32_t& value) {
    if (pos > bytes || bytes - pos < 4) return false;
    value = uint32_t(data[pos]) | (uint32_t(data[pos + 1]) << 8) |
            (uint32_t(data[pos + 2]) << 16) | (uint32_t(data[pos + 3]) << 24);
    pos += 4;
    return true;
}

bool readFloat(const uint8_t* data, size_t bytes, size_t pos, float& value) {
    if (pos > bytes || bytes - pos < 4) return false;
    const uint32_t bits = uint32_t(data[pos]) | (uint32_t(data[pos + 1]) << 8) |
                          (uint32_t(data[pos + 2]) << 16) | (uint32_t(data[pos + 3]) << 24);
    std::memcpy(&value, &bits, sizeof(value));
    return std::isfinite(value);
}

bool skipBytes(size_t bytes, size_t& pos, size_t count) {
    if (pos > bytes || count > bytes - pos) return false;
    pos += count;
    return true;
}

} // namespace

bool decodeQuaternion10(uint32_t word, std::array<float, 4>& result) {
    const uint32_t omitted = word >> 30;
    constexpr float scale = 0.7071067811865475f;
    const uint32_t fields[3] = {(word >> 20) & 0x3ffu, (word >> 10) & 0x3ffu, word & 0x3ffu};
    float components[3];
    float squared = 0.0f;
    for (size_t i = 0; i < 3; ++i) {
        components[i] = static_cast<float>(fields[i]) * (2.0f * scale / 1023.0f) - scale;
        squared += components[i] * components[i];
    }
    // The three fields are quantised to 10 bits, so the sum of their squares can exceed one by a few
    // thousandths even for a valid key. Accept up to a 1% excess and renormalise below.
    if (!std::isfinite(squared) || squared > 1.01f) return false;
    size_t component = 0;
    for (size_t i = 0; i < 4; ++i) {
        result[i] = i == omitted ? std::sqrt(std::max(0.0f, 1.0f - squared)) : components[component++];
    }
    float lengthSquared = 0.0f;
    for (float value : result) lengthSquared += value * value;
    if (!std::isfinite(lengthSquared) || lengthSquared < 1e-12f) return false;
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    for (float& value : result) value *= inverseLength;
    return true;
}

namespace {

struct PreviousEvent {
    bool valid = false;
    uint32_t basic = 0;
    uint32_t type = 0;
    uint32_t other = 0;
    bool ugly = false;
    bool hasStructSize = false;
    uint16_t structSize = 0;
    bool hasInterpolation = false;
    uint16_t interpolation = 0;
};

bool parseList(const uint8_t* data, size_t bytes, size_t& pos, unsigned depth,
               std::vector<ObjMesh::AnimationTrack>& tracks, uint32_t& durationFrames,
               size_t& keyBudget, std::string& error) {
    if (depth > kMaxNestedLists) { error = "EVE nested list depth exceeds the bounded parser limit"; return false; }
    uint32_t nestedRef = 0;
    if (!readU32(data, bytes, pos, nestedRef)) { error = "truncated EVE list header"; return false; }
    if (nestedRef != 0 && nestedRef != kNullRef32) {
        // The nested TRS payload is structurally consumed by the serializer, but
        // the outer EVE_ListTracks owns the runtime track array. Do not merge it.
        std::vector<ObjMesh::AnimationTrack> nestedTracks;
        uint32_t nestedDuration = 0;
        if (!parseList(data, bytes, pos, depth + 1, nestedTracks, nestedDuration, keyBudget, error)) return false;
    }
    uint16_t count = 0;
    if (!readU16(data, bytes, pos, count)) { error = "truncated EVE list track count"; return false; }
    uint16_t version = 0;
    if (count >= 0x8000) {
        version = count;
        if (!readU16(data, bytes, pos, count)) { error = "truncated versioned EVE track count"; return false; }
    }
    uint16_t listFlags = 0;
    if (!readU16(data, bytes, pos, listFlags)) { error = "truncated EVE list flags"; return false; }
    (void)listFlags;
    if (count > kMaxTracksPerList || tracks.size() > kMaxTracksPerList - count) {
        error = "EVE list exceeds the bounded track count"; return false;
    }

    for (uint16_t trackIndex = 0; trackIndex < count; ++trackIndex) {
        uint16_t flags = 0, gizmo = 0;
        uint32_t dataLength = 0;
        if (!readU16(data, bytes, pos, flags) || !readU16(data, bytes, pos, gizmo) ||
            !readU32(data, bytes, pos, dataLength)) {
            error = "truncated EVE track header"; return false;
        }
        (void)dataLength;
        if (flags & 0x8000u) {
            if ((flags & 0x3f00u) == 0) {
                uint32_t typeKey = 0;
                if (!readU32(data, bytes, pos, typeKey)) { error = "truncated EVE type key"; return false; }
            }
        } else {
            uint32_t goKey = 0;
            if (!readU32(data, bytes, pos, goKey)) { error = "truncated EVE GO key"; return false; }
        }
        uint32_t eventCount = 0;
        if (!readU32(data, bytes, pos, eventCount) || eventCount > kMaxEventsPerTrack) {
            error = "invalid EVE event count"; return false;
        }
        ObjMesh::AnimationTrack track;
        track.gizmo = gizmo;
        uint32_t elapsedFrames = 0;
        PreviousEvent previous;
        for (uint32_t eventIndex = 0; eventIndex < eventCount; ++eventIndex) {
            const size_t eventStart = pos;
            uint32_t frameWord = 0;
            if (flags & 0x0200u) {
                if (pos >= bytes) { error = "truncated byte-sized EVE frame"; return false; }
                frameWord = data[pos++];
            } else {
                uint16_t frame = 0;
                if (!readU16(data, bytes, pos, frame)) { error = "truncated EVE frame"; return false; }
                frameWord = frame;
            }
            const bool ugly = (frameWord & 0x8000u) != 0;
            uint32_t basic = 0, eventType = 0, other = 0;
            if ((flags & 0x0800u) && eventIndex > 0) {
                if (dataLength > 0 && (flags & 0x1000u) && (flags & 0x2000u) && previous.valid && previous.ugly) {
                    basic = 0; eventType = 2; other = 0;
                } else {
                    if (!previous.valid) { error = "EVE event uses missing previous-event flags"; return false; }
                    basic = previous.basic; eventType = previous.type; other = previous.other;
                }
            } else {
                uint32_t eventWord = 0;
                if (version >= 0x8000) {
                    if (!readU32(data, bytes, pos, eventWord)) { error = "truncated versioned EVE event type"; return false; }
                } else {
                    uint16_t shortWord = 0;
                    if (!readU16(data, bytes, pos, shortWord)) { error = "truncated EVE event type"; return false; }
                    eventWord = shortWord;
                }
                basic = eventWord & 0x3fu;
                eventType = (eventWord >> 6) & 0x1fu;
                other = eventWord >> 11;
            }

            bool hasStructSize = previous.hasStructSize;
            uint16_t structSize = previous.structSize;
            bool hasInterpolation = previous.hasInterpolation;
            uint16_t interpolation = previous.interpolation;
            if (eventType == 2) {
                if (basic & 0x20u) {
                    if (!skipBytes(bytes, pos, 4)) { error = "truncated EVE basic-flag payload"; return false; }
                } else {
                    if (eventIndex == 0 || !(flags & 0x2000u)) {
                        if (!readU16(data, bytes, pos, structSize)) { error = "truncated EVE interpolation struct size"; return false; }
                        hasStructSize = true;
                    } else if (hasStructSize && !previous.ugly) {
                        structSize >>= 1;
                    }
                    if (eventIndex == 0 || !(flags & 0x1000u)) {
                        if (!readU16(data, bytes, pos, interpolation)) { error = "truncated EVE interpolation type"; return false; }
                        hasInterpolation = true;
                    }
                    if (!hasInterpolation) { error = "EVE event has no inherited interpolation type"; return false; }
                    const uint16_t type = interpolation;
                    const bool rotation = (type & 0x0004u) || (type & 0x0010u);
                    const bool translation = (type & 0x0001u) || (type & 0x0002u);
                    if ((rotation && (type & 0x0780u)) || (translation && (type & 0xf800u))) {
                        error = "unsupported compressed EVE rotation/translation flags"; return false;
                    }
                    size_t valueBytes = 0;
                    switch (type & 3u) {
                        case 0: valueBytes = (type & 0x10u) ? 4 : ((type & 0x4u) ? 68 : 0); break;
                        case 1: valueBytes = 12; break;
                        case 2: valueBytes = 24; break;
                        case 3: valueBytes = 36; break;
                    }
                    if (!valueBytes && (rotation || translation)) {
                        error = "unsupported EVE interpolation value layout"; return false;
                    }
                    if (pos > bytes || valueBytes > bytes - pos) { error = "truncated EVE interpolation value"; return false; }
                    if (type == 0x4010u) {
                        uint32_t word = 0;
                        if (!readU32(data, bytes, pos, word)) { error = "truncated quaternion10 word"; return false; }
                        ObjMesh::AnimationKey key;
                        key.frame = elapsedFrames;
                        key.rawQuaternionWord = word;
                        key.componentCount = 4;
                        if (!decodeQuaternion10(word, key.value)) {
                            error = "candidate quaternion10 decoder rejected an EVE key"; return false;
                        }
                        if (keyBudget >= kMaxKeysPerActionKit) { error = "EVE action kit exceeds the bounded decoded-key budget"; return false; }
                        ++keyBudget;
                        track.keys.push_back(key);
                        track.interpolationType = type;
                    } else if (type == 0x0001u) {
                        ObjMesh::AnimationKey key;
                        key.frame = elapsedFrames;
                        key.componentCount = 3;
                        for (size_t component = 0; component < 3; ++component) {
                            if (!readFloat(data, bytes, pos + component * 4, key.value[component])) {
                                error = "EVE float3 translation contains a non-finite/truncated value"; return false;
                            }
                        }
                        pos += 12;
                        if (keyBudget >= kMaxKeysPerActionKit) { error = "EVE action kit exceeds the bounded decoded-key budget"; return false; }
                        ++keyBudget;
                        track.keys.push_back(key);
                        track.interpolationType = type;
                    } else {
                        error = "EVE interpolation type is structurally known but not decoded by this candidate runtime reader";
                        return false;
                    }
                    const size_t consumed = pos - eventStart;
                    if ((type & 0x0008u) && structSize && consumed < structSize) {
                        uint32_t timeCount = 0;
                        if (!readU32(data, bytes, pos, timeCount) || timeCount > 65536 ||
                            timeCount > (bytes - pos) / 8 + 1) {
                            error = "invalid EVE interpolation time count"; return false;
                        }
                        const size_t timeBytes = 4 + (timeCount == 0 ? 0 : size_t(timeCount) * 2 - 1) * 4;
                        if (!skipBytes(bytes, pos, timeBytes - 4)) { error = "truncated EVE interpolation time table"; return false; }
                    }
                }
            } else if (eventType == 1) {
                uint32_t nodeCount = 0;
                if (!readU32(data, bytes, pos, nodeCount) || nodeCount > 65536 ||
                    nodeCount > (bytes - pos) / 8) { error = "invalid EVE AI node count"; return false; }
                if (!skipBytes(bytes, pos, size_t(nodeCount) * 8)) { error = "truncated EVE AI node array"; return false; }
            } else if (eventType == 4) {
                if (!skipBytes(bytes, pos, 24)) { error = "truncated EVE event payload"; return false; }
            } else if (eventType != 0 && eventType != 8 && eventType != 12 && eventType != 16 &&
                       eventType != 20 && eventType != 24) {
                error = "unknown EVE event type"; return false;
            }
            previous = {true, basic, eventType, other, ugly, hasStructSize, structSize,
                        hasInterpolation, interpolation};
            elapsedFrames += frameWord & 0x7fffu;
        }
        durationFrames = std::max(durationFrames, elapsedFrames);
        tracks.push_back(std::move(track));
    }
    return true;
}

} // namespace

bool Ps2AnimationReader::decodeActionKit(const uint8_t* decodedEntries, size_t decodedBytes,
                                        uint32_t actionKitKey, ObjMesh& mesh,
                                        Ps2AnimationLoadReport& report, std::string& error) const {
    report = {};
    report.candidateGizmoProfiles[0].gizmo = 0;
    report.candidateGizmoProfiles[1].gizmo = 33;
    report.candidateGizmoProfiles[2].gizmo = 0xffff;
    if (!decodedEntries || decodedBytes == 0 || decodedBytes > Ps2ResourceDecoder::kMaxDecodedBytes) {
        error = "decoded FileEntry stream is empty or exceeds the safe resource limit";
        return false;
    }
    Ps2ResourceDecoder decoder;
    JadeFileEntryReport entries;
    if (!decoder.inspectFileEntries(decodedEntries, decodedBytes, entries, error)) return false;
    std::unordered_map<uint32_t, const JadeFileEntryRecord*> records;
    records.reserve(entries.records.size());
    for (const auto& record : entries.records) records[record.key] = &record;
    const auto kitIt = records.find(actionKitKey);
    if (kitIt == records.end()) { error = "selected ACT_ActionKit key was not found"; return false; }
    const auto& kitRecord = *kitIt->second;
    if (kitRecord.payloadBytes == 0 || kitRecord.payloadBytes % 4 != 0 ||
        kitRecord.payloadBytes / 4 > kMaxActionKeys) {
        error = "ACT_ActionKit payload has an invalid bounded key array"; return false;
    }
    const uint8_t* kit = decodedEntries + kitRecord.payloadOffset;
    const size_t actionCount = kitRecord.payloadBytes / 4;
    std::vector<ObjMesh::AnimationClip> clips;
    std::unordered_set<uint32_t> seenActions;
    size_t totalKitKeys = 0;
    size_t totalKitTracks = 0;
    std::unordered_set<uint32_t> seenListsGlobally;
    for (size_t index = 0; index < actionCount; ++index) {
        size_t kitPos = index * 4;
        uint32_t actionKey = 0;
        if (!readU32(kit, kitRecord.payloadBytes, kitPos, actionKey)) {
            error = "truncated ACT_ActionKit key"; return false;
        }
        if (actionKey == 0 || actionKey == kNullRef32 || !seenActions.insert(actionKey).second) continue;
        const auto actionIt = records.find(actionKey);
        if (actionIt == records.end()) { ++report.unresolvedActions; continue; }
        const auto& actionRecord = *actionIt->second;
        const uint8_t* action = decodedEntries + actionRecord.payloadOffset;
        const size_t actionBytes = actionRecord.payloadBytes;
        if (actionBytes < 2) { error = "ACT_Action payload is shorter than its header"; return false; }
        const uint8_t itemCount = action[0];
        if (itemCount == 0 || itemCount > 32 || size_t(itemCount) > (actionBytes - 2) / 50) {
            error = "ACT_Action does not fit the observed bounded 50-byte item layout"; return false;
        }
        std::vector<uint32_t> listKeys;
        std::unordered_set<uint32_t> seenLists;
        for (uint8_t item = 0; item < itemCount; ++item) {
            const size_t itemOffset = 2 + size_t(item) * 50;
            for (size_t slot = 0; slot < 8; ++slot) {
                size_t refPos = itemOffset + slot * 4;
                uint32_t listKey = 0;
                if (!readU32(action, actionBytes, refPos, listKey)) {
                    error = "truncated ACT_Action track-list reference"; return false;
                }
                if (listKey != 0 && listKey != kNullRef32 && seenLists.insert(listKey).second)
                    listKeys.push_back(listKey);
            }
        }
        if (listKeys.size() > kMaxListRefsPerAction) { error = "ACT_Action references too many EVE lists"; return false; }
        ObjMesh::AnimationClip clip;
        clip.actionKey = actionKey;
        size_t clipKeyBudget = 0;
        for (uint32_t listKey : listKeys) {
            const auto listIt = records.find(listKey);
            if (listIt == records.end()) { ++report.unresolvedActions; continue; }
            const auto& listRecord = *listIt->second;
            size_t pos = 0;
            const size_t trackStart = clip.tracks.size();
            if (!parseList(decodedEntries + listRecord.payloadOffset, listRecord.payloadBytes,
                           pos, 0, clip.tracks, clip.durationFrames, clipKeyBudget, error)) return false;
            if (clipKeyBudget > kMaxKeysPerClip) { error = "ACT_Action exceeds the bounded per-clip key budget"; return false; }
            if (pos != listRecord.payloadBytes) {
                error = "EVE list has unexplained trailing bytes"; return false;
            }
            if (seenListsGlobally.insert(listKey).second) {
                ++report.uniqueTrackLists;
                report.uniqueTracks += clip.tracks.size() - trackStart;
                for (size_t trackIndex = trackStart; trackIndex < clip.tracks.size(); ++trackIndex)
                    report.uniqueKeys += clip.tracks[trackIndex].keys.size();
            }
            clip.sourceTrackListKeys.push_back(listKey);
        }
        if (clip.tracks.size() > kMaxTracksPerClip - std::min(totalKitTracks, kMaxTracksPerClip) ||
            clipKeyBudget > kMaxKeysPerActionKit - std::min(totalKitKeys, kMaxKeysPerActionKit)) {
            error = "ACT_ActionKit exceeds the bounded clip/track/key memory budget";
            return false;
        }
        totalKitTracks += clip.tracks.size();
        totalKitKeys += clipKeyBudget;
        if (!clip.tracks.empty()) {
            if (clips.size() >= kMaxOutputClips) { error = "ACT_ActionKit contains too many clips"; return false; }
            clips.push_back(std::move(clip));
        }
    }
    if (clips.empty()) { error = "ACT_ActionKit contains no resolved supported EVE clips"; return false; }
    for (const auto& clip : clips) {
        ++report.clips;
        report.tracks += clip.tracks.size();
        std::array<bool, 3> hasTranslation{};
        std::array<bool, 3> hasRotation{};
        for (const auto& track : clip.tracks) {
            report.keys += track.keys.size();
            size_t profileIndex = 3;
            if (track.gizmo == 0) profileIndex = 0;
            else if (track.gizmo == 33) profileIndex = 1;
            else if (track.gizmo == 0xffff) profileIndex = 2;
            if (profileIndex >= report.candidateGizmoProfiles.size() || track.keys.empty()) continue;
            auto& profile = report.candidateGizmoProfiles[profileIndex];
            if (track.interpolationType == 0x0001u) {
                ++profile.translationTracks;
                profile.translationKeys += track.keys.size();
                hasTranslation[profileIndex] = true;
            } else if (track.interpolationType == 0x4010u) {
                ++profile.rotationTracks;
                profile.rotationKeys += track.keys.size();
                hasRotation[profileIndex] = true;
                for (const auto& key : track.keys) {
                    const float identityAngle = 2.0f * std::acos(
                        std::clamp(std::fabs(key.value[3]), 0.0f, 1.0f)) *
                        (180.0f / 3.14159265358979323846f);
                    profile.maxRotationFromIdentityDegrees = std::max(
                        profile.maxRotationFromIdentityDegrees, identityAngle);
                    if (identityAngle < 1.0f) ++profile.nearIdentityRotationKeys;
                }
            }
        }
        for (size_t index = 0; index < report.candidateGizmoProfiles.size(); ++index) {
            if (hasTranslation[index]) ++report.candidateGizmoProfiles[index].actionsWithTranslation;
            if (hasRotation[index]) ++report.candidateGizmoProfiles[index].actionsWithRotation;
        }
    }
    mesh.animations = std::move(clips);
    error.clear();
    return true;
}

} // namespace tmnt::resources
