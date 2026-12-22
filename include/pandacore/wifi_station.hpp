#pragma once

#include <atomic>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

namespace pandacore::wifi_station {
// The application publishes station IP and disconnect events into this group.
struct Events {
    EventGroupHandle_t group;
    std::atomic<bool>& connected;
    EventBits_t got_ip;
    EventBits_t disconnected;
};

// Keep calls serialized with other uses of the radio. Timeout units are RTOS ticks.
EventBits_t connect_once(const Events& events, TickType_t timeout);
bool connect_with_timeout(const Events& events, TickType_t timeout);

// Use during setup with WIFI_STORAGE_RAM and the station radio exclusively held.
// Try the supplied credentials and restore the old station config before returning.
// A successful test leaves the station disconnected and the caller can save separately.
bool test_and_restore(const Events& events, TickType_t timeout,
                      const char* ssid, const char* password);
}  // namespace pandacore::wifi_station
