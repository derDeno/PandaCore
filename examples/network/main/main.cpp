#include "pandacore/network.hpp"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <cstdio>

namespace net = pandacore::network;

namespace {
nvs_handle_t settings;
bool save(const net::Credentials& pair) {
    return nvs_set_blob(settings, "network", &pair, sizeof(pair)) == ESP_OK &&
           nvs_commit(settings) == ESP_OK;
}
}  // namespace

extern "C" void app_main() {
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(nvs_open("pc_example", NVS_READWRITE, &settings));
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    net::Config config{"pandacore"};
    config.save = save;
    size_t size = sizeof(config.saved);
    const auto loaded = nvs_get_blob(settings, "network", &config.saved, &size);
    if (loaded != ESP_OK && loaded != ESP_ERR_NVS_NOT_FOUND) ESP_ERROR_CHECK(loaded);
    if (size != sizeof(config.saved)) config.saved = {};

    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    std::snprintf(config.setup_ap.ssid, sizeof(config.setup_ap.ssid),
                  "Setup-%02X%02X%02X", mac[3], mac[4], mac[5]);
    std::snprintf(config.setup_ap.password, sizeof(config.setup_ap.password),
                  "%08lx%08lx", static_cast<unsigned long>(esp_random()),
                  static_cast<unsigned long>(esp_random()));
    if (!net::start(config)) {
        std::puts("Network initialization failed");
        return;
    }
    bool shown = false;
    for (;;) {
        net::poll();
        const auto state = net::status();
        if (state.setup_active && !shown) {
            // Development only. Never print the credentials for the user's network.
            std::printf("Setup AP %s, temporary password %s\n",
                        config.setup_ap.ssid, config.setup_ap.password);
        }
        shown = state.setup_active;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
