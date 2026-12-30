#include "pandacore/device_http.hpp"
#include "pandacore/device_mqtt.hpp"
#include "pandacore/device_wifi.hpp"
#include "pandacore/pandacore.hpp"

#include <cstdio>
#include <string_view>
#include <cstring>
#include <cmath>
#include <cinttypes>
#include "esp_system.h"
#include <memory>
#include <new>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

namespace pandacore::device::api {
using SettingsNamespace = storage::Namespace;
namespace {
constexpr char kTag[] = "PandaCoreAPI";
Config profile{};
Sessions sessions;
constexpr size_t kMaxBodyLength = 512;
constexpr size_t kMaxSsidLength = 32;
constexpr size_t kMaxPasswordLength = 63;
constexpr size_t kMaxMqttHostLength = 128;
constexpr size_t kMaxMqttUsernameLength = 64;
constexpr size_t kMaxMqttPasswordLength = 63;
httpd_handle_t server = nullptr;

github_ota::HttpUpdates &updates() {
  static github_ota::HttpUpdates client(profile.updates, [] {
    ota::Policy policy;
    policy.allow_boot_mismatch = profile.allow_boot_mismatch;
    return policy;
  }());
  return client;
}
}  // namespace

void configure(const Config &config) { profile = config; }

void open_backup_session() {
  // The local serial console is the authorization channel. Never send tokens to ESP logs.
  static bool issued = false;
  Sessions::Token token{};
  if (!issued && sessions.issue(3600, token)) {
    issued = true;
    std::printf("Settings backup token (valid for one hour): %s\n", token);
  }
}

esp_err_t send_json(httpd_req_t *request, const char *status, const char *body) {
  httpd_resp_set_status(request, status);
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  return pandacore::http::json(request, body);
}

bool receive_body(httpd_req_t *request, char *body, size_t capacity) {
  const size_t length = request->content_len;
  if (length == 0 || length >= capacity) return false;
  if (pandacore::http::read_body_bytes(request, body, capacity - 1) != ESP_OK) return false;
  body[length] = '\0';
  return true;
}

bool add_status(cJSON *response) {
  const esp_app_desc_t *firmware = esp_app_get_description();
  const auto wifi_status = wifi::status();
  const auto mqtt_status = mqtt::status();
  cJSON *network = response == nullptr ? nullptr : cJSON_AddObjectToObject(response, "network");
  cJSON *mqtt = response == nullptr ? nullptr : cJSON_AddObjectToObject(response, "mqtt");
  return network && mqtt &&
      cJSON_AddStringToObject(response, "firmware_version", firmware->version) &&
      cJSON_AddNumberToObject(response, "uptime", system_info().uptime_us / 1000000) &&
      cJSON_AddBoolToObject(network, "connected", wifi_status.connected) &&
      cJSON_AddBoolToObject(network, "mdns_available", wifi::mdns_available()) &&
      cJSON_AddStringToObject(network, "mode", wifi_status.access_point ? "ap" : "station") &&
      cJSON_AddStringToObject(network, "ssid", wifi_status.ssid) &&
      (wifi_status.connected ? cJSON_AddNumberToObject(network, "rssi", wifi_status.rssi)
                             : cJSON_AddNullToObject(network, "rssi")) &&
      cJSON_AddStringToObject(network, "hostname", wifi::hostname()) &&
      cJSON_AddStringToObject(network, "mac", wifi_status.mac) &&
      cJSON_AddStringToObject(network, "ip", wifi_status.ip) &&
      cJSON_AddBoolToObject(mqtt, "connected", mqtt_status.connected) &&
      cJSON_AddStringToObject(mqtt, "host", mqtt_status.host) &&
      cJSON_AddNumberToObject(mqtt, "port", mqtt_status.port) &&
      cJSON_AddStringToObject(mqtt, "state_topic", mqtt_status.state_topic) &&
      cJSON_AddStringToObject(mqtt, "availability_topic", mqtt_status.availability_topic);
}

namespace {
esp_err_t logs_handler(httpd_req_t *request) {
  uint64_t since = 0;
  if (httpd_req_get_url_query_len(request) > 0) {
    char query[96];
    const auto number = [&](const char *name, uint64_t *value) {
      char text[21];
      if (httpd_query_key_value(query, name, text, sizeof(text)) != ESP_OK) return false;
      return logs::parseCursor(text, UINT64_MAX, *value);
    };
    uint64_t boot;
    if (httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK ||
        !number("since", &since) || !number("boot", &boot) || boot > UINT32_MAX) {
      return send_json(request, "400 Bad Request", "{\"error\":\"invalid_log_cursor\"}");
    }
    if (boot != system_info().boot_id) since = 0;
  }

  // A bounded snapshot keeps socket writes outside the logging lock and off the HTTP task stack.
  std::unique_ptr<char[]> text(new (std::nothrow) char[CONFIG_PANDACORE_LOG_CAPACITY]);
  if (!text) return send_json(request, "503 Service Unavailable", "{\"error\":\"log_buffer_unavailable\"}");
  const auto snapshot = logs::read(since, text.get(), CONFIG_PANDACORE_LOG_CAPACITY);
  char cursor[21];
  char boot[11];
  std::snprintf(cursor, sizeof(cursor), "%" PRIu64, snapshot.next);
  std::snprintf(boot, sizeof(boot), "%" PRIu32, system_info().boot_id);
  httpd_resp_set_type(request, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  httpd_resp_set_hdr(request, "X-Log-Cursor", cursor);
  httpd_resp_set_hdr(request, "X-Log-Boot", boot);
  httpd_resp_set_hdr(request, "X-Log-Dropped", snapshot.dropped ? "1" : "0");
  return httpd_resp_send(request, text.get(), snapshot.size);
}

esp_err_t info_handler(httpd_req_t *request) {
  const esp_app_desc_t *firmware = esp_app_get_description();
  esp_chip_info_t chip{};
  esp_chip_info(&chip);
  multi_heap_info_t memory{};
  heap_caps_get_info(&memory, MALLOC_CAP_8BIT);
  uint32_t flash_size = 0;
  const bool has_flash_size = esp_flash_get_size(nullptr, &flash_size) == ESP_OK;
  const esp_partition_t *running = esp_ota_get_running_partition();
  char sha256[65]{};
  esp_app_get_elf_sha256(sha256, sizeof(sha256));
  cJSON *response = cJSON_CreateObject();
  if (response == nullptr ||
      !cJSON_AddStringToObject(response, "target", CONFIG_IDF_TARGET) ||
      !cJSON_AddStringToObject(response, "pcb_revision", pandacore::pcb_hw()) ||
      !cJSON_AddStringToObject(response, "pcb_serial", pandacore::pcb_serial()) ||
      !cJSON_AddNumberToObject(response, "chip_revision", chip.revision) ||
      !cJSON_AddNumberToObject(response, "cpu_cores", chip.cores) ||
      !cJSON_AddNumberToObject(response, "cpu_mhz", CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ) ||
      !(has_flash_size ? cJSON_AddNumberToObject(response, "flash_bytes", flash_size)
                       : cJSON_AddNullToObject(response, "flash_bytes")) ||
      !cJSON_AddStringToObject(response, "project", firmware->project_name) ||
      !cJSON_AddStringToObject(response, "sdk_version", firmware->idf_ver) ||
      !cJSON_AddStringToObject(response, "build_date", firmware->date) ||
      !cJSON_AddStringToObject(response, "build_time", firmware->time) ||
      !cJSON_AddStringToObject(response, "elf_sha256", sha256) ||
      !cJSON_AddStringToObject(response, "firmware_partition", running ? running->label : "unknown") ||
      !(running ? cJSON_AddNumberToObject(response, "firmware_partition_bytes", running->size)
                : cJSON_AddNullToObject(response, "firmware_partition_bytes")) ||
      !cJSON_AddNumberToObject(response, "reset_reason", esp_reset_reason()) ||
      !cJSON_AddNumberToObject(response, "heap_free_bytes", memory.total_free_bytes) ||
      !cJSON_AddNumberToObject(response, "heap_min_free_bytes", memory.minimum_free_bytes) ||
      !cJSON_AddNumberToObject(response, "heap_largest_block_bytes", memory.largest_free_block) ||
      !cJSON_AddNumberToObject(response, "task_count", uxTaskGetNumberOfTasks()) ||
      !cJSON_AddNumberToObject(response, "log_capacity_bytes", CONFIG_PANDACORE_LOG_CAPACITY)) {
    cJSON_Delete(response);
    return send_json(request, "500 Internal Server Error", "{\"error\":\"response_failed\"}");
  }
  char *json = cJSON_PrintUnformatted(response);
  cJSON_Delete(response);
  if (json == nullptr) return send_json(request, "500 Internal Server Error", "{\"error\":\"response_failed\"}");
  const esp_err_t result = send_json(request, "200 OK", json);
  cJSON_free(json);
  return result;
}

esp_err_t wifi_settings_get_handler(httpd_req_t *request) {
  char ssid[kMaxSsidLength + 1]{};
  char password[kMaxPasswordLength + 1]{};
  SettingsNamespace settings("wifi", NVS_READONLY);
  esp_err_t result = settings.status();
  if (result == ESP_OK) {
    size_t ssid_size = sizeof(ssid);
    size_t password_size = sizeof(password);
    const esp_err_t ssid_result = nvs_get_str(settings.handle(), "ssid", ssid, &ssid_size);
    const esp_err_t password_result = nvs_get_str(settings.handle(), "password", password, &password_size);
    settings.close();
    if ((ssid_result != ESP_OK && ssid_result != ESP_ERR_NVS_NOT_FOUND) ||
        (password_result != ESP_OK && password_result != ESP_ERR_NVS_NOT_FOUND)) {
      return send_json(request, "500 Internal Server Error", "{\"error\":\"settings_read_failed\"}");
    }
  } else if (result != ESP_ERR_NVS_NOT_FOUND) {
    return send_json(request, "503 Service Unavailable", "{\"error\":\"settings_unavailable\"}");
  }

  cJSON *response = cJSON_CreateObject();
  if (response == nullptr || !cJSON_AddStringToObject(response, "ssid", ssid) ||
      !cJSON_AddBoolToObject(response, "password_configured", password[0] != '\0')) {
    cJSON_Delete(response);
    return send_json(request, "500 Internal Server Error", "{\"error\":\"response_failed\"}");
  }
  char *json = cJSON_PrintUnformatted(response);
  cJSON_Delete(response);
  if (json == nullptr) return send_json(request, "500 Internal Server Error", "{\"error\":\"response_failed\"}");
  const esp_err_t send_result = send_json(request, "200 OK", json);
  cJSON_free(json);
  return send_result;
}

void reboot_task(void *) {
  vTaskDelay(pdMS_TO_TICKS(1500));
  esp_restart();
}

esp_err_t wifi_settings_post_handler(httpd_req_t *request) {
  char body[kMaxBodyLength + 1]{};
  if (!receive_body(request, body, sizeof(body))) {
    return send_json(request, "400 Bad Request", "{\"error\":\"invalid_request\"}");
  }
  cJSON *root = cJSON_Parse(body);
  if (root == nullptr || !cJSON_IsObject(root)) {
    cJSON_Delete(root);
    return send_json(request, "400 Bad Request", "{\"error\":\"invalid_request\"}");
  }
  const cJSON *ssid_item = cJSON_GetObjectItemCaseSensitive(root, "ssid");
  const cJSON *password_item = cJSON_GetObjectItemCaseSensitive(root, "password");
  const char *ssid = cJSON_IsString(ssid_item) ? ssid_item->valuestring : nullptr;
  const char *password = cJSON_IsString(password_item) ? password_item->valuestring : nullptr;
  const size_t ssid_length = ssid == nullptr ? 0 : std::strlen(ssid);
  const size_t password_length = password == nullptr ? 0 : std::strlen(password);
  const bool valid = ssid != nullptr && password != nullptr && ssid_length > 0 &&
                     ssid_length <= kMaxSsidLength &&
                     (password_length == 0 || (password_length >= 8 && password_length <= kMaxPasswordLength));
  if (!valid) {
    cJSON_Delete(root);
    return send_json(request, "400 Bad Request", "{\"error\":\"invalid_wifi_settings\"}");
  }

  if (wifi::captive_portal_url() && !wifi::test_credentials(ssid, password)) {
    cJSON_Delete(root);
    return send_json(request, "400 Bad Request", "{\"error\":\"wifi_connection_failed\"}");
  }

  SettingsNamespace settings("wifi", NVS_READWRITE);
  esp_err_t result = settings.status();
  if (result != ESP_OK) {
    cJSON_Delete(root);
    return send_json(request, "503 Service Unavailable", "{\"error\":\"settings_unavailable\"}");
  }
  result = nvs_set_str(settings.handle(), "ssid", ssid);
  if (result == ESP_OK) result = nvs_set_str(settings.handle(), "password", password);
  if (result == ESP_OK) result = settings.commit();
  settings.close();
  cJSON_Delete(root);
  if (result != ESP_OK) return send_json(request, "500 Internal Server Error", "{\"error\":\"save_failed\"}");
  if (!schedule_restart()) {
    return send_json(request, "500 Internal Server Error", "{\"error\":\"reboot_schedule_failed\",\"saved\":true}");
  }
  return send_json(request, "202 Accepted", "{\"saved\":true,\"rebooting\":true}");
}

esp_err_t device_restart_handler(httpd_req_t *request) {
  if (!schedule_restart()) return send_json(request, "500 Internal Server Error", "{\"error\":\"reboot_schedule_failed\"}");
  return send_json(request, "202 Accepted", "{\"rebooting\":true}");
}

esp_err_t device_reset_handler(httpd_req_t *request) {
  const esp_err_t result = nvs_flash_erase();
  if (result != ESP_OK) return send_json(request, "500 Internal Server Error", "{\"error\":\"reset_failed\"}");
  if (!schedule_restart()) return send_json(request, "500 Internal Server Error", "{\"error\":\"reboot_schedule_failed\",\"reset\":true}");
  return send_json(request, "202 Accepted", "{\"reset\":true,\"rebooting\":true}");
}

esp_err_t mqtt_settings_get_handler(httpd_req_t *request) {
  uint8_t enabled = 0;
  uint16_t port = 1883;
  char host[kMaxMqttHostLength + 1]{};
  char username[kMaxMqttUsernameLength + 1]{};
  char password[kMaxMqttPasswordLength + 1]{};
  SettingsNamespace settings("mqtt", NVS_READONLY);
  esp_err_t result = settings.status();
  if (result == ESP_OK) {
    size_t host_size = sizeof(host);
    size_t username_size = sizeof(username);
    size_t password_size = sizeof(password);
    const esp_err_t enabled_result = nvs_get_u8(settings.handle(), "enabled", &enabled);
    const esp_err_t port_result = nvs_get_u16(settings.handle(), "port", &port);
    const esp_err_t host_result = nvs_get_str(settings.handle(), "host", host, &host_size);
    const esp_err_t username_result = nvs_get_str(settings.handle(), "username", username, &username_size);
    const esp_err_t password_result = nvs_get_str(settings.handle(), "password", password, &password_size);
    settings.close();
    if ((enabled_result != ESP_OK && enabled_result != ESP_ERR_NVS_NOT_FOUND) ||
        (port_result != ESP_OK && port_result != ESP_ERR_NVS_NOT_FOUND) ||
        (host_result != ESP_OK && host_result != ESP_ERR_NVS_NOT_FOUND) ||
        (username_result != ESP_OK && username_result != ESP_ERR_NVS_NOT_FOUND) ||
        (password_result != ESP_OK && password_result != ESP_ERR_NVS_NOT_FOUND)) {
      return send_json(request, "500 Internal Server Error", "{\"error\":\"settings_read_failed\"}");
    }
  } else if (result != ESP_ERR_NVS_NOT_FOUND) {
    return send_json(request, "503 Service Unavailable", "{\"error\":\"settings_unavailable\"}");
  }
  cJSON *response = cJSON_CreateObject();
  if (response == nullptr || !cJSON_AddBoolToObject(response, "enabled", enabled != 0) ||
      !cJSON_AddNumberToObject(response, "port", port) || !cJSON_AddStringToObject(response, "host", host) ||
      !cJSON_AddStringToObject(response, "username", username) ||
      !cJSON_AddBoolToObject(response, "password_configured", password[0] != '\0')) {
    cJSON_Delete(response);
    return send_json(request, "500 Internal Server Error", "{\"error\":\"response_failed\"}");
  }
  char *json = cJSON_PrintUnformatted(response);
  cJSON_Delete(response);
  if (json == nullptr) return send_json(request, "500 Internal Server Error", "{\"error\":\"response_failed\"}");
  const esp_err_t send_result = send_json(request, "200 OK", json);
  cJSON_free(json);
  return send_result;
}

esp_err_t mqtt_settings_post_handler(httpd_req_t *request) {
  char body[kMaxBodyLength + 1]{};
  if (!receive_body(request, body, sizeof(body))) return send_json(request, "400 Bad Request", "{\"error\":\"invalid_request\"}");
  cJSON *root = cJSON_Parse(body);
  if (root == nullptr || !cJSON_IsObject(root)) {
    cJSON_Delete(root);
    return send_json(request, "400 Bad Request", "{\"error\":\"invalid_request\"}");
  }
  const cJSON *enabled_item = cJSON_GetObjectItemCaseSensitive(root, "enabled");
  const cJSON *host_item = cJSON_GetObjectItemCaseSensitive(root, "host");
  const cJSON *port_item = cJSON_GetObjectItemCaseSensitive(root, "port");
  const cJSON *username_item = cJSON_GetObjectItemCaseSensitive(root, "username");
  const cJSON *password_item = cJSON_GetObjectItemCaseSensitive(root, "password");
  const cJSON *clear_password_item = cJSON_GetObjectItemCaseSensitive(root, "clear_password");
  const char *host = cJSON_IsString(host_item) && host_item->valuestring != nullptr ? host_item->valuestring : nullptr;
  const char *username = cJSON_IsString(username_item) && username_item->valuestring != nullptr ? username_item->valuestring : nullptr;
  const char *password = cJSON_IsString(password_item) && password_item->valuestring != nullptr ? password_item->valuestring : nullptr;
  const size_t host_length = host == nullptr ? 0 : std::strlen(host);
  const size_t username_length = username == nullptr ? 0 : std::strlen(username);
  const size_t password_length = password == nullptr ? 0 : std::strlen(password);
  const bool enabled_valid = cJSON_IsBool(enabled_item);
  const bool valid = enabled_valid && host != nullptr && username != nullptr && password != nullptr &&
                     cJSON_IsNumber(port_item) && port_item->valuedouble >= 1 && port_item->valuedouble <= 65535 &&
                     port_item->valuedouble == port_item->valueint && host_length <= kMaxMqttHostLength &&
                     username_length <= kMaxMqttUsernameLength && password_length <= kMaxMqttPasswordLength &&
                     (!cJSON_IsTrue(enabled_item) || host_length > 0) &&
                     (clear_password_item == nullptr || cJSON_IsBool(clear_password_item));
  if (!valid) {
    cJSON_Delete(root);
    return send_json(request, "400 Bad Request", "{\"error\":\"invalid_mqtt_settings\"}");
  }

  char saved_password[kMaxMqttPasswordLength + 1]{};
  SettingsNamespace settings("mqtt", NVS_READWRITE);
  esp_err_t result = settings.status();
  if (result != ESP_OK) {
    cJSON_Delete(root);
    return send_json(request, "503 Service Unavailable", "{\"error\":\"settings_unavailable\"}");
  }
  if (password_length == 0 && !cJSON_IsTrue(clear_password_item)) {
    size_t saved_password_size = sizeof(saved_password);
    const esp_err_t password_result = nvs_get_str(settings.handle(), "password", saved_password, &saved_password_size);
    if (password_result != ESP_OK && password_result != ESP_ERR_NVS_NOT_FOUND) result = password_result;
  }
  if (result == ESP_OK) result = nvs_set_u8(settings.handle(), "enabled", cJSON_IsTrue(enabled_item) ? 1 : 0);
  if (result == ESP_OK) result = nvs_set_str(settings.handle(), "host", host);
  if (result == ESP_OK) result = nvs_set_u16(settings.handle(), "port", static_cast<uint16_t>(port_item->valueint));
  if (result == ESP_OK) result = nvs_set_str(settings.handle(), "username", username);
  if (result == ESP_OK) result = nvs_set_str(settings.handle(), "password", password_length > 0 ? password : saved_password);
  if (result == ESP_OK) result = settings.commit();
  settings.close();
  cJSON_Delete(root);
  if (result != ESP_OK) return send_json(request, "500 Internal Server Error", "{\"error\":\"save_failed\"}");
  mqtt::reload();
  return send_json(request, "200 OK", "{\"saved\":true,\"restarting\":true}");
}

esp_err_t device_settings_get_handler(httpd_req_t *request) {
  cJSON *response = cJSON_CreateObject();
  const auto status = response && cJSON_AddStringToObject(response, "hostname", wifi::hostname()) &&
                      cJSON_AddStringToObject(response, "dhcp_hostname", wifi::dhcp_hostname())
      ? profile.read_settings(response) : ESP_FAIL;
  char *json = status == ESP_OK ? cJSON_PrintUnformatted(response) : nullptr;
  cJSON_Delete(response);
  if (status == ESP_ERR_INVALID_STATE)
    return send_json(request, "503 Service Unavailable", R"({"error":"settings_unavailable"})");
  if (status == ESP_ERR_INVALID_RESPONSE)
    return send_json(request, "500 Internal Server Error", R"({"error":"settings_read_failed"})");
  if (!json) return send_json(request, "500 Internal Server Error", R"({"error":"response_failed"})");
  const auto result = send_json(request, "200 OK", json);
  cJSON_free(json);
  return result;
}

esp_err_t settings_result(httpd_req_t *request, esp_err_t status) {
  if (status == ESP_ERR_INVALID_ARG)
    return send_json(request, "400 Bad Request", R"({"error":"invalid_device_settings"})");
  if (status == ESP_ERR_INVALID_STATE)
    return send_json(request, "503 Service Unavailable", R"({"error":"settings_unavailable"})");
  if (status != ESP_OK) return send_json(request, "500 Internal Server Error", R"({"error":"save_failed"})");
  return send_json(request, "200 OK", R"({"saved":true})");
}

esp_err_t device_settings_post_handler(httpd_req_t *request) {
  char body[kMaxBodyLength + 1]{};
  cJSON *root = receive_body(request, body, sizeof(body)) ? cJSON_Parse(body) : nullptr;
  if (!cJSON_IsObject(root)) {
    cJSON_Delete(root);
    return send_json(request, "400 Bad Request", R"({"error":"invalid_request"})");
  }
  const auto status = profile.write_settings(root, false, false);
  cJSON_Delete(root);
  return settings_result(request, status);
}

// Only application settings enter the backup. Wi-Fi and broker credentials stay on the device.
esp_err_t process_backup(const void *data, size_t size, bool validate_only) {
  const auto *text = static_cast<const char *>(data);
  if (!size || text[size - 1] || std::memchr(text, 0, size - 1)) return ESP_ERR_INVALID_ARG;
  cJSON *root = cJSON_ParseWithLengthOpts(text, size, nullptr, true);
  const auto *project = cJSON_GetObjectItemCaseSensitive(root, "project");
  const auto *version = cJSON_GetObjectItemCaseSensitive(root, "version");
  const auto *settings = cJSON_GetObjectItemCaseSensitive(root, "settings");
  const bool valid = cJSON_IsObject(root) && cJSON_GetArraySize(root) == 3 && cJSON_IsString(project) &&
      !std::strcmp(project->valuestring, esp_app_get_description()->project_name) &&
      cJSON_IsNumber(version) && version->valuedouble == 1 && cJSON_IsObject(settings);
  const auto result = valid ? profile.write_settings(settings, true, validate_only) : ESP_ERR_INVALID_ARG;
  cJSON_Delete(root);
  return result;
}

constexpr storage::Record backup{"pc_backup", "settings", kMaxBodyLength + 1,
    [](const void *data, size_t size) { return process_backup(data, size, true) == ESP_OK; }};

esp_err_t backup_handler(httpd_req_t *request) {
  cJSON *root = cJSON_CreateObject();
  cJSON *settings = root ? cJSON_AddObjectToObject(root, "settings") : nullptr;
  const bool ready = settings && cJSON_AddStringToObject(root, "project", esp_app_get_description()->project_name) &&
      cJSON_AddNumberToObject(root, "version", 1) && profile.read_settings(settings) == ESP_OK;
  char *json = ready ? cJSON_PrintUnformatted(root) : nullptr;
  cJSON_Delete(root);
  const auto status = json ? storage::save(backup, json, std::strlen(json) + 1) : ESP_FAIL;
  cJSON_free(json);
  return settings_result(request, status);
}

esp_err_t download_handler(httpd_req_t *request) {
  char body[backup.limit]{};
  size_t size = sizeof(body);
  const auto status = storage::load(backup, body, size);
  if (status == ESP_ERR_NVS_NOT_FOUND)
    return send_json(request, "404 Not Found", R"({"error":"no_backup"})");
  if (status != ESP_OK)
    return send_json(request, "500 Internal Server Error", R"({"error":"invalid_backup"})");
  return send_json(request, "200 OK", body);
}

esp_err_t restore_handler(httpd_req_t *request) {
  char body[backup.limit]{};
  if (!receive_body(request, body, sizeof(body)))
    return send_json(request, "400 Bad Request", R"({"error":"invalid_request"})");
  return settings_result(request, process_backup(body, request->content_len + 1, false));
}

esp_err_t github_update_status_handler(httpd_req_t *request) {
  return updates().status(request);
}

esp_err_t github_update_check_handler(httpd_req_t *request) {
  char type[sizeof("application/json")];
  if (httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) != ESP_OK ||
      std::strcmp(type, "application/json") != 0) {
    return send_json(request, "415 Unsupported Media Type", "{\"error\":\"invalid_content_type\"}");
  }
  return updates().status(request, true);
}

esp_err_t github_update_install_handler(httpd_req_t *request) {
  char type[sizeof("application/octet-stream")];
  if (httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) != ESP_OK ||
      std::strcmp(type, "application/octet-stream") != 0) {
    return send_json(request, "415 Unsupported Media Type", "{\"error\":\"invalid_content_type\"}");
  }
  return updates().install(request);
}

esp_err_t firmware_update_handler(httpd_req_t *request) {
  if (updates().installing()) {
    return send_json(request, "409 Conflict", "{\"error\":\"update_in_progress\"}");
  }
  pandacore::ota::Policy policy;
  policy.allow_boot_mismatch = profile.allow_boot_mismatch;
  const auto receive = [](void *stream, void *dest, size_t count) -> int {
    return httpd_req_recv(static_cast<httpd_req_t *>(stream), static_cast<char *>(dest), count);
  };
  const auto result = pandacore::ota::install_detailed(receive, request, request->content_len, policy);
  using pandacore::ota::InstallFailure;
  switch (result.failure) {
    case InstallFailure::none: break;
    case InstallFailure::invalid_size:
    case InstallFailure::no_target:
      return send_json(request, "400 Bad Request", "{\"error\":\"invalid_firmware_size\"}");
    case InstallFailure::incomplete_upload:
      return send_json(request, "400 Bad Request", "{\"error\":\"update_upload_incomplete\"}");
    case InstallFailure::wrong_project:
      return send_json(request, "400 Bad Request", profile.wrong_project_json);
    case InstallFailure::write:
      return send_json(request, "500 Internal Server Error", "{\"error\":\"update_write_failed\"}");
    case InstallFailure::validate:
      return send_json(request, "400 Bad Request", "{\"error\":\"invalid_firmware_image\"}");
    case InstallFailure::select:
      return send_json(request, "500 Internal Server Error", "{\"error\":\"update_select_failed\"}");
    default:
      return send_json(request, "500 Internal Server Error", "{\"error\":\"update_begin_failed\"}");
  }
  if (!schedule_restart()) return send_json(request, "500 Internal Server Error", "{\"error\":\"reboot_schedule_failed\",\"installed\":true}");
  return send_json(request, "202 Accepted", "{\"installed\":true,\"rebooting\":true}");
}

esp_err_t wifi_scan_handler(httpd_req_t *request) {
  if (!wifi::captive_portal_url()) return send_json(request, "403 Forbidden", "{\"error\":\"setup_only\"}");
  if (!wifi::scan_networks()) {
    return send_json(request, "503 Service Unavailable", "{\"error\":\"scan_busy\"}");
  }
  cJSON *networks = cJSON_CreateArray();
  wifi_ap_record_t record{};
  for (int i = 0; networks && i < 20 && esp_wifi_scan_get_ap_record(&record) == ESP_OK; ++i) {
    if (!record.ssid[0]) continue;
    cJSON *entry = cJSON_CreateObject();
    if (!entry || !cJSON_AddStringToObject(entry, "ssid", reinterpret_cast<const char *>(record.ssid)) ||
        !cJSON_AddNumberToObject(entry, "rssi", record.rssi) ||
        !cJSON_AddBoolToObject(entry, "locked", record.authmode != WIFI_AUTH_OPEN) ||
        !cJSON_AddItemToArray(networks, entry)) {
      cJSON_Delete(entry);
      break;
    }
  }
  esp_wifi_clear_ap_list();
  char *json = cJSON_PrintUnformatted(networks);
  cJSON_Delete(networks);
  if (!json) return send_json(request, "500 Internal Server Error", "{\"error\":\"response_failed\"}");
  const esp_err_t result = send_json(request, "200 OK", json);
  cJSON_free(json);
  return result;
}

bool portal_host(httpd_req_t *request, const char *portal) {
  char host[64]{};
  if (httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) != ESP_OK) return false;
  const std::string_view url(portal);
  const auto address = url.substr(7, url.size() - 8);  // http://<AP IPv4>/
  return std::string_view(host, std::strcspn(host, ":")) == address;
}

esp_err_t webui_handler(httpd_req_t *request) {
  const std::string_view path(request->uri, std::strcspn(request->uri, "?"));
  if (path.substr(0, 5) == "/api/") return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Unknown API route");
  const char *portal = wifi::captive_portal_url();
  const bool language_asset = path == "/shared/i18n.js" || path == profile.language_asset;
  const bool setup_asset = language_asset || path == "/shared/setup.js";
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  httpd_resp_set_hdr(request, "X-Frame-Options", "DENY");
  httpd_resp_set_hdr(request, "Referrer-Policy", "no-referrer");
  httpd_resp_set_type(request, "text/html; charset=utf-8");
  if (portal && (!portal_host(request, portal) ||
                 (path != "/" && path != "/index.html" && path != "/favicon.svg" && !setup_asset))) {
    char body[192];
    std::snprintf(body, sizeof(body), "<meta http-equiv='refresh' content='0;url=%s'>"
                  "<a href='%s'>Open setup</a>", portal, portal);
    // Apple captive assistants look for a successful HTML response.
    if (path != "/hotspot-detect.html" && path != "/library/test/success.html") {
      httpd_resp_set_status(request, "302 Found");
      httpd_resp_set_hdr(request, "Location", portal);
    }
    return httpd_resp_sendstr(request, body);
  }
  if (path == "/favicon.svg" || setup_asset || path.substr(0, 8) == "/shared/")
    return http::asset(request, nullptr);
  return http::asset(request, const_cast<char *>(portal ? "/portal.html" : "/index.html"));
}

Route routes[] = {
    {"/api/v1/settings/device", HTTP_GET, device_settings_get_handler},
    {"/api/v1/settings/device", HTTP_POST, device_settings_post_handler},
    {"/api/v1/backup", HTTP_POST, backup_handler},
    {"/api/v1/backup", HTTP_GET, download_handler},
    {"/api/v1/restore", HTTP_POST, restore_handler},
    {"/api/v1/logs", HTTP_GET, logs_handler},
    {"/api/v1/info", HTTP_GET, info_handler},
    {"/api/v1/settings/wifi", HTTP_GET, wifi_settings_get_handler},
    {"/api/v1/settings/wifi", HTTP_POST, wifi_settings_post_handler},
    {"/api/v1/settings/mqtt", HTTP_GET, mqtt_settings_get_handler},
    {"/api/v1/settings/mqtt", HTTP_POST, mqtt_settings_post_handler},
    {"/api/v1/device/reset", HTTP_POST, device_reset_handler},
    {"/api/v1/device/restart", HTTP_POST, device_restart_handler},
    {"/api/v1/update/firmware", HTTP_POST, firmware_update_handler},
    {"/api/v1/update/github", HTTP_GET, github_update_status_handler},
    {"/api/v1/update/github", HTTP_POST, github_update_install_handler},
    {"/api/v1/update/github/check", HTTP_POST, github_update_check_handler},
    {"/api/v1/settings/wifi/scan", HTTP_GET, wifi_scan_handler},
    {"/*", HTTP_GET, webui_handler},
};

esp_err_t dispatch(httpd_req_t *request) {
  const auto handler = static_cast<const Route *>(request->user_ctx)->handler;
  const char *portal = wifi::captive_portal_url();
  if (portal && handler != webui_handler &&
      ((handler != wifi_settings_post_handler && handler != wifi_scan_handler) || !portal_host(request, portal))) {
    return send_json(request, "403 Forbidden", "{\"error\":\"setup_in_progress\"}");
  }
  if (handler == backup_handler || handler == download_handler || handler == restore_handler) {
    char auth[sizeof("Bearer ") + sizeof(Sessions::Token) - 1]{};
    if (httpd_req_get_hdr_value_str(request, "Authorization", auth, sizeof(auth)) != ESP_OK ||
        std::strncmp(auth, "Bearer ", 7) || !sessions.valid(auth + 7))
      return send_json(request, "401 Unauthorized", R"({"error":"backup_token_required"})");
  }
  return handler(request);
}
}  // namespace

std::string firmware_update_state() {
  static const auto release_url = pandacore::github_ota::releases_url(profile.updates.repository);
  const auto status = updates().update_status();
  return pandacore::discovery::firmware_state({esp_app_get_description()->version,
                                              status.latest_version, release_url, {}, status.installing});
}

bool schedule_restart() {
  return xTaskCreate(reboot_task, "device_reboot", 2048, nullptr, 5, nullptr) == pdPASS;
}

void start() {
  if (server != nullptr) return;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.lru_purge_enable = true;
  config.uri_match_fn = httpd_uri_match_wildcard;
  constexpr size_t max_routes = 32;
  if (profile.count > max_routes - std::size(routes)) {
    ESP_LOGE(kTag, "Too many HTTP routes");
    return;
  }
  const size_t count = profile.count + std::size(routes);
  config.max_uri_handlers = count;
  config.stack_size = 6144;
  httpd_uri_t uris[max_routes]{};
  for (size_t i = 0; i < count; ++i) {
    const auto &route = i < profile.count ? profile.routes[i] : routes[i - profile.count];
    uris[i] = {.uri = route.path, .method = route.method, .handler = dispatch,
               .user_ctx = const_cast<Route *>(&route)};
  }
  const char *failed_path = nullptr;
  if (pandacore::http::start_transport(server, config, uris, count, &failed_path) != ESP_OK) {
    if (failed_path) {
      ESP_LOGE(kTag, "Could not register %s", failed_path);
    } else {
      ESP_LOGE(kTag, "Could not start HTTP server");
    }
    return;
  }
  ESP_LOGI(kTag, "REST API listening on port %d", config.server_port);
  // A reachable setup or station server is required for subsequent OTA recovery.
  if (pandacore::ota::pending_verification() && pandacore::ota::confirm_running() != ESP_OK)
    ESP_LOGE(kTag, "Could not confirm running firmware");
}
}  // namespace pandacore::device::api
