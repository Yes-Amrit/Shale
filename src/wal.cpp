// wal.cpp
//
// Append is simple: build the bytes, put a checksum in front, write, flush.
// Replay does the reverse and trusts nothing until the checksum matches.

#include "wal.h"

#include <filesystem>
#include <iterator>

#include "coding.h"

namespace shale {

WriteAheadLog::WriteAheadLog(const std::string& path)
    : out_(path, std::ios::binary | std::ios::app) {}

bool WriteAheadLog::append(ValueType type, const std::string& key,
                           const std::string& value) {
  std::string body;
  encodeRecord(&body, {key, value, type});

  std::string record;
  putU32(&record, crc32(body.data(), body.size()));
  record += body;

  out_.write(record.data(), static_cast<std::streamsize>(record.size()));
  out_.flush();
  return out_.good();
}

size_t WriteAheadLog::replay(const std::string& path, MemTable* table) {
  std::string data;
  {
    std::ifstream in(path, std::ios::binary);
    if (!in) return 0;  // no log yet: first run
    data.assign(std::istreambuf_iterator<char>(in),
                std::istreambuf_iterator<char>());
  }  // file is closed here, Windows needs that before resizing

  size_t good = 0;  // bytes that belong to complete, correct records
  size_t count = 0;
  while (data.size() - good >= 4) {
    size_t pos = good + 4;
    Entry e;
    if (!decodeRecord(data, &pos, &e)) break;
    if (crc32(data.data() + good + 4, pos - good - 4) != getU32(data, good))
      break;

    if (e.type == ValueType::kDeletion) {
      table->remove(e.key);
    } else {
      table->put(e.key, e.value);
    }
    good = pos;
    count++;
  }

  if (good < data.size()) std::filesystem::resize_file(path, good);
  return count;
}

}  // namespace shale