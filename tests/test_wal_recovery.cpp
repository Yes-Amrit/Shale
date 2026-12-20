// test_wal_recovery.cpp
//
// "Crash" here means: the log object goes away, the MemTable is lost, and
// a new MemTable has to be rebuilt from the file alone.

#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "wal.h"

using namespace shale;

int main() {
  const std::string path = "test_wal.log";
  std::filesystem::remove(path);

  // no log file yet is fine
  {
    MemTable table;
    CHECK(WriteAheadLog::replay(path, &table) == 0);
  }

  // write, "crash", recover
  {
    WriteAheadLog wal(path);
    CHECK(wal.isOpen());
    CHECK(wal.append(ValueType::kValue, "a", "1"));
    CHECK(wal.append(ValueType::kValue, "b", "2"));
    CHECK(wal.append(ValueType::kValue, "a", "3"));
    CHECK(wal.append(ValueType::kDeletion, "b", ""));
  }
  {
    MemTable table;
    std::string value;
    CHECK(WriteAheadLog::replay(path, &table) == 4);
    CHECK(table.get("a", &value) == LookupResult::kFound && value == "3");
    CHECK(table.get("b", &value) == LookupResult::kDeleted);
  }

  // half-written last record gets cut off, and later writes still work
  const auto goodSize = std::filesystem::file_size(path);
  {
    std::ofstream out(path, std::ios::binary | std::ios::app);
    out << "junk-from-crash";
  }
  {
    MemTable table;
    CHECK(WriteAheadLog::replay(path, &table) == 4);
    CHECK(std::filesystem::file_size(path) == goodSize);
    WriteAheadLog wal(path);
    CHECK(wal.append(ValueType::kValue, "c", "4"));
  }
  {
    MemTable table;
    CHECK(WriteAheadLog::replay(path, &table) == 5);
  }

  // a flipped byte in the last record fails the checksum
  {
    std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(-1, std::ios::end);
    f.put('X');
  }
  {
    MemTable table;
    CHECK(WriteAheadLog::replay(path, &table) == 4);
    CHECK(table.get("c", nullptr) == LookupResult::kNotFound);
  }

  std::filesystem::remove(path);
  std::cout << "All WAL tests passed." << std::endl;
  return 0;
}