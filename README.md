# Shale
 
A log-structured merge-tree (LSM-Tree) key-value storage engine, built from scratch in C++.
 
Shale implements the same core design used by production storage engines like **LevelDB**, **RocksDB**, and **Cassandra**: writes are buffered in memory and logged for durability, flushed to disk as immutable sorted files, and periodically compacted in the background to reclaim space and bound read latency.
 
Repository: [github.com/Yes-Amrit/Shale](https://github.com/Yes-Amrit/Shale)
 
---
 
## Why an LSM-Tree
 
Traditional B-Tree based stores update data in place, which means every write can trigger random disk I/O. An LSM-Tree instead **always writes sequentially** — new data is appended, never overwritten in place — and defers the cost of organizing that data to a background process (compaction). This trade-off makes writes extremely fast at the cost of slightly more expensive reads, which is why LSM-Trees are the backbone of most modern write-heavy systems (time-series databases, message queues, blockchain state stores, and mobile/embedded databases).
 
---