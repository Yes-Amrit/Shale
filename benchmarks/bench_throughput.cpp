// bench_throughput.cpp
//
// Measures what Shale actually does, on the machine it runs on:
//   1. sequential write throughput (includes flushes and compaction)
//   2. time to reopen after a crash (WAL replay + loading tables)
//   3. random read latency, for keys that exist and keys that don't
//   4. what the Bloom filter saves, measured by running the same missing-key
//      lookups with the filter on and off
//
// Usage: bench_throughput [numKeys] [valueBytes]   (defaults 100000, 100)
//
// Things to keep in mind when quoting the numbers:
//  - Use a Release build. A Debug build is several times slower.
//  - Reads come from the OS page cache, not a cold disk, so the Bloom
//    filter's TIME saving is understated. Its saving in disk reads is exact.
//  - WAL writes are flushed to the OS but not fsync'ed (see wal.h).
//  - One machine, one run. Run it a few times and report a range.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "db.h"
#include "sstable.h"

using namespace shale;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

std::string keyFor(uint64_t n) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "key%010llu",
                static_cast<unsigned long long>(n));
  return buf;
}

double secondsSince(Clock::time_point start) {
  return std::chrono::duration<double>(Clock::now() - start).count();
}

struct Latency {
  double avgUs, p50Us, p99Us;
};

Latency summarize(std::vector<uint64_t>* ns) {
  std::sort(ns->begin(), ns->end());
  uint64_t sum = 0;
  for (uint64_t v : *ns) sum += v;
  const auto at = [&](double q) {
    return static_cast<double>((*ns)[static_cast<size_t>(q * (ns->size() - 1))]) / 1000.0;
  };
  return {static_cast<double>(sum) / ns->size() / 1000.0, at(0.50), at(0.99)};
}

int countTables(const std::string& dir) {
  int count = 0;
  for (const auto& item : fs::directory_iterator(dir))
    if (item.path().extension() == ".sst") count++;
  return count;
}

// Random lookups, each timed on its own. `suffix` turns an existing key
// into one that is NOT in the database but still inside the key range.
Latency timeReads(const DB& db, uint64_t numKeys, size_t reads,
                  const std::string& suffix, size_t* hits) {
  std::mt19937_64 rng(42);  // fixed seed: same lookups every run
  std::vector<uint64_t> ns;
  ns.reserve(reads);
  std::string value;
  *hits = 0;
  for (size_t i = 0; i < reads; i++) {
    const std::string key = keyFor(rng() % numKeys) + suffix;
    const auto start = Clock::now();
    const bool found = db.get(key, &value);
    ns.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(
                     Clock::now() - start)
                     .count());
    if (found) (*hits)++;
  }
  return summarize(&ns);
}

}  // namespace

int main(int argc, char** argv) {
  const uint64_t numKeys = argc > 1 ? std::stoull(argv[1]) : 100000;
  const size_t valueBytes = argc > 2 ? std::stoull(argv[2]) : 100;
  const size_t reads = 20000;
  const std::string dir = "bench_db";
  const std::string value(valueBytes, 'x');

#ifdef NDEBUG
  const char* build = "Release";
#else
  const char* build = "DEBUG (numbers are NOT representative)";
#endif
  std::cout << "Shale benchmark | build: " << build << " | keys: " << numKeys
            << " | value: " << valueBytes << " B\n\n";

  fs::remove_all(dir);

  // ---- 1. sequential writes ----
  double writeSeconds = 0;
  {
    auto db = DB::open(dir);
    if (!db) { std::cerr << "open failed\n"; return 1; }
    const auto start = Clock::now();
    for (uint64_t i = 0; i < numKeys; i++) {
      if (!db->put(keyFor(i), value)) { std::cerr << "put failed\n"; return 1; }
    }
    writeSeconds = secondsSince(start);
    // no close(): the DB is dropped like a crash, so step 2 has real work
  }
  const double writeMB =
      static_cast<double>(numKeys) * (keyFor(0).size() + valueBytes) / 1e6;
  const int tablesAfterWrite = countTables(dir);
  const auto walBytes = fs::exists(dir + "/wal.log") ? fs::file_size(dir + "/wal.log") : 0;

  // ---- 2. reopen after a crash ----
  const auto reopenStart = Clock::now();
  auto db = DB::open(dir);
  const double reopenMs = secondsSince(reopenStart) * 1000.0;
  if (!db) { std::cerr << "reopen failed\n"; return 1; }

  // ---- 3. random reads ----
  // close() flushes the MemTable first, so every lookup below goes through
  // the SSTable path (Bloom filter, index, one block read) and not RAM.
  db->close();
  const int tablesAtRead = countTables(dir);
  size_t presentHits = 0, missingHits = 0;
  const Latency present = timeReads(*db, numKeys, reads, "", &presentHits);
  const Latency missing = timeReads(*db, numKeys, reads, "x", &missingHits);
  if (presentHits != reads || missingHits != 0) {
    std::cerr << "WRONG RESULTS: hits=" << presentHits << " missing-hits="
              << missingHits << "\n";
    return 1;
  }
  db.reset();
  fs::remove_all(dir);

  // ---- 4. Bloom filter on vs off ----
  // 8 tables with interleaved keys (table t holds every 8th key), so every
  // table's key range covers every lookup. That is the worst case for the
  // sparse index alone and the case the filter is made for.
  const int kTables = 8;
  const size_t missingLookups = 10000;
  fs::create_directories(dir);
  for (int t = 0; t < kTables; t++) {
    std::vector<Entry> entries;
    for (uint64_t i = t; i < numKeys; i += kTables)
      entries.push_back({keyFor(i), value, ValueType::kValue});
    if (!SSTable::write(dir + "/t" + std::to_string(t) + ".sst", entries)) {
      std::cerr << "table write failed\n";
      return 1;
    }
  }
  uint64_t readsWith = 0, readsWithout = 0;
  double secondsWith = 0, secondsWithout = 0;
  for (const bool useBloom : {true, false}) {
    std::vector<std::unique_ptr<SSTable>> tables;
    for (int t = 0; t < kTables; t++)
      tables.push_back(SSTable::open(dir + "/t" + std::to_string(t) + ".sst", useBloom));
    std::mt19937_64 rng(7);
    std::string out;
    const auto start = Clock::now();
    for (size_t i = 0; i < missingLookups; i++) {
      const std::string key = keyFor(rng() % numKeys) + "x";
      for (const auto& table : tables) table->get(key, &out);
    }
    const double elapsed = secondsSince(start);
    uint64_t blockReads = 0;
    for (const auto& table : tables) blockReads += table->blockReads();
    (useBloom ? readsWith : readsWithout) = blockReads;
    (useBloom ? secondsWith : secondsWithout) = elapsed;
  }
  fs::remove_all(dir);

  // ---- report ----
  std::printf("Sequential writes\n");
  std::printf("  %.0f ops/s, %.1f MB/s  (%llu keys in %.2f s)\n",
              numKeys / writeSeconds, writeMB / writeSeconds,
              static_cast<unsigned long long>(numKeys), writeSeconds);
  std::printf("  SSTables on disk after load: %d (after compaction)\n", tablesAfterWrite);
  std::printf("\nReopen after crash\n");
  std::printf("  %.1f ms  (WAL %llu bytes, %d tables)\n", reopenMs,
              static_cast<unsigned long long>(walBytes), tablesAfterWrite);
  std::printf("\nRandom reads from SSTables (%d tables), %zu lookups each\n",
              tablesAtRead, reads);
  std::printf("  existing keys: avg %.1f us, p50 %.1f us, p99 %.1f us\n",
              present.avgUs, present.p50Us, present.p99Us);
  std::printf("  missing keys:  avg %.1f us, p50 %.1f us, p99 %.1f us\n",
              missing.avgUs, missing.p50Us, missing.p99Us);
  std::printf("\nBloom filter, %zu missing-key lookups across %d tables\n",
              missingLookups, kTables);
  std::printf("  with filter:    %llu disk reads, %.2f s\n",
              static_cast<unsigned long long>(readsWith), secondsWith);
  std::printf("  without filter: %llu disk reads, %.2f s\n",
              static_cast<unsigned long long>(readsWithout), secondsWithout);
  std::printf("  disk reads avoided: %.1f%%\n",
              100.0 * (1.0 - static_cast<double>(readsWith) / readsWithout));
  return 0;
}