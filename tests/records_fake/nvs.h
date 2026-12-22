#pragma once
#include "../ota_fake/esp_err.h"
#include <cstddef>
using nvs_handle_t = unsigned;
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };
constexpr auto ESP_ERR_INVALID_RESPONSE = 5;
constexpr auto ESP_ERR_NVS_NOT_FOUND = 6;
esp_err_t nvs_open(const char*, nvs_open_mode_t, nvs_handle_t*);
esp_err_t nvs_get_blob(nvs_handle_t, const char*, void*, std::size_t*);
esp_err_t nvs_set_blob(nvs_handle_t, const char*, const void*, std::size_t);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
