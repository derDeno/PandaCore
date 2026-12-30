#include "pandacore/discovery.hpp"
#include "pandacore/releases.hpp"

#include <cassert>

int main() {
    using pandacore::releases::newer_stable;
    assert(newer_stable("v1.10.0", "1.9.9"));
    assert(!newer_stable("1.2.3", "1.2.3"));
    assert(!newer_stable("2.0.0-rc.1", "1.9.9"));
    assert(!newer_stable("2..0", "1.0.0"));
    assert(!newer_stable("02.0.0", "1.0.0"));
    assert(!newer_stable("4294967296.0.0", "1.0.0"));
    pandacore::releases::Offer offer{"device", "rev-a", "2.0.0", "https://example.test/firmware.bin"};
    using pandacore::releases::applicable;
    assert(applicable(offer, "device", "rev-a", "1.0.0"));
    assert(!applicable(offer, "device", "rev-b", "1.0.0"));
    assert(!applicable(offer, "other", "rev-a", "1.0.0"));
    offer.url = "http://example.test/firmware.bin";
    assert(!applicable(offer, "device", "rev-a", "1.0.0"));

    using namespace pandacore::discovery;
    Entity entity{Domain::sensor, "device", "Device", "heap", "Free \"heap\"",
                  "device/heap", "device/availability", nullptr, "B"};
    Publication publication;
    assert(make(entity, publication));
    assert(publication.topic == "homeassistant/sensor/device/heap/config");
    assert(publication.json.find(R"("unique_id":"device:heap")") != std::string::npos);
    assert(publication.json.find(R"(Free \"heap\")") != std::string::npos);
    assert(publication.json.find("device/availability") != std::string::npos);
    assert(publication.json.find("serial_number") == std::string::npos);
    entity.device = {"PandaBoards", "PandaCore", "PCB-\"01\"", "1.2.3", "2.0", "http://192.0.2.1/"};
    entity.unique_id = "legacy_heap";
    entity.value_template = "{{ value_json.heap }}";
    assert(make(entity, publication));
    assert(publication.json.find(R"("unique_id":"legacy_heap")") != std::string::npos);
    assert(publication.json.find("{{ value_json.heap }}") != std::string::npos);
    assert(publication.json.find("\"serial_number\":\"PCB-\\\"01\\\"\"") != std::string::npos);
    assert(publication.json.find(R"("sw_version":"1.2.3","hw_version":"2.0")") != std::string::npos);
    assert(publication.json.find(R"("configuration_url":"http://192.0.2.1/")") != std::string::npos);
    entity.domain = Domain::switch_entity;
    assert(!make(entity, publication));
    entity.command_topic = "device/set";
    assert(make(entity, publication));
    assert(publication.json.find(R"("command_topic":"device/set")") != std::string::npos);
    entity.device_id = "device/+";
    assert(!make(entity, publication));

    Entity update{Domain::update, "device", "Device", "firmware", "Firmware Update",
                  "device/update/state", "device/availability"};
    update.device = entity.device;
    assert(make(update, publication));
    assert(publication.topic == "homeassistant/update/device/firmware/config");
    assert(publication.json.find(R"("identifiers":["device"])") != std::string::npos);
    assert(publication.json.find(R"("device_class":"firmware","entity_category":"config")") != std::string::npos);
    assert(publication.json.find("command_topic") == std::string::npos);
    update.command_topic = "device/update/set";
    assert(!make(update, publication));

    Entity control{Domain::button, "device", "Device", "start", "Start", nullptr, "device/availability"};
    assert(!make(control, publication));
    control.command_topic = "device/cmd/start";
    assert(make(control, publication));
    assert(publication.json.find("state_topic") == std::string::npos);
    assert(publication.json.find(R"("payload_press":"PRESS","retain":false)") != std::string::npos);
    control.domain = Domain::lock;
    assert(!make(control, publication));
    control.state_topic = "device/state";
    assert(make(control, publication));
    assert(publication.json.find(R"("optimistic":false,"retain":false)") != std::string::npos);
    control.domain = Domain::number;
    control.number = {2, 1, 0.1, true};
    assert(!make(control, publication));
    control.number = {1, 2, 0, true};
    assert(!make(control, publication));
    control.number = {1, 2, 0.1, true};
    assert(make(control, publication));
    assert(publication.json.find(R"("min":1,"max":2,"step":0.1,"mode":"slider")") != std::string::npos);
    control.command_topic = "device/cmd/+";
    assert(!make(control, publication));

    const FirmwareState current{"1.2.3"};
    assert(firmware_state(current) ==
           R"({"installed_version":"1.2.3","latest_version":"1.2.3","update_percentage":null,"in_progress":false})");
    FirmwareState installing{"1.2.3", "v1.3.0", "https://example.test/releases", {}, true, 0};
    assert(firmware_state(installing) ==
           R"({"installed_version":"1.2.3","latest_version":"v1.3.0","release_url":"https://example.test/releases","update_percentage":0,"in_progress":true})");
    installing.update_percentage = -1;
    assert(firmware_state(installing).find(R"("update_percentage":null,"in_progress":true)") != std::string::npos);
}
