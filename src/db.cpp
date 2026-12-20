// db.cpp
//
// The order of steps matters more than the code itself:
//
//  - put:   log first, memory second. If I crash in between, replay fixes
//           it. The other way round could lose a write I already confirmed.
//  - flush: write the SSTable completely, THEN empty the WAL. A crash
//           between the two just replays the same data twice, which is
//           harmless. Emptying first could lose data.

#include "db.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace shale {

namespace fs = std::filesystem;

namespace {

std::string walPath(const std::string& dir) {
  return (fs::path(dir) / "wal.log").string();
}

// 000042.sst. Zero padding keeps the files in order when listed.
std::string tablePath(const std::string& dir, uint64_t number) {
  std::string digits = std::to_string(number);
  if (digits.size() < 6) digits.insert(0, 6 - digits.size(), '0');
  return (fs::path(dir) / (digits + ".sst")).string();
}

bool allDigits(const std::string& s) {
  return !s.empty() &&
         std::all_of(s.begin(), s.end(),
                     [](unsigned char c) { return c >= '0' && c <= '9'; });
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

    // 1. Find the SSTables. A leftover .tmp file is a flush that crashed
    //    halfway, it was never a real table, so it is deleted.
    std::vector<std::pair<uint64_t, std::string>> files;
    for (const auto& item : fs::directory_iterator(dir)) {
      const fs::path p = item.path();
      if (p.extension() == ".tmp") {
        fs::remove(p);
      } else if (p.extension() == ".sst" && allDigits(p.stem().string())) {
        files.emplace_back(std::stoull(p.stem().string()), p.string());
      }
    }
    std::sort(files.begin(), files.end());

    // 2. Load them oldest to newest.
    for (const auto& [number, path] : files) {
      auto table = SSTable::open(path);
      if (!table) return nullptr;
      db->tables_.push_back(std::move(table));
      db->nextFileNumber_ = number + 1;
    }

    // 3. Replay the WAL, then keep appending to the same file.
    WriteAheadLog::replay(walPath(dir), db->memtable_.get());
    db->wal_ = std::make_unique<WriteAheadLog>(walPath(dir));
    if (!db->wal_->isOpen()) return nullptr;

    // A big WAL may refill the MemTable right away.
    if (db->memtable_->shouldFlush()) db->flush();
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
    switch ((*it)->get(key, out_value)) {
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

  const std::string path = tablePath(dir_, nextFileNumber_);
  if (!SSTable::write(path, memtable_->entries())) return false;

  auto table = SSTable::open(path);
  if (!table) {
    std::error_code ignored;
    fs::remove(path, ignored);  // don't leave a bad file that blocks open()
    return false;
  }
  tables_.push_back(std::move(table));
  nextFileNumber_++;

  // The data is safe in the SSTable now, so the log and the MemTable can
  // start fresh. The log is closed before deleting (Windows needs that).
  wal_.reset();
  std::error_code ignored;
  fs::remove(walPath(dir_), ignored);
  wal_ = std::make_unique<WriteAheadLog>(walPath(dir_));
  memtable_ = std::make_unique<MemTable>(memtableBytes_);
  return wal_->isOpen();
}

bool DB::close() {
  if (closed_) return true;
  const bool flushed = flush();
  closed_ = true;
  return flushed;
}

}  // namespace shale