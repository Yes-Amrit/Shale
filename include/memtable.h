// memtable.h
//
// The MemTable is where recent writes live in memory before they go to disk.
// It is a thin wrapper around my SkipList, and it adds two things the skip
// list doesn't know about:
//
//   1. Delete markers (tombstones). I can't just remove a key on delete,
//      because an older value may already sit in an SSTable on disk, and
//      that old value would "come back to life". So a delete is stored as
//      a normal entry that says "this key is deleted".
//
//   2. Size tracking. I count roughly how many bytes I'm holding, so the DB
//      layer knows when to flush this table into an SSTable.
//
// Single-threaded for now, same as the skip list.

#ifndef SHALE_MEMTABLE_H
#define SHALE_MEMTABLE_H

#include <cstddef>
#include <string>
#include <vector>

#include "skiplist.h"

namespace shale {

// Flush threshold used when the caller doesn't pick one (4 MB).
constexpr size_t kDefaultMemTableBytes = 4 * 1024 * 1024;

// Is an entry a real value, or a delete marker?
enum class ValueType : char { kValue = 'V', kDeletion = 'D' };

// get() needs three answers, not two. kDeleted means "stop searching, this
// key is gone". kNotFound means "I don't know, check the SSTables".
enum class LookupResult { kFound, kDeleted, kNotFound };

// One decoded entry. The flush step will write these into an SSTable,
// tombstones included.
struct Entry {
  std::string key;
  std::string value;  // empty for tombstones
  ValueType type;
};

class MemTable {
 public:
  explicit MemTable(size_t maxBytes = kDefaultMemTableBytes);

  // Adds a key, or overwrites it (also revives a deleted key).
  void put(const std::string& key, const std::string& value);

  // Records a tombstone, even if this table has never seen the key.
  void remove(const std::string& key);

  // Fills `out_value` only when the result is kFound.
  LookupResult get(const std::string& key, std::string* out_value) const;

  // Key bytes + value bytes + 1 type byte per entry. Node pointers are not
  // counted, so real memory use is higher than this.
  size_t approximateBytes() const { return bytes_; }

  // Number of entries, tombstones included.
  size_t entryCount() const { return table_.size(); }

  // True once the table has reached its limit.
  bool shouldFlush() const { return bytes_ >= maxBytes_; }

  // Every entry in sorted key order.
  std::vector<Entry> entries() const;

 private:
  // Shared by put() and remove(), so size tracking lives in one place.
  void add(const std::string& key, ValueType type, const std::string& value);

  SkipList table_;
  size_t maxBytes_;
  size_t bytes_ = 0;
};

}  // namespace shale

#endif  // SHALE_MEMTABLE_H