#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

// Triangle-expanded vertices in source coordinates. Each vertex is position XYZ
// followed by a generated flat normal XYZ; material/texture data is not inferred.
struct ObjMesh {
    struct Bone {
        uint32_t fileEntryKey = 0;
        int16_t parentIndex = -1;
        std::array<float, 16> localBindMatrix{};
        std::array<float, 16> inverseGlobalBindMatrix{};
    };
    struct AnimationKey {
        uint32_t frame = 0;
        uint32_t rawQuaternionWord = 0;
        uint8_t componentCount = 0;
        std::array<float, 4> value{};
    };
    struct AnimationTrack {
        uint16_t gizmo = 0xffff;
        uint16_t interpolationType = 0;
        std::vector<AnimationKey> keys;
    };
    struct AnimationClip {
        uint32_t actionKey = 0;
        uint32_t durationFrames = 0;
        std::vector<uint32_t> sourceTrackListKeys;
        std::vector<AnimationTrack> tracks;
    };

    struct IndexedTextureMip {
        uint32_t width = 0;
        uint32_t height = 0;
        uint64_t byteOffset = 0;
        uint64_t byteCount = 0;
    };
    struct IndexedTextureCandidate {
        uint32_t key = 0;
        uint32_t paletteKey = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t maxMipLevel = 0;
        std::array<uint8_t, 1024> paletteBytes{};
        std::vector<uint8_t> indices;
        std::vector<IndexedTextureMip> mipLevels;
    };
    std::vector<IndexedTextureCandidate> indexedTextureCandidates;
    std::vector<float> vertices;
    // Optional UV coordinates aligned one-to-one with expanded triangle vertices.
    // Empty when the source geometry has no UV section.
    std::vector<std::array<float, 2>> textureCoordinates;
    // Optional source geometry-group table retained without resolving its
    // material-slot values to resource keys or rendered materials.
    struct GeometryGroup {
        uint64_t firstTriangle = 0;
        uint64_t triangleCount = 0;
        int32_t sourceMaterialSlot = -1;
        // Candidate zero-based lookup through an observed local type-4 pack.
        // This remains provisional; it is not a confirmed material assignment.
        uint32_t candidateMaterialKey = 0;
        bool hasCandidateMaterialKey = false;
        // Indexed-texture candidate reached from the group key. Pixel indices
        // and palette bytes are retained; the app may render this provisionally.
        uint32_t candidateTextureKey = 0;
        uint32_t candidatePaletteKey = 0;
        uint32_t candidateTextureWidth = 0;
        uint32_t candidateTextureHeight = 0;
        uint32_t candidateTextureMaxMipLevel = 0;
        uint64_t candidateTextureIndexBytes = 0;
        bool hasCandidateIndexedTexture = false;
        uint32_t indexedTextureCandidateIndex = 0;
        bool hasRetainedIndexedTexture = false;
    };
    std::vector<GeometryGroup> geometryGroups;
    // RGBA vertex colors aligned with the expanded triangle-vertex stream.
    // Empty when the source format has no per-vertex color block.
    std::vector<std::array<float, 4>> colors;
    bool hasVertexColors = false;
    // Four global GEO bone IDs and weights for each expanded vertex. Static/OBJ
    // imports may leave these arrays empty; PS2 GEO fills them for all vertices.
    std::vector<std::array<uint16_t, 4>> boneIndices;
    std::vector<std::array<float, 4>> boneWeights;
    std::vector<Bone> skeleton;
    std::vector<AnimationClip> animations;
    uint64_t sourceVertexCount = 0;
    uint64_t triangleCount = 0;
    float boundsMin[3]{};
    float boundsMax[3]{};
};

class WavefrontObjReader {
public:
    static constexpr uint64_t kMaxFileBytes = 32ull * 1024ull * 1024ull;
    static constexpr uint64_t kMaxSourceVertices = 250'000;
    static constexpr uint64_t kMaxTriangles = 300'000;

    bool parseFd(int fd, uint64_t fileBytes, ObjMesh& out, std::string& error) const;
    bool parseBytes(const uint8_t* bytes, uint64_t fileBytes,
                    ObjMesh& out, std::string& error) const;
};

} // namespace tmnt::resources
