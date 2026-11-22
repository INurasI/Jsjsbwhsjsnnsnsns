#pragma once

#include "tmnt_pc_file_entry_reader.h"
#include "wavefront_obj_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

/**
 * Supplies a record that the level's own resource does not contain.
 *
 * The scene reader resolves a GAO's geometry and material links inside the FileEntry stream it was handed;
 * the archive walk showed that most levels it refuses reference a key that stream does not carry at all.
 * An implementation makes that key resolvable, and the reader uses it only as a fallback: a record present
 * locally is never replaced by a remote one, and a refusal to supply one is reported by the caller rather
 * than turned into a guess.
 */
class TmntPcExternalRecordSource {
public:
    virtual ~TmntPcExternalRecordSource() = default;

    /**
     * Copies the payload of the record for `key` with type `type` into `payload`, or returns false.
     * `error` should say which of the archive's facts refused it. Implementations are expected to bound
     * themselves: the reader calls this once per unresolved link and will not retry.
     */
    virtual bool findRecord(uint32_t key, uint32_t type, std::vector<uint8_t>& payload,
                            std::string& error) = 0;

    /**
     * The types of the records the archive holds under `key`, when the implementation can say. A key held only by
     * records of other types names a non-geometry object (a particle generator, a camera, a string), which the static
     * geometry path does not draw; the reader tells that apart from a key that should have named geometry. The default
     * answers nothing, which keeps the refusal.
     */
    virtual bool typesHeldBy(uint32_t key, std::vector<uint32_t>& types) {
        (void)key;
        types.clear();
        return false;
    }
};

struct TmntPcSceneDiagnostics {
    size_t fileEntries = 0;
    size_t version13Objects = 0;
    size_t linkedObjects = 0;
    size_t materialReferencesUnresolvedLocally = 0;
    size_t supportedMaterialPacks = 0;
    size_t groupMaterialKeysCandidateResolved = 0;
    size_t groupMaterialKeysCandidateUnresolved = 0;
    size_t groupIndexedTextureCandidates = 0;
    size_t indexedTextureCandidateAttempts = 0;
    size_t indexedTexturesRetained = 0;
    uint64_t retainedTextureIndexBytes = 0;
    size_t renderedObjects = 0;
    size_t rejectedGeometry = 0;
    // `rejectedGeometry` by the geometry reader's own header conditions (index into
    // TmntPcGeometryDiagnostics' cause bits), so a level whose links all die at one check is distinguishable
    // from one whose links die at many — and the reader keeps a single source of truth for what refuses.
    // Records refused before the header stage (no parse failure, empty or oversized expansion) are counted
    // in rejectedGeometry but not here; the difference between the two totals is that stage, not a loss.
    size_t rejectedGeometryCauses[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    // Rejections at the geometry-read stage of the pipeline, as opposed to the two later stages that also
    // raise `rejectedGeometry` (empty vertex stream, expansion refusal). Cause bits exist only for this
    // stage, so this is the denominator they belong to.
    size_t geometryParseFailures = 0;
    // How many records refused with each exact *combination* of header causes, indexed by the kCause* bitmask.
    // The per-cause counts say which checks fired somewhere; this says whether one check explains a record by
    // itself, which is the difference between "implement colours and a population opens up" and "implement
    // colours and the same records still refuse for three other reasons". `rejectedGeometryAlone[i]` is the
    // single-bit case, kept as its own array because it is the number a decision is taken on, and it has to be
    // recomputable from the combination counts rather than asserted.
    // Which half of the `colors` requirement fired, per refused record: a flag with no colour count
    // declared, a flag whose count is exactly one entry per vertex (the shape a colour array would take), a
    // flag with some other count, and the count-invalid-without-a-flag case. Kept as a value census rather than
    // a cause bit so the seven-bucket vocabulary the whole artifact set is written against does not move.
    size_t rejectColorsReason[4] = {0, 0, 0, 0};
    // The next question after `flag_one_colour_per_vertex` is not whether the header declares a colour array
    // — it is whether the array has a place in this record's body that the record itself confirms, since a
    // placement read from the counts is only worth what the structure under it agrees to. These count the
    // probe's outcomes over the records that refuse for the colour requirement and nothing else, where the
    // rest of the header is already known trustworthy: `probed` splits into `accepted` (exactly one reading
    // of the six was consistent), `ambiguous` (more than one was, so nothing was chosen) and `refused` (none
    // was). `placements` and `strides` are the accepted readings, and they are the census a layout is decided
    // on: one row agreeing proves nothing, a population agreeing on the same place and the same width does.
    size_t colorSectionsProbed = 0;
    size_t colorSectionsAccepted = 0;
    size_t colorSectionsAmbiguous = 0;
    size_t colorSectionsRefused = 0;
    size_t colorSectionPlacements[3] = {0, 0, 0};
    size_t colorSectionStrides[2] = {0, 0};
    // The census over the same records, counted rather than decided: where each of the six probes ended,
    // and the width each record's own leftover after its face table would give per vertex (see
    // TmntPcColorSectionCensus). Sizes are fixed by that struct: 8 verdicts, 33 width buckets.
    size_t colorSectionVerdicts[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    size_t colorSectionTailWidths[33] = {};
    // The step each probe reached, per candidate row (six colour candidates, then the no-array control).
    size_t colorSectionStages[7][12] = {};
    // The refusal shape of the same records (see TmntPcColorRefusalShape), flattened: records, the fits per width,
    // then the uv, vertex, group and normal buckets, in that order.
    size_t colorRefusalShape[213] = {};   // TmntPcColorRefusalShape::kFlatSlots, checked where it is filled
    // The header words of the refused record (words 0 to 10, then its byte size), so the sweep can be recounted
    // from the artifact by the checker, without the reader. Known only when the record has its eleven words.
    // One entry per refused record, in the order the probe met them: a level can hold more than one geometry record.
    std::vector<std::array<size_t, 12>> colorRefusalHeaders;
    // What the colour-aware entry point of the same reader would have made of the records the probe located:
    // a count, and the triangles and source vertices in them. This is a measurement of an unread path, not a
    // change to the level — the recovered meshes are thrown away — and it exists because "the array is in the
    // tail at three floats" is only worth flipping the level path on if the reader then accepts the record and
    // what it accepts has triangles in it. A record the probe located but the parse still refused would show
    // here as a shortfall against `colorSectionsAccepted`, which is the gap the walk reports, not hides.
    size_t colorAwareRecoveries = 0;
    size_t colorAwareRecoveryShortfalls = 0;
    uint64_t colorAwareTriangles = 0;
    uint64_t colorAwareSourceVertices = 0;
    static constexpr uint32_t kCauseSignatureCount = 128;  // every subset of the seven header causes
    size_t rejectedGeometrySignatures[kCauseSignatureCount] = {};
    size_t rejectedGeometryAlone[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    // The refused words, bucketed by exactly the split that distinguishes "one shifted sentinel word" from
    // "refused values": under the shift reading every groupCount refusal is 0xF0CEFACE and every metadata
    // refusal is 1; genuine refusals leave other values in both. Buckets are exhaustive: an unexplained
    // value lands in `other`, never silently in neither.
    size_t rejectGroupSentinel = 0;
    size_t rejectGroupZero = 0;
    size_t rejectGroupOther = 0;
    size_t rejectMetadataOne = 0;
    size_t rejectMetadataOther = 0;
    size_t rejectColorsFlagOne = 0;
    size_t rejectColorsOther = 0;
    uint64_t triangles = 0;
    uint64_t geometryOpaqueTailBytes = 0;
    /// Links resolved through the external source rather than the resource's own stream, and the refusals
    /// the source reported. A level assembled with these numbers is assembled from more than one file of the
    /// archive, which a caller has to be able to say out loud.
    // A GAO whose link DWORDs say "no material" or "no geometry" is not a level waiting for a resolver: it is
    // an object the format itself leaves unlinked. Counted separately because folding them into the refused
    // geometry count is how a bucket gets explained by the wrong cause.
    size_t gaoWithoutGeometryLink = 0;
    size_t gaoWithoutMaterialLink = 0;
    // Version-13 GAOs whose Visu flag (0x4000) is clear. They have no GeometricObject, so they are skipped before
    // their link DWORDs are read; the archive walk measured 657 of the 1986 unresolved links on such objects.
    size_t gaoWithoutVisual = 0;
    // Version-13 GAOs with a valid name and the Visu flag: the only ones that can draw anything. A file with none
    // is a file with nothing to draw, whatever its name says.
    size_t visualObjects = 0;
    // A GAO whose two link DWORDs fall outside its own record, and the count of GAOs whose geometry key this
    // stream genuinely does not contain. Both exist so a refusal can be attributed to the record it is written
    // in rather than to the link rule that was never reached: the real archive showed 107 rows classified as
    // "no geometry record here" of which several had asked nothing at all.
    size_t gaoLinkBytesUnreadable = 0;
    size_t geometryKeyMissingHere = 0;
    // A visual GAO whose placement matrix was refused, by the first check it failed. Counted because a refused
    // placement is skipped without a word, which is how 26 levels with a resolved geometry key came out as refusals
    // with no reason attached.
    size_t placementUnreadable = 0;
    size_t placementNonFinite = 0;
    size_t placementNotAffine = 0;
    // The first refused placement of this resource, written out in full: its flags, the matrix Type word, the
    // homogeneous lane and the rotation column lengths. One sample, because the question it answers is what the
    // refused matrices have in common, not how many there are.
    std::string firstPlacementRefusal;
    /// Type-1 records this stream holds, and how many of them at least one version-13 GAO names. A refused
    /// level whose unnamed count is non-zero is refusing a naming question inside its own resource, not a
    /// cross-resource one; the two need different fixes and the archive is the only witness.
    size_t geometryRecordsHere = 0;
    size_t geometryRecordsNamedHere = 0;
    size_t externalRecordsResolved = 0;
    size_t externalRecordsRefused = 0;
    // Visual links whose geometry key is held in the archive only by non-geometry records. They are skipped and
    // counted, not refused: the static path draws geometry, and these name something else.
    size_t externalNonGeometryLinks = 0;
    size_t externalBytes = 0;
};

/**
 * Conservative static-geometry assembler for decoded TMNT PC resource streams.
 * It only draws version-13 GAOs whose bounded candidate geometry link resolves
 * uniquely to a type-1 revision-13 geometry record and whose 4x4 placement is
 * finite and affine. For a locally unique supported type-4 pack, it attaches a
 * provisional zero-based group-slot-to-key candidate to each in-range group.
 * It also validates local type-5 → indexed-texture candidates and retains
 * metadata/raw bytes under an 8 MiB index-byte cap. Corpus links support these
 * lookups without proving visual assignment; the app may attempt a diagnostic
 * render. It does not infer scene membership, animation, collision, gameplay,
 * or unknown fields.
 */
class TmntPcSceneReader {
public:
    static constexpr size_t kMaxInstances = 4096;
    static constexpr size_t kMaxExpandedVertices = 450000;

    /**
     * `external`, when given, is asked for a geometry record only after this stream has failed to supply one
     * — a local record always wins, and a refusal from the source is counted rather than hidden. Without it
     * the behaviour is exactly the one the archive walk measured: 269 of the archive's 748 `_wow` resources
     * assemble, and 284 stop because their GAOs name keys this resource does not carry.
     */
    bool decodeStaticGeometry(const uint8_t* decodedEntries, size_t decodedBytes,
                              ObjMesh& combinedMesh, TmntPcSceneDiagnostics& diagnostics,
                              std::string& error,
                              TmntPcExternalRecordSource* external = nullptr) const;
};

} // namespace tmnt::resources
