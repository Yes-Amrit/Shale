// test_memtable.cpp
//
// Tests for the MemTable: tombstones, size tracking and sorted output.
// I use my own CHECK instead of assert, because assert is switched off in
// Release builds and the tests would "pass" without checking anything.

#include <cstdlib>
#include <iostream>
#include <string>

#include "memtable.h"

#define CHECK(cond)                                             \
  do {                                                          \
    if (!(cond)) {                                              \
      std::cerr << "[FAIL] line " << __LINE__ << ": " << #cond \
                << std::endl;                                   \
      std::exit(1);                                             \
    }                                                           \
  } while (0)

using shale::LookupResult;

int main() {
  // put, get, and a key that was never written
  {
    shale::MemTable table;
    std::string value;
    table.put("a", "1");
    CHECK(table.get("a", &value) == LookupResult::kFound && value == "1");
    CHECK(table.get("missing", &value) == LookupResult::kNotFound);
  }

  // delete leaves a tombstone, and put brings the key back
  {
    shale::MemTable table;
    std::string value;
    table.put("a", "1");
    table.remove("a");
    CHECK(table.get("a", &value) == LookupResult::kDeleted);
    CHECK(table.entryCount() == 1);
    table.put("a", "2");
    CHECK(table.get("a", &value) == LookupResult::kFound && value == "2");
  }

  // deleting an unseen key must still be recorded
  {
    shale::MemTable table;
    table.remove("only-on-disk");
    CHECK(table.get("only-on-disk", nullptr) == LookupResult::kDeleted);
  }

  // empty value is a real value, not a delete
  {
    shale::MemTable table;
    table.put("a", "");
    CHECK(table.get("a", nullptr) == LookupResult::kFound);
  }

  // size follows inserts, overwrites and deletes
  {
    shale::MemTable table;
    table.put("key", "value");  // 3 + 1 + 5
    CHECK(table.approximateBytes() == 9);
    table.put("key", "hi");     // 3 + 1 + 2
    CHECK(table.approximateBytes() == 6);
    table.remove("key");        // 3 + 1
    CHECK(table.approximateBytes() == 4);
  }

  // flush signal
  {
    shale::MemTable table(10);
    table.put("a", "123");  // 5 bytes
    CHECK(!table.shouldFlush());
    table.put("b", "123");  // 10 bytes
    CHECK(table.shouldFlush());
  }

  // entries come out sorted, tombstones included
  {
    shale::MemTable table;
    table.put("c", "3");
    table.put("a", "1");
    table.remove("b");
    auto all = table.entries();
    CHECK(all.size() == 3);
    CHECK(all[0].key == "a" && all[0].value == "1");
    CHECK(all[1].key == "b" && all[1].type == shale::ValueType::kDeletion);
    CHECK(all[2].key == "c");
  }

  std::cout << "All memtable tests passed." << std::endl;
  return 0;
}