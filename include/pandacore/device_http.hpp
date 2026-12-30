#pragma once

#include <string>
#include "esp_http_server.h"
#include "pandacore/github_ota_http.hpp"

struct cJSON;

namespace pandacore::device::api {
struct Route {
  const char *path;
  httpd_method_t method;
  esp_err_t (*handler)(httpd_req_t *);
};

struct Config {
  github_ota::Config updates;
  const char *language_asset;
  const char *wrong_project_json;
  const Route *routes;
  size_t count;
  // Export only non-secret fields. Validate complete backups before applying any changes.
  esp_err_t (*read_settings)(cJSON *output);
  esp_err_t (*write_settings)(const cJSON *input, bool complete, bool validate_only);
  bool allow_boot_mismatch = false;
};

// Configure once before starting Wi-Fi or MQTT. Route and string storage must persist.
void configure(const Config &config);
void start();
void open_backup_session();
bool schedule_restart();
std::string firmware_update_state();
bool add_status(cJSON *response);
bool receive_body(httpd_req_t *request, char *body, size_t capacity);
esp_err_t send_json(httpd_req_t *request, const char *status, const char *body);
}  // namespace pandacore::device::api
