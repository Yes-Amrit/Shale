// memtable.cpp
//
// The trick here: the skip list only stores strings, so I put one type byte
// in front of every value ('V' = value, 'D' = deleted). That way the skip
// list doesn't need to know anything about tombstones.

#include "memtable.h"

namespace shale {

MemTable::MemTable(size_t maxBytes) : maxBytes_(maxBytes) {}

void MemTable::put(const std::string& key, const std::string& value) {
  add(key, ValueType::kValue, value);
}

void MemTable::remove(const std::string& key) {
  add(key, ValueType::kDeletion, "");
}

void MemTable::add(const std::string& key, ValueType type,
                   const std::string& value) {
  std::string stored(1, static_cast<char>(type));
  stored += value;

  // On overwrite, swap the old size for the new one. The key is already
  // counted, so only the stored value changes.
  std::string old;
  if (table_.find(key, &old)) {
    bytes_ -= old.size();
  } else {
    bytes_ += key.size();
  }
  bytes_ += stored.size();

  table_.insert(key, stored);
}

LookupResult MemTable::get(const std::string& key,
                           std::string* out_value) const {
  std::string stored;
  if (!table_.find(key, &stored)) {
    return LookupResult::kNotFound;
  }
  if (stored[0] == static_cast<char>(ValueType::kDeletion)) {
    return LookupResult::kDeleted;
  }
  if (out_value != nullptr) {
    *out_value = stored.substr(1);  // skip the type byte
  }
  return LookupResult::kFound;
}

std::vector<Entry> MemTable::entries() const {
  std::vector<Entry> result;
  result.reserve(table_.size());
  for (const auto& [key, stored] : table_.sortedEntries()) {
    result.push_back(
        {key, stored.substr(1), static_cast<ValueType>(stored[0])});
  }
  return result;
}

}  // namespace shale