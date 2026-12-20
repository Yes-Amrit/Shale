// sstable.cpp
//
// I write to a temporary file first and rename it at the end, so a crash in
// the middle never leaves a half-made file under the real name.

#include "sstable.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include "coding.h"

namespace shale {

namespace {
constexpr size_t kIndexInterval = 16;
constexpr size_t kFooterSize = 28;
// Marks the file as a Shale table, version 2 (with Bloom filter). Tables
// from the older layout are refused instead of being misread.
constexpr uint32_t kMagic = 0x53484C32;
}  // namespace

bool SSTable::write(const std::string& path,
                    const std::vector<Entry>& entries) {
  std::string file;
  std::string index;
  uint32_t indexCount = 0;
  BloomFilter bloom(entries.size());

  for (size_t i = 0; i < entries.size(); i++) {
    bloom.add(entries[i].key);  // tombstone keys too, they must be found
    if (i % kIndexInterval == 0) {
      putU32(&index, static_cast<uint32_t>(entries[i].key.size()));
      index += entries[i].key;
      putU64(&index, file.size());
      indexCount++;
    }
    encodeRecord(&file, entries[i]);
  }

  const uint64_t bloomOffset = file.size();
  bloom.serialize(&file);
  const uint64_t indexOffset = file.size();
  file += index;
  const uint32_t checksum = crc32(file.data(), file.size());
  putU64(&file, indexOffset);
  putU32(&file, indexCount);
  putU64(&file, bloomOffset);
  putU32(&file, checksum);
  putU32(&file, kMagic);

  const std::string tmp = path + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out.write(file.data(), static_cast<std::streamsize>(file.size()));
    out.flush();
    if (!out.good()) return false;
  }
  std::error_code error;
  std::filesystem::rename(tmp, path, error);
  return !error;
}

std::unique_ptr<SSTable> SSTable::open(const std::string& path,
                                       bool useBloom) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return nullptr;
  // Reads the whole file once to verify the checksum.
  const std::string file((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());

  if (file.size() < kFooterSize) return nullptr;
  const size_t footer = file.size() - kFooterSize;
  if (getU32(file, footer + 24) != kMagic) return nullptr;
  if (getU32(file, footer + 20) != crc32(file.data(), footer)) return nullptr;

  const uint64_t indexOffset = getU64(file, footer);
  const uint64_t bloomOffset = getU64(file, footer + 12);
  if (bloomOffset > indexOffset || indexOffset > footer) return nullptr;

  std::unique_ptr<SSTable> table(new SSTable());
  table->path_ = path;
  table->useBloom_ = useBloom;
  table->dataEnd_ = bloomOffset;
  if (!BloomFilter::deserialize(
          file.substr(bloomOffset, indexOffset - bloomOffset),
          &table->bloom_))
    return nullptr;

  size_t pos = indexOffset;
  const uint32_t count = getU32(file, footer + 8);
  for (uint32_t i = 0; i < count; i++) {
    if (footer - pos < 4) return nullptr;
    const uint64_t keyLen = getU32(file, pos);
    if (keyLen + 8 > footer - pos - 4) return nullptr;
    table->index_.emplace_back(file.substr(pos + 4, keyLen),
                               getU64(file, pos + 4 + keyLen));
    pos += 4 + keyLen + 8;
  }
  return table;
}

std::string SSTable::readRange(uint64_t begin, uint64_t end) const {
  std::string bytes(end - begin, '\0');
  std::ifstream in(path_, std::ios::binary);
  in.seekg(static_cast<std::streamoff>(begin));
  in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!in) throw std::runtime_error("cannot read SSTable: " + path_);
  return bytes;
}

LookupResult SSTable::get(const std::string& key,
                          std::string* out_value) const {
  // "Definitely not here" costs no disk read at all.
  if (useBloom_ && !bloom_.mayContain(key)) return LookupResult::kNotFound;

  // First index key that is bigger than `key`. The block before it is the
  // only place `key` can be.
  auto next = std::upper_bound(
      index_.begin(), index_.end(), key,
      [](const std::string& k, const auto& item) { return k < item.first; });
  if (next == index_.begin()) return LookupResult::kNotFound;

  const uint64_t begin = std::prev(next)->second;
  const uint64_t end = next == index_.end() ? dataEnd_ : next->second;
  blockReads_++;
  const std::string block = readRange(begin, end);

  size_t pos = 0;
  Entry e;
  while (decodeRecord(block, &pos, &e)) {
    if (e.key == key) {
      if (e.type == ValueType::kDeletion) return LookupResult::kDeleted;
      if (out_value != nullptr) *out_value = e.value;
      return LookupResult::kFound;
    }
    if (e.key > key) break;  // sorted, so it can't appear later
  }
  return LookupResult::kNotFound;
}

std::vector<Entry> SSTable::entries() const {
  const std::string data = readRange(0, dataEnd_);
  std::vector<Entry> result;
  size_t pos = 0;
  Entry e;
  while (decodeRecord(data, &pos, &e)) result.push_back(e);
  return result;
}

}  // namespace shale