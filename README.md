# Shale

A log-structured merge-tree (LSM-tree) key-value storage engine, written from scratch in C++20 using only the standard library.

Shale is a small version of the design behind LevelDB, RocksDB and Cassandra: writes go to a log and an in-memory table, the in-memory table is flushed to disk as immutable sorted files, and those files are merged over time. I built it to understand how those engines work, one component at a time, with tests for each.

Repository: [github.com/Yes-Amrit/Shale](https://github.com/Yes-Amrit/Shale)

---

## Why an LSM-tree

A B-tree updates data in place, so a write can mean random disk I/O. An LSM-tree only appends (to a log) and writes whole new files, so writes stay sequential. The price is on the read side: a key can be in the MemTable or in any of several files, so reads have to check more places. Bloom filters and compaction exist to keep that cost down.

---

## Architecture

```
            put / get / delete
                    │
                    ▼
        ┌───────────────────────┐
        │   Write-Ahead Log     │  every write is appended here first
        └───────────┬───────────┘
                    ▼
        ┌───────────────────────┐
        │       MemTable        │  skip list, sorted, holds tombstones
        └───────────┬───────────┘
                    │ flush when it reaches 4 MB
                    ▼
   SSTables on disk, oldest ───────────► newest
   [ bloom | index | data ]  [ ... ]  [ ... ]  [ ... ]
                    │
                    │ 4 similar-sized neighbours → merge into 1
                    ▼
                compaction
```

**Write path.** `put` / `remove` append a checksummed record to the WAL, then update the MemTable. A delete is stored as a *tombstone*, not removed, so an older value in an SSTable can't reappear. When the MemTable reaches its size limit it is written out as a new SSTable, then the WAL is emptied.

**Read path.** `get` checks the MemTable, then the SSTables from newest to oldest. The first table that knows the key (value *or* tombstone) decides the answer. Each table asks its Bloom filter first, so most tables that don't have the key are skipped without touching the disk.

**Compaction.** After a flush, if 4 neighbouring tables are of similar size (largest ≤ 2× smallest), they are merged with a k-way merge. The newest version of each key wins. Tombstones are dropped only when the merge includes the oldest table, because otherwise an older table might still hold the value the tombstone hides.

**Recovery.** On open: load all SSTables, then replay the WAL into a new MemTable. A half-written record at the end of the WAL (a crash mid-write) is detected by its checksum and cut off. A compacted table's file name records which tables it replaced (`000004-000001.sst` replaces 1 to 4), so if a crash leaves the old files behind, `open()` deletes them.

---

## On-disk formats

```
WAL record   [crc32 4][key len 4][value len 4][type 1][key][value]

SSTable      [ data: records in key order, tombstones included ]
             [ bloom filter over every key ]
             [ sparse index: every 16th key + file offset ]
             [ footer: index offset, index count, bloom offset, crc32, magic ]

Files        wal.log
             000007.sst            flushed table
             000004-000001.sst     compacted table, replaced tables 1..4
```

---

## Components

| File | What it does |
|---|---|
| `skiplist` | Sorted in-memory structure behind the MemTable. O(log n) average insert / find / remove. |
| `memtable` | Wraps the skip list. Adds tombstones and byte-size tracking for the flush decision. |
| `wal` | Append-only log with a CRC per record. Replay stops at the first damaged record and trims it. |
| `sstable` | Immutable sorted file: Bloom filter, sparse index, whole-file CRC. Written to `.tmp`, then renamed. |
| `bloom_filter` | 10 bits per key, 7 hashes (double hashing over FNV-1a). Measured about 1% false alarms. |
| `compaction` | Chooses what to merge (size-tiered) and does the k-way merge. |
| `db` | Public API: `open`, `put`, `get`, `remove`, `close`. Ties everything together and handles recovery. |
| `coding` | Little-endian number encoding, record encoding and CRC32 shared by WAL and SSTable. |

---

## Building and testing

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

There are 7 test programs. The ones worth knowing about:

- **WAL:** recovery after a simulated crash, a junk tail left by a half-written record, and a flipped byte caught by the checksum.
- **SSTable:** lookups for keys that exist, are deleted, or are missing; damaged files are refused.
- **DB:** data survives a crash and a clean close; the newest value wins across tables; a delete is not undone by an older table.
- **Compaction:** the merge itself; and a randomized run of 400 writes and deletes with a tiny MemTable (many flushes and merges) where every key is checked against a plain `std::map`, before and after a crash and a reopen.
- **Crash during compaction:** a leftover set of old tables next to a merged table is cleaned up on open.

A "crash" in the tests means the database object is dropped without calling `close()`.

## Try it

```bash
./build/shale_app mydb
> put name Amrit Raj
> get name
> quit
```

Start it again with the same folder and the data is still there.

---

## Benchmarks

```bash
./build/bench_throughput [numKeys] [valueBytes]     # defaults: 100000, 100
```

**Setup:** Windows, MSYS2 UCRT64, GCC 16.1, Release build. CPU: AMD Ryzen 7 5800H with Radeon Graphics; RAM: 16.0 GB DDR4; SSD: 512GB NVMe SSD (Intel SSDPEKNU512GZ). 100K keys was run twice, 1M keys once.

| Keys | Sequential writes | Reopen after crash | Random read of existing key (avg / p99) | Random read of missing key (avg / p99) |
|---|---|---|---|---|
| 100K | 99K–104K ops/s (about 11–12 MB/s of key+value data) | 147–149 ms | 60–61 µs / 100–105 µs | 1.1–1.2 µs / 54–60 µs |
| 1M | 68K ops/s (7.7 MB/s) | 1.35 s | 64 µs / 109 µs | 1.4 µs / 56 µs |

- Writes include WAL appends, flushes and inline compaction.
- Reads are 20,000 random lookups with a fixed seed, timed one by one, after `close()` so every lookup goes through the SSTables (3 tables at 100K keys, 7 at 1M).
- The missing-key p99 (about 55 µs) matches the 1% of lookups where the Bloom filter gives a false alarm and the table is read for nothing.

**Bloom filter on vs off.** 8 tables with interleaved keys, so every table's key range covers every lookup, then 10,000 lookups for keys that don't exist:

| | Disk reads | Time |
|---|---|---|
| With Bloom filter | 666–669 | 0.04–0.05 s |
| Without | 80,000 | 4.2–4.7 s |

That is 99.2% of disk reads avoided. This is a deliberate worst case for the index alone, not a typical workload. The disk-read count is exact. The time difference depends on the OS file cache and on how costly opening a file is on this machine.

**Caveats.** One machine, a handful of runs. Reads are served from the OS file cache, not a cold disk. WAL writes are not `fsync`'ed (see below). Write throughput drops at 1M keys, which is consistent with compaction rewriting data, but I haven't measured that separately.

---

## Design decisions and trade-offs

- **Skip list for the MemTable.** O(log n) like a balanced tree, but with no rotations or rebalancing, so it is much simpler to write and test. The current version is single-threaded.
- **Tombstones instead of deleting.** Needed because the key may also exist in older SSTables. They are removed only when a compaction includes the oldest table.
- **Size-tiered compaction.** Simpler than leveled and cheaper in write amplification, but reads may have to check more tables. Only neighbouring tables are merged so the age order stays correct.
- **Atomic file replacement.** SSTables are written to `.tmp` and renamed, so a crash never leaves a half-written table under a real name.
- **No manifest file.** The set of live tables is found by scanning the folder, and compacted tables carry the range they replaced in their name. That is enough here. A manifest would be the cleaner design.
- **Checksums everywhere.** WAL records and SSTables carry a CRC32. A damaged SSTable makes `open()` fail instead of quietly losing data.

## Known limitations

- **No `fsync`.** The WAL is flushed to the OS, so data survives a crash of the program but not necessarily a power cut.
- **Single-threaded.** One thread uses the database. Compaction runs inline during a flush, so the write that triggers it waits for the merge.
- **Compaction loads the tables being merged into memory.** A streaming merge would be needed for large tables.
- **Slow-ish opens and reads.** `open()` reads every table fully to check its checksum, so reopen time grows with data size. Each lookup opens the file again, and there is no block cache; that is why a read costs about 60 µs.
- **No range scans, iterators, snapshots or transactions.** Keys and values are limited to 4 GB each by the 32-bit length fields (not tested at that size).

## Possible next steps

Keep file handles open and add a block cache; `fsync` with group commit; background compaction on its own thread; a manifest; range iterators; leveled compaction.

---

## Project summary (STAR)

**Situation.** Most simple file-backed key-value stores update data in place, so writes turn into random disk I/O. Production engines like LevelDB and RocksDB avoid that with an LSM-tree, but using them as a library hides how it actually works.

**Task.** Build a persistent key-value store from scratch in C++ with no database library, that recovers its data after a crash, keeps writes sequential, and keeps reads reasonable as files pile up.

**Action.**
- Wrote a skip list MemTable and wrapped it with tombstone-based deletes and size tracking.
- Built a write-ahead log where every record carries a CRC32. Replay stops at the first damaged record and trims it, so a crash in the middle of a write can't corrupt recovery or swallow later writes.
- Designed the SSTable format: sorted records, a sparse index (every 16th key) so a lookup reads one small block, a whole-file checksum, and write-to-temp-then-rename so tables appear atomically.
- Added a Bloom filter (double hashing, 10 bits per key) to each SSTable so lookups skip tables that can't hold the key.
- Wired it together in a `DB` class with an explicit ordering for crash safety: log before memory on writes, and new table before emptying the log on flush.
- Implemented size-tiered compaction with a heap-based k-way merge. Tombstones are dropped only when the oldest table is part of the merge. Merged tables record the range they replaced in their file name, so a crash mid-compaction is repaired on the next open.
- Wrote 7 test programs, including crash simulation, corruption detection, and a randomized comparison of the database against a `std::map`. Wrote a benchmark that can also run the same lookups with the Bloom filter switched off.

**Result.** A working engine that passes all its tests and recovers correctly after simulated crashes. On my machine it sustained about 100K sequential writes per second with 100-byte values (100K keys), served random reads from SSTables in about 60 µs on average, and the Bloom filters avoided 99.2% of disk reads for missing keys in an 8-table worst case. Known gaps (no `fsync`, single-threaded, inline compaction) are listed above.