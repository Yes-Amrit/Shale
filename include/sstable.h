// sstable.h
//
// SSTable = Sorted String Table. When the MemTable is full, it is written
// to one of these files. The file is never changed after that.
//
// Layout:
//   data    records in key order (tombstones included)
//   index   every 16th key and where its record starts
//   footer  index offset 8 | index count 4 | crc32 4 | magic 4
//
// The index is "sparse": I keep it in memory, jump to the right block of 16
// records, and scan only that block instead of the whole file.

#ifndef SHALE_SSTABLE_H
#define SHALE_SSTABLE_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "memtable.h"

namespace shale {

class SSTable {
 public:
  // Writes `entries` (must be sorted, no duplicate keys, which is what
  // MemTable::entries() gives). Returns false on failure.
  static bool write(const std::string& path,
                    const std::vector<Entry>& entries);

  // Returns nullptr if the file is missing or damaged.
  static std::unique_ptr<SSTable> open(const std::string& path);

  // Same three answers as the MemTable. Throws if the file can't be read,
  // because saying "not found" then could bring back an older value.
  LookupResult get(const std::string& key, std::string* out_value) const;

  // Everything in the file, in order. Compaction will need this.
  std::vector<Entry> entries() const;

 private:
  SSTable() = default;

  // Reads the bytes in [begin, end) from the file.
  std::string readRange(uint64_t begin, uint64_t end) const;

  std::string path_;
  std::vector<std::pair<std::string, uint64_t>> index_;
  uint64_t dataEnd_ = 0;  // where the data part stops
};

}  // namespace shale

#endif  // SHALE_SSTABLE_H