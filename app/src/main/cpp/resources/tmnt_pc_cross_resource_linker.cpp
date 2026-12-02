#include "tmnt_pc_cross_resource_linker.h"

#include "tmnt_pc_file_entry_reader.h"
#include "tmnt_pc_resource_decoder.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace tmnt::resources {
namespace {

bool hasBinExtension(const std::string& name) {
    return name.size() >= 4 && std::strcmp(name.c_str() + name.size() - 4, ".bin") == 0;
}

std::string hexKey(uint32_t key) {
    char buffer[19];
    std::snprintf(buffer, sizeof buffer, "0x%08x", key);
    return std::string(buffer);
}

} // namespace

void TmntPcRecordKeyMap::add(uint32_t key, size_t entryIndex) {
    auto& holders = entries_[key];
    for (const size_t existing : holders) {
        if (existing == entryIndex) return;  // The same resource listed twice is still one resource.
    }
    if (holders.size() == 1) ++ambiguousKeys_;
    holders.push_back(static_cast<uint32_t>(entryIndex));
}

void TmntPcRecordKeyMap::buildFromIndex(const TmntBig42Index& index) {
    entries_.clear();
    ambiguousKeys_ = 0;
    types_.clear();
    for (size_t i = 0; i < index.entries.size(); ++i) {
        if (index.entries[i].key != 0) add(index.entries[i].key, i);
    }
}

size_t TmntPcRecordKeyMap::buildFromRecords(TmntBig42Reader& archive, const TmntBig42Index& index,
                                            size_t maxResources, std::string& error) {
    size_t read = 0;
    size_t refused = 0;
    for (size_t i = 0; i < index.entries.size() && read < maxResources; ++i) {
        const TmntBig42Entry& entry = index.entries[i];
        if (!entry.dataRangeValid || !hasBinExtension(entry.name)) continue;
        ++read;
        std::vector<uint8_t> stored;
        std::vector<uint8_t> decoded;
        std::vector<uint8_t> opaqueTail;
        std::vector<TmntPcFileEntry> records;
        TmntPcDecodeStats decodeStats;
        std::string stageError;
        if (!archive.readPayload(entry, stored, stageError) ||
            !TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats,
                                            stageError) ||
            !TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, stageError)) {
            ++refused;
            continue;
        }
        for (const auto& record : records) {
            if (record.key != 0) addRecord(record.key, i, record.type);
        }
    }
    error = read == 0 ? "no resource in this archive could be read for the key map" : std::string();
    return refused;
}

void TmntPcRecordKeyMap::addRecord(uint32_t key, size_t entryIndex, uint32_t type) {
    add(key, entryIndex);
    types_[key].insert(type);
}

const std::set<uint32_t>* TmntPcRecordKeyMap::typesOf(uint32_t key) const {
    const auto found = types_.find(key);
    return found == types_.end() ? nullptr : &found->second;
}

bool TmntPcCrossResourceLinker::typesHeldBy(uint32_t key, std::vector<uint32_t>& types) {
    types.clear();
    const std::set<uint32_t>* held = recordTypes_ == nullptr ? nullptr : recordTypes_->typesOf(key);
    if (held == nullptr) return false;
    types.assign(held->begin(), held->end());
    return true;
}

bool TmntPcRecordKeyMap::find(uint32_t key, size_t& entryIndex, size_t& candidateCount) const {
    candidateCount = 0;
    const auto found = entries_.find(key);
    if (found == entries_.end() || found->second.empty()) return false;
    candidateCount = found->second.size();
    entryIndex = found->second.front();
    return true;
}

TmntBig42ResourceFetcher::TmntBig42ResourceFetcher(TmntBig42Reader& archive, const TmntBig42Index& index,
                                                   const TmntPcRecordKeyMap* recordKeys)
    : archive_(archive), index_(index), recordKeys_(recordKeys) {}

TmntPcFetchStatus TmntBig42ResourceFetcher::fetch(uint32_t key, std::vector<uint8_t>& stored,
                                                  std::string& error) {
    stored.clear();
    const TmntBig42Entry* match = nullptr;
    size_t candidates = 0;
    if (recordKeys_ != nullptr) {
        size_t entryIndex = 0;
        if (!recordKeys_->find(key, entryIndex, candidates)) {
            error = "no resource in this archive holds a record keyed " + hexKey(key);
            return TmntPcFetchStatus::kKeyAbsent;
        }
        if (entryIndex >= index_.entries.size()) {
            error = "the key map points at resource " + std::to_string(entryIndex) +
                    ", which the archive's index does not list";
            return TmntPcFetchStatus::kResourceUnusable;
        }
        match = &index_.entries[entryIndex];
    } else {
        for (const auto& entry : index_.entries) {
            if (entry.key != key) continue;
            ++candidates;
            match = &entry;
        }
    }
    if (candidates == 0) {
        error = "no file record in this archive carries key " + hexKey(key);
        return TmntPcFetchStatus::kKeyAbsent;
    }
    if (candidates > 1) {
        error = "key " + hexKey(key) + " is held by " + std::to_string(candidates) +
                (recordKeys_ != nullptr ? " resources of this archive" : " file records of this archive's index") +
                ", and nothing chooses between them";
        return TmntPcFetchStatus::kKeyAmbiguous;
    }
    if (!match->dataRangeValid) {
        error = "the resource behind key " + hexKey(key) + " has no validated data range" +
                (match->diagnostic.empty() ? std::string() : std::string(": ") + match->diagnostic);
        return TmntPcFetchStatus::kResourceUnusable;
    }
    if (!archive_.readPayload(*match, stored, error)) {
        error = "the resource behind key " + hexKey(key) + " could not be read: " + error;
        return TmntPcFetchStatus::kResourceUnusable;
    }
    return TmntPcFetchStatus::kOk;
}

TmntPcCrossResourceLinker::TmntPcCrossResourceLinker(TmntPcResourceFetcher& fetcher) : fetcher_(fetcher) {}

void TmntPcCrossResourceLinker::beginLevel() noexcept {
    cache_.clear();
    stats_ = Stats{};
}

const TmntPcCrossResourceLinker::CachedResource* TmntPcCrossResourceLinker::load(uint32_t key,
                                                                                 std::string& error) {
    const auto cached = cache_.find(key);
    if (cached != cache_.end()) {
        // Counted where the hit is known, and only there: the refusal that came with the read is a fact about
        // the resource, this one is the archive being asked twice.
        if (cached->second.failed) ++stats_.refusalsFromCache;
        return &cached->second;
    }

    // Both caps are tested before the read, not after it, so at most one resource may cross a line: a level
    // that has spent its budget is refused without another large allocation behind the refusal.
    if (stats_.resourcesRead >= kMaxResourcesPerLevel) {
        error = "this level has already read " + std::to_string(stats_.resourcesRead) +
                " resources of its own key space, the limit for one level";
        ++stats_.capRefusals;
        return nullptr;
    }
    if (stats_.decodedBytes >= kMaxDecodedBytesPerLevel) {
        error = "this level has already pulled " + std::to_string(stats_.decodedBytes) +
                " decoded bytes from outside its own resource, the limit for one level";
        ++stats_.capRefusals;
        return nullptr;
    }
    ++stats_.resourcesRead;

    CachedResource resource;
    std::vector<uint8_t> stored;
    const TmntPcFetchStatus status = fetcher_.fetch(key, stored, error);
    if (status != TmntPcFetchStatus::kOk) {
        if (status == TmntPcFetchStatus::kKeyAbsent) ++stats_.missingIndexKey;
        else if (status == TmntPcFetchStatus::kKeyAmbiguous) ++stats_.ambiguousIndexKey;
        else ++stats_.unreadable;
        resource.failed = true;
        resource.error = error;
    } else {
        std::vector<uint8_t> opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::string decodeError;
        if (!TmntPcResourceDecoder().decode(stored.data(), stored.size(), resource.decoded, opaqueTail,
                                           decodeStats, decodeError)) {
            error = "the resource behind key " + hexKey(key) + " refused its own framing: " + decodeError;
            resource.failed = true;
            resource.error = error;
            ++stats_.unreadable;
        } else {
            stats_.decodedBytes += decodeStats.decodedBytes;
            std::string entryError;
            if (!TmntPcFileEntryReader().read(resource.decoded.data(), resource.decoded.size(),
                                              resource.records, entryError)) {
                error = "the resource behind key " + hexKey(key) + " is not a FileEntry stream: " + entryError;
                resource.failed = true;
                resource.error = error;
                ++stats_.unreadable;
            }
        }
    }
    return &cache_.emplace(key, std::move(resource)).first->second;
}

bool TmntPcCrossResourceLinker::findRecord(uint32_t key, uint32_t type, std::vector<uint8_t>& payload,
                                          std::string& error) {
    payload.clear();
    ++stats_.lookedUp;

    std::string loadError;
    const CachedResource* resource = load(key, loadError);
    if (!resource) {
        error = loadError;
        return false;
    }
    if (resource->failed) {
        // The reason is the one the read produced, and the read is not repeated for a second ask.
        error = resource->error;
        return false;
    }

    const TmntPcFileEntry* match = nullptr;
    size_t candidates = 0;
    for (const auto& record : resource->records) {
        if (record.key != key || record.type != type) continue;
        ++candidates;
        if (candidates > 1) break;
        match = &record;
    }
    if (candidates != 1 || match == nullptr) {
        error = "the resource behind key " + hexKey(key) + " carries " + std::to_string(candidates) +
                " record(s) of type " + std::to_string(type) +
                ", and nothing in the archive chooses between them";
        if (candidates == 0) {
            // Counted before the generic refusal below because these two cases call for different code: one
            // needs a rule for picking between holders, the other needs a link that walks into a file and
            // takes what that file offers.
            ++stats_.holderLacksAskedType;
            size_t ofType = 0;
            for (const auto& record : resource->records) {
                if (record.type == type) ++ofType;
            }
            if (ofType > 0) ++stats_.askedTypeUnderAnotherKey;
            if (ofType == 1) ++stats_.askedTypeUniqueInHolder;
        } else {
            ++stats_.ambiguousRecord;
        }
        return false;
    }
    if (match->payloadOffset > resource->decoded.size() ||
        match->payloadSize > resource->decoded.size() - match->payloadOffset) {
        error = "the record behind key " + hexKey(key) + " points at " + std::to_string(match->payloadSize) +
                " bytes from offset " + std::to_string(match->payloadOffset) + " of a resource that is " +
                std::to_string(resource->decoded.size()) + " bytes long";
        ++stats_.unreadable;
        return false;
    }
    if (match->payloadSize == 0) {
        // A record with no bytes is a real entry in the stream and not a usable payload. Returning it empty
        // would let the caller report a resolved link and then assemble geometry from nothing, so the refusal
        // is named here instead.
        error = "the resource behind key " + hexKey(key) + " holds a record of type " +
                std::to_string(type) + " with no bytes in it";
        ++stats_.emptyRecord;
        return false;
    }
    payload.assign(resource->decoded.begin() + static_cast<long>(match->payloadOffset),
                   resource->decoded.begin() + static_cast<long>(match->payloadOffset + match->payloadSize));
    return true;
}

} // namespace tmnt::resources
