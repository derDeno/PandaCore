#include "pandacore/pandacore.hpp"
#include "github_updates.hpp"

#include "bootloader_random.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <utility>

namespace pc = pandacore;
namespace net = pandacore::network;

namespace {
bool settings_valid(const void* data, size_t size) {
    if (size != 1) return false;
    const auto value = *static_cast<const unsigned char*>(data);
    return value <= 1;
}

bool credentials_valid(const void* data, size_t size) {
    if (size != sizeof(net::Credentials)) return false;
    const auto& pair = *static_cast<const net::Credentials*>(data);
    return pair.ssid[0] && std::memchr(pair.ssid, 0, sizeof(pair.ssid)) &&
           std::memchr(pair.password, 0, sizeof(pair.password)) &&
           (!pair.password[0] || std::strlen(pair.password) >= 8);
}

constexpr pc::storage::Record credentials{"pc_device", "wifi", sizeof(net::Credentials), credentials_valid};
constexpr pc::storage::Record settings{"pc_device", "settings", 1, settings_valid};
pc::Sessions sessions;
pc::http::Server server;
pc::mqtt::Client broker;
char device_id[32]{};
char availability[64]{};
char state_topic[64]{};
char update_topic[64]{};
esp_timer_handle_t reboot_timer{};
bool server_up = false;
std::atomic<bool> report_heap{true};
std::atomic<bool> discovery_pending{false};
char index_asset[] = "/index.html";

constexpr pc::http::Access Public = pc::http::Access::public_read;
constexpr pc::http::Access Private = pc::http::Access::authorized;

bool save_wifi(const net::Credentials& pair) {
    return pc::storage::save(credentials, &pair, sizeof(pair)) == ESP_OK;
}

bool authorized(httpd_req_t* request, void*) {
    char value[40]{};
    return httpd_req_get_hdr_value_str(request, "Authorization", value, sizeof(value)) == ESP_OK &&
        std::strncmp(value, "Bearer ", 7) == 0 && sessions.valid(value + 7);
}

esp_err_t logs(httpd_req_t* request, void*) {
    char buffer[512];
    const auto snapshot = pc::logs::read(0, buffer, sizeof(buffer));
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    return httpd_resp_send(request, buffer, snapshot.size);
}

esp_err_t export_settings(httpd_req_t* request, void*) {
    unsigned char value = 1;
    size_t size = sizeof(value);
    const auto result = pc::storage::load(settings, &value, size);
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND)
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Settings unavailable");
    httpd_resp_set_type(request, "application/octet-stream");
    httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=settings.bin");
    return httpd_resp_send(request, reinterpret_cast<const char*>(&value), 1);
}

esp_err_t import_settings(httpd_req_t* request, void*) {
    if (request->content_len != 1)
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Expected one settings byte");
    unsigned char value;
    if (pc::http::read_body(request, &value, sizeof(value)) != ESP_OK) return ESP_FAIL;
    if (!settings_valid(&value, sizeof(value)))
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid settings file");
    if (pc::storage::save(settings, &value, sizeof(value)) != ESP_OK)
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Settings write failed");
    report_heap = value != 0;
    return pc::http::json(request, "{\"saved\":true}");
}

struct Upload {
    httpd_req_t* request;
    int64_t deadline;
};

int read_upload(void* stream, void* output, size_t size) {
    const auto& upload = *static_cast<const Upload*>(stream);
    if (esp_timer_get_time() >= upload.deadline) return -1;
    return httpd_req_recv(upload.request, static_cast<char*>(output), size);
}

esp_err_t update(httpd_req_t* request, void*) {
    if (github_updates::installing())
        return httpd_resp_send_custom_err(request, "409 Conflict", "Update in progress");
    char type[32]{};
    if (httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) != ESP_OK ||
        std::strcmp(type, "application/octet-stream")) {
        httpd_resp_send_custom_err(request, "415 Unsupported Media Type", "Select a raw app .bin file");
        return ESP_FAIL;
    }
    Upload upload{request, esp_timer_get_time() + 120000000};
    const auto error = pc::ota::install(read_upload, &upload, request->content_len);
    if (error == ESP_ERR_OTA_VALIDATE_FAILED || error == ESP_ERR_INVALID_SIZE) {
        httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid, oversized or incomplete application");
        return ESP_FAIL;
    }
    if (error != ESP_OK) {
        httpd_resp_send_custom_err(request, "409 Conflict", "Update could not be staged");
        return ESP_FAIL;
    }
    return pc::http::json(request, "{\"staged\":true}");
}

esp_err_t reboot(httpd_req_t* request, void*) {
    if (github_updates::installing())
        return httpd_resp_send_custom_err(request, "409 Conflict", "Update in progress");
    const auto result = pc::http::json(request, "{\"restarting\":true}");
    if (result == ESP_OK) esp_timer_start_once(reboot_timer, 500000);
    return result;
}

esp_err_t check_release(httpd_req_t* request, void*) {
    char query[80], version[40];
    if (httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "version", version, sizeof(version)) != ESP_OK)
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Expected a stable version");
    const auto installed = esp_app_get_description()->version;
    return pc::http::json(request, pc::releases::newer_stable(version, installed)
                                    ? "{\"newer\":true}" : "{\"newer\":false}");
}

constexpr size_t app_limit = 1700 * 1024;
const pc::http::Route routes[] = {
    {"/", HTTP_GET, pc::http::asset, index_asset, Public},
    {"/style.css", HTTP_GET, pc::http::asset, nullptr, Public},
    {"/app.js", HTTP_GET, pc::http::asset, nullptr, Public},
    {"/shared/i18n.js", HTTP_GET, pc::http::asset, nullptr, Public},
    {"/i18n/en.json", HTTP_GET, pc::http::asset, nullptr, Public},
    {"/i18n/de.json", HTTP_GET, pc::http::asset, nullptr, Public},
    {"/api/info", HTTP_GET, pc::http::system_info},
    {"/api/logs", HTTP_GET, logs},
    {"/api/settings", HTTP_GET, export_settings},
    {"/api/settings", HTTP_POST, import_settings, nullptr, Private, 1},
    {"/api/ota", HTTP_POST, update, nullptr, Private, app_limit},
    {"/api/ota/github", HTTP_GET, github_updates::status},
    {"/api/ota/github", HTTP_POST, github_updates::install, nullptr, Private, 33},
    {"/api/restart", HTTP_POST, reboot},
    {"/api/release", HTTP_GET, check_release},
};

void mqtt_connected(void*) { discovery_pending = true; }

bool publish_discovery() {
    char url[sizeof("http://255.255.255.255/")]{};
    esp_netif_ip_info_t info{};
    auto* station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (station && esp_netif_get_ip_info(station, &info) == ESP_OK && info.ip.addr)
        std::snprintf(url, sizeof(url), "http://" IPSTR "/", IP2STR(&info.ip));

    pc::discovery::DeviceInfo device;
    device.manufacturer = "PandaBoards";
    device.model = "PandaCore example";
    device.sw_version = esp_app_get_description()->version;
    device.configuration_url = url;
#ifdef CONFIG_PANDACORE_PCB_IDENTITY
    device.serial_number = pc::pcb_serial();
    device.hw_version = pc::pcb_hw();
#endif
    pc::discovery::Publication publication;
    pc::discovery::Entity heap{pc::discovery::Domain::sensor, device_id, "PandaCore example",
        "free_heap", "Free heap", state_topic, availability, nullptr, "B"};
    heap.device = device;
    if (!pc::discovery::make(heap, publication) ||
        broker.publish(publication.topic.c_str(), publication.json, true) < 0) return false;
    if (!github_updates::enabled()) {
        const auto topic = pc::discovery::config_topic("update", device_id, "firmware");
        return broker.publish(topic.c_str(), {}, true) >= 0;
    }

    pc::discovery::Entity firmware{pc::discovery::Domain::update, device_id, "PandaCore example",
        "firmware", "Firmware Update", update_topic, availability};
    firmware.device = device;
    return pc::discovery::make(firmware, publication) &&
           broker.publish(publication.topic.c_str(), publication.json, true) >= 0;
}

void poll_mqtt_discovery(int64_t now) {
    static int64_t next_poll = 0;
    static std::string last_firmware_state;
    if (!broker.online() || now < next_poll) return;
    next_poll = now + 1000000;
    if (discovery_pending.exchange(false)) {
        last_firmware_state.clear();
        if (!publish_discovery()) {
            discovery_pending = true;
            return;
        }
    }
    if (github_updates::enabled()) {
        auto payload = github_updates::firmware_state();
        if (payload != last_firmware_state && broker.publish(update_topic, payload, true) >= 0)
            last_firmware_state = std::move(payload);
    }
}

void start_application(const uint8_t (&mac)[6]) {
    github_updates::start_clock();
    pc::Sessions::Token token;
    // The local serial console is the development example's authentication channel.
    if (!sessions.issue(3600, token)) return;
    if (server.start({routes, sizeof(routes) / sizeof(*routes), authorized}) != ESP_OK) {
        sessions.clear();
        std::puts("Could not start HTTP server");
        return;
    }
    server_up = true;
    std::printf("Open the device IP in a browser. One-hour access token: %s\n", token);
    if (CONFIG_PANDA_EXAMPLE_BROKER[0]) {
        std::snprintf(device_id, sizeof(device_id), "pandacore-%02x%02x%02x",
                      unsigned(mac[3]), unsigned(mac[4]), unsigned(mac[5]));
        std::snprintf(state_topic, sizeof(state_topic), "%s/heap", device_id);
        std::snprintf(update_topic, sizeof(update_topic), "%s/update/state", device_id);
        std::snprintf(availability, sizeof(availability), "%s/availability", device_id);
        const auto result = broker.start({CONFIG_PANDA_EXAMPLE_BROKER, device_id, availability,
                                         nullptr, nullptr, nullptr, mqtt_connected});
        if (result != ESP_OK) std::puts("Could not start MQTT");
    }
}
}  // namespace

extern "C" void app_main() {
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    const esp_timer_create_args_t timer{[](void*) { esp_restart(); }, nullptr, ESP_TIMER_TASK,
                                       "restart", false};
    ESP_ERROR_CHECK(esp_timer_create(&timer, &reboot_timer));
    net::Config config{"pandacore"};
    config.save = save_wifi;
    size_t size = sizeof(config.saved);
    if (pc::storage::load(credentials, &config.saved, size) != ESP_OK) config.saved = {};
    unsigned char report = 1;
    size = sizeof(report);
    if (pc::storage::load(settings, &report, size) == ESP_OK) report_heap = report != 0;
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    std::snprintf(config.setup_ap.ssid, sizeof(config.setup_ap.ssid), "Setup-%02X%02X%02X",
                  unsigned(mac[3]), unsigned(mac[4]), unsigned(mac[5]));
    bootloader_random_enable();
    const auto first = static_cast<unsigned long>(esp_random());
    const auto second = static_cast<unsigned long>(esp_random());
    bootloader_random_disable();
    std::snprintf(config.setup_ap.password, sizeof(config.setup_ap.password), "%08lx%08lx", first, second);
    if (!net::start(config)) {
        std::puts("Wi-Fi initialization failed");
        if (pc::ota::pending_verification()) pc::ota::reject_running();
        return;
    }
    if (pc::ota::pending_verification()) ESP_ERROR_CHECK(pc::ota::confirm_running());
    pc::logs::write("Device initialized\n", 19);
    bool shown = false;
    int64_t last_publish = 0;
    for (;;) {
        net::poll();
        const auto status = net::status();
        if (status.setup_active && !shown) {
            std::printf("Setup network %s, password %s\n", config.setup_ap.ssid, config.setup_ap.password);
        }
        shown = status.setup_active;
        if (!server_up && status.phase == net::Phase::online && !status.setup_active)
            start_application(mac);
        if (server_up && status.phase != net::Phase::online) {
            broker.stop();
            server.stop();
            sessions.clear();
            server_up = false;
        }
        const auto now = esp_timer_get_time();
        poll_mqtt_discovery(now);
        if (broker.online() && report_heap && now - last_publish >= 5000000) {
            last_publish = now;
            const auto payload = std::to_string(pc::system_info().free_heap);
            broker.publish(state_topic, payload, true);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
