#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace pandacore::logs {

struct Snapshot {
  uint64_t next;
  size_t size;
  bool dropped;
};

// Callers synchronize access; storage never grows with log volume.
template <size_t Capacity>
class Buffer {
  static_assert(Capacity > 0);
 public:
  void append(const char *text, size_t length) {
    if (!length) return;
    const uint64_t next = total_ + length;
    if (length > Capacity) {
      text += length - Capacity;
      length = Capacity;
    }
    const size_t offset = (next - length) % Capacity;
    const size_t first = length < Capacity - offset ? length : Capacity - offset;
    std::memcpy(data_ + offset, text, first);
    std::memcpy(data_, text + first, length - first);
    total_ = next;
  }

  Snapshot read(uint64_t since, char *output, size_t limit) const {
    const uint64_t oldest = total_ > Capacity ? total_ - Capacity : 0;
    if (since > total_) since = 0;
    const bool dropped = since < oldest;
    if (dropped) since = oldest;
    const size_t available = total_ - since;
    const size_t size = available < limit ? available : limit;
    if (!size) return {since, 0, dropped};
    const size_t offset = since % Capacity;
    const size_t first = size < Capacity - offset ? size : Capacity - offset;
    std::memcpy(output, data_ + offset, first);
    std::memcpy(output + first, data_, size - first);
    return {since + size, size, dropped};
  }

  template <size_t N>
  Snapshot read(uint64_t since, char (&output)[N]) const {
    return read(since, output, N);
  }

 private:
  char data_[Capacity]{};
  uint64_t total_ = 0;
};

// Strict decimal cursors reject signs, whitespace and overflow before reading logs.
inline bool parseCursor(const char *text, uint64_t limit, uint64_t &value) {
  if (!text || !*text) return false;
  uint64_t parsed = 0;
  for (; *text; ++text) {
    if (*text < '0' || *text > '9') return false;
    const uint8_t digit = *text - '0';
    if (parsed > limit / 10 || (parsed == limit / 10 && digit > limit % 10)) return false;
    parsed = parsed * 10 + digit;
  }
  value = parsed;
  return true;
}

// Task-safe access to the configured shared buffer. No automatic console output.
// Install once at startup to mirror ESP logs while preserving console output.
void start_capture();
void write(const char *text, size_t length);
Snapshot read(uint64_t since, char *output, size_t limit);
}  // namespace pandacore::logs
