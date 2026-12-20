// wal.h
//
// Write-Ahead Log. The MemTable lives in memory, so a crash would wipe it.
// Before any write goes into the MemTable, I append it to this file. On
// restart I replay the file and get the MemTable back.
//
// One record on disk: [crc32 4][record from coding.h]
//
// Limit to remember: append() flushes to the operating system, so data
// survives my program crashing, but not a power cut. That needs fsync,
// which I haven't added yet.

#ifndef SHALE_WAL_H
#define SHALE_WAL_H

#include <cstddef>
#include <fstream>
#include <string>

#include "memtable.h"

namespace shale {

class WriteAheadLog {
 public:
  // Opens (or creates) the log for appending. Call replay() first.
  explicit WriteAheadLog(const std::string& path);

  bool isOpen() const { return out_.is_open(); }

  // Returns false if the write failed. Then the caller must NOT apply the
  // change to the MemTable.
  bool append(ValueType type, const std::string& key,
              const std::string& value);

  // Applies every good record to `table` and returns how many there were.
  // Stops at the first broken record (a half-written one from a crash) and
  // cuts it off, so new appends don't land behind garbage.
  static size_t replay(const std::string& path, MemTable* table);

 private:
  std::ofstream out_;
};

}  // namespace shale

#endif  // SHALE_WAL_H