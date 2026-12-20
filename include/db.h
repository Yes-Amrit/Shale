// db.h
//
// The public face of Shale. Everything built so far (WAL, MemTable,
// SSTables) is wired together here, so a user only sees Open, Put, Get,
// Delete and Close.
//
// A database is one folder:
//   wal.log             writes that are not in an SSTable yet
//   000001.sst          a flushed table. A bigger number means newer.
//   000004-000001.sst   a compacted table. It replaced tables 1 to 4.
//
// Write path: WAL -> MemTable -> (when full) new SSTable, then the WAL is
// emptied. Read path: MemTable -> SSTables from newest to oldest. The first
// table that knows the key (value OR tombstone) gives the answer.
//
// After a flush, tables of similar size are merged (see compaction.h).
//
// Not thread-safe. One DB object, one thread.

#ifndef SHALE_DB_H
#define SHALE_DB_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "memtable.h"
#include "sstable.h"
#include "wal.h"

namespace shale {

class DB {
 public:
  // Opens the folder (creates it if missing) and recovers: loads every
  // SSTable, then replays the WAL. Returns nullptr if anything is damaged,
  // because quietly skipping a bad file would lose data without telling.
  static std::unique_ptr<DB> open(
      const std::string& dir, size_t memtableBytes = kDefaultMemTableBytes);

  // Returns false if the write was NOT saved. A failed flush after a saved
  // write is not an error: the data is safe in the WAL and the flush is
  // tried again on the next write.
  bool put(const std::string& key, const std::string& value);
  bool remove(const std::string& key);

  // True only if the key exists and is not deleted. Throws if an SSTable
  // can't be read (see sstable.h for why).
  bool get(const std::string& key, std::string* out_value) const;

  // Flushes the MemTable to an SSTable so the next open starts fast. After
  // this, writes are refused. Skipping close() is still safe, the WAL
  // brings everything back.
  bool close();

 private:
  DB(const std::string& dir, size_t memtableBytes);

  // One SSTable on disk. It covers the file numbers lo..hi. A plain flushed
  // table has lo == hi, a compacted one covers the tables it replaced.
  struct TableFile {
    uint64_t lo;
    uint64_t hi;
    std::string path;
    uint64_t bytes;
    std::unique_ptr<SSTable> table;
  };

  bool apply(ValueType type, const std::string& key,
             const std::string& value);
  bool flush();
  void maybeCompact();
  bool compactRun(size_t begin, size_t end);

  std::string dir_;
  size_t memtableBytes_;
  std::unique_ptr<MemTable> memtable_;
  std::unique_ptr<WriteAheadLog> wal_;
  std::vector<TableFile> tables_;  // oldest first
  uint64_t nextFileNumber_ = 1;
  bool closed_ = false;
};

}  // namespace shale

#endif  // SHALE_DB_H