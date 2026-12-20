// test_db.cpp
//
// End-to-end tests through the public API only. A "crash" here means the DB
// object is destroyed without calling close(), so only the WAL remembers.
// A small MemTable limit forces many flushes, so reads really go to disk.

#include <cstdio>
#include <filesystem>
#include <string>

#include "check.h"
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

int main() {
  const std::string dir = "test_db_dir";
  fs::remove_all(dir);
  std::string value;

  // basic put, get, overwrite, delete
  {
    auto db = DB::open(dir);
    CHECK(db != nullptr);
    CHECK(db->put("a", "1"));
    CHECK(db->get("a", &value) && value == "1");
    CHECK(db->put("a", "2"));
    CHECK(db->get("a", &value) && value == "2");
    CHECK(db->remove("a"));
    CHECK(!db->get("a", &value));
    CHECK(!db->get("never-written", &value));
  }  // no close(): this is a crash
  fs::remove_all(dir);

  // crash recovery from the WAL only
  {
    auto db = DB::open(dir);
    db->put("x", "10");
    db->put("y", "20");
    db->remove("x");
  }
  {
    auto db = DB::open(dir);
    CHECK(db != nullptr);
    CHECK(!db->get("x", &value));
    CHECK(db->get("y", &value) && value == "20");
  }
  fs::remove_all(dir);

  // many writes, tiny MemTable: data must end up in SSTables and stay
  // readable, also after a crash and after a clean close
  {
    auto db = DB::open(dir, 200);
    for (int i = 0; i < 100; i++) CHECK(db->put(keyFor(i), "value" + std::to_string(i)));
    CHECK(countTables(dir) >= 1);
    for (int i = 0; i < 100; i++)
      CHECK(db->get(keyFor(i), &value) && value == "value" + std::to_string(i));
  }
  {
    auto db = DB::open(dir, 200);
    CHECK(db != nullptr);
    for (int i = 0; i < 100; i++)
      CHECK(db->get(keyFor(i), &value) && value == "value" + std::to_string(i));
    CHECK(db->close());
    CHECK(!db->put("late", "write"));  // closed DB refuses writes
  }
  {
    auto db = DB::open(dir, 200);
    CHECK(db != nullptr);
    CHECK(db->get(keyFor(57), &value) && value == "value57");
  }
  fs::remove_all(dir);

  // newest value wins across tables, and a delete is not undone by an
  // older table that still holds the value
  {
    auto db = DB::open(dir, 200);
    db->put("k", "old");
    for (int i = 0; i < 40; i++) db->put(keyFor(i), "filler-value");  // pushes "k" to disk
    CHECK(db->get("k", &value) && value == "old");
    db->put("k", "new");
    for (int i = 40; i < 80; i++) db->put(keyFor(i), "filler-value");
    CHECK(db->get("k", &value) && value == "new");
    db->remove("k");
    for (int i = 80; i < 120; i++) db->put(keyFor(i), "filler-value");
    CHECK(!db->get("k", &value));
  }
  {
    auto db = DB::open(dir, 200);
    CHECK(db != nullptr);
    CHECK(!db->get("k", &value));
  }
  fs::remove_all(dir);

  // a damaged SSTable makes open() fail instead of losing data quietly
  {
    {
      auto db = DB::open(dir);
      db->put("a", "1");
      CHECK(db->close());
    }
    std::string table;
    for (const auto& item : fs::directory_iterator(dir))
      if (item.path().extension() == ".sst") table = item.path().string();
    CHECK(!table.empty());
    fs::resize_file(table, 5);
    CHECK(DB::open(dir) == nullptr);
  }
  fs::remove_all(dir);

  std::cout << "All DB tests passed." << std::endl;
  return 0;
}