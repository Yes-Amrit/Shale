// sstable.h
//
// SSTable = Sorted String Table. When the MemTable is full, it is written
// to one of these files. The file is never changed after that.
//
// Layout:
//   data    records in key order (tombstones included)
//   bloom   Bloom filter over every key in this file (tombstones too)
//   index   every 16th key and where its record starts
//   footer  index offset 8 | index count 4 | bloom offset 8 | crc32 4 |
//           magic 4
//
// A lookup first asks the Bloom filter. "Definitely not" ends it with no
// disk read. Otherwise the sparse index (kept in memory) points to the one
// block of 16 records that can hold the key, and only that block is read.

#ifndef SHALE_SSTABLE_H
#define SHALE_SSTABLE_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "bloom_filter.h"
#include "memtable.h"

namespace shale {

class SSTable {
 public:
  // Writes `entries` (must be sorted, no duplicate keys, which is what
  // MemTable::entries() gives). Returns false on failure.
  static bool write(const std::string& path,
                    const std::vector<Entry>& entries);

  // Returns nullptr if the file is missing or damaged.
  // useBloom=false ignores the Bloom filter. That exists ONLY so the
  // benchmark can measure what the filter saves. Real code leaves it on.
  static std::unique_ptr<SSTable> open(const std::string& path,
                                       bool useBloom = true);

  // Same three answers as the MemTable. Throws if the file can't be read,
  // because saying "not found" then could bring back an older value.
  LookupResult get(const std::string& key, std::string* out_value) const;

  // Everything in the file, in order. Compaction will need this.
  std::vector<Entry> entries() const;

  // How many times get() actually went to disk. Only here so tests and
  // benchmarks can show what the Bloom filter saves.
  uint64_t blockReads() const { return blockReads_; }

 private:
  SSTable() = default;

  // Reads the bytes in [begin, end) from the file.
  std::string readRange(uint64_t begin, uint64_t end) const;

  std::string path_;
  BloomFilter bloom_;
  std::vector<std::pair<std::string, uint64_t>> index_;
  uint64_t dataEnd_ = 0;  // where the data part stops
  mutable uint64_t blockReads_ = 0;
  bool useBloom_ = true;
};

}  // namespace shale

#endif  // SHALE_SSTABLE_H