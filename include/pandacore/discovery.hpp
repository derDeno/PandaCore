#pragma once

#include <string>

namespace pandacore::discovery {
// Use this with custom Home Assistant payloads. Invalid names return an empty topic.
std::string config_topic(const char* domain, const char* device_id, const char* object_id,
                         const char* prefix = "homeassistant");

enum class Domain { sensor, binary_sensor, switch_entity };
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
};
struct Publication { std::string topic, json; };
bool make(const Entity& entity, Publication& output, const char* prefix = "homeassistant");
}  // namespace pandacore::discovery
