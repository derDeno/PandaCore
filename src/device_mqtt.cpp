#include "pandacore/device_mqtt.hpp"
#include "pandacore/device_http.hpp"
#include "pandacore/device_wifi.hpp"
#include "pandacore/storage.hpp"
#include "pandacore/mqtt.hpp"
#include "pandacore/pcb_identity.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <utility>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "mqtt_client.h"

namespace pandacore::device::mqtt {
namespace {
using SettingsNamespace = storage::Namespace;
using discovery::Domain;
using discovery::Entity;
Config profile{};
constexpr char kTag[] = "PandaCoreMQTT";
constexpr char kDiscoveryPrefix[] = "homeassistant";
constexpr char kHaStatusTopic[] = "homeassistant/status";
constexpr EventBits_t kReload = BIT0;
constexpr EventBits_t kRefresh = BIT1;
constexpr size_t kHostLength = 128;
constexpr size_t kUsernameLength = 64;
constexpr size_t kPasswordLength = 63;

EventGroupHandle_t gEvents = nullptr;
std::atomic<bool> gConnected{false};
char gDeviceId[13]{};
char gStateTopic[48]{};
char gAvailabilityTopic[48]{};
char gCommandTopic[48]{};
char gFirmwareTopic[48]{};

struct Settings {
  bool enabled = false;
  uint16_t port = 1883;
  char host[kHostLength + 1]{};
  char username[kUsernameLength + 1]{};
  char password[kPasswordLength + 1]{};
};

bool read_string(nvs_handle_t handle, const char *key, char *value, size_t capacity) {
  size_t size = capacity;
  const esp_err_t result = nvs_get_str(handle, key, value, &size);
  return result == ESP_OK || result == ESP_ERR_NVS_NOT_FOUND;
}

bool load_settings(Settings *settings) {
  if (settings == nullptr) return false;
  SettingsNamespace settings_nvs("mqtt", NVS_READONLY);
  if (settings_nvs.status() != ESP_OK) return true;
  uint8_t enabled = 0;
  nvs_get_u8(settings_nvs.handle(), "enabled", &enabled);
  nvs_get_u16(settings_nvs.handle(), "port", &settings->port);
  const bool valid = read_string(settings_nvs.handle(), "host", settings->host, sizeof(settings->host)) &&
                     read_string(settings_nvs.handle(), "username", settings->username, sizeof(settings->username)) &&
                     read_string(settings_nvs.handle(), "password", settings->password, sizeof(settings->password));
  settings->enabled = enabled != 0 && settings->host[0] != '\0' && settings->port != 0;
  return valid;
}

int publish(esp_mqtt_client_handle_t client, const char *topic, const char *payload, bool retain = true) {
  return pandacore::mqtt::publish_now(client, topic, payload, 0, retain);
}

void publish_state(esp_mqtt_client_handle_t client) {
  cJSON *state = profile.state();
  if (!state) return;
  char *payload = cJSON_PrintUnformatted(state);
  cJSON_Delete(state);
  if (payload != nullptr) {
    publish(client, gStateTopic, payload);
    cJSON_free(payload);
  }
}

Entity entity(Domain domain, const char *id, const char *name, const char *value = nullptr) {
  Entity result{domain, gDeviceId, wifi::dhcp_hostname(), id, name,
                domain == Domain::button ? nullptr : gStateTopic, gAvailabilityTopic};
  result.value_template = value;
  return result;
}

void announce(const Discovery &publisher, Entity item) {
  const auto unique_id = std::string(profile.prefix) + "_" + gDeviceId + "_" + item.object_id;
  item.unique_id = unique_id.c_str();
  item.device = publisher.device;
  std::string command;
  if (item.domain == Domain::button || item.domain == Domain::number || item.domain == Domain::lock) {
    command = std::string(gCommandTopic) + "/" + item.object_id;
    item.command_topic = command.c_str();
  }
  discovery::Publication publication;
  if (discovery::make(item, publication, kDiscoveryPrefix))
    publish(publisher.client, publication.topic.c_str(), publication.json.c_str());
}
}  // namespace

void Discovery::remove(const char *domain, const char *id) const {
  const auto topic = discovery::config_topic(domain, gDeviceId, id, kDiscoveryPrefix);
  if (!topic.empty()) publish(client, topic.c_str(), "");
}

void Discovery::sensor(const char *id, const char *name, const char *value, const char *unit,
                       const char *device_class, const char *state_class) const {
  auto item = entity(Domain::sensor, id, name, value);
  item.unit = unit;
  item.device_class = device_class;
  item.state_class = state_class;
  announce(*this, item);
}

void Discovery::binary(const char *id, const char *name, const char *value) const {
  announce(*this, entity(Domain::binary_sensor, id, name, value));
}

void Discovery::button(const char *id, const char *name, bool supported) const {
  if (!supported) return remove("button", id);
  announce(*this, entity(Domain::button, id, name));
}

void Discovery::number(const char *id, const char *name, const char *value, double min, double max,
                       double step, const char *unit, bool slider) const {
  auto item = entity(Domain::number, id, name, value);
  item.unit = unit;
  item.number = {min, max, step, slider};
  item.configuration = !slider;
  announce(*this, item);
}

void Discovery::lock(const char *id, const char *name, const char *value, bool supported) const {
  if (!supported) return remove("lock", id);
  announce(*this, entity(Domain::lock, id, name, value));
}

namespace {
void publish_firmware_state(esp_mqtt_client_handle_t client, std::string &last_state) {
  auto state = api::firmware_update_state();
  if (state != last_state && publish(client, gFirmwareTopic, state.c_str()) >= 0) {
    last_state = std::move(state);
  }
}

void publish_discovery(esp_mqtt_client_handle_t client, const char *station_ip) {
  char url[sizeof("http://255.255.255.255/")]{};
  if (*station_ip) std::snprintf(url, sizeof(url), "http://%s/", station_ip);
  Discovery discovery{client, {}};
  discovery.device.manufacturer = profile.manufacturer;
  discovery.device.model = profile.model;
  discovery.device.sw_version = esp_app_get_description()->version;
  discovery.device.configuration_url = url;
  discovery.device.serial_number = pandacore::pcb_serial();
  discovery.device.hw_version = pandacore::pcb_hw();
  profile.describe(discovery);
  auto restart = entity(Domain::button, "restart", "Restart");
  restart.device_class = "restart";
  restart.configuration = true;
  announce(discovery, restart);
  auto firmware = entity(Domain::update, "firmware", "Firmware update");
  firmware.state_topic = gFirmwareTopic;
  announce(discovery, firmware);
  publish_state(client);
}

bool message_is(const esp_mqtt_event_handle_t event, const char *topic, const char *payload) {
  const size_t payload_size = std::strlen(payload);
  return event->topic != nullptr && event->topic_len == static_cast<int>(std::strlen(topic)) &&
         std::memcmp(event->topic, topic, event->topic_len) == 0 && event->data != nullptr &&
         event->data_len == static_cast<int>(payload_size) && std::memcmp(event->data, payload, payload_size) == 0;
}

void handle_command(esp_mqtt_event_handle_t event) {
  if (!pandacore::mqtt::complete_message(*event)) return;
  if (message_is(event, kHaStatusTopic, "online")) {
    xEventGroupSetBits(gEvents, kRefresh);
    return;
  }
  if (event->retain) return;
  std::string_view path(event->topic, event->topic_len);
  const std::string_view prefix(gCommandTopic);
  if (path.size() <= prefix.size() || path.substr(0, prefix.size()) != prefix ||
      path[prefix.size()] != '/') return;
  path.remove_prefix(prefix.size() + 1);
  const std::string_view payload(event->data, event->data_len);
  if (path == "restart" && payload == "PRESS") {
    if (api::schedule_restart()) publish(event->client, gAvailabilityTopic, "offline");
    else ESP_LOGW(kTag, "Could not schedule Home Assistant restart");
  } else {
    profile.command(path, payload);
  }
}

void mqtt_event_handler(void *, esp_event_base_t, int32_t event_id, void *event_data) {
  auto event = static_cast<esp_mqtt_event_handle_t>(event_data);
  if (event == nullptr) return;
  if (event_id == MQTT_EVENT_CONNECTED) {
    publish(event->client, gAvailabilityTopic, "online");
    char topic[64];
    std::snprintf(topic, sizeof(topic), "%s/+", gCommandTopic);
    esp_mqtt_client_subscribe(event->client, topic, 0);
    esp_mqtt_client_subscribe(event->client, kHaStatusTopic, 0);
    gConnected.store(true);
    xEventGroupSetBits(gEvents, kRefresh);
    ESP_LOGI(kTag, "Connected to MQTT broker");
  } else if (event_id == MQTT_EVENT_DISCONNECTED) {
    gConnected.store(false);
    ESP_LOGW(kTag, "Disconnected from MQTT broker");
  } else if (event_id == MQTT_EVENT_DATA) {
    handle_command(event);
  } else if (event_id == MQTT_EVENT_ERROR) {
    ESP_LOGW(kTag, "MQTT transport error");
  }
}

void set_device_id() {
  uint8_t mac[6]{};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  std::snprintf(gDeviceId, sizeof(gDeviceId), "%02x%02x%02x%02x%02x%02x",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  std::snprintf(gStateTopic, sizeof(gStateTopic), "%s/%s/state", profile.prefix, gDeviceId);
  std::snprintf(gAvailabilityTopic, sizeof(gAvailabilityTopic), "%s/%s/availability", profile.prefix, gDeviceId);
  std::snprintf(gCommandTopic, sizeof(gCommandTopic), "%s/%s/cmd", profile.prefix, gDeviceId);
  std::snprintf(gFirmwareTopic, sizeof(gFirmwareTopic), "%s/%s/update/state", profile.prefix, gDeviceId);
}

esp_mqtt_client_handle_t start_broker(const Settings& settings) {
  esp_mqtt_client_config_t config{};
  config.broker.address.hostname = settings.host;
  config.broker.address.port = settings.port;
  config.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  config.credentials.username = settings.username[0] == '\0' ? nullptr : settings.username;
  config.credentials.authentication.password = settings.password[0] == '\0' ? nullptr : settings.password;
  config.session.keepalive = 60;
  config.session.last_will.topic = gAvailabilityTopic;
  config.session.last_will.msg = "offline";
  config.session.last_will.qos = 0;
  config.session.last_will.retain = 1;
  esp_mqtt_client_handle_t client = nullptr;
  pandacore::mqtt::start_transport(config, mqtt_event_handler, nullptr, client);
  return client;
}

void mqtt_task(void *) {
  while (true) {
    Settings settings{};
    const bool configured = load_settings(&settings) && settings.enabled;
    auto client = configured ? start_broker(settings) : nullptr;
    if (client == nullptr && configured) ESP_LOGE(kTag, "Could not start MQTT client");

    uint32_t last_sequence = UINT32_MAX;
    uint32_t last_state_ms = 0;
    unsigned last_capabilities = UINT32_MAX;
    char last_station_ip[sizeof(wifi::Status::ip)]{};
    std::string last_firmware_state;
    if (client == nullptr) {
      xEventGroupWaitBits(gEvents, kReload, pdTRUE, pdFALSE, pdMS_TO_TICKS(5000));
      continue;
    }
    while (true) {
      const EventBits_t bits = xEventGroupWaitBits(gEvents, kReload | kRefresh, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000));
      if ((bits & kReload) != 0) break;
      if (!gConnected.load()) continue;
      const uint32_t now = static_cast<uint32_t>(esp_timer_get_time() / 1000);
      const unsigned capabilities = profile.capabilities();
      const auto network = wifi::status();
      const char *station_ip = network.connected ? network.ip : "";
      if (capabilities != last_capabilities || (bits & kRefresh) != 0 ||
          std::strcmp(station_ip, last_station_ip) != 0) {
        publish_discovery(client, station_ip);
        last_capabilities = capabilities;
        std::snprintf(last_station_ip, sizeof(last_station_ip), "%s", station_ip);
        last_firmware_state.clear();
      }
      publish_firmware_state(client, last_firmware_state);
      const uint32_t sequence = profile.sequence();
      if (sequence != last_sequence || now - last_state_ms >= 5000) {
        publish_state(client);
        last_sequence = sequence;
        last_state_ms = now;
      }
    }
    if (client != nullptr) {
      if (gConnected.load()) publish(client, gAvailabilityTopic, "offline");
      gConnected.store(false);
      esp_mqtt_client_stop(client);
      esp_mqtt_client_destroy(client);
    }
  }
}
}  // namespace

Status status() {
  Status result{};
  if (!gConnected.load()) return result;
  Settings settings{};
  if (!load_settings(&settings) || !settings.enabled) return result;
  result.connected = gConnected.load();
  std::snprintf(result.host, sizeof(result.host), "%s", settings.host);
  result.port = settings.port;
  std::snprintf(result.state_topic, sizeof(result.state_topic), "%s", gStateTopic);
  std::snprintf(result.availability_topic, sizeof(result.availability_topic), "%s", gAvailabilityTopic);
  return result;
}

void refresh() {
  if (gEvents) xEventGroupSetBits(gEvents, kRefresh);
}

void start(const Config &config) {
  if (!config.manufacturer || !config.model || !config.capabilities || !config.sequence ||
      !config.state || !config.describe || !config.command || gEvents != nullptr || !config.prefix || !*config.prefix || std::strlen(config.prefix) > 20 ||
      std::strspn(config.prefix, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
          std::strlen(config.prefix)) return;
  profile = config;
  set_device_id();
  gEvents = xEventGroupCreate();
  if (gEvents == nullptr || xTaskCreate(mqtt_task, "device_mqtt", 6144, nullptr, 4, nullptr) != pdPASS) {
    ESP_LOGE(kTag, "Could not create MQTT task");
    return;
  }
}

void reload() {
  if (gEvents != nullptr) xEventGroupSetBits(gEvents, kReload);
}

}  // namespace pandacore::device::mqtt
