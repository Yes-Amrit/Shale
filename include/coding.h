// coding.h
//
// Small helpers shared by the WAL and the SSTable, so both turn an entry
// into bytes in exactly the same way.
//
// Record layout: [key length 4][value length 4][type 1][key][value]
// Numbers are stored little-endian, so the file means the same everywhere.

#ifndef SHALE_CODING_H
#define SHALE_CODING_H

#include <cstddef>
#include <cstdint>
#include <string>

#include "memtable.h"

namespace shale {

inline void putU32(std::string* out, uint32_t v) {
  for (int i = 0; i < 4; i++) out->push_back(static_cast<char>(v >> (8 * i)));
}

inline void putU64(std::string* out, uint64_t v) {
  for (int i = 0; i < 8; i++) out->push_back(static_cast<char>(v >> (8 * i)));
}

// The caller must make sure the bytes exist before calling these two.
inline uint32_t getU32(const std::string& in, size_t pos) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++)
    v |= static_cast<uint32_t>(static_cast<unsigned char>(in[pos + i]))
         << (8 * i);
  return v;
}

inline uint64_t getU64(const std::string& in, size_t pos) {
  return getU32(in, pos) |
         (static_cast<uint64_t>(getU32(in, pos + 4)) << 32);
}

// CRC32 checksum. If even one byte on disk changes or goes missing, this
// number won't match. Bit-by-bit version: slow but short. A lookup table
// is the upgrade if benchmarks show it matters.
inline uint32_t crc32(const char* data, size_t n) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    crc ^= static_cast<unsigned char>(data[i]);
    for (int b = 0; b < 8; b++)
      crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

inline void encodeRecord(std::string* out, const Entry& e) {
  putU32(out, static_cast<uint32_t>(e.key.size()));
  putU32(out, static_cast<uint32_t>(e.value.size()));
  out->push_back(static_cast<char>(e.type));
  *out += e.key;
  *out += e.value;
}

// Reads one record at *pos and moves *pos past it. Returns false if the
// bytes are cut short or make no sense.
inline bool decodeRecord(const std::string& in, size_t* pos, Entry* e) {
  if (*pos > in.size() || in.size() - *pos < 9) return false;
  uint64_t keyLen = getU32(in, *pos);
  uint64_t valueLen = getU32(in, *pos + 4);
  char type = in[*pos + 8];
  if (type != static_cast<char>(ValueType::kValue) &&
      type != static_cast<char>(ValueType::kDeletion))
    return false;
  if (keyLen + valueLen > in.size() - *pos - 9) return false;
  e->type = static_cast<ValueType>(type);
  e->key = in.substr(*pos + 9, keyLen);
  e->value = in.substr(*pos + 9 + keyLen, valueLen);
  *pos += 9 + keyLen + valueLen;
  return true;
}

}  // namespace shale

#endif  // SHALE_CODING_H