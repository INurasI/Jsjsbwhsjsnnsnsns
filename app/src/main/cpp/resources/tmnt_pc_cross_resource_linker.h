#ifndef TMNT_RESOURCES_PC_CROSS_RESOURCE_LINKER_H
#define TMNT_RESOURCES_PC_CROSS_RESOURCE_LINKER_H

#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_scene_reader.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace tmnt::resources {

// Why a key could not be turned into resource bytes, as far as the archive's index is concerned. The linker
// keeps these apart because they answer different questions: "this key is not a resource here" says the key
// space is not the archive either, while "we found the resource and could not read it" says the link was
// right and the read is what failed.
enum class TmntPcFetchStatus {
    kOk,
    kKeyAbsent,
    kKeyAmbiguous,
    kResourceUnusable,
};

// Fetching one resource's stored bytes by Magma key. Its own interface rather than a method on the linker so
// a test can drive the resolution policy below without a whole archive on disk.
class TmntPcResourceFetcher {
public:
    virtual ~TmntPcResourceFetcher() = default;
    virtual TmntPcFetchStatus fetch(uint32_t key, std::vector<uint8_t>& stored, std::string& error) = 0;
};

// Which resource holds a record key. A GAO links by a record key, and a .bin resource in the archive is one
// file whose own record carries a key, so the two are the same thing only if the archive says so. This map is
// how that is established rather than assumed: built from the file records it costs nothing and answers only
// for keys the index itself lists; built from records it costs one pass over the archive and answers for the
// keys inside the resources.
class TmntPcRecordKeyMap {
public:
    // Every resource in the archive, keyed by the key its file record carries.
    void buildFromIndex(const TmntBig42Index& index);
    // Reads and frames `maxResources` resources to key the records inside them as well. Returns the number of
    // resources whose framing was refused, which is a fact about the archive, not a failure of the map: the
    // keys those resources would have contributed simply stay absent.
    size_t buildFromRecords(TmntBig42Reader& archive, const TmntBig42Index& index, size_t maxResources,
                            std::string& error);

    // The entry that holds this key, with the number of entries claiming it. A count above one is a refusal
    // the caller must report, because nothing in the archive chooses between the candidates.
    bool find(uint32_t key, size_t& entryIndex, size_t& candidateCount) const;

    // Adds one record of `type` under `key`, held by resource `entryIndex`. The types are kept per key so a caller can
    // ask what kinds of record a key names, which is the question a link to a non-geometry object raises.
    void addRecord(uint32_t key, size_t entryIndex, uint32_t type);
    // The distinct types of the records under `key` across the archive, or null when none were recorded for it.
    const std::set<uint32_t>* typesOf(uint32_t key) const;

    size_t keyCount() const noexcept { return entries_.size(); }
    size_t ambiguousKeyCount() const noexcept { return ambiguousKeys_; }

private:
    void add(uint32_t key, size_t entryIndex);

    std::map<uint32_t, std::vector<uint32_t>> entries_;
    size_t ambiguousKeys_ = 0;
    std::map<uint32_t, std::set<uint32_t>> types_;
};

// The archive-backed fetcher: the key is resolved to a resource by the map when one is given, and by the
// archive's file records otherwise.
class TmntBig42ResourceFetcher final : public TmntPcResourceFetcher {
public:
    TmntBig42ResourceFetcher(TmntBig42Reader& archive, const TmntBig42Index& index,
                             const TmntPcRecordKeyMap* recordKeys = nullptr);
    TmntPcFetchStatus fetch(uint32_t key, std::vector<uint8_t>& stored, std::string& error) override;

private:
    TmntBig42Reader& archive_;
    const TmntBig42Index& index_;
    const TmntPcRecordKeyMap* recordKeys_;
};

// A GAO links its geometry and material by key, and the measurement says those keys are not always in the
// resource that carries the GAO: of the 1433 levels that parse a FileEntry chain, 284 name a geometry key
// their own resource does not contain, and none of them has a duplicated key to argue about. So the key
// space is global to the archive, and resolving a link means going looking in another resource.
//
// This is a resolver, not a loader: it is asked for one (key, type) record at a time, reads the resource
// holding that key through a fetcher, decodes its framing, and returns the record's payload. It keeps only
// what its two caps allow, because a level is not worth an unbounded read of the archive.
class TmntPcCrossResourceLinker final : public TmntPcExternalRecordSource {
public:
    // A level can only link as many resources as it has objects to link them with, and the object count is
    // already bounded by the scene reader against measured data (`kMaxInstances`, which the archive walk checks
    // against every level's linked-object count). Deriving this cap from that one keeps a second number from
    // being invented and retuned separately, and means the resolver cannot be the reason a level that the
    // reader would otherwise assemble is refused.
    static constexpr size_t kMaxResourcesPerLevel = TmntPcSceneReader::kMaxInstances;
    // Decoded bytes a single level may pull in from outside its own resource. It is the app's existing
    // per-resource budget, `kDefaultMaxDecodedBytes`: giving a level more for its externals than for itself
    // would be a guess about which half of the archive deserves the memory. `cross_resource.cap_refusals` in
    // the walk report is the falsifier — it must stay 0, and a nonzero count is the measurement that says the
    // figure is too small rather than the archive being too big.
    static constexpr uint64_t kMaxDecodedBytesPerLevel = 64ull * 1024 * 1024;

    explicit TmntPcCrossResourceLinker(TmntPcResourceFetcher& fetcher);

    // The record-type table the link question is answered from. Without one, typesHeldBy answers nothing and the
    // reader keeps the refusal it had before.
    void setRecordTypes(const TmntPcRecordKeyMap* types) noexcept { recordTypes_ = types; }
    bool typesHeldBy(uint32_t key, std::vector<uint32_t>& types) override;

    void beginLevel() noexcept;
    bool findRecord(uint32_t key, uint32_t type, std::vector<uint8_t>& payload,
                    std::string& error) override;

    // The cache holds at most one entry per read, and reads are what the first cap bounds, so no separate
    // cache limit is needed: the retention follows the read budget rather than competing with it.
    struct Stats {
        size_t resourcesRead = 0;   // resources fetched for this level, hits in the cache excluded
        size_t lookedUp = 0;        // keys the level asked for
        size_t missingIndexKey = 0;   // no file record in the archive carries this key
        size_t ambiguousIndexKey = 0; // the index itself lists this key in more than one file record
        size_t ambiguousRecord = 0;   // the resource carries the type more than once under one key
        // The key names exactly one resource, and that resource has no record of the asked type under it —
        // which is a fact about the link, not about the archive's willingness to be read: a link may name a
        // *file* rather than the record inside it. The second counter is the difference between that and a
        // plain miss, and it is what tells a reader whether a different selection rule would find geometry.
        size_t holderLacksAskedType = 0;
        size_t askedTypeUnderAnotherKey = 0;
        // …and of those, how many holders carry exactly one such record. It is the difference between a rule
        // that has a determinate thing to take and one that would have to choose, which is refused everywhere
        // else in this reader.
        size_t askedTypeUniqueInHolder = 0;
        size_t unreadable = 0;        // the resource could not be read, decoded or framed
        size_t capRefusals = 0;       // refused because the level's own budget was spent, not because of the key
        // The two ways a refusal is not a fresh fact about the archive, counted because the first cross-resource
        // run had 476 refused links against 348 classified ones and no way to say which was which.
        size_t refusalsFromCache = 0;  // a resource that failed once answers again without being read
        size_t emptyRecord = 0;        // the record is there and holds nothing, which is not a geometry payload
        uint64_t decodedBytes = 0;  // bytes decoded from foreign resources, the budget being spent
    };
    const Stats& stats() const noexcept { return stats_; }

private:
    // The decoded resource, kept so several records can be taken out of one read; the FileEntry stream is
    // framed once because the walk measures the same resource against two links.
    struct CachedResource {
        std::vector<uint8_t> decoded;
        std::vector<TmntPcFileEntry> records;
        bool failed = false;     // read once, refused once: a repeated ask reports the same reason
        std::string error;
    };

    const CachedResource* load(uint32_t key, std::string& error);

    TmntPcResourceFetcher& fetcher_;
    const TmntPcRecordKeyMap* recordTypes_ = nullptr;
    std::map<uint32_t, CachedResource> cache_;
    Stats stats_;
};

} // namespace tmnt::resources

#endif // TMNT_RESOURCES_PC_CROSS_RESOURCE_LINKER_H
