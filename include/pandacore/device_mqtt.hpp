#pragma once

#include <cstdint>
#include "pandacore/discovery.hpp"
#include "mqtt_client.h"

struct cJSON;

namespace pandacore::device::mqtt {

struct Status {
  bool connected = false;
  char host[129]{};
  uint16_t port = 1883;
  char state_topic[48]{};
  char availability_topic[48]{};
};
Status status();
struct Discovery {
  esp_mqtt_client_handle_t client;
  discovery::DeviceInfo device;

  void sensor(const char *id, const char *name, const char *value, const char *unit = nullptr,
              const char *device_class = nullptr, const char *state_class = nullptr) const;
  void binary(const char *id, const char *name, const char *value) const;
  void button(const char *id, const char *name, bool supported) const;
  void number(const char *id, const char *name, const char *value, double min, double max,
              double step, const char *unit, bool slider = false) const;
  void lock(const char *id, const char *name, const char *value, bool supported) const;
  void remove(const char *domain, const char *id) const;
};

struct Config {
  const char *prefix;  // 1-20 ASCII letters, digits, underscores or hyphens
  const char *manufacturer;
  const char *model;
  unsigned (*capabilities)();
  uint32_t (*sequence)();
  cJSON *(*state)();  // Ownership passes to the publishing task.
  void (*describe)(const Discovery &);
  void (*command)(std::string_view id, std::string_view payload);
};
void start(const Config &config);
void refresh();
void reload();

}  // namespace pandacore::device::mqtt
