// skiplist.cpp
//
// Implementation of the Skip List declared in skiplist.h. The core trick
// used everywhere below is the "update array" pattern: before doing an
// insert or delete, we walk down from the top level to the bottom,
// recording at each level the last node we passed before either finding
// the target key or dropping past it. That array of "last node per level"
// tells us exactly which forward pointers need to be rewired when we
// splice a node in or unlink one out. Every one of insert/find/remove
// shares this same walk, just with slightly different behavior once the
// target position is found.

#include "skiplist.h"

namespace shale {

SkipList::SkipList()
    : level_(1),
      size_(0),
      rng_(std::random_device{}()),
      coin_(0.0, 1.0) {
  // The head is a dummy node that never holds real data. It exists purely
  // so every level has a defined starting point to walk from — this way
  // insert/remove don't need special-case code for "the list is empty" or
  // "we're inserting at the very front."
  head_ = new Node("", "", kMaxLevel);
}

SkipList::~SkipList() {
  // Walk the bottom level (which touches every node exactly once) and
  // free each one. Higher-level forward pointers don't need separate
  // cleanup since they point at the same nodes we're already freeing here.
  Node* current = head_->forward[0];
  while (current != nullptr) {
    Node* next = current->forward[0];
    delete current;
    current = next;
  }
  delete head_;
}

int SkipList::randomLevel() {
  int lvl = 1;
  // Keep "flipping heads" to climb a level, stopping at the cap so we
  // never allocate a forward vector bigger than head_'s.
  while (coin_(rng_) < kLevelProbability && lvl < kMaxLevel) {
    lvl++;
  }
  return lvl;
}

void SkipList::insert(const std::string& key, const std::string& value) {
  // update[i] will hold the node just before the insertion point at
  // level i, once the walk below finishes.
  std::vector<Node*> update(kMaxLevel, head_);
  Node* current = head_;

  // Start at the highest active level and drop down one level at a time,
  // moving right as far as possible without overshooting the key.
  for (int i = level_ - 1; i >= 0; i--) {
    while (current->forward[i] != nullptr &&
           current->forward[i]->key < key) {
      current = current->forward[i];
    }
    update[i] = current;
  }

  // current->forward[0] is now either the node holding `key` (if it
  // already exists) or the node right after where it should go.
  current = current->forward[0];

  if (current != nullptr && current->key == key) {
    // Key already present — this is an update, not a fresh insert, so we
    // don't touch size_ or allocate a new node.
    current->value = value;
    return;
  }

  // Key doesn't exist yet — decide how tall the new node should be and
  // grow the list's active level if this node reaches higher than
  // anything inserted so far.
  int newLevel = randomLevel();
  if (newLevel > level_) {
    for (int i = level_; i < newLevel; i++) {
      update[i] = head_;
    }
    level_ = newLevel;
  }

  Node* newNode = new Node(key, value, newLevel);
  for (int i = 0; i < newLevel; i++) {
    newNode->forward[i] = update[i]->forward[i];
    update[i]->forward[i] = newNode;
  }
  size_++;
}

bool SkipList::find(const std::string& key, std::string* out_value) const {
  Node* current = head_;
  for (int i = level_ - 1; i >= 0; i--) {
    while (current->forward[i] != nullptr &&
           current->forward[i]->key < key) {
      current = current->forward[i];
    }
  }
  current = current->forward[0];

  if (current != nullptr && current->key == key) {
    if (out_value != nullptr) {
      *out_value = current->value;
    }
    return true;
  }
  return false;
}

bool SkipList::remove(const std::string& key) {
  std::vector<Node*> update(kMaxLevel, head_);
  Node* current = head_;

  for (int i = level_ - 1; i >= 0; i--) {
    while (current->forward[i] != nullptr &&
           current->forward[i]->key < key) {
      current = current->forward[i];
    }
    update[i] = current;
  }
  current = current->forward[0];

  if (current == nullptr || current->key != key) {
    // Nothing to remove — key was never in the list.
    return false;
  }

  // Unlink the target node from every level it participates in by
  // pointing each predecessor past it.
  for (int i = 0; i < level_; i++) {
    if (update[i]->forward[i] != current) {
      // This node doesn't exist at level i, so there's nothing to
      // rewire here — the levels above its own height simply skip it.
      break;
    }
    update[i]->forward[i] = current->forward[i];
  }

  delete current;
  size_--;

  // If removing this node emptied out the topmost levels, shrink level_
  // so future walks don't waste time scanning levels with nothing on them.
  while (level_ > 1 && head_->forward[level_ - 1] == nullptr) {
    level_--;
  }

  return true;
}

std::vector<std::string> SkipList::sortedKeys() const {
  std::vector<std::string> keys;
  keys.reserve(size_);
  Node* current = head_->forward[0];
  while (current != nullptr) {
    keys.push_back(current->key);
    current = current->forward[0];
  }
  return keys;
}

std::vector<std::pair<std::string, std::string>> SkipList::sortedEntries()
    const {
  std::vector<std::pair<std::string, std::string>> entries;
  entries.reserve(size_);
  Node* current = head_->forward[0];
  while (current != nullptr) {
    entries.emplace_back(current->key, current->value);
    current = current->forward[0];
  }
  return entries;
}

}  // namespace shale