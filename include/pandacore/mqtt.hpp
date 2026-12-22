#pragma once

#include <atomic>
#include <string_view>
#include "mqtt_client.h"

namespace pandacore::mqtt {
// Use the application's ESP-MQTT config and deliver the original SDK events.
// The caller owns the client handle and stops it from its application task.
esp_err_t start_transport(const esp_mqtt_client_config_t& config, esp_event_handler_t handler,
                          void* context, esp_mqtt_client_handle_t& client);
int publish_now(esp_mqtt_client_handle_t client, const char* topic, const char* payload,
                int qos, bool retain);
// The application decides whether retained messages are accepted.
bool complete_message(const esp_mqtt_event_t& event);

struct Config {
    const char* uri;
    const char* client_id;
    const char* availability_topic;
    const char* username = nullptr;
    const char* password = nullptr;
    const char* ca_pem = nullptr;
    void (*connected)(void*) = nullptr;
    void (*message)(std::string_view topic, std::string_view payload, void*) = nullptr;
    void* context = nullptr;
};

class Client {
public:
    Client() = default;
    ~Client() { stop(); }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    esp_err_t start(const Config& config);
    esp_err_t stop();
    bool online() const { return connected_; }
    int publish(const char* topic, std::string_view data, bool retain = false);
    int subscribe(const char* topic);

private:
    static void event(void* context, esp_event_base_t, int32_t id, void* data);
    esp_mqtt_client_handle_t handle_ = nullptr;
    Config config_{};
    std::atomic<bool> connected_{false};
    char topic_[192]{};
    char payload_[512]{};
    size_t topic_size_ = 0, received_ = 0, expected_ = 0;
    bool receiving_ = false;
};
}  // namespace pandacore::mqtt
