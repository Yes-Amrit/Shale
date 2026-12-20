// compaction.cpp
//
// The merge is a k-way merge: every table is already sorted, so I keep one
// cursor per table and a min-heap that always hands me the smallest key.
// Same idea as merging sorted lists in merge sort, just with k lists.

#include "compaction.h"

#include <algorithm>
#include <queue>

namespace shale {

bool pickCompaction(const std::vector<uint64_t>& sizes, size_t* start) {
  if (sizes.size() < kCompactionWidth) return false;
  for (size_t i = 0; i + kCompactionWidth <= sizes.size(); i++) {
    const auto window = std::minmax_element(sizes.begin() + i,
                                            sizes.begin() + i + kCompactionWidth);
    if (*window.second <= kTierRatio * *window.first) {
      *start = i;
      return true;
    }
  }
  return false;
}

bool compactTables(const std::vector<const SSTable*>& inputs,
                   const std::string& outPath, bool dropTombstones) {
  std::vector<std::vector<Entry>> all;
  for (const SSTable* table : inputs) all.push_back(table->entries());

  struct Cursor {
    size_t table;
    size_t pos;
  };
  const auto keyOf = [&](const Cursor& c) -> const std::string& {
    return all[c.table][c.pos].key;
  };

  // The heap's "top" is the entry with the smallest key. For the same key,
  // the NEWEST table (highest index) comes first, so it wins.
  const auto lowerPriority = [&](const Cursor& a, const Cursor& b) {
    if (keyOf(a) != keyOf(b)) return keyOf(a) > keyOf(b);
    return a.table < b.table;
  };
  std::priority_queue<Cursor, std::vector<Cursor>, decltype(lowerPriority)>
      heap(lowerPriority);

  const auto pushNext = [&](Cursor c) {
    if (++c.pos < all[c.table].size()) heap.push(c);
  };
  for (size_t t = 0; t < all.size(); t++)
    if (!all[t].empty()) heap.push({t, 0});

  std::vector<Entry> merged;
  while (!heap.empty()) {
    const Cursor top = heap.top();
    heap.pop();
    Entry winner = all[top.table][top.pos];
    pushNext(top);

    // Older versions of the same key are thrown away.
    while (!heap.empty() && keyOf(heap.top()) == winner.key) {
      const Cursor older = heap.top();
      heap.pop();
      pushNext(older);
    }

    if (winner.type == ValueType::kDeletion && dropTombstones) continue;
    merged.push_back(std::move(winner));
  }

  return SSTable::write(outPath, merged);
}

}  // namespace shale