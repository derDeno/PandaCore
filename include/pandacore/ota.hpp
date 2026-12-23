#pragma once

#include <cstddef>
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_partition.h"

namespace pandacore::ota {
using Read = int (*)(void*, void*, std::size_t);
struct Policy {
    // Trusted application configuration. Zero for a raw app image.
    std::size_t application_offset = 0;
    const char* project_name = nullptr;
    esp_err_t (*prepare)(const esp_app_desc_t&, void*) = nullptr;
    // Called after ESP-IDF validates the image, before changing the boot partition.
    esp_err_t (*validate)(const esp_partition_t&, const esp_app_desc_t&, void*) = nullptr;
    void (*finished)(esp_err_t, void*) = nullptr;
    void* context = nullptr;
    // Permit recovery when an earlier boot fell back to the running partition.
    // Use when this updater owns the application's OTA writes.
    bool allow_boot_mismatch = false;
    // Optional release tag. The image version must match, ignoring a leading v.
    const char* expected_version = nullptr;
};

enum class InstallFailure {
    none,
    busy,
    invalid_argument,
    no_target,
    boot_pending,
    invalid_size,
    incomplete_upload,
    wrong_project,
    prepare,
    begin,
    write,
    validate,
    select,
    wrong_version,
};

struct InstallResult {
    esp_err_t error;
    InstallFailure failure;
};

// Read returns a positive byte count, zero for EOF, or a negative value on failure.
InstallResult install_detailed(Read read, void* stream, std::size_t total, const Policy& policy = {});
esp_err_t install(Read read, void* stream, std::size_t total, const Policy& policy = {});
esp_err_t confirm_running();
esp_err_t reject_running();
bool pending_verification();
}  // namespace pandacore::ota
