// test_skiplist.cpp
//
// Correctness tests for the Skip List. This structure underpins the
// MemTable, which underpins basically everything else in Shale, so it
// needs to be trustworthy before any other component is built on top of
// it. Rather than pull in a testing framework this early, these tests use
// plain asserts and a small hand-rolled runner — enough to catch real bugs
// without adding a dependency this early in the project. Each test prints
// its own pass/fail so a failure is easy to trace back to exactly which
// behavior broke. GoogleTest or Catch2 can replace this later once the
// project has more moving pieces worth testing together.

#include <algorithm>
#include <cassert>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#include "skiplist.h"

namespace {

// Small helper so each test can report itself consistently instead of
// repeating the same std::cout boilerplate everywhere.
void reportPass(const std::string& testName) {
  std::cout << "[PASS] " << testName << std::endl;
}

// Inserts 1000 random keys and checks that walking the list in order
// (via sortedKeys) produces an already-sorted sequence. This is really a
// test of the level-walking logic in insert() — if the update-array
// wiring were subtly wrong, this is where it would show up as an
// out-of-order or missing key.
void testThousandRandomInsertsStaySorted() {
  shale::SkipList list;
  std::mt19937 rng(42);  // fixed seed so failures are reproducible
  std::uniform_int_distribution<int> dist(0, 999999);

  std::vector<int> insertedKeys;
  for (int i = 0; i < 1000; i++) {
    int k = dist(rng);
    insertedKeys.push_back(k);
    list.insert(std::to_string(k), "value-" + std::to_string(k));
  }

  std::vector<std::string> keys = list.sortedKeys();
  assert(std::is_sorted(keys.begin(), keys.end()) &&
         "keys returned by sortedKeys() must be in ascending order");

  // Every value we successfully inserted should still be findable,
  // confirming find() agrees with what insert() actually stored.
  for (int k : insertedKeys) {
    std::string value;
    assert(list.find(std::to_string(k), &value) &&
           "previously inserted key should still be found");
  }

  reportPass("1000 random inserts stay sorted and findable");
}

// Confirms that inserting the same key twice updates the value in place
// instead of creating a second entry. If this were broken, size() would
// grow on the second insert and/or find() could return the stale value.
void testDuplicateKeyUpdatesValue() {
  shale::SkipList list;
  list.insert("shared-key", "first-value");
  list.insert("shared-key", "second-value");

  std::string value;
  bool found = list.find("shared-key", &value);
  assert(found && "key inserted twice should still be findable");
  assert(value == "second-value" &&
         "second insert with the same key should overwrite the first");
  assert(list.size() == 1 &&
         "inserting the same key twice must not create a duplicate node");

  reportPass("duplicate key insert updates value instead of duplicating");
}

// Basic delete behavior: after removing a key, find() should no longer
// see it.
void testRemoveMakesKeyUnfindable() {
  shale::SkipList list;
  list.insert("temp-key", "temp-value");

  bool removed = list.remove("temp-key");
  assert(removed && "remove() should return true for a key that existed");

  std::string value;
  bool found = list.find("temp-key", &value);
  assert(!found && "removed key should no longer be findable");

  reportPass("remove() makes key unfindable afterward");
}

// A key that's deleted and then re-inserted should behave like a brand
// new key — this catches bugs where a stale pointer or leftover level
// wiring from the deleted node interferes with the new insert.
void testDeleteThenReinsert() {
  shale::SkipList list;
  list.insert("cycle-key", "original-value");
  list.remove("cycle-key");
  list.insert("cycle-key", "new-value");

  std::string value;
  bool found = list.find("cycle-key", &value);
  assert(found && "key should be findable again after re-insertion");
  assert(value == "new-value" &&
         "re-inserted key should carry the new value, not the old one");

  reportPass("delete followed by re-insert works correctly");
}

// find() and remove() on a completely empty list should fail gracefully
// (return false) rather than crash. This mainly guards against null
// pointer dereferences in the level-walking loop when head_->forward[i]
// is nullptr at every level.
void testEmptyListDoesNotCrash() {
  shale::SkipList list;

  std::string value;
  bool found = list.find("anything", &value);
  assert(!found && "find() on an empty list should return false");

  bool removed = list.remove("anything");
  assert(!removed && "remove() on an empty list should return false");

  reportPass("find() and remove() on an empty list do not crash");
}

}  // namespace

int main() {
  testThousandRandomInsertsStaySorted();
  testDuplicateKeyUpdatesValue();
  testRemoveMakesKeyUnfindable();
  testDeleteThenReinsert();
  testEmptyListDoesNotCrash();

  std::cout << "\nAll skip list tests passed." << std::endl;
  return 0;
}