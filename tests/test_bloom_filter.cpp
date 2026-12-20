// test_bloom_filter.cpp
//
// Two promises to check: no false negatives (ever), and a low false-alarm
// rate. The hash is fixed, so the numbers below are the same on every run.

#include <string>

#include "bloom_filter.h"
#include "check.h"

using namespace shale;

int main() {
  // no false negatives
  BloomFilter filter(1000);
  for (int i = 0; i < 1000; i++) filter.add("present-" + std::to_string(i));
  for (int i = 0; i < 1000; i++)
    CHECK(filter.mayContain("present-" + std::to_string(i)));

  // false-alarm rate on keys that were never added (expected about 1%)
  int falseAlarms = 0;
  for (int i = 0; i < 10000; i++)
    if (filter.mayContain("absent-" + std::to_string(i))) falseAlarms++;
  std::cout << "false alarms: " << falseAlarms << " / 10000" << std::endl;
  CHECK(falseAlarms < 300);  // under 3%

  // saved and loaded filter gives the same answers
  std::string bytes;
  filter.serialize(&bytes);
  BloomFilter loaded;
  CHECK(BloomFilter::deserialize(bytes, &loaded));
  for (int i = 0; i < 1000; i++)
    CHECK(loaded.mayContain("present-" + std::to_string(i)));
  for (int i = 0; i < 1000; i++)
    CHECK(loaded.mayContain("absent-" + std::to_string(i)) ==
          filter.mayContain("absent-" + std::to_string(i)));

  // broken data is refused
  BloomFilter junk;
  CHECK(!BloomFilter::deserialize("short", &junk));
  CHECK(!BloomFilter::deserialize(bytes.substr(0, bytes.size() - 1), &junk));

  // empty filter: nothing is "maybe" by accident of sizing
  BloomFilter empty(0);
  CHECK(!empty.mayContain("anything"));

  std::cout << "All Bloom filter tests passed." << std::endl;
  return 0;
}