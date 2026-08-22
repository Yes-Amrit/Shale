# Shale
 
A log-structured merge-tree (LSM-Tree) key-value storage engine, built from scratch in C++.
 
Shale implements the same core design used by production storage engines like **LevelDB**, **RocksDB**, and **Cassandra**: writes are buffered in memory and logged for durability, flushed to disk as immutable sorted files, and periodically compacted in the background to reclaim space and bound read latency.
 
Repository: [github.com/Yes-Amrit/Shale](https://github.com/Yes-Amrit/Shale)
 
---
 
## Why an LSM-Tree
 
Traditional B-Tree based stores update data in place, which means every write can trigger random disk I/O. An LSM-Tree instead **always writes sequentially** — new data is appended, never overwritten in place — and defers the cost of organizing that data to a background process (compaction). This trade-off makes writes extremely fast at the cost of slightly more expensive reads, which is why LSM-Trees are the backbone of most modern write-heavy systems (time-series databases, message queues, blockchain state stores, and mobile/embedded databases).
 
---

## Architecture
 
```
                         ┌─────────────┐
                         │   Client    │
                         │ Put/Get/Del │
                         └──────┬──────┘
                                │
                                ▼
                   ┌─────────────────────┐
                   │  Write-Ahead Log    │   Durability layer.
                   │       (WAL)         │   Every mutation is appended
                   └──────────┬──────────┘   here before touching memory.
                              │
                              ▼
                    ┌────────────────────┐
                    │      MemTable      │   In-memory, sorted (Skip List).
                    │   (Skip List)      │   Serves all recent writes.
                    └──────────┬─────────┘
                               │  flush when full
                               ▼
        ┌───────────────────────────────────────────┐
        │                    Disk                   │
        │                                           │
        │   Level 0   [SSTable] [SSTable] [SSTable] │  Newest, may overlap
        │                    │                      │
        │                    ▼ background compaction│
        │   Level 1   [SSTable]   [SSTable]         │  Larger, non-overlapping
        │                │                          │
        │                ▼  merge, drop tombstones  │
        │   Level N   [ ─────────  SSTable  ───── ] │  Coldest, largest
        │                                           │
        └───────────────────────────────────────────┘
 
  Each SSTable carries a Bloom Filter, checked before disk I/O
  to skip files that provably do not contain the requested key.
```
 
**Read path:** `Get(key)` checks the MemTable first (freshest data), then consults each SSTable level from newest to oldest — skipping any file whose Bloom filter reports the key cannot be present — until a match or a definitive "not found" is reached.
 
**Write path:** `Put(key, value)` is appended to the WAL for crash durability, then inserted into the in-memory Skip List. When the MemTable exceeds a size threshold, it is frozen and flushed to disk as a new immutable, sorted SSTable.
 
**Compaction:** A background process periodically merges SSTables within and across levels, discarding obsolete/overwritten values and tombstoned (deleted) keys, keeping read amplification bounded as data grows.
 
---
 
## Components
 
| Component | Responsibility |
|---|---|
| `skiplist.h/.cpp` | Ordered, in-memory data structure backing the MemTable — O(log n) average insert/find/delete |
| `wal.h/.cpp` | Append-only durability log; replayed on startup to recover unflushed writes after a crash |
| `memtable.h/.cpp` | Write-facing wrapper around the Skip List; tracks size and triggers flush |
| `sstable.h/.cpp` | Immutable, sorted on-disk file format with an index block for fast lookup |
| `bloom_filter.h/.cpp` | Probabilistic membership filter attached to each SSTable to avoid unnecessary disk reads |
| `compaction.h/.cpp` | Background merge process that consolidates SSTables and removes stale/deleted data |
| `db.h/.cpp` | Public API surface: `Open`, `Put`, `Get`, `Delete`, `Close` |
 
---