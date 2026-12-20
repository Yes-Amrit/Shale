// bloom_filter.h
//
// A Bloom filter answers "is this key in the set?" with one of two answers:
//   - "definitely not"  -> always correct
//   - "maybe"           -> usually right, sometimes a false alarm
// It never forgets a key that was added (no false negatives).
//
// I attach one to every SSTable. A lookup asks the filter first, and on
// "definitely not" the table is skipped without any disk read. That is what
// keeps reads fast when there are many tables.
//
// How it works: a row of bits, all 0. To add a key, hash it several times
// and set those bit positions to 1. To check a key, hash it the same way:
// if any of its bits is 0, the key was never added.
//
// With 10 bits per key and 7 hashes, false alarms are about 1%.

#ifndef SHALE_BLOOM_FILTER_H
#define SHALE_BLOOM_FILTER_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace shale {

class BloomFilter {
 public:
  // Sized for `expectedKeys`. Adding many more than that makes false alarms
  // more frequent, but never causes a wrong "definitely not".
  explicit BloomFilter(size_t expectedKeys = 0, size_t bitsPerKey = 10);

  void add(const std::string& key);
  bool mayContain(const std::string& key) const;

  // Appends the filter's bytes to `out`.
  void serialize(std::string* out) const;

  // Returns false if `data` is not a valid filter.
  static bool deserialize(const std::string& data, BloomFilter* out);

 private:
  std::vector<unsigned char> bits_;
  uint64_t numBits_ = 0;
  uint32_t numHashes_ = 0;
};

}  // namespace shale

#endif  // SHALE_BLOOM_FILTER_H