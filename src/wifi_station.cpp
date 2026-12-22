#include "pandacore/wifi_station.hpp"

#include <cstring>
#include "esp_wifi.h"
#include "freertos/task.h"

namespace pandacore::wifi_station {
EventBits_t connect_once(const Events& events, TickType_t timeout) {
    const auto mask = events.got_ip | events.disconnected;
    xEventGroupClearBits(events.group, mask);
    if (events.connected.load()) return events.got_ip;

    const TickType_t started = xTaskGetTickCount();
    const esp_err_t result = esp_wifi_connect();
    if (result != ESP_OK && result != ESP_ERR_WIFI_CONN) return 0;

    const TickType_t elapsed = xTaskGetTickCount() - started;
    const TickType_t remaining = elapsed < timeout ? timeout - elapsed : 0;
    const auto bits = xEventGroupWaitBits(events.group, mask, pdFALSE, pdFALSE, remaining);
    return events.connected.load() ? events.got_ip : bits & events.disconnected;
}

bool connect_with_timeout(const Events& events, TickType_t timeout) {
    const TickType_t started = xTaskGetTickCount();
    for (TickType_t elapsed = 0; elapsed < timeout; elapsed = xTaskGetTickCount() - started) {
        const auto bits = connect_once(events, timeout - elapsed);
        if (bits & events.got_ip) return true;
        if (!(bits & events.disconnected)) return false;
    }
    return false;
}

bool test_and_restore(const Events& events, TickType_t timeout,
                      const char* ssid, const char* password) {
    wifi_config_t previous{}, trial{};
    if (!ssid || !*ssid || !password) return false;
    const auto ssid_length = std::strlen(ssid);
    const auto password_length = std::strlen(password);
    if (ssid_length > sizeof(trial.sta.ssid) || password_length >= sizeof(trial.sta.password) ||
        esp_wifi_get_config(WIFI_IF_STA, &previous) != ESP_OK) return false;

    std::memcpy(trial.sta.ssid, ssid, ssid_length);
    std::memcpy(trial.sta.password, password, password_length);
    esp_wifi_disconnect();
    events.connected.store(false);
    const bool got_ip = esp_wifi_set_config(WIFI_IF_STA, &trial) == ESP_OK &&
                        connect_with_timeout(events, timeout);
    wifi_ap_record_t record{};
    const bool matched = got_ip && esp_wifi_sta_get_ap_info(&record) == ESP_OK &&
        std::strncmp(reinterpret_cast<const char*>(record.ssid), ssid, sizeof(record.ssid)) == 0;

    esp_wifi_disconnect();
    events.connected.store(false);
    xEventGroupClearBits(events.group, events.got_ip);
    const bool restored = esp_wifi_set_config(WIFI_IF_STA, &previous) == ESP_OK;
    return restored && matched;
}
}  // namespace pandacore::wifi_station
