// test_sstable.cpp
//
// Uses 100 keys so the sparse index has several blocks to choose from.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "sstable.h"

using namespace shale;

// k000, k002, k004 ... padded so string order matches number order.
static std::string keyFor(int n) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "k%03d", n);
  return buf;
}

int main() {
  const std::string path = "test_table.sst";
  std::filesystem::remove(path);

  MemTable mem;
  for (int i = 0; i < 100; i++)
    mem.put(keyFor(i * 2), "v" + std::to_string(i * 2));
  mem.remove(keyFor(50));
  CHECK(SSTable::write(path, mem.entries()));

  {
    auto table = SSTable::open(path);
    CHECK(table != nullptr);

    std::string value;
    for (int i = 0; i < 100; i++) {
      if (i * 2 == 50) continue;
      CHECK(table->get(keyFor(i * 2), &value) == LookupResult::kFound);
      CHECK(value == "v" + std::to_string(i * 2));
    }
    CHECK(table->get(keyFor(50), &value) == LookupResult::kDeleted);

    // before the first key, between two keys, after the last key
    CHECK(table->get("a", &value) == LookupResult::kNotFound);
    CHECK(table->get(keyFor(31), &value) == LookupResult::kNotFound);
    CHECK(table->get("z", &value) == LookupResult::kNotFound);

    CHECK(table->entries().size() == 100);
  }

  // Bloom filter: 1000 keys that are NOT in the file, but sit inside its
  // key range, so the sparse index alone would send every one to disk.
  {
    auto table = SSTable::open(path);
    CHECK(table != nullptr);
    std::string value;
    for (int i = 0; i < 100; i++)
      for (int j = 0; j < 10; j++)
        CHECK(table->get(keyFor(i * 2) + "-" + std::to_string(j), &value) ==
              LookupResult::kNotFound);
    std::cout << "disk reads for 1000 absent keys: " << table->blockReads()
              << std::endl;
    CHECK(table->blockReads() < 50);  // without the filter it would be 1000
  }

  // a damaged file must be refused
  {
    std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(12);
    f.put('X');
  }
  CHECK(SSTable::open(path) == nullptr);
  CHECK(SSTable::open("does_not_exist.sst") == nullptr);

  std::filesystem::remove(path);
  std::cout << "All SSTable tests passed." << std::endl;
  return 0;
}