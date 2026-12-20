cmake_minimum_required(VERSION 3.14)
project(Shale VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(shale_core
    src/skiplist.cpp
    src/memtable.cpp
    src/wal.cpp
    src/sstable.cpp
    src/db.cpp
    src/bloom_filter.cpp
    src/compaction.cpp
)
target_include_directories(shale_core PUBLIC include)

add_executable(shale_app src/main.cpp)

enable_testing()

add_executable(test_skiplist tests/test_skiplist.cpp)
target_link_libraries(test_skiplist PRIVATE shale_core)
add_test(NAME SkipListTests COMMAND test_skiplist)

add_executable(test_memtable tests/test_memtable.cpp)
target_link_libraries(test_memtable PRIVATE shale_core)
add_test(NAME MemTableTests COMMAND test_memtable)

add_executable(test_wal_recovery tests/test_wal_recovery.cpp)
target_link_libraries(test_wal_recovery PRIVATE shale_core)
add_test(NAME WalRecoveryTests COMMAND test_wal_recovery)

add_executable(test_sstable tests/test_sstable.cpp)
target_link_libraries(test_sstable PRIVATE shale_core)
add_test(NAME SSTableTests COMMAND test_sstable)

add_executable(test_db tests/test_db.cpp)
target_link_libraries(test_db PRIVATE shale_core)
add_test(NAME DBTests COMMAND test_db)

add_executable(test_bloom_filter tests/test_bloom_filter.cpp)
target_link_libraries(test_bloom_filter PRIVATE shale_core)
add_test(NAME BloomFilterTests COMMAND test_bloom_filter)

add_executable(test_compaction tests/test_compaction.cpp)
target_link_libraries(test_compaction PRIVATE shale_core)
add_test(NAME CompactionTests COMMAND test_compaction)