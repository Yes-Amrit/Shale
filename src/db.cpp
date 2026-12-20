// db.cpp
//
// The order of steps matters more than the code itself:
//
//  - put:     log first, memory second. If I crash in between, replay
//             fixes it. The other way round could lose a write I already
//             confirmed.
//  - flush:   write the SSTable completely, THEN empty the WAL. A crash
//             between the two just replays the same data twice, which is
//             harmless. Emptying first could lose data.
//  - compact: write the merged table completely (the rename is the commit
//             point), THEN delete the old ones. A crash in between leaves
//             both. The merged file's name says which tables it replaced,
//             so open() deletes the leftovers. No manifest needed.

#include "db.h"

#include <algorithm>
#include <filesystem>
#include <utility>

#include "compaction.h"

namespace shale {

namespace fs = std::filesystem;

namespace {

std::string walPath(const std::string& dir) {
  return (fs::path(dir) / "wal.log").string();
}

std::string padded(uint64_t number) {
  std::string digits = std::to_string(number);
  if (digits.size() < 6) digits.insert(0, 6 - digits.size(), '0');
  return digits;
}

// 000042.sst for a flushed table, 000045-000042.sst for a compacted one
// (numbers hi-lo). Zero padding keeps the files in order when listed.
std::string tablePath(const std::string& dir, uint64_t hi, uint64_t lo) {
  std::string name = padded(hi);
  if (lo != hi) name += "-" + padded(lo);
  return (fs::path(dir) / (name + ".sst")).string();
}

bool allDigits(const std::string& s) {
  return !s.empty() &&
         std::all_of(s.begin(), s.end(),
                     [](unsigned char c) { return c >= '0' && c <= '9'; });
}

// Reads "000042" or "000045-000042" from a file name. False for any other
// name, which open() then ignores.
bool parseName(const std::string& stem, uint64_t* hi, uint64_t* lo) {
  const size_t dash = stem.find('-');
  if (dash == std::string::npos) {
    if (!allDigits(stem)) return false;
    *hi = *lo = std::stoull(stem);
    return true;
  }
  const std::string a = stem.substr(0, dash);
  const std::string b = stem.substr(dash + 1);
  if (!allDigits(a) || !allDigits(b)) return false;
  *hi = std::stoull(a);
  *lo = std::stoull(b);
  return *lo < *hi;
}

}  // namespace

DB::DB(const std::string& dir, size_t memtableBytes)
    : dir_(dir),
      memtableBytes_(memtableBytes),
      memtable_(std::make_unique<MemTable>(memtableBytes)) {}

std::unique_ptr<DB> DB::open(const std::string& dir, size_t memtableBytes) {
  try {
    fs::create_directories(dir);
    std::unique_ptr<DB> db(new DB(dir, memtableBytes));

    // 1. Find the SSTables. A leftover .tmp file is a flush or compaction
    //    that crashed halfway, it was never a real table, so it is deleted.
    struct Found {
      uint64_t lo, hi;
      std::string path;
    };
    std::vector<Found> files;
    for (const auto& item : fs::directory_iterator(dir)) {
      const fs::path p = item.path();
      uint64_t hi = 0, lo = 0;
      if (p.extension() == ".tmp") {
        fs::remove(p);
      } else if (p.extension() == ".sst" &&
                 parseName(p.stem().string(), &hi, &lo)) {
        files.push_back({lo, hi, p.string()});
      }
    }

    // 2. A compacted table replaces every table inside its number range.
    //    If those are still around, a crash hit between "merged file
    //    written" and "old files deleted". Finish the job now.
    std::vector<Found> live;
    for (const Found& g : files) {
      const bool covered = std::any_of(
          files.begin(), files.end(), [&](const Found& f) {
            return f.lo <= g.lo && g.hi <= f.hi &&
                   !(f.lo == g.lo && f.hi == g.hi);
          });
      if (covered) {
        fs::remove(g.path);
      } else {
        live.push_back(g);
      }
    }
    std::sort(live.begin(), live.end(),
              [](const Found& a, const Found& b) { return a.hi < b.hi; });

    // 3. Load them oldest to newest.
    for (const Found& f : live) {
      auto table = SSTable::open(f.path);
      if (!table) return nullptr;
      db->tables_.push_back(
          {f.lo, f.hi, f.path, fs::file_size(f.path), std::move(table)});
      db->nextFileNumber_ = f.hi + 1;
    }

    // 4. Replay the WAL, then keep appending to the same file.
    WriteAheadLog::replay(walPath(dir), db->memtable_.get());
    db->wal_ = std::make_unique<WriteAheadLog>(walPath(dir));
    if (!db->wal_->isOpen()) return nullptr;

    // A big WAL may refill the MemTable right away.
    if (db->memtable_->shouldFlush()) db->flush();
    db->maybeCompact();
    return db;
  } catch (const fs::filesystem_error&) {
    return nullptr;
  }
}

bool DB::put(const std::string& key, const std::string& value) {
  return apply(ValueType::kValue, key, value);
}

bool DB::remove(const std::string& key) {
  return apply(ValueType::kDeletion, key, "");
}

bool DB::apply(ValueType type, const std::string& key,
               const std::string& value) {
  if (closed_) return false;
  if (!wal_->append(type, key, value)) return false;

  if (type == ValueType::kDeletion) {
    memtable_->remove(key);
  } else {
    memtable_->put(key, value);
  }

  if (memtable_->shouldFlush()) flush();  // failure is fine, WAL has it
  return true;
}

bool DB::get(const std::string& key, std::string* out_value) const {
  // Newest data first. A tombstone ends the search just like a value does,
  // otherwise a deleted key would come back from an older table.
  switch (memtable_->get(key, out_value)) {
    case LookupResult::kFound:
      return true;
    case LookupResult::kDeleted:
      return false;
    case LookupResult::kNotFound:
      break;
  }
  for (auto it = tables_.rbegin(); it != tables_.rend(); ++it) {
    switch (it->table->get(key, out_value)) {
      case LookupResult::kFound:
        return true;
      case LookupResult::kDeleted:
        return false;
      case LookupResult::kNotFound:
        break;
    }
  }
  return false;
}

bool DB::flush() {
  if (memtable_->entryCount() == 0) return true;

  const std::string path = tablePath(dir_, nextFileNumber_, nextFileNumber_);
  if (!SSTable::write(path, memtable_->entries())) return false;

  auto table = SSTable::open(path);
  if (!table) {
    std::error_code ignored;
    fs::remove(path, ignored);  // don't leave a bad file that blocks open()
    return false;
  }
  tables_.push_back({nextFileNumber_, nextFileNumber_, path,
                     fs::file_size(path), std::move(table)});
  nextFileNumber_++;

  // The data is safe in the SSTable now, so the log and the MemTable can
  // start fresh. The log is closed before deleting (Windows needs that).
  wal_.reset();
  std::error_code ignored;
  fs::remove(walPath(dir_), ignored);
  wal_ = std::make_unique<WriteAheadLog>(walPath(dir_));
  memtable_ = std::make_unique<MemTable>(memtableBytes_);
  const bool walOk = wal_->isOpen();

  maybeCompact();
  return walOk;
}

// Keeps merging while there is a run of similar-sized tables. One merge can
// create a table that now matches its neighbours, so it loops.
void DB::maybeCompact() {
  while (true) {
    std::vector<uint64_t> sizes;
    for (const TableFile& t : tables_) sizes.push_back(t.bytes);
    size_t start = 0;
    if (!pickCompaction(sizes, &start)) return;
    if (!compactRun(start, start + kCompactionWidth)) return;
  }
}

bool DB::compactRun(size_t begin, size_t end) {
  try {
    std::vector<const SSTable*> inputs;
    for (size_t i = begin; i < end; i++) inputs.push_back(tables_[i].table.get());
    const uint64_t lo = tables_[begin].lo;
    const uint64_t hi = tables_[end - 1].hi;
    const std::string path = tablePath(dir_, hi, lo);

    // Tombstones may only go if this run starts at the oldest table. If
    // older tables exist, they might still hold the value a tombstone hides.
    if (!compactTables(inputs, path, /*dropTombstones=*/begin == 0))
      return false;

    auto merged = SSTable::open(path);
    if (!merged) {
      std::error_code ignored;
      fs::remove(path, ignored);
      return false;
    }

    // The merged file is committed. Swap it in, then delete the old files.
    std::vector<std::string> oldPaths;
    for (size_t i = begin; i < end; i++) oldPaths.push_back(tables_[i].path);
    tables_.erase(tables_.begin() + begin, tables_.begin() + end);
    tables_.insert(tables_.begin() + begin,
                   TableFile{lo, hi, path, fs::file_size(path),
                             std::move(merged)});
    std::error_code ignored;
    for (const std::string& p : oldPaths) fs::remove(p, ignored);
    return true;
  } catch (const std::exception&) {
    return false;  // tables stay as they were, nothing is lost
  }
}

bool DB::close() {
  if (closed_) return true;
  const bool flushed = flush();
  closed_ = true;
  return flushed;
}

}  // namespace shale