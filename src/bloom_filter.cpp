// bloom_filter.cpp
//
// I don't want 7 separate hash functions. The standard shortcut is double
// hashing: compute two hashes h1 and h2 once, then use h1 + i*h2 as the
// i-th position. It behaves almost like independent hashes.

#include "bloom_filter.h"

#include <algorithm>
#include <cmath>

#include "coding.h"

namespace shale {

namespace {

// FNV-1a: tiny and fast. The seed lets me get two different hashes.
uint64_t fnv1a(const std::string& s, uint64_t seed) {
  uint64_t h = seed;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

// FNV alone mixes the low bits weakly for keys like "key001", "key002".
// This extra scramble spreads them out.
uint64_t scramble(uint64_t x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
}

}  // namespace

BloomFilter::BloomFilter(size_t expectedKeys, size_t bitsPerKey) {
  // Minimum 64 bits so tiny and empty tables still work.
  uint64_t bits = std::max<uint64_t>(64, expectedKeys * bitsPerKey);
  numBits_ = (bits + 7) / 8 * 8;  // whole bytes
  bits_.assign(numBits_ / 8, 0);

  // Best number of hashes is about 0.69 * bitsPerKey (from the math of
  // the false-alarm rate).
  int k = static_cast<int>(std::lround(bitsPerKey * 0.69));
  numHashes_ = static_cast<uint32_t>(std::clamp(k, 1, 30));
}

void BloomFilter::add(const std::string& key) {
  const uint64_t h1 = scramble(fnv1a(key, 14695981039346656037ULL));
  const uint64_t h2 = scramble(fnv1a(key, 0x9E3779B97F4A7C15ULL)) | 1;
  for (uint32_t i = 0; i < numHashes_; i++) {
    const uint64_t bit = (h1 + i * h2) % numBits_;
    bits_[bit / 8] |= static_cast<unsigned char>(1u << (bit % 8));
  }
}

bool BloomFilter::mayContain(const std::string& key) const {
  const uint64_t h1 = scramble(fnv1a(key, 14695981039346656037ULL));
  const uint64_t h2 = scramble(fnv1a(key, 0x9E3779B97F4A7C15ULL)) | 1;
  for (uint32_t i = 0; i < numHashes_; i++) {
    const uint64_t bit = (h1 + i * h2) % numBits_;
    if (!(bits_[bit / 8] & (1u << (bit % 8)))) return false;
  }
  return true;
}

void BloomFilter::serialize(std::string* out) const {
  putU64(out, numBits_);
  putU32(out, numHashes_);
  out->append(reinterpret_cast<const char*>(bits_.data()), bits_.size());
}

bool BloomFilter::deserialize(const std::string& data, BloomFilter* out) {
  if (data.size() < 12) return false;
  const uint64_t numBits = getU64(data, 0);
  const uint32_t numHashes = getU32(data, 8);
  if (numBits == 0 || numBits % 8 != 0 || numHashes == 0 || numHashes > 30)
    return false;
  if (data.size() - 12 != numBits / 8) return false;

  out->numBits_ = numBits;
  out->numHashes_ = numHashes;
  out->bits_.assign(data.begin() + 12, data.end());
  return true;
}

}  // namespace shale