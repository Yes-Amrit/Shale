// skiplist.h
//
// This file defines a Skip List, which is the data structure sitting at the
// heart of the MemTable. Every write to Shale lands here first (after the
// WAL), so this structure needs to keep keys in sorted order at all times
// while staying fast on average. A Skip List gets us that with a much
// simpler implementation than a balanced tree (no rotations, no rebalancing
// logic) by using multiple "levels" of linked lists — higher levels skip
// over more nodes, letting search jump ahead instead of walking one node at
// a time. Insert, find, and remove all run in O(log n) on average because of
// this layered structure. This version is intentionally single-threaded and
// has no concurrency protection yet — that gets added later once this base
// version is proven correct.

#ifndef SHALE_SKIPLIST_H
#define SHALE_SKIPLIST_H

#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace shale {

// Ceiling on how many levels a node can occupy. 16 levels comfortably
// supports millions of entries before the odds of needing a 17th level
// become negligible (probability shrinks by half at every level).
constexpr int kMaxLevel = 16;

// Probability used by the coin flip when deciding how tall a new node
// should be. 0.5 is the standard choice from the original Pugh paper —
// it keeps the expected node height small while still giving enough
// "express lanes" for fast search.
constexpr double kLevelProbability = 0.5;

class SkipList {
 public:
  SkipList();
  ~SkipList();

  // Prevent copying — the list owns raw pointers internally, and a naive
  // copy would leave two lists pointing at the same nodes. Not needed for
  // this project, so it's simplest to just disable it outright.
  SkipList(const SkipList&) = delete;
  SkipList& operator=(const SkipList&) = delete;

  // Inserts a new key/value pair. If the key already exists, its value is
  // overwritten in place rather than creating a duplicate node.
  void insert(const std::string& key, const std::string& value);

  // Looks up a key. Returns true and fills `out_value` if found, otherwise
  // returns false and leaves `out_value` untouched.
  bool find(const std::string& key, std::string* out_value) const;

  // Removes a key if present. Returns true if something was actually
  // removed, false if the key didn't exist.
  bool remove(const std::string& key);

  // Returns how many keys are currently stored. Mainly used by tests and,
  // later, by the MemTable to decide when it's time to flush.
  size_t size() const { return size_; }

  // Returns all keys in sorted order. This walks the bottom level of the
  // list (level 0), which always contains every node — useful for tests
  // and eventually for iterating the MemTable during a flush.
  std::vector<std::string> sortedKeys() const;

  // Same walk as sortedKeys(), but returns key and value together, so the
  // MemTable doesn't have to search again for every key during a flush.
  std::vector<std::pair<std::string, std::string>> sortedEntries() const;

 private:
  // A single node in the list. `forward` holds one pointer per level this
  // node participates in — forward[0] is the normal "next node" pointer,
  // and forward[i] for higher i skips further ahead.
  struct Node {
    std::string key;
    std::string value;
    std::vector<Node*> forward;

    Node(std::string k, std::string v, int level)
        : key(std::move(k)), value(std::move(v)), forward(level, nullptr) {}
  };

  // Decides the height of a newly inserted node by flipping a biased coin
  // repeatedly — each "heads" bumps the node up one more level, capped at
  // kMaxLevel. This randomness is what keeps the list balanced on average
  // without needing any explicit rebalancing logic.
  int randomLevel();

  Node* head_;        // Sentinel node; holds no real key, just points into
                       // the list at every level.
  int level_;          // Highest level currently in use across the list.
  size_t size_;         // Number of real (non-sentinel) nodes stored.
  std::mt19937 rng_;    // Random engine driving randomLevel().
  std::uniform_real_distribution<double> coin_;  // Distribution for the
                                                  // coin flip in [0, 1).
};

}  // namespace shale

#endif  // SHALE_SKIPLIST_H