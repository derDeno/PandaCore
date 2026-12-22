#include "pandacore/logs.hpp"

#include "freertos/FreeRTOS.h"
#include "sdkconfig.h"

namespace pandacore::logs {
namespace {
Buffer<CONFIG_PANDACORE_LOG_CAPACITY> buffer;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
}  // namespace

void write(const char *text, size_t length) {
  portENTER_CRITICAL(&lock);
  buffer.append(text, length);
  portEXIT_CRITICAL(&lock);
}

Snapshot read(uint64_t since, char *output, size_t limit) {
  portENTER_CRITICAL(&lock);
  const auto snapshot = buffer.read(since, output, limit);
  portEXIT_CRITICAL(&lock);
  return snapshot;
}
}  // namespace pandacore::logs
