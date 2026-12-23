#pragma once

#include <cstdint>
#include "sdkconfig.h"

#ifdef CONFIG_PANDACORE_PCB_IDENTITY
#include "pandacore/pcb_identity.hpp"
#endif
#ifdef CONFIG_PANDACORE_HTTP
#include "pandacore/http.hpp"
#endif
#ifdef CONFIG_PANDACORE_OTA
#include "pandacore/ota.hpp"
#include "pandacore/releases.hpp"
#endif
#ifdef CONFIG_PANDACORE_GITHUB_OTA
#include "pandacore/github_ota.hpp"
#endif
#ifdef CONFIG_PANDACORE_STORAGE
#include "pandacore/storage.hpp"
#endif
#ifdef CONFIG_PANDACORE_SESSIONS
#include "pandacore/sessions.hpp"
#endif
#ifdef CONFIG_PANDACORE_MQTT
#include "pandacore/mqtt.hpp"
#endif
#ifdef CONFIG_PANDACORE_DISCOVERY
#include "pandacore/discovery.hpp"
#endif

#ifdef CONFIG_PANDACORE_WIFI
#include "pandacore/network.hpp"
#endif
#ifdef CONFIG_PANDACORE_WIFI_STATION
#include "pandacore/wifi_station.hpp"
#endif
#ifdef CONFIG_PANDACORE_CAPTIVE_DNS
#include "pandacore/captive_dns.hpp"
#endif
#ifdef CONFIG_PANDACORE_LOGGING
#include "pandacore/logs.hpp"
#endif
#ifdef CONFIG_PANDACORE_WEB_ASSETS
#include "pandacore/web_assets.hpp"
#endif

namespace pandacore {
struct SystemInfo {
    const char* target;
    const char* idf_version;
    std::int64_t uptime_us;
    std::uint32_t free_heap;
    std::uint32_t minimum_free_heap;
    std::uint32_t boot_id;
};

SystemInfo system_info();
}  // namespace pandacore
