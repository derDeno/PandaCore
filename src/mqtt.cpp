#include "pandacore/mqtt.hpp"

#include "sdkconfig.h"
#ifdef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#include "esp_crt_bundle.h"
#endif
#include <cstring>

namespace pandacore::mqtt {
namespace {
bool starts_with(const char* uri, const char* prefix) {
    return std::strncmp(uri, prefix, std::strlen(prefix)) == 0;
}
}  // namespace

esp_err_t start_transport(const esp_mqtt_client_config_t& config, esp_event_handler_t handler,
                          void* context, esp_mqtt_client_handle_t& client) {
    if (client) return ESP_ERR_INVALID_STATE;
    if (!handler) return ESP_ERR_INVALID_ARG;
    client = esp_mqtt_client_init(&config);
    if (!client) return ESP_ERR_NO_MEM;
    auto error = esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, handler, context);
    if (error == ESP_OK) error = esp_mqtt_client_start(client);
    if (error != ESP_OK) {
        esp_mqtt_client_destroy(client);
        client = nullptr;
    }
    return error;
}

int publish_now(esp_mqtt_client_handle_t client, const char* topic, const char* payload,
                int qos, bool retain) {
    if (!client || !topic || !*topic || !payload || qos < 0 || qos > 2) return ESP_FAIL;
    return esp_mqtt_client_publish(client, topic, payload, 0, qos, retain ? 1 : 0);
}

bool complete_message(const esp_mqtt_event_t& event) {
    return event.topic && event.topic_len > 0 && event.data && event.data_len > 0 &&
           event.current_data_offset == 0 && event.data_len == event.total_data_len;
}

esp_err_t Client::start(const Config& config) {
    if (handle_) return ESP_ERR_INVALID_STATE;
    if (!config.uri || !config.client_id || !*config.client_id ||
        !config.availability_topic || !*config.availability_topic ||
        std::strpbrk(config.availability_topic, "#+")) return ESP_ERR_INVALID_ARG;
    const bool tls = starts_with(config.uri, "mqtts://");
    if ((!tls && !starts_with(config.uri, "mqtt://")) || (!tls && (config.username || config.password)))
        return ESP_ERR_INVALID_ARG;
    const auto* authority = config.uri + (tls ? 8 : 7);
    if (!*authority || std::strpbrk(authority, "/@?#")) return ESP_ERR_INVALID_ARG;

    esp_mqtt_client_config_t options{};
    options.broker.address.uri = config.uri;
    if (tls) {
        options.broker.verification.certificate = config.ca_pem;
#ifdef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
        if (!config.ca_pem) options.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
#else
        if (!config.ca_pem) return ESP_ERR_INVALID_ARG;
#endif
    }
    options.credentials.client_id = config.client_id;
    options.credentials.username = config.username;
    options.credentials.authentication.password = config.password;
    options.session.last_will.topic = config.availability_topic;
    options.session.last_will.msg = "offline";
    options.session.last_will.qos = 1;
    options.session.last_will.retain = true;
    options.outbox.limit = 32768;

    config_ = config;
    return start_transport(options, event, this, handle_);
}

esp_err_t Client::stop() {
    if (!handle_) return ESP_OK;
    if (connected_) {
        // Best-effort notification before shutting down the MQTT task.
        publish_now(handle_, config_.availability_topic, "offline", 0, true);
    }
    const auto error = esp_mqtt_client_destroy(handle_);
    if (error == ESP_OK) {
        handle_ = nullptr;
        connected_ = false;
        receiving_ = false;
    }
    return error;
}

int Client::publish(const char* topic, std::string_view data, bool retain) {
    if (!connected_ || !topic || !*topic || std::strpbrk(topic, "#+") || data.size() > 4096) return -1;
    return esp_mqtt_client_enqueue(handle_, topic, data.empty() ? "" : data.data(),
                                   static_cast<int>(data.size()), 1, retain, true);
}

int Client::subscribe(const char* topic) {
    return connected_ && topic && *topic ? esp_mqtt_client_subscribe(handle_, topic, 1) : -1;
}

void Client::event(void* context, esp_event_base_t, int32_t id, void* data) {
    auto& self = *static_cast<Client*>(context);
    if (id == MQTT_EVENT_CONNECTED) {
        self.connected_ = true;
        self.publish(self.config_.availability_topic, "online", true);
        if (self.config_.connected) self.config_.connected(self.config_.context);
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        self.connected_ = false;
        self.receiving_ = false;
    } else if (id == MQTT_EVENT_DATA && self.config_.message) {
        const auto& msg = *static_cast<const esp_mqtt_event_t*>(data);
        if (msg.current_data_offset == 0) {
            self.topic_size_ = msg.topic_len;
            self.expected_ = msg.total_data_len;
            self.received_ = 0;
            self.receiving_ = msg.topic && self.topic_size_ > 0 &&
                self.topic_size_ <= sizeof(self.topic_) && self.expected_ <= sizeof(self.payload_);
            if (self.receiving_) std::memcpy(self.topic_, msg.topic, self.topic_size_);
        }
        if (!self.receiving_ || static_cast<size_t>(msg.current_data_offset) != self.received_ ||
            static_cast<size_t>(msg.data_len) > self.expected_ - self.received_ ||
            (msg.data_len && !msg.data)) {
            self.receiving_ = false;
            return;
        }
        if (msg.data_len) std::memcpy(self.payload_ + self.received_, msg.data, msg.data_len);
        self.received_ += msg.data_len;
        if (self.received_ == self.expected_) {
            self.receiving_ = false;
            self.config_.message({self.topic_, self.topic_size_},
                                 {self.payload_, self.received_}, self.config_.context);
        }
    }
}
}  // namespace pandacore::mqtt
