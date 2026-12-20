// compaction.h
//
// Every flush adds one more SSTable, so reads slowly get worse. Compaction
// fixes that by merging several tables into one: if a key appears in more
// than one table, only the newest version is kept.
//
// Policy: size-tiered. When 4 neighbouring tables are about the same size,
// merge them into one bigger table. Merging only similar sizes avoids
// rewriting a huge table over and over for a few small ones.
//
// Why "neighbouring"? Table order is the age order (newest wins). If I
// merged tables 1 and 3 but not 2, the result would have no correct
// position in that order.
//
// Memory note: the tables being merged are loaded fully into memory. Fine
// at this scale. A streaming merge is the upgrade for big tables.

#ifndef SHALE_COMPACTION_H
#define SHALE_COMPACTION_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sstable.h"

namespace shale {

// How many tables one compaction merges.
constexpr size_t kCompactionWidth = 4;

// Tables count as "similar" if the biggest is at most this many times the
// smallest.
constexpr uint64_t kTierRatio = 2;

// `sizes` are file sizes from oldest table to newest. Finds the oldest run
// of kCompactionWidth neighbours with similar sizes and returns its first
// index in *start. Returns false if there is no such run.
bool pickCompaction(const std::vector<uint64_t>& sizes, size_t* start);

// Merges `inputs` (oldest first) into a new SSTable at `outPath`. When two
// inputs have the same key, the later one in the list wins.
//
// dropTombstones may be true ONLY if nothing older than these inputs
// exists anywhere. A tombstone exists to hide an older value. If an older
// table still holds that value, dropping the tombstone brings it back.
bool compactTables(const std::vector<const SSTable*>& inputs,
                   const std::string& outPath, bool dropTombstones);

}  // namespace shale

#endif  // SHALE_COMPACTION_H