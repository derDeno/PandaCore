#include "pandacore/logs.hpp"

#include "freertos/FreeRTOS.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include <cstdarg>
#include <cstdio>

namespace pandacore::logs {
namespace {
Buffer<CONFIG_PANDACORE_LOG_CAPACITY> buffer;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
vprintf_like_t previous_output = nullptr;

int capture(const char *format, va_list arguments) {
  char text[512];
  va_list copy;
  va_copy(copy, arguments);
  const int length = std::vsnprintf(text, sizeof(text), format, copy);
  va_end(copy);
  if (length > 0) {
    const size_t size = static_cast<size_t>(length) < sizeof(text) ? length : sizeof(text) - 1;
    if (static_cast<size_t>(length) >= sizeof(text)) text[size - 1] = '\n';
    pandacore::logs::write(text, size);
  }
  return previous_output(format, arguments);
}
}  // namespace

void start_capture() {
  if (previous_output != nullptr) return;
  previous_output = &std::vprintf;
  previous_output = esp_log_set_vprintf(capture);
}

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
