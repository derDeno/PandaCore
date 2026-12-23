#include "pandacore/pandacore.hpp"
#include "esp_log.h"

extern "C" void app_main() {
    const auto info = pandacore::system_info();
    ESP_LOGI("example", "Target %s, ESP-IDF %s, free heap %lu",
             info.target, info.idf_version, static_cast<unsigned long>(info.free_heap));

#ifdef CONFIG_PANDACORE_PCB_IDENTITY
    ESP_LOGI("example", "PCB serial: %s, hardware: %s",
             pandacore::pcb_serial(), pandacore::pcb_hw());
#endif
#ifdef CONFIG_PANDACORE_LOGGING
    pandacore::logs::write("boot", 4);
    char text[16];
    auto log = pandacore::logs::read(0, text, sizeof(text));
    ESP_LOGI("example", "Log: %.*s", static_cast<int>(log.size), text);
#endif
#ifdef CONFIG_PANDACORE_CAPTIVE_DNS
    uint8_t query[64] = {0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                         3, 'w', 'w', 'w', 0, 0, 1, 0, 1};
    const uint8_t ip[] = {192, 168, 4, 1};
    auto size = pandacore::captive_dns::reply(query, 21, sizeof(query), ip);
    ESP_LOGI("example", "DNS response: %u bytes", static_cast<unsigned>(size));
#endif
#ifdef CONFIG_PANDACORE_WEB_ASSETS
    if (const auto* page = pandacore::web::find("/index.html")) {
        ESP_LOGI("example", "%s: %u gzip bytes", page->path, static_cast<unsigned>(page->size));
    }
#endif
}
