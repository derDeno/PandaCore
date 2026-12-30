#pragma once

#include <string>
#include <string_view>

namespace pandacore::discovery {
// Use this with custom Home Assistant payloads. Invalid names return an empty topic.
std::string config_topic(const char* domain, const char* device_id, const char* object_id,
                         const char* prefix = "homeassistant");

enum class Domain { sensor, binary_sensor, switch_entity, update, button, number, lock };

struct DeviceInfo {
    std::string_view manufacturer{};
    std::string_view model{};
    std::string_view serial_number{};
    std::string_view sw_version{};
    std::string_view hw_version{};
    std::string_view configuration_url{};
};

struct Entity {
    Domain domain;
    const char* device_id;
    const char* device_name;
    const char* object_id;
    const char* name;
    const char* state_topic;
    const char* availability_topic;
    const char* command_topic = nullptr;
    const char* unit = nullptr;
    const char* unique_id = nullptr;
    const char* value_template = nullptr;
    DeviceInfo device{};
    const char* device_class = nullptr;
    const char* state_class = nullptr;
    bool configuration = false;
    struct Number {
        double minimum = 0, maximum = 100, step = 1;
        bool slider = false;
    } number{};
};
struct Publication { std::string topic, json; };
bool make(const Entity& entity, Publication& output, const char* prefix = "homeassistant");

struct FirmwareState {
    std::string_view installed_version;
    std::string_view latest_version{};
    std::string_view release_url{};
    std::string_view entity_picture{};
    bool in_progress = false;
    int update_percentage = -1;
};

// An empty latest version reports the installed version as the latest.
// Use -1 to clear a previously reported percentage.
std::string firmware_state(const FirmwareState& state);
}  // namespace pandacore::discovery
