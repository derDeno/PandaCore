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
    entity.unique_id = "legacy_heap";
    entity.value_template = "{{ value_json.heap }}";
    assert(make(entity, publication));
    assert(publication.json.find(R"("unique_id":"legacy_heap")") != std::string::npos);
    assert(publication.json.find("{{ value_json.heap }}") != std::string::npos);
    entity.domain = Domain::switch_entity;
    assert(!make(entity, publication));
    entity.command_topic = "device/set";
    assert(make(entity, publication));
    assert(publication.json.find(R"("command_topic":"device/set")") != std::string::npos);
    entity.device_id = "device/+";
    assert(!make(entity, publication));
}
