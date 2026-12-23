#include "pandacore/discovery.hpp"
#include "json_string.hpp"

#include <cstring>
#include <utility>

namespace pandacore::discovery {
namespace {
bool identifier(const char* text) {
    if (!text || !*text || std::strlen(text) > 64) return false;
    for (; *text; ++text) {
        const char c = *text;
        if (!(('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') ||
              ('0' <= c && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

bool topic(const char* text) {
    return text && *text && std::strlen(text) <= 192 && !std::strpbrk(text, "#+");
}

void field(std::string& body, const char* key, std::string_view value) {
    detail::append_json_string(body, key);
    body += ':';
    detail::append_json_string(body, value);
}

void optional_field(std::string& body, const char* key, std::string_view value) {
    if (value.empty()) return;
    body += ',';
    field(body, key, value);
}
}  // namespace

std::string config_topic(const char* domain, const char* device_id, const char* object_id, const char* prefix) {
    if (!topic(prefix) || !identifier(domain) || !identifier(device_id) || !identifier(object_id))
        return {};
    return std::string(prefix) + '/' + domain + '/' + device_id + '/' + object_id + "/config";
}

bool make(const Entity& e, Publication& output, const char* prefix) {
    if (!topic(e.state_topic) || !topic(e.availability_topic) ||
        !e.device_name || !e.name || std::strlen(e.name) > 128 ||
        std::strlen(e.device_name) > 128 || (e.unit && std::strlen(e.unit) > 32) ||
        (e.unique_id && (!*e.unique_id || std::strlen(e.unique_id) > 192)) ||
        (e.value_template && std::strlen(e.value_template) > 256)) return false;
    const char* domain;
    switch (e.domain) {
    case Domain::sensor: domain = "sensor"; break;
    case Domain::binary_sensor: domain = "binary_sensor"; break;
    case Domain::switch_entity: domain = "switch"; break;
    case Domain::update: domain = "update"; break;
    default: return false;
    }
    if (e.domain == Domain::switch_entity ? !topic(e.command_topic) : e.command_topic != nullptr)
        return false;
    Publication pub;
    pub.topic = config_topic(domain, e.device_id, e.object_id, prefix);
    if (pub.topic.empty()) return false;
    auto& body = pub.json;
    body = '{';
    field(body, "name", e.name);
    body += ',';
    const auto unique_id = e.unique_id ? std::string(e.unique_id) : std::string(e.device_id) + ':' + e.object_id;
    field(body, "unique_id", unique_id.c_str());
    body += ',';
    field(body, "state_topic", e.state_topic);
    body += ',';
    field(body, "availability_topic", e.availability_topic);
    if (e.command_topic) {
        body += ',';
        field(body, "command_topic", e.command_topic);
    }
    if (e.value_template) {
        body += ',';
        field(body, "value_template", e.value_template);
    }
    if (e.unit && e.domain == Domain::sensor) {
        body += ',';
        field(body, "unit_of_measurement", e.unit);
    }
    if (e.domain == Domain::update)
        body += ",\"device_class\":\"firmware\",\"entity_category\":\"config\"";
    body += ",\"device\":{\"identifiers\":[";
    detail::append_json_string(body, e.device_id);
    body += "],";
    field(body, "name", e.device_name);
    optional_field(body, "manufacturer", e.device.manufacturer);
    optional_field(body, "model", e.device.model);
    optional_field(body, "serial_number", e.device.serial_number);
    optional_field(body, "sw_version", e.device.sw_version);
    optional_field(body, "hw_version", e.device.hw_version);
    optional_field(body, "configuration_url", e.device.configuration_url);
    body += "}}";
    output = std::move(pub);
    return true;
}

std::string firmware_state(const FirmwareState& state) {
    std::string body = "{";
    field(body, "installed_version", state.installed_version);
    body += ',';
    field(body, "latest_version", state.latest_version.empty() ? state.installed_version : state.latest_version);
    optional_field(body, "release_url", state.release_url);
    optional_field(body, "entity_picture", state.entity_picture);
    const bool has_percentage = state.update_percentage >= 0 && state.update_percentage <= 100;
    body += ",\"update_percentage\":";
    body += has_percentage ? std::to_string(state.update_percentage) : "null";
    body += state.in_progress || has_percentage ? ",\"in_progress\":true}" : ",\"in_progress\":false}";
    return body;
}
}  // namespace pandacore::discovery
