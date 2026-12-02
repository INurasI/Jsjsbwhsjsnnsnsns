// Does the colour array a PC geometry record declares have a place in the record's own body, and can a
// reader find that place without being told it? These tests answer that on records this file writes,
// where the truth is known: the array is put at one placement and one width, and the probe has to name
// exactly that one — and name it through the record's own arithmetic, not by trusting the candidate list.
// The negative cases carry the weight. A probe that accepted everything would look brilliant on the
// archive and prove nothing, so a colourless record and a truncated array must come back with no
// candidate, and a record too small to discriminate must come back as *ambiguous* rather than picked.
#include "resources/tmnt_pc_geometry_color_section.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

using namespace tmnt::resources;

namespace {

constexpr uint32_t kBefore = TmntPcColorSectionLayout::kPlacementBeforePositions;
constexpr uint32_t kGroups = TmntPcColorSectionLayout::kPlacementBeforeGroups;
constexpr uint32_t kTail = TmntPcColorSectionLayout::kPlacementTail;

void put32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(value >> (i * 8)));
}
void put16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8));
}
void putFloat(std::vector<uint8_t>& out, float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(out, bits);
}
float floatAt(const std::vector<uint8_t>& payload, uint64_t at) {
    uint32_t bits = uint32_t(payload[at]) | (uint32_t(payload[at + 1]) << 8) |
                    (uint32_t(payload[at + 2]) << 16) | (uint32_t(payload[at + 3]) << 24);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// A record shaped like the ones the archive carries: a few hundred vertices at world coordinates that
// are nowhere near [0,1], a UV set that is, two groups so the group table is more than one word, and a
// face table whose indices are inside both arrays. The array, when there is one, holds tints.
std::vector<uint8_t> recordFor(uint32_t vertexCount, uint32_t placement, uint32_t stride,
                               bool withColors, bool withNormals, float colorBase,
                               uint32_t groupCount = 2) {
    std::vector<uint8_t> out;
    const uint32_t colorCount = withColors ? vertexCount : 0;
    const uint32_t header[10] = {1, 13, vertexCount, vertexCount * 2, vertexCount, colorCount,
                                 withColors ? 1u : 0u, vertexCount, groupCount, 0};
    for (uint32_t value : header) put32(out, value);
    put32(out, withNormals ? 1u : 0u);
    auto writeArray = [&](uint32_t components, float base, float step) {
        for (uint32_t v = 0; v < vertexCount; ++v)
            for (uint32_t c = 0; c < components; ++c)
                putFloat(out, base + step * float(v * 3 + c));
    };
    // A tint array: every component in [0,1] when colorBase is 0, and outside it when the caller
    // wants the array filled with something that is a coordinate rather than a colour.
    auto writeTints = [&](uint32_t components) {
        for (uint32_t v = 0; v < vertexCount; ++v)
            for (uint32_t c = 0; c < components; ++c)
                putFloat(out, colorBase + 0.25f * float(c));
    };
    if (withColors && placement == kBefore) writeTints(stride / 4);
    writeArray(3, -50.0f, 0.31f);  // positions: world units, deliberately outside [0,1]
    if (withNormals) writeArray(3, 0.0f, 0.0f);  // unit-ish normals, all zero is still finite
    writeArray(2, 0.0f, 0.007f);   // uvs, inside [0,1]
    if (withColors && placement == kGroups) writeTints(stride / 4);
    const uint32_t triangles = vertexCount;  // split across the groups
    for (uint32_t group = 0; group < groupCount; ++group) {
        put32(out, group + 1 == groupCount ? triangles - triangles / 2 : triangles / 2);
        put32(out, group);  // material slot
    }
    for (uint32_t face = 0; face < triangles; ++face) {
        for (uint32_t corner = 0; corner < 3; ++corner)
            put16(out, static_cast<uint16_t>((face * 3 + corner) % vertexCount));
        for (uint32_t corner = 0; corner < 3; ++corner)
            put16(out, static_cast<uint16_t>((face + corner) % vertexCount));
        put16(out, 0);
        put16(out, 0);
    }
    if (withColors && placement == kTail) writeTints(stride / 4);
    return out;
}

void testFindsTheOneLayoutThatWasWritten() {
    for (uint32_t placement : {kBefore, kGroups, kTail}) {
        for (uint32_t stride : TmntPcColorSectionLayout::kStrides) {
            for (bool normals : {false, true}) {
                const std::vector<uint8_t> payload = recordFor(400, placement, stride, true, normals, 0.0f);
                TmntPcColorSectionLayout layout{};
                uint32_t candidates = 0;
                const bool found = findTmntPcColorSection(payload.data(), payload.size(),
                                                          400, 400, 2, layout, candidates);
                assert(found);
                assert(candidates == 1);
                assert(layout.placement == placement);
                assert(layout.bytesPerVertex == stride);
                assert(layout.components == stride / 4);
                assert(layout.triangles == 400);
                assert(layout.trailingBytes == 0);
                assert(layout.normalSectionPresent == normals);
                assert(layout.verdict == kColorSectionAccepted);
                // Where the array actually starts, so a later parse knows what to skip.
                assert(floatAt(payload, layout.colorOffset) >= 0.0f);
                assert(floatAt(payload, layout.colorOffset) <= 1.0f);
            }
        }
    }
}

// The array is not free to be anywhere: a record that carries none has to offer no candidate at all,
// for every size of record. If this ever accepts, the checks below are decorative.
void testAColorlessRecordOffersNothing() {
    for (uint32_t vertexCount : {3u, 400u}) {
        const std::vector<uint8_t> payload = recordFor(vertexCount, kBefore, 12, false, false, 0.0f);
        for (uint32_t placement : {kBefore, kGroups, kTail}) {
            for (uint32_t stride : TmntPcColorSectionLayout::kStrides) {
                TmntPcColorSectionLayout layout{};
                assert(!probeTmntPcColorSection(payload.data(), payload.size(), vertexCount,
                                                vertexCount, 2, stride, placement, layout));
                assert(layout.verdict != kColorSectionAccepted);
            }
        }
    }
}

// The bytes between the sections are where a wrong placement would put the array, and in this format
// some of them are in [0,1] by nature — a UV set is. So the probe cannot promise that a record has one
// reading; what it promises is that the *true* reading is refused when its own contents are not tints.
// Here the array holds coordinates: the structure still lines up, and only the component check says no.
// That is also the limit of the method, stated in a test: uniqueness across candidates is something the
// archive's own agreement over thousands of records has to establish, not this file.
void testAnArrayOfCoordinatesIsRefusedAtItsOwnPlace() {
    for (uint32_t placement : {kBefore, kGroups, kTail}) {
        const std::vector<uint8_t> payload = recordFor(400, placement, 12, true, false, 12.5f);
        TmntPcColorSectionLayout layout{};
        assert(!probeTmntPcColorSection(payload.data(), payload.size(), 400, 400, 2, 12,
                                        placement, layout));
        assert(layout.structureFits);  // the offsets are fine; the numbers are not
        assert(layout.verdict == kColorSectionColorsOutOfRange);
    }
}

// One float short and the array no longer ends where the payload does: the candidate a reader trusting
// the header alone would have taken has to fail on size, not on luck.
void testTruncatingTheArrayBreaksTheFit() {
    for (uint32_t stride : TmntPcColorSectionLayout::kStrides) {
        std::vector<uint8_t> payload = recordFor(400, kTail, stride, true, false, 0.0f);
        payload.resize(payload.size() - 4);
        TmntPcColorSectionLayout layout{};
        assert(!probeTmntPcColorSection(payload.data(), payload.size(), 400, 400, 2, stride, kTail, layout));
        assert(layout.verdict == kColorSectionTrailingBytes ||
               layout.verdict == kColorSectionBodyOutOfBounds);
    }
}

// Placement has to be decided by the record's structure, not assumed from the candidate list. Here the
// array is the last thing in the body, which is the one arrangement an in-body reading cannot imitate:
// sliding the array in front of the group table moves the group table into data that is not a group
// table. So exactly one candidate survives, and it is the tail — and a tail the wrong width is refused
// on size rather than on luck.
void testAnArrayAfterTheFaceTableIsLocatedByStructure() {
    std::vector<uint8_t> payload = recordFor(400, kBefore, 12, false, false, 0.0f);  // no array
    const uint32_t stride = 12;
    for (uint32_t i = 0; i < 400u * stride / 4; ++i) putFloat(payload, 0.25f);        // array appended
    TmntPcColorSectionLayout layout{};
    uint32_t candidates = 0;
    assert(findTmntPcColorSection(payload.data(), payload.size(), 400, 400, 2, layout, candidates));
    assert(candidates == 1);
    assert(layout.placement == kTail);
    assert(layout.bytesPerVertex == stride);
    assert(layout.colorOffset == payload.size() - 400u * stride);
    // The same bytes read as float4 would overrun what is left, so the second width is refused.
    TmntPcColorSectionLayout wide{};
    assert(!probeTmntPcColorSection(payload.data(), payload.size(), 400, 400, 2, 16, kTail, wide));
    assert(wide.verdict == kColorSectionTrailingBytes || wide.verdict == kColorSectionBodyOutOfBounds);
    // And an in-body candidate at this size is refused by the structure it would put off place.
    for (uint32_t placement : {kBefore, kGroups}) {
        TmntPcColorSectionLayout inside{};
        assert(!probeTmntPcColorSection(payload.data(), payload.size(), 400, 400, 2, 12,
                                        placement, inside));
    }
}

// The rule that keeps this a measurement is that a tie is reported as a tie. Several readings of one
// record are consistent at once when the record happens to hold a second valid group table and face table
// exactly an array's width further on — which is what this hand-written payload arranges, because no
// generator produces two valid tables by accident and the refusal is only a real guard if something can
// reach it. All three placements fit it, so the *stride* is the only thing this record decides, and
// `find` has to report the tie rather than take whichever candidate it tried first: a census over one
// record like this would be a coin toss, and a census over a thousand that all land the same way is
// evidence. The widths are still refused on size, which is the part the record can settle alone.
void testTwoPlacementsThatBothFitAreNotPicked() {
    std::vector<uint8_t> out;
    const uint32_t header[10] = {1, 13, 2, 4, 2, 2, 1, 0, 1, 0};  // two vertices, no UVs, one group
    for (uint32_t value : header) put32(out, value);
    put32(out, 0);                                        // no normal section
    for (unsigned i = 0; i < 2u * 3; ++i) putFloat(out, 0.25f);  // positions, and the tail candidate's colours
    put32(out, 1); put32(out, 0);                         // group table
    for (unsigned i = 0; i < 8; ++i) put16(out, 1);       // face table
    put32(out, 1); put32(out, 0);                         // a second copy of both, an array's width on
    for (unsigned i = 0; i < 8; ++i) put16(out, 0);
    assert(out.size() == 116);
    TmntPcColorSectionLayout before{};
    TmntPcColorSectionLayout tail{};
    assert(probeTmntPcColorSection(out.data(), out.size(), 2, 0, 1, 12, kBefore, before));
    assert(probeTmntPcColorSection(out.data(), out.size(), 2, 0, 1, 12, kTail, tail));
    TmntPcColorSectionLayout picked{};
    uint32_t candidates = 0;
    assert(!findTmntPcColorSection(out.data(), out.size(), 2, 0, 1, picked, candidates));
    assert(candidates == 3);  // before positions, before groups, and in the tail all fit
    assert(picked.placement == TmntPcColorSectionLayout::kPlacementCount);  // nothing was chosen
}

// A record whose declared counts cannot be probed at all has to say so rather than agree with a
// candidate: groupCount 0 leaves no face table to check the reading against, and a width no colour
// container could hold is refused rather than guessed at.
void testAnUnprobeableRecordIsNotAnAnswer() {
    const std::vector<uint8_t> payload = recordFor(400, kBefore, 12, true, false, 0.0f);
    TmntPcColorSectionLayout layout{};
    assert(!probeTmntPcColorSection(payload.data(), payload.size(), 400, 400, 0, 12, kBefore, layout));
    assert(layout.verdict == kColorSectionNotProbeable);
    assert(!probeTmntPcColorSection(payload.data(), payload.size(), 0, 400, 2, 12, kBefore, layout));
    assert(layout.verdict == kColorSectionNotProbeable);
    assert(!probeTmntPcColorSection(payload.data(), payload.size(), 400, 400, 2, 8, kBefore, layout));
    assert(layout.verdict == kColorSectionNotProbeable);
    assert(!probeTmntPcColorSection(payload.data(), payload.size() / 4, 400, 400, 2, 12, kBefore, layout));
    assert(layout.verdict == kColorSectionBodyOutOfBounds);
}

} // namespace

int main() {
    testFindsTheOneLayoutThatWasWritten();
    testAColorlessRecordOffersNothing();
    testAnArrayOfCoordinatesIsRefusedAtItsOwnPlace();
    testTruncatingTheArrayBreaksTheFit();
    testAnArrayAfterTheFaceTableIsLocatedByStructure();
    testTwoPlacementsThatBothFitAreNotPicked();
    testAnUnprobeableRecordIsNotAnAnswer();
    std::cout << "TMNT PC colour-section probe tests passed\n";
}
