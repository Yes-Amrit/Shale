// test_compaction.cpp
//
// Three layers: the merge itself, the choice of what to merge, and the
// whole DB. The DB test compares every key against a plain std::map, which
// is the simplest possible "correct database".

#include <cstdio>
#include <filesystem>
#include <map>
#include <string>

#include "check.h"
#include "compaction.h"
#include "db.h"

using namespace shale;
namespace fs = std::filesystem;

static std::string keyFor(int n) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "key%03d", n);
  return buf;
}

static int countTables(const std::string& dir) {
  int count = 0;
  for (const auto& item : fs::directory_iterator(dir))
    if (item.path().extension() == ".sst") count++;
  return count;
}

static void checkAgainstModel(DB* db, const std::map<std::string, std::string>& model) {
  std::string value;
  for (int i = 0; i < 50; i++) {
    const auto it = model.find(keyFor(i));
    if (it == model.end()) {
      CHECK(!db->get(keyFor(i), &value));
    } else {
      CHECK(db->get(keyFor(i), &value) && value == it->second);
    }
  }
}

int main() {
  // --- the merge: newest wins, tombstones dropped only when allowed ---
  {
    MemTable m1, m2, m3;
    m1.put("a", "1"); m1.put("b", "2"); m1.put("c", "3");   // oldest
    m2.put("b", "20"); m2.remove("c");
    m3.put("d", "4"); m3.remove("a");                        // newest
    CHECK(SSTable::write("c1.sst", m1.entries()));
    CHECK(SSTable::write("c2.sst", m2.entries()));
    CHECK(SSTable::write("c3.sst", m3.entries()));
    auto t1 = SSTable::open("c1.sst");
    auto t2 = SSTable::open("c2.sst");
    auto t3 = SSTable::open("c3.sst");
    CHECK(t1 && t2 && t3);
    const std::vector<const SSTable*> inputs = {t1.get(), t2.get(), t3.get()};

    CHECK(compactTables(inputs, "keep.sst", false));
    auto keep = SSTable::open("keep.sst");
    CHECK(keep != nullptr);
    auto kept = keep->entries();
    CHECK(kept.size() == 4);  // a(deleted) b=20 c(deleted) d=4
    CHECK(kept[0].key == "a" && kept[0].type == ValueType::kDeletion);
    CHECK(kept[1].key == "b" && kept[1].value == "20");
    CHECK(kept[2].key == "c" && kept[2].type == ValueType::kDeletion);
    CHECK(kept[3].key == "d" && kept[3].value == "4");

    CHECK(compactTables(inputs, "drop.sst", true));
    auto drop = SSTable::open("drop.sst");
    CHECK(drop != nullptr);
    auto dropped = drop->entries();
    CHECK(dropped.size() == 2);  // only b=20 and d=4 are left
    CHECK(dropped[0].key == "b" && dropped[1].key == "d");

    for (const char* f : {"c1.sst", "c2.sst", "c3.sst", "keep.sst", "drop.sst"})
      fs::remove(f);
  }

  // --- choosing what to merge ---
  {
    size_t start = 99;
    CHECK(!pickCompaction({100, 100, 100}, &start));
    CHECK(pickCompaction({100, 100, 100, 100}, &start) && start == 0);
    CHECK(pickCompaction({100, 1000, 100, 100, 100, 100}, &start) && start == 2);
    CHECK(!pickCompaction({100, 1000, 100, 1000}, &start));
    CHECK(!pickCompaction({100, 100, 100, 500}, &start));  // too different
  }

  // --- the whole DB, many flushes, overwrites and deletes ---
  const std::string dir = "test_compaction_dir";
  fs::remove_all(dir);
  std::map<std::string, std::string> model;
  {
    auto db = DB::open(dir, 200);
    CHECK(db != nullptr);
    for (int i = 0; i < 400; i++) {
      const std::string k = keyFor((i * 7) % 50);
      if (i % 5 == 4) {
        CHECK(db->remove(k));
        model.erase(k);
      } else {
        const std::string v = "value-" + std::to_string(i);
        CHECK(db->put(k, v));
        model[k] = v;
      }
    }
    checkAgainstModel(db.get(), model);
    std::cout << "tables after 400 writes: " << countTables(dir) << std::endl;
    CHECK(countTables(dir) <= 8);  // without compaction it would be ~35
  }
  {  // after a crash
    auto db = DB::open(dir, 200);
    CHECK(db != nullptr);
    checkAgainstModel(db.get(), model);
    CHECK(db->close());
  }
  {  // after a clean close
    auto db = DB::open(dir, 200);
    CHECK(db != nullptr);
    checkAgainstModel(db.get(), model);
  }
  fs::remove_all(dir);

  // --- crash between "merged table written" and "old tables deleted" ---
  // Table 1 and 2 are old, 000002-000001 is the merged result. open() must
  // notice the merged file covers 1..2 and delete the leftovers.
  {
    fs::create_directories(dir);
    MemTable old1, old2, merged;
    old1.put("k", "from-table-1");
    old2.put("k", "from-table-2");
    merged.put("k", "from-merged");
    CHECK(SSTable::write(dir + "/000001.sst", old1.entries()));
    CHECK(SSTable::write(dir + "/000002.sst", old2.entries()));
    CHECK(SSTable::write(dir + "/000002-000001.sst", merged.entries()));
    CHECK(countTables(dir) == 3);

    auto db = DB::open(dir);
    CHECK(db != nullptr);
    CHECK(countTables(dir) == 1);
    std::string value;
    CHECK(db->get("k", &value) && value == "from-merged");
  }
  fs::remove_all(dir);

  std::cout << "All compaction tests passed." << std::endl;
  return 0;
}