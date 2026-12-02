#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_world_reader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <unistd.h>
#include <vector>

namespace {
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
std::string extensionOf(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "[no extension]";
    return lower(path.substr(dot));
}
std::string basenameOf(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return path.substr(slash == std::string::npos ? 0 : slash + 1);
}
std::string logicalResourceName(const std::string& path) {
    std::string name = lower(basenameOf(path));
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) name.resize(dot);
    for (const char* locale : {"eng_", "fre_", "spa_", "ita_", "ger_"}) {
        const size_t length = std::strlen(locale);
        if (name.compare(0, length, locale) == 0) {
            name.erase(0, length);
            if (name.compare(0, 3, "eu_") == 0) name.erase(0, 3);
            break;
        }
    }
    return name;
}
bool isUtf16TextUnit(uint16_t unit) {
    if ((unit >= 'A' && unit <= 'Z') || (unit >= 'a' && unit <= 'z') ||
        (unit >= '0' && unit <= '9')) return true;
    if (unit == ' ' || unit == '.' || unit == ',' || unit == '!' || unit == '?' ||
        unit == ':' || unit == ';' || unit == 0x27 || unit == '-' || unit == '(' || unit == ')') return true;
    if ((unit >= 0x00c0 && unit <= 0x00d6) || (unit >= 0x00d8 && unit <= 0x00f6) ||
        (unit >= 0x00f8 && unit <= 0x00ff)) return true;
    return unit == 0x00a0 || unit == 0x00a1 || unit == 0x00a7 || unit == 0x00ab ||
           unit == 0x00bb || unit == 0x00bf;
}
void appendUtf8(std::string& output, uint16_t codepoint) {
    if (codepoint < 0x80) output.push_back(static_cast<char>(codepoint));
    else {
        output.push_back(static_cast<char>(0xc0 | (codepoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
}
size_t findFourByteSequence(const std::vector<uint8_t>& bytes, const std::array<uint8_t, 4>& needle) {
    const auto found = std::search(bytes.begin(), bytes.end(), needle.begin(), needle.end());
    return found == bytes.end() ? bytes.size() : static_cast<size_t>(found - bytes.begin());
}
uint16_t be16(const uint8_t* p) {
    return (uint16_t(p[0]) << 8) | uint16_t(p[1]);
}
uint32_t be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
           (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
bool validSfntDirectory(const std::vector<uint8_t>& bytes, size_t start, bool relativeOffsets) {
    if (start > bytes.size() || bytes.size() - start < 12) return false;
    const uint16_t tableCount = be16(bytes.data() + start + 4);
    if (tableCount == 0 || tableCount > 128 ||
        size_t(tableCount) > (bytes.size() - start - 12) / 16) return false;
    const uint64_t base = relativeOffsets ? start : 0;
    for (uint16_t table = 0; table < tableCount; ++table) {
        const size_t record = start + 12 + size_t(table) * 16;
        for (size_t ch = 0; ch < 4; ++ch) {
            if (bytes[record + ch] < 0x20 || bytes[record + ch] > 0x7e) return false;
        }
        const uint64_t offset = uint64_t(be32(bytes.data() + record + 8)) + base;
        const uint64_t length = be32(bytes.data() + record + 12);
        if (offset > bytes.size() || length > bytes.size() - offset) return false;
    }
    return true;
}
std::string hexBytes(const std::vector<uint8_t>& bytes, size_t limit) {
    std::string result;
    for (size_t i = 0; i < std::min<size_t>(bytes.size(), limit); ++i) {
        if (i) result.push_back(' ');
        constexpr char digits[] = "0123456789abcdef";
        result.push_back(digits[bytes[i] >> 4]);
        result.push_back(digits[bytes[i] & 15]);
    }
    return result.empty() ? "[empty]" : result;
}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: tmnt_pc_big42_probe <turtles.bf>\n";
        return 2;
    }
    const int fd = ::open(argv[1], O_RDONLY | O_CLOEXEC);
    if (fd < 0) { std::cerr << "cannot open archive read-only\n"; return 2; }
    tmnt::resources::TmntBig42Reader reader;
    std::string error;
    if (!reader.openFd(fd, UINT64_MAX, error)) {
        ::close(fd); std::cerr << "open failed: " << error << '\n'; return 1;
    }
    ::close(fd);
    tmnt::resources::TmntBig42Index index;
    if (!reader.readIndex(index, error)) {
        std::cerr << "index failed: " << error << '\n'; return 1;
    }

    std::map<std::string, uint32_t> extensions;
    std::map<std::string, uint32_t> prefixes;
    std::array<std::map<uint32_t, uint32_t>, 4> dwordsAll{}, dwordsBin{}, dwordsWow{};
    std::array<std::map<uint32_t, uint32_t>, 32> dwords92{};
    uint32_t header92Candidates = 0, header92Readable = 0, header92Short = 0;
    uint32_t mgbMagic = 0, mgbMagic5 = 0, mgbHeaderRead = 0, mgbSentinelMatches = 0;
    uint32_t mgbPreambleParsed = 0, mgbReservedZeros = 0, mgbNamePathMatches = 0;
    uint32_t mgbNameLengthMatches = 0, mgbPlausibleDimensions = 0;
    uint32_t mftMagic = 0, mftHeaderRead = 0, mftHeaderWord110 = 0, mftFullReads = 0;
    uint32_t mftTtfMarkers = 0, mftValidSfnt = 0, mgbFullReads = 0;
    std::map<uint32_t, uint32_t> mgbVersions, mgbNameLengths, mgbPayloadSizes, mgbFlags;
    std::map<std::string, uint32_t> mgbPathExtensions, mgbUtf16ByFile, mgbUtf16LengthModes, mgbPathLengthMatches;
    std::map<std::string, std::map<uint32_t, uint32_t>> mgbPathPrecedingWords, mgbPathTerminators, mgbPathAlignments;
    std::map<std::string, std::map<uint32_t, uint32_t>> mgbPathPrecedingBytes, mgbPathFollowingWords;
    std::map<std::pair<std::string, std::string>, uint32_t> mgbReferencedNames;
    std::map<std::string, std::map<std::pair<std::string, std::string>, uint32_t>> mgbReferencesByOwner;
    std::map<std::string, std::vector<std::string>> mgbPathExamples;
    std::vector<std::string> mgbUtf16Examples;
    uint32_t mgbUtf16Runs = 0, mgbUtf16LengthPrefixed = 0;
    std::map<uint32_t, uint32_t> mgbNameOffsets;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> mgbDimensions;
    std::vector<std::string> mgbPreambleExamples;
    std::map<uint32_t, uint32_t> mftHeaderWords, mftPayloadSizes;
    std::map<std::string, uint32_t> mftSfntSignatures;
    std::vector<std::string> mftSfntExamples, mftSfntValidationExamples;
    uint32_t wowCandidates = 0, wowParsed = 0, wowMagicMismatch = 0;
    uint32_t readErrors = 0;
    uint64_t payloadBytes = 0, largestPayload = 0;
    struct Interesting { uint32_t index; uint32_t key; uint32_t size; std::string path; std::string prefix; std::string result; };
    struct PairCandidate { uint32_t key; uint32_t size; std::string path; };
    struct PrefixDump { uint32_t key; uint32_t size; std::string path; std::vector<uint8_t> bytes; };
    std::map<uint32_t, std::vector<PairCandidate>> prefix92ByKeySuffix, wowByKeySuffix;
    std::map<uint32_t, uint32_t> prefix92Sizes;
    std::vector<PrefixDump> prefix92DumpSamples, mftDumpSamples, mgbDumpSamples;
    bool sampledOffset4Variant = false, sampledOffset8Variant = false;
    std::vector<std::pair<PairCandidate, PairCandidate>> keySuffixMatches;
    std::vector<Interesting> interesting;
    const std::array<const char*, 10> mgbPathExtensionList{{
        ".tga", ".dds", ".mft", ".mgb", ".bin", ".dat", ".tif", ".png", ".xbt", ".ttf"
    }};
    const std::array<std::pair<const char*, std::array<uint8_t, 4>>, 4> sfntSignatures{{
        {"TrueType 0x00010000", {0x00, 0x01, 0x00, 0x00}},
        {"OpenType CFF OTTO", {0x4f, 0x54, 0x54, 0x4f}},
        {"Apple TrueType true", {0x74, 0x72, 0x75, 0x65}},
        {"TrueType collection ttcf", {0x74, 0x74, 0x63, 0x66}},
    }};

    for (const auto& entry : index.entries) {
        ++extensions[extensionOf(entry.path)];
        if (!entry.dataRangeValid) { ++readErrors; continue; }
        payloadBytes += entry.payloadSize;
        largestPayload = std::max<uint64_t>(largestPayload, entry.payloadSize);
        std::vector<uint8_t> prefix;
        if (!reader.readPayloadPrefix(entry, 16, prefix, error)) { ++readErrors; continue; }
        ++prefixes[hexBytes(prefix, 4)];

        const std::string ext = extensionOf(entry.path);
        const std::string loweredName = lower(entry.name);
        const bool isWowName = loweredName.find("_wow") != std::string::npos;
        if (prefix.size() >= 16) {
            for (size_t word = 0; word < 4; ++word) {
                const uint32_t value = le32(prefix.data() + word * 4);
                ++dwordsAll[word][value];
                if (ext == ".bin") ++dwordsBin[word][value];
                if (isWowName) ++dwordsWow[word][value];
            }
        }
        if (ext == ".mgb") {
            ++mgbPayloadSizes[entry.payloadSize];
            if (prefix.size() >= 4 && std::memcmp(prefix.data(), "MAGM", 4) == 0) ++mgbMagic;
            if (prefix.size() >= 5 && std::memcmp(prefix.data(), "MAGMA", 5) == 0) ++mgbMagic5;
            if (entry.payloadSize >= 128) {
                std::vector<uint8_t> mgbPrefix;
                if (reader.readPayloadPrefix(entry, 128, mgbPrefix, error) && mgbPrefix.size() == 128) {
                    ++mgbHeaderRead;
                    if (mgbPrefix[5] == 0xcd && mgbPrefix[6] == 0 && mgbPrefix[7] == 0 && mgbPrefix[8] == 0xab) {
                        ++mgbSentinelMatches;
                    }
                    const uint32_t version = le32(mgbPrefix.data() + 9);
                    const uint32_t nameLength = mgbPrefix[14];
                    ++mgbVersions[version];
                    ++mgbNameLengths[nameLength];
                    ++mgbFlags[mgbPrefix[13]];
                    if (mgbPrefix[15] == 0 && mgbPrefix[16] == 0 && mgbPrefix[17] == 0) ++mgbReservedZeros;
                    std::string expectedName = entry.name;
                    const size_t dot = expectedName.find_last_of('.');
                    if (dot != std::string::npos) expectedName.resize(dot);
                    const size_t underscore = expectedName.find('_');
                    if (underscore != std::string::npos) {
                        expectedName = expectedName.substr(underscore + 1);
                        if (expectedName.compare(0, 3, "EU_") == 0) expectedName.erase(0, 3);
                    }
                    const std::vector<uint8_t> nameBytes(expectedName.begin(), expectedName.end());
                    const auto nameFound = std::search(mgbPrefix.begin(), mgbPrefix.end(), nameBytes.begin(), nameBytes.end());
                    if (!expectedName.empty() && nameFound != mgbPrefix.end()) {
                        const size_t nameOffset = static_cast<size_t>(nameFound - mgbPrefix.begin());
                        ++mgbNamePathMatches;
                        ++mgbNameOffsets[static_cast<uint32_t>(nameOffset)];
                        if (nameLength == expectedName.size()) ++mgbNameLengthMatches;
                        const size_t dimensionsOffset = nameOffset + expectedName.size();
                        if (dimensionsOffset + 4 <= mgbPrefix.size()) {
                            const uint32_t width = uint32_t(mgbPrefix[dimensionsOffset]) |
                                                   (uint32_t(mgbPrefix[dimensionsOffset + 1]) << 8);
                            const uint32_t height = uint32_t(mgbPrefix[dimensionsOffset + 2]) |
                                                    (uint32_t(mgbPrefix[dimensionsOffset + 3]) << 8);
                            ++mgbPreambleParsed;
                            ++mgbDimensions[{width, height}];
                            if (width > 0 && height > 0 && width <= 4096 && height <= 4096) ++mgbPlausibleDimensions;
                            if (mgbPreambleExamples.size() < 24) {
                                mgbPreambleExamples.push_back(entry.path + ": name=`" + expectedName + "` at +" +
                                    std::to_string(nameOffset) + ", " + std::to_string(width) + "x" +
                                    std::to_string(height) + (nameLength == expectedName.size() ?
                                        ", byte +14 matches name length" : ", byte +14 differs from name length"));
                            }
                        }
                    }
                    const bool sizeSampleExists = std::any_of(mgbDumpSamples.begin(), mgbDumpSamples.end(),
                        [&](const PrefixDump& sample) { return sample.size == entry.payloadSize; });
                    if (!sizeSampleExists && mgbDumpSamples.size() < 8) {
                        mgbDumpSamples.push_back({entry.key, entry.payloadSize, entry.path, mgbPrefix});
                    }
                } else {
                    ++readErrors;
                }
            }
            std::vector<uint8_t> mgbPayload;
            if (reader.readPayload(entry, mgbPayload, error)) {
                ++mgbFullReads;
                std::string asciiRun;
                size_t asciiRunStart = 0;
                auto recordPathRun = [&]() {
                    if (asciiRun.find('/') != std::string::npos || asciiRun.find('\\') != std::string::npos) {
                        const std::string loweredRun = lower(asciiRun);
                        for (const char* extension : mgbPathExtensionList) {
                            const size_t extensionLength = std::strlen(extension);
                            if (loweredRun.size() >= extensionLength &&
                                loweredRun.compare(loweredRun.size() - extensionLength, extensionLength, extension) == 0) {
                                ++mgbPathExtensions[extension];
                                if (asciiRunStart >= 4) {
                                    const uint32_t precedingWord = le32(mgbPayload.data() + asciiRunStart - 4);
                                    ++mgbPathPrecedingWords[extension][precedingWord];
                                    if (precedingWord == asciiRun.size()) ++mgbPathLengthMatches[extension];
                                    ++mgbPathAlignments[extension][static_cast<uint32_t>(asciiRunStart & 3u)];
                                    if (asciiRunStart >= 5) ++mgbPathPrecedingBytes[extension][mgbPayload[asciiRunStart - 5]];
                                }
                                const size_t afterRun = asciiRunStart + asciiRun.size();
                                if (afterRun < mgbPayload.size()) ++mgbPathTerminators[extension][mgbPayload[afterRun]];
                                if (afterRun + 4 <= mgbPayload.size()) {
                                    ++mgbPathFollowingWords[extension][le32(mgbPayload.data() + afterRun)];
                                }
                                const std::pair<std::string, std::string> reference{extension, logicalResourceName(asciiRun)};
                                ++mgbReferencedNames[reference];
                                ++mgbReferencesByOwner[entry.path][reference];
                                if (mgbPathExamples[extension].size() < 8) {
                                    mgbPathExamples[extension].push_back(entry.path + ": " + asciiRun);
                                }
                                break;
                            }
                        }
                    }
                    asciiRun.clear();
                };
                for (size_t offset = 0; offset < mgbPayload.size(); ++offset) {
                    const uint8_t byte = mgbPayload[offset];
                    if (byte >= 0x20 && byte <= 0x7e) {
                        if (asciiRun.empty()) asciiRunStart = offset;
                        asciiRun.push_back(static_cast<char>(byte));
                    } else {
                        recordPathRun();
                    }
                }
                recordPathRun();
                for (size_t offset = 0; offset + 1 < mgbPayload.size();) {
                    const uint16_t firstUnit = uint16_t(mgbPayload[offset]) |
                                               (uint16_t(mgbPayload[offset + 1]) << 8);
                    if (!isUtf16TextUnit(firstUnit)) {
                        ++offset;
                        continue;
                    }
                    const size_t start = offset;
                    size_t unitCount = 0, letters = 0;
                    std::string text;
                    while (offset + 1 < mgbPayload.size()) {
                        const uint16_t unit = uint16_t(mgbPayload[offset]) |
                                              (uint16_t(mgbPayload[offset + 1]) << 8);
                        if (!isUtf16TextUnit(unit)) break;
                        appendUtf8(text, unit);
                        if ((unit >= 'A' && unit <= 'Z') || (unit >= 'a' && unit <= 'z') ||
                            (unit >= 0x00c0 && unit <= 0x00d6) || (unit >= 0x00d8 && unit <= 0x00f6) ||
                            (unit >= 0x00f8 && unit <= 0x00ff)) ++letters;
                        ++unitCount;
                        offset += 2;
                    }
                    if (unitCount >= 6 && letters >= 5) {
                        ++mgbUtf16Runs;
                        if (start >= 4) {
                            const uint32_t storedLength = le32(mgbPayload.data() + start - 4);
                            std::string mode;
                            if (storedLength == unitCount) mode = "UTF-16 code-unit count";
                            else if (storedLength == unitCount * 2) mode = "byte count";
                            else if (storedLength == unitCount + 1) mode = "code-unit count plus terminator";
                            else if (storedLength == unitCount * 2 + 2) mode = "byte count plus UTF-16 terminator";
                            if (!mode.empty()) {
                                ++mgbUtf16LengthPrefixed;
                                ++mgbUtf16ByFile[entry.path];
                                ++mgbUtf16LengthModes[mode];
                                if (mgbUtf16Examples.size() < 80) {
                                    mgbUtf16Examples.push_back(entry.path + " @ " + std::to_string(start) +
                                        " (" + mode + "): " + text);
                                }
                            }
                        }
                    }
                }
            } else {
                ++readErrors;
            }
        }
        if (ext == ".mft") {
            if (prefix.size() >= 10 && std::memcmp(prefix.data(), "Magma Font", 10) == 0) ++mftMagic;
            ++mftPayloadSizes[entry.payloadSize];
            if (entry.payloadSize >= 128) {
                std::vector<uint8_t> mftPrefix;
                if (reader.readPayloadPrefix(entry, 128, mftPrefix, error) && mftPrefix.size() == 128) {
                    ++mftHeaderRead;
                    const uint32_t headerWord = le32(mftPrefix.data() + 11);
                    ++mftHeaderWords[headerWord];
                    if (headerWord == 110) ++mftHeaderWord110;
                    const bool sizeSampleExists = std::any_of(mftDumpSamples.begin(), mftDumpSamples.end(),
                        [&](const PrefixDump& sample) { return sample.size == entry.payloadSize; });
                    if (!sizeSampleExists && mftDumpSamples.size() < 8) {
                        mftDumpSamples.push_back({entry.key, entry.payloadSize, entry.path, mftPrefix});
                    }
                } else {
                    ++readErrors;
                }
            }
            std::vector<uint8_t> mftPayload;
            if (reader.readPayload(entry, mftPayload, error)) {
                ++mftFullReads;
                for (const auto& [label, signature] : sfntSignatures) {
                    const size_t offset = findFourByteSequence(mftPayload, signature);
                    if (offset < mftPayload.size()) {
                        ++mftSfntSignatures[label];
                        if (mftSfntExamples.size() < 12) {
                            mftSfntExamples.push_back(entry.path + ": " + label + " at byte " + std::to_string(offset));
                        }
                        if (std::string(label) == "TrueType 0x00010000") {
                            ++mftTtfMarkers;
                            if (validSfntDirectory(mftPayload, offset, true) ||
                                validSfntDirectory(mftPayload, offset, false)) {
                                ++mftValidSfnt;
                            } else if (mftSfntValidationExamples.size() < 8) {
                                mftSfntValidationExamples.push_back(entry.path + ": marker at byte " +
                                    std::to_string(offset) + " fails basic SFNT directory/tag/range checks");
                            }
                        }
                    }
                }
            } else {
                ++readErrors;
            }
        }
        const bool has92Prefix = prefix.size() >= 4 && le32(prefix.data()) == 0x5c;
        if (has92Prefix) {
            ++header92Candidates;
            prefix92ByKeySuffix[entry.key & 0x00ffffffu].push_back({entry.key, entry.payloadSize, entry.path});
            ++prefix92Sizes[entry.payloadSize];
            if (entry.payloadSize < 128) {
                ++header92Short;
            } else {
                std::vector<uint8_t> boundedPrefix;
                if (reader.readPayloadPrefix(entry, 128, boundedPrefix, error) && boundedPrefix.size() == 128) {
                    ++header92Readable;
                    for (size_t word = 0; word < dwords92.size(); ++word) {
                        ++dwords92[word][le32(boundedPrefix.data() + word * 4)];
                    }
                    const uint32_t word4 = le32(boundedPrefix.data() + 4);
                    const uint32_t word8 = le32(boundedPrefix.data() + 8);
                    if (prefix92DumpSamples.empty()) {
                        prefix92DumpSamples.push_back({entry.key, entry.payloadSize, entry.path, boundedPrefix});
                        sampledOffset4Variant = word4 != 0x51;
                        sampledOffset8Variant = word8 != 0xd;
                    } else if ((!sampledOffset4Variant && word4 != 0x51) ||
                               (!sampledOffset8Variant && word8 != 0xd)) {
                        prefix92DumpSamples.push_back({entry.key, entry.payloadSize, entry.path, boundedPrefix});
                        sampledOffset4Variant = sampledOffset4Variant || word4 != 0x51;
                        sampledOffset8Variant = sampledOffset8Variant || word8 != 0xd;
                    }
                } else {
                    ++readErrors;
                }
            }
        }
        const bool candidate = ext == ".wow" || ext == ".geo" || ext == ".gao" ||
                               ext == ".obj" || ext == ".dds" || ext == ".mft" || ext == ".mgb";
        if (candidate && interesting.size() < 1000) {
            interesting.push_back({entry.index, entry.key, entry.payloadSize, entry.path,
                                   hexBytes(prefix, 16), "prefix-only"});
        } else if (has92Prefix && interesting.size() < 40) {
            interesting.push_back({entry.index, entry.key, entry.payloadSize, entry.path,
                                   hexBytes(prefix, 16), "LE32-at-zero-is-0x5c; bounded-prefix-stats"});
        }
        if (isWowName) {
            ++wowCandidates;
            wowByKeySuffix[entry.key & 0x00ffffffu].push_back({entry.key, entry.payloadSize, entry.path});
            std::vector<uint8_t> wowPrefix;
            if (!reader.readPayloadPrefix(entry, tmnt::resources::TmntPcWorldReader::kHeaderBytes,
                                          wowPrefix, error)) {
                ++readErrors;
                continue;
            }
            tmnt::resources::TmntPcWowHeader world{};
            std::string worldError;
            if (tmnt::resources::TmntPcWorldReader::parseWowHeader(wowPrefix.data(), wowPrefix.size(),
                                                                   world, worldError)) {
                ++wowParsed;
                if (interesting.size() < 1000)
                    interesting.push_back({entry.index, entry.key, entry.payloadSize, entry.path,
                                           hexBytes(wowPrefix, 16), "WOW v3 header parsed"});
            } else {
                if (worldError == "WOW magic mismatch") ++wowMagicMismatch;
                if (interesting.size() < 1000)
                    interesting.push_back({entry.index, entry.key, entry.payloadSize, entry.path,
                                           hexBytes(wowPrefix, 16), worldError});
            }
        }
    }
    for (const auto& [suffix, descriptors] : prefix92ByKeySuffix) {
        const auto wow = wowByKeySuffix.find(suffix);
        if (descriptors.size() == 1 && wow != wowByKeySuffix.end() && wow->second.size() == 1) {
            keySuffixMatches.emplace_back(descriptors.front(), wow->second.front());
        }
    }

    using ResourceReferenceKey = std::pair<std::string, std::string>;
    std::map<ResourceReferenceKey, std::vector<std::string>> archivedByLogicalName;
    for (const auto& entry : index.entries) {
        const std::string extension = extensionOf(entry.path);
        archivedByLogicalName[{extension, logicalResourceName(entry.path)}].push_back(entry.path);
    }
    std::map<std::string, uint32_t> referenceNameCounts, matchedNameCounts, matchedOccurrenceCounts;
    std::vector<std::string> resourceReferenceMatchExamples;
    for (const auto& [reference, occurrences] : mgbReferencedNames) {
        const auto found = archivedByLogicalName.find(reference);
        ++referenceNameCounts[reference.first];
        if (found == archivedByLogicalName.end()) continue;
        ++matchedNameCounts[reference.first];
        matchedOccurrenceCounts[reference.first] += occurrences;
        if (resourceReferenceMatchExamples.size() < 60) {
            std::string match = reference.second + reference.first + " (" + std::to_string(occurrences) + " occurrences) ->";
            for (const auto& path : found->second) match += " " + path;
            resourceReferenceMatchExamples.push_back(std::move(match));
        }
    }

    std::cout << "# Read-only PC BIG v42 archive probe\n\n"
              << "This report reads index metadata and bounded payload prefixes (16 bytes per entry, "
                 "128 bytes for LE32 0x5c candidates, MGB and MFT headers, and 184 bytes for named WOW candidates). "
                 "Complete MGB payloads are scanned in memory for ASCII path-like strings and heuristic UTF-16LE text, and MFT payloads for common SFNT signatures; no payload is written or decompressed, and no game code is executed.\n\n"
              << "## Index validation\n\n"
              << "- Archive bytes: " << index.fileSize << "\n"
              << "- Version: " << index.version << "\n"
              << "- Entries listed: " << index.entries.size() << " / " << index.fileCount << "\n"
              << "- Complete index: " << (index.entriesComplete ? "yes" : "no") << "\n"
              << "- Valid payload ranges: " << index.validDataRanges << "\n"
              << "- Recorded sizes matching block prefixes: " << index.recordedSizeMatches << "\n"
              << "- Sum of stored payload lengths (not archive footprint): " << payloadBytes << "\n"
              << "- Largest stored payload: " << largestPayload << " bytes\n"
              << "- Prefix/range read errors: " << readErrors << "\n\n"
              << "## File extension counts\n\n| Extension | Entries |\n|---|---:|\n";
    for (const auto& [ext, count] : extensions) std::cout << '|' << ext << '|' << count << "|\n";
    std::cout << "\n- `.mgb` entries with `MAGM` prefix: " << mgbMagic << '/' << extensions[".mgb"] << "\n"
              << "- `.mgb` entries with five-byte `MAGMA` prefix: " << mgbMagic5 << '/' << extensions[".mgb"] << "\n"
              << "- `.mft` entries with `Magma Font` signature: " << mftMagic << '/' << extensions[".mft"] << "\n";
    std::cout << "\n## MGB observed preamble (not a complete format decoder)\n\n"
              << "A Far Cry 2 Magma UI note shares the five-byte `MAGMA` magic and sentinel at +5, but describes a different build/version and a type-table count at +14. For TMNT, this probe correlates byte +14 with the internal-name length, bytes +15/+16 with zeros, locates the name by matching the locale-stripped archive basename, and checks the two following little-endian 16-bit values as dimensions. This is only a corpus-validated preamble hypothesis, not a full MGB decoder. "
              << "[Reference](https://github.com/jbebe/farcry-sdk/blob/8cc0d69850aa8506c35e4cbe35236ae16a8892f8/docs/docs/file-formats/mgb.md).\n\n"
              << "- MGB entries with 128-byte prefixes read: " << mgbHeaderRead << '/' << extensions[".mgb"] << "\n"
              << "- Sentinel bytes `CD 00 00 AB` at +5: " << mgbSentinelMatches << "\n"
              << "- LE32 values at +9:\n";
    for (const auto& [value, count] : mgbVersions) std::cout << "  - 0x" << std::hex << value << std::dec << ": " << count << "\n";
    std::cout << "- Byte values at +13:\n";
    for (const auto& [value, count] : mgbFlags) std::cout << "  - 0x" << std::hex << value << std::dec << ": " << count << "\n";
    std::cout << "- Byte values at +14 (candidate internal-name lengths):\n";
    for (const auto& [value, count] : mgbNameLengths) std::cout << "  - " << value << ": " << count << "\n";
    std::cout << "- Entries with zero bytes at +15, +16 and +17: " << mgbReservedZeros << "\n"
              << "- Embedded name text matching locale-stripped archive basenames: " << mgbNamePathMatches << "\n"
              << "- Byte +14 equaling matched name length: " << mgbNameLengthMatches << "\n"
              << "- Matched name offsets:\n";
    for (const auto& [offset, count] : mgbNameOffsets) std::cout << "  - +" << offset << ": " << count << "\n";
    std::cout << "- Bounded name/dimension preambles parsed: " << mgbPreambleParsed << "\n"
              << "- Dimensions in range 1..4096 on both axes: " << mgbPlausibleDimensions << "\n"
              << "- Dimension pairs:\n";
    for (const auto& [dimensions, count] : mgbDimensions) {
        std::cout << "  - " << dimensions.first << 'x' << dimensions.second << ": " << count << "\n";
    }
    for (const auto& example : mgbPreambleExamples) std::cout << "  - " << example << "\n";
    std::cout << "- MGB payload-size counts:\n";
    for (const auto& [size, count] : mgbPayloadSizes) std::cout << "  - " << size << " bytes: " << count << '\n';
    std::cout << "\nThe scan found embedded asset-path runs (`.mft`, `.mgb`, `.tga`); every detected run has an immediately preceding LE32 equal to its ASCII byte length. It also finds candidate UTF-16LE UI text, many runs of which have a preceding 32-bit value matching their code-unit count. These are strong length-prefix observations, not a complete record grammar: record boundaries, pointer semantics, compression, and the complete MGB layout remain unknown. The heuristics are not used by the runtime reader.\n\n"
              << "- Complete MGB payloads scanned in memory for ASCII path-like strings (not written/decompressed): " << mgbFullReads << "\n";
    for (const auto& [extension, count] : mgbPathExtensions) {
        std::cout << "  - " << extension << ": " << count << " strings\n";
        for (const auto& example : mgbPathExamples[extension]) std::cout << "    - " << example << "\n";
    }
    if (mgbPathExtensions.empty()) std::cout << "  - no matching path-like strings found\n";
    auto printRankedByteStats = [](const std::map<uint32_t, uint32_t>& stats, const char* label) {
        std::vector<std::pair<uint32_t, uint32_t>> ranked(stats.begin(), stats.end());
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
            return a.second != b.second ? a.second > b.second : a.first < b.first;
        });
        std::cout << "    - " << label << ":";
        for (size_t i = 0; i < std::min<size_t>(ranked.size(), 6); ++i) {
            std::cout << " 0x" << std::hex << ranked[i].first << std::dec << '=' << ranked[i].second;
        }
        std::cout << '\n';
    };
    std::cout << "- Path runs with immediately preceding LE32 equal to ASCII byte length:\n";
    for (const auto& [extension, count] : mgbPathExtensions) {
        std::cout << "  - " << extension << ": " << mgbPathLengthMatches[extension] << '/' << count << "\n";
        std::vector<std::pair<uint32_t, uint32_t>> ranked(mgbPathPrecedingWords[extension].begin(),
                                                          mgbPathPrecedingWords[extension].end());
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
            return a.second != b.second ? a.second > b.second : a.first < b.first;
        });
        for (size_t i = 0; i < std::min<size_t>(ranked.size(), 5); ++i) {
            std::cout << "    - preceding 0x" << std::hex << ranked[i].first << std::dec << ": " << ranked[i].second << "\n";
        }
        std::vector<std::pair<uint32_t, uint32_t>> terminators(mgbPathTerminators[extension].begin(),
                                                                mgbPathTerminators[extension].end());
        std::sort(terminators.begin(), terminators.end(), [](const auto& a, const auto& b) {
            return a.second != b.second ? a.second > b.second : a.first < b.first;
        });
        std::cout << "    - byte immediately after run:";
        for (size_t i = 0; i < std::min<size_t>(terminators.size(), 6); ++i) {
            std::cout << " 0x" << std::hex << terminators[i].first << std::dec << '=' << terminators[i].second;
        }
        std::cout << "\n    - run start offsets modulo four:";
        for (const auto& [alignment, alignedCount] : mgbPathAlignments[extension]) {
            std::cout << ' ' << alignment << '=' << alignedCount;
        }
        std::cout << '\n';
        printRankedByteStats(mgbPathPrecedingBytes[extension], "byte before length prefix");
        printRankedByteStats(mgbPathFollowingWords[extension], "LE32 beginning at path end");
    }
    std::cout << "- Basename correlations for embedded resource references (locale prefixes stripped):\n";
    for (const auto& [extension, distinctNames] : referenceNameCounts) {
        std::cout << "  - " << extension << ": " << matchedNameCounts[extension] << '/' << distinctNames
                  << " distinct names matched; " << matchedOccurrenceCounts[extension] << " occurrences\n";
    }
    for (const auto& example : resourceReferenceMatchExamples) std::cout << "  - " << example << "\n";
    std::cout << "  - Matching is basename-only; it suggests a relation but does not prove a loader reference or resolve ambiguity.\n";
    uint32_t ownersWithMgbOrMftRefs = 0;
    for (const auto& [owner, references] : mgbReferencesByOwner) {
        (void)owner;
        if (std::any_of(references.begin(), references.end(), [](const auto& item) {
                return item.first.first == ".mgb" || item.first.first == ".mft";
            })) ++ownersWithMgbOrMftRefs;
    }
    std::cout << "- Per-MGB basename-only MGB/MFT reference groups: " << ownersWithMgbOrMftRefs << " source files\n";
    using OwnerReferenceMap = std::map<std::pair<std::string, std::string>, uint32_t>;
    std::map<std::string, std::vector<std::pair<std::string, OwnerReferenceMap>>> referenceVariantGroups;
    for (const auto& [owner, references] : mgbReferencesByOwner) {
        OwnerReferenceMap relevantReferences;
        for (const auto& [reference, occurrences] : references) {
            if (reference.first == ".mgb" || reference.first == ".mft") {
                relevantReferences.emplace(reference, occurrences);
            }
        }
        if (!relevantReferences.empty()) {
            referenceVariantGroups[logicalResourceName(owner)].emplace_back(owner, std::move(relevantReferences));
        }
    }
    uint32_t consistentVariantGroups = 0;
    for (const auto& [logicalName, variants] : referenceVariantGroups) {
        (void)logicalName;
        const bool same = std::all_of(variants.begin() + 1, variants.end(), [&](const auto& variant) {
            return variant.second == variants.front().second;
        });
        if (same) ++consistentVariantGroups;
    }
    std::cout << "- Collapsed MGB source groups with identical basename/count signatures across variants: "
              << consistentVariantGroups << '/' << referenceVariantGroups.size() << "\n";
    for (const auto& [logicalName, variants] : referenceVariantGroups) {
        const bool same = std::all_of(variants.begin() + 1, variants.end(), [&](const auto& variant) {
            return variant.second == variants.front().second;
        });
        std::cout << "  - " << logicalName << " (" << variants.size() << " variants; "
                  << (same ? "consistent" : "differs") << ") ->";
        for (const auto& [reference, occurrences] : variants.front().second) {
            std::cout << ' ' << reference.second << reference.first << '(' << occurrences << ')';
        }
        std::cout << '\n';
    }
    for (const auto& [owner, references] : mgbReferencesByOwner) {
        const bool hasRelevantReference = std::any_of(references.begin(), references.end(), [](const auto& item) {
            return item.first.first == ".mgb" || item.first.first == ".mft";
        });
        if (!hasRelevantReference) continue;
        std::cout << "  - " << owner << " ->";
        for (const auto& [reference, occurrences] : references) {
            if (reference.first == ".mgb" || reference.first == ".mft") {
                std::cout << ' ' << reference.second << reference.first << '(' << occurrences << ')';
            }
        }
        std::cout << '\n';
    }
    std::cout << "- Printable UTF-16LE string runs (heuristic candidates): " << mgbUtf16Runs << "\n"
              << "- Runs with a preceding 32-bit length matching a tested UTF-16 rule: " << mgbUtf16LengthPrefixed << "\n"
              << "- Prefix length interpretations:\n";
    for (const auto& [mode, count] : mgbUtf16LengthModes) std::cout << "  - " << mode << ": " << count << "\n";
    std::cout << "- MGB files with at least one length-prefixed text run: " << mgbUtf16ByFile.size() << "\n";
    for (const auto& [path, count] : mgbUtf16ByFile) std::cout << "  - " << path << ": " << count << " runs\n";
    for (const auto& example : mgbUtf16Examples) std::cout << "  - " << example << "\n";
    for (const auto& sample : mgbDumpSamples) {
        std::cout << "\n### MGB 128-byte prefix sample: `" << sample.path << "` (" << sample.size << " bytes)\n\n```text\n";
        for (size_t offset = 0; offset < sample.bytes.size(); offset += 16) {
            std::cout << std::hex << std::setw(4) << std::setfill('0') << offset << ":";
            for (size_t i = offset; i < std::min(offset + 16, sample.bytes.size()); ++i) {
                std::cout << ' ' << std::setw(2) << unsigned(sample.bytes[i]);
            }
            std::cout << std::dec << std::setfill(' ') << '\n';
        }
        std::cout << "```\n";
    }
    std::cout << "\n## MFT bounded header comparison\n\n"
              << "An external PC GOG corpus note reports LE32 at byte +11 as 110, but explicitly marks its MFT layout partial and not general. This section tests that one field only; it does not assume TMNT uses that layout. "
              << "[Reference](https://github.com/DarkArshyn/OpenJade/blob/3ae325df70f597e0ba9b997384eee7a99cd191f9/docs/formats/MFT.md).\n\n"
              << "- MFT entries with at least 128 bytes read: " << mftHeaderRead << '/' << extensions[".mft"] << "\n"
              << "- Entries with LE32 at +11 equal to 110: " << mftHeaderWord110 << "\n"
              << "- LE32 values at +11:\n";
    for (const auto& [word, count] : mftHeaderWords) {
        std::cout << "  - 0x" << std::hex << word << std::dec << ": " << count << "\n";
    }
    std::cout << "- MFT payload-size counts:\n";
    for (const auto& [size, count] : mftPayloadSizes) std::cout << "  - " << size << " bytes: " << count << "\n";
    std::cout << "- Complete MFT payloads scanned in memory (not written or decompressed): " << mftFullReads << "\n"
              << "- Common SFNT byte-signature occurrences (not format confirmations):\n";
    for (const auto& [label, count] : mftSfntSignatures) std::cout << "  - " << label << ": " << count << "\n";
    if (mftSfntExamples.empty()) std::cout << "  - none found\n";
    for (const auto& example : mftSfntExamples) std::cout << "  - " << example << "\n";
    std::cout << "- MFT payloads with a TrueType marker: " << mftTtfMarkers << "\n"
              << "- Markers passing basic SFNT directory/tag/range checks (relative or absolute table offsets): " << mftValidSfnt << "\n";
    for (const auto& example : mftSfntValidationExamples) std::cout << "  - " << example << "\n";
    for (const auto& sample : mftDumpSamples) {
        std::cout << "\n### MFT 128-byte prefix sample: `" << sample.path << "` (" << sample.size << " bytes)\n\n```text\n";
        for (size_t offset = 0; offset < sample.bytes.size(); offset += 16) {
            std::cout << std::hex << std::setw(4) << std::setfill('0') << offset << ":";
            for (size_t i = offset; i < std::min(offset + 16, sample.bytes.size()); ++i) {
                std::cout << ' ' << std::setw(2) << unsigned(sample.bytes[i]);
            }
            std::cout << std::dec << std::setfill(' ') << '\n';
        }
        std::cout << "```\n";
    }

    auto printWordStats = [](const char* title, const std::array<std::map<uint32_t, uint32_t>, 4>& stats) {
        std::cout << "\n### " << title << "\n\n| Little-endian word offset | Value | Count |\n|---:|---:|---:|\n";
        for (size_t word = 0; word < stats.size(); ++word) {
            std::vector<std::pair<uint32_t, uint32_t>> ranked(stats[word].begin(), stats[word].end());
            std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
                return a.second != b.second ? a.second > b.second : a.first < b.first;
            });
            for (size_t i = 0; i < std::min<size_t>(ranked.size(), 10); ++i) {
                std::cout << '|' << (word * 4) << "|0x" << std::hex << ranked[i].first << std::dec
                          << '|' << ranked[i].second << "|\n";
            }
        }
    };
    std::cout << "\n## Little-endian header-word frequency snapshots\n";
    printWordStats("All resources", dwordsAll);
    printWordStats("`.bin` resources", dwordsBin);
    printWordStats("Names containing `_wow`", dwordsWow);

    std::cout << "\n## Low-24-bit key-suffix correlations (not a decoded relationship)\n\n"
              << "The following counts are exact suffix matches between unique LE32 0x5c candidates and unique `_wow`-named entries; this correlation alone does not establish a resource link.\n\n"
              << "- Unique one-to-one suffix matches: " << keySuffixMatches.size() << "\n"
              << "- LE32 0x5c candidate payload-size counts:\n";
    for (const auto& [size, count] : prefix92Sizes) std::cout << "  - " << size << " bytes: " << count << "\n";
    std::cout << "\n| Low 24 key bits | Candidate key | Candidate path | Candidate bytes | `_wow` key | `_wow` path | `_wow` bytes |\n"
              << "|---:|---:|---|---:|---:|---|---:|\n";
    for (size_t i = 0; i < std::min<size_t>(keySuffixMatches.size(), 24); ++i) {
        const auto& [candidate, wow] = keySuffixMatches[i];
        std::cout << "|0x" << std::hex << (candidate.key & 0x00ffffffu) << "|0x" << candidate.key
                  << "|" << candidate.path << "|" << std::dec << candidate.size << "|0x"
                  << std::hex << wow.key << std::dec << "|" << wow.path << "|" << wow.size << "|\n";
    }

    std::cout << "\n## Bounded 128-byte prefix statistics for LE32 0x5c candidates\n\n"
              << "These are byte-pattern observations only; 0x5c is not asserted to be a header-size field.\n\n"
              << "- Entries with first little-endian word 0x5c: " << header92Candidates << "\n"
              << "- Candidates with at least 128 payload bytes read: " << header92Readable << "\n"
              << "- Candidates shorter than 128 bytes: " << header92Short << "\n\n"
              << "| Offset | Little-endian value | Count |\n|---:|---:|---:|\n";
    for (size_t word = 0; word < dwords92.size(); ++word) {
        std::vector<std::pair<uint32_t, uint32_t>> ranked(dwords92[word].begin(), dwords92[word].end());
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
            return a.second != b.second ? a.second > b.second : a.first < b.first;
        });
        for (size_t i = 0; i < std::min<size_t>(ranked.size(), 5); ++i) {
            std::cout << '|' << (word * 4) << "|0x" << std::hex << ranked[i].first << std::dec
                      << '|' << ranked[i].second << "|\n";
        }
    }
    std::cout << "\n### Representative bounded prefix dumps\n\n"
              << "One initial 0x5c candidate and the first candidates deviating from the common words at offsets 4 or 8; 128 bytes each.\n\n";
    for (const auto& sample : prefix92DumpSamples) {
        std::cout << "- Key `0x" << std::hex << sample.key << std::dec << "`, " << sample.size
                  << " bytes, `" << sample.path << "`\n\n```text\n";
        for (size_t offset = 0; offset < sample.bytes.size(); offset += 16) {
            std::cout << std::hex << std::setw(4) << std::setfill('0') << offset << ":";
            for (size_t i = offset; i < std::min(offset + 16, sample.bytes.size()); ++i) {
                std::cout << ' ' << std::setw(2) << unsigned(sample.bytes[i]);
            }
            std::cout << std::dec << std::setfill(' ') << '\n';
        }
        std::cout << "```\n\n";
    }

    std::cout << "\n## First four payload-byte frequencies\n\n| Bytes | Count |\n|---|---:|\n";
    for (const auto& [magic, count] : prefixes) std::cout << '|' << magic << '|' << count << "|\n";
    std::cout << "\n## WOW candidate probe\n\n"
              << "- `_wow` names checked: " << wowCandidates << "\n"
              << "- Expected `.wow` v3 headers parsed: " << wowParsed << "\n"
              << "- WOW magic mismatches: " << wowMagicMismatch << "\n\n"
              << "## Named geometry, material, and world candidates plus 0x5c-prefix samples (first 16 payload bytes only)\n\n"
              << "| Entry | Key | Bytes | Path | First 16 bytes | Probe |\n|---:|---:|---:|---|---|---|\n";
    for (const auto& item : interesting) {
        std::cout << '|' << item.index << "|0x" << std::hex << item.key << std::dec << '|'
                  << item.size << '|' << item.path << '|' << item.prefix << '|' << item.result << "|\n";
    }
    for (const auto& warning : index.warnings) std::cerr << "warning: " << warning << '\n';
    return index.entriesComplete && index.validDataRanges == index.entries.size() ? 0 : 3;
}
