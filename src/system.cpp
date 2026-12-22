#include "pandacore/pandacore.hpp"

#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"

namespace pandacore {
SystemInfo system_info() {
    static const auto boot_id = esp_random();
    return {CONFIG_IDF_TARGET, esp_get_idf_version(), esp_timer_get_time(),
            esp_get_free_heap_size(), esp_get_minimum_free_heap_size(), boot_id};
}
}  // namespace pandacore
