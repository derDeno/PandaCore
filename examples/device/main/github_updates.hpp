#pragma once

#include "esp_http_server.h"
#include <string>

namespace github_updates {
void start_clock();
bool enabled();
bool installing();
std::string firmware_state();
esp_err_t status(httpd_req_t* request, void*);
esp_err_t install(httpd_req_t* request, void*);
} // namespace github_updates
