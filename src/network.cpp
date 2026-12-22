#include "pandacore/network.hpp"
#include "pandacore/hostname.hpp"
#include "network_state.hpp"

#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "sdkconfig.h"
#ifdef CONFIG_PANDACORE_CAPTIVE_PORTAL
#include "portal.hpp"
#endif
#ifdef CONFIG_PANDACORE_MDNS
#include "mdns.h"
#endif
#include <atomic>

namespace pandacore::network {
namespace {
using detail::Link;
using detail::ScanState;
uint64_t now_ms() { return esp_timer_get_time() / 1000; }

esp_netif_t* sta;
bool initialized;
bool started;
bool ap_active;
bool portal_active;
bool mdns_active;
char hostname[64]{};
char fallback[64]{};
bool (*persist)(const Credentials&);
std::atomic<Link> connection{Link::failed};
std::atomic<ScanState> scan_result{ScanState::pending};
Scan networks;

void event(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        connection = Link::failed;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        auto* scan = static_cast<wifi_event_sta_scan_done_t*>(data);
        scan_result = scan->status == 0 ? ScanState::complete : ScanState::failed;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto* got = static_cast<ip_event_got_ip_t*>(data);
        if (got->esp_netif == sta && got->ip_info.ip.addr) connection = Link::connected;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        connection = Link::failed;
    }
}

struct Radio {
    void disconnect() {
        esp_wifi_disconnect();
        connection = Link::failed;
    }

    void connect(const Credentials& pair) {
        wifi_config_t cfg{};
        std::memcpy(cfg.sta.ssid, pair.ssid, std::strlen(pair.ssid));
        std::memcpy(cfg.sta.password, pair.password, std::strlen(pair.password));
        cfg.sta.threshold.authmode = pair.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        connection = Link::pending;
        if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK || esp_wifi_connect() != ESP_OK)
            connection = Link::failed;
    }

    Link link(const Credentials& expected) {
        const auto state = connection.load();
        if (state != Link::connected) return state;
        wifi_ap_record_t record{};
        esp_netif_ip_info_t ip{};
        if (esp_wifi_sta_get_ap_info(&record) != ESP_OK ||
            std::strcmp(expected.ssid, reinterpret_cast<const char*>(record.ssid)) ||
            esp_netif_get_ip_info(sta, &ip) != ESP_OK || !ip.ip.addr) return Link::failed;
        return Link::connected;
    }

    bool save(const Credentials& pair) { return persist && persist(pair); }

    bool start_scan() {
        networks = {};
        scan_result = ScanState::pending;
        return esp_wifi_scan_start(nullptr, false) == ESP_OK;
    }

    ScanState scan_state() {
        const auto result = scan_result.load();
        if (result != ScanState::complete) return result;
        uint16_t count = 0;
        if (esp_wifi_scan_get_ap_num(&count) != ESP_OK) return ScanState::failed;
        for (unsigned i = 0; i < count && networks.count < max_networks; ++i) {
            wifi_ap_record_t record{};
            if (esp_wifi_scan_get_ap_record(&record) != ESP_OK) return ScanState::failed;
            detail::add_network(networks, reinterpret_cast<const char*>(record.ssid),
                                record.rssi, record.authmode == WIFI_AUTH_OPEN);
        }
        esp_wifi_clear_ap_list();
        return ScanState::complete;
    }

    void stop_scan() {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        networks = {};
    }
};

Radio radio;
detail::Controller<Radio> controller(radio, CONFIG_PANDACORE_WIFI_TIMEOUT_MS,
                                    CONFIG_PANDACORE_WIFI_RETRY_MS);

#ifdef CONFIG_PANDACORE_AP_FALLBACK
esp_netif_t* ap;
bool configure_ap(const Credentials& settings) {
    ap = esp_netif_create_default_wifi_ap();
    if (!ap) return false;
    wifi_config_t cfg{};
    cfg.ap.ssid_len = std::strlen(settings.ssid);
    std::memcpy(cfg.ap.ssid, settings.ssid, cfg.ap.ssid_len);
    std::memcpy(cfg.ap.password, settings.password, std::strlen(settings.password));
    cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    cfg.ap.max_connection = 4;
    cfg.ap.channel = 1;
    // Set protection before the radio starts, including on later fallback.
    return esp_wifi_set_mode(WIFI_MODE_APSTA) == ESP_OK &&
           esp_wifi_set_config(WIFI_IF_AP, &cfg) == ESP_OK;
}
#endif

#ifdef CONFIG_PANDACORE_MDNS
bool using_fallback;
uint64_t check_after;
void service_mdns(uint64_t now) {
    if (controller.phase != Phase::online) {
        if (mdns_active) mdns_free();
        mdns_active = false;
        using_fallback = false;
        check_after = 0;
        return;
    }
    if (now < check_after) return;
    check_after = now + 2000;
    if (!mdns_active) {
        if (mdns_init() != ESP_OK) return;
        mdns_result_t* records = nullptr;
        const auto result = mdns_query(hostname, nullptr, nullptr, MDNS_TYPE_ANY, 750, 1, &records);
        using_fallback = records != nullptr;
        mdns_query_results_free(records);
        if (result != ESP_OK || mdns_hostname_set(using_fallback ? fallback : hostname) != ESP_OK) {
            mdns_free();
            return;
        }
        mdns_active = true;
        return;
    }
    char actual[MDNS_NAME_BUF_LEN]{};
    if (mdns_hostname_get(actual) != ESP_OK) return;
    const auto action = detail::after_probe(using_fallback ? fallback : hostname, actual, using_fallback);
    if (action == detail::HostAction::keep) return;
    // Simultaneous boots can cause a second conflict after the initial query.
    if (action == detail::HostAction::fallback && mdns_hostname_set(fallback) == ESP_OK) {
        using_fallback = true;
    } else {
        mdns_free();
        mdns_active = false;
        check_after = now + 30000;
    }
}
#endif
}  // namespace

bool start(const Config& config) {
    if (initialized || (config.saved.ssid[0] && !detail::valid(config.saved))) return false;
#ifdef CONFIG_PANDACORE_AP_FALLBACK
    if (!detail::valid(config.setup_ap, false)) return false;
#endif
#ifdef CONFIG_PANDACORE_CAPTIVE_PORTAL
    if (!config.save) return false;
#endif
    uint8_t mac[6];
    if (!config.hostname || std::strlen(config.hostname) > 32 ||
        esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK ||
        !fallback_hostname(config.hostname, mac, fallback, sizeof(fallback))) return false;
    initialized = true;
    sta = esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (!sta || esp_wifi_init(&init) != ESP_OK ||
        esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) return false;
    if (esp_netif_set_hostname(sta, config.hostname) != ESP_OK) return false;
    std::strcpy(hostname, config.hostname);
    persist = config.save;
    if (esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event, nullptr) != ESP_OK ||
        esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, event, nullptr) != ESP_OK)
        return false;
#ifdef CONFIG_PANDACORE_AP_FALLBACK
    if (!configure_ap(config.setup_ap)) return false;
    ap_active = !config.saved.ssid[0];
#endif
    if (!ap_active && esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) return false;
    if (esp_wifi_start() != ESP_OK) return false;
    started = true;
    controller.begin(config.saved, now_ms());
    return true;
}

void poll() {
    if (!started) return;
    controller.tick(now_ms());
#ifdef CONFIG_PANDACORE_AP_FALLBACK
    if (ap_active != controller.setup) {
#ifdef CONFIG_PANDACORE_CAPTIVE_PORTAL
        if (ap_active) {
            portal::stop();
            portal_active = false;
        }
#endif
        if (esp_wifi_set_mode(controller.setup ? WIFI_MODE_APSTA : WIFI_MODE_STA) == ESP_OK)
            ap_active = controller.setup;
    }
#ifdef CONFIG_PANDACORE_CAPTIVE_PORTAL
    if (ap_active && controller.setup) portal_active = portal::poll(ap);
#endif
#endif
#ifdef CONFIG_PANDACORE_MDNS
    service_mdns(now_ms());
#endif
}

Status status() {
    Status out{controller.phase, controller.error, ap_active, portal_active, mdns_active, {}};
#ifdef CONFIG_PANDACORE_MDNS
    if (mdns_active && using_fallback) std::strcpy(out.hostname, fallback);
    else
#endif
        std::strcpy(out.hostname, hostname);
    return out;
}

bool open_setup() { return started && controller.open_setup(now_ms()); }
bool scan() { return started && controller.scan(now_ms()); }
const Scan& results() { return networks; }
bool test(const Credentials& pair) { return started && persist && controller.test(pair, now_ms()); }
bool confirm() { return started && controller.confirm(now_ms()); }
bool cancel() { return started && controller.cancel(now_ms()); }
}  // namespace pandacore::network
