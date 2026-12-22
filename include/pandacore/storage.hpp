#pragma once

#include <cstddef>
#include "nvs.h"

namespace pandacore::storage {
// Owns a handle to an existing NVS schema on the default partition.
// Check status() before using handle(). Writes require an explicit commit().
class Namespace {
public:
    Namespace(const char* name, nvs_open_mode_t mode);
    ~Namespace() { close(); }
    Namespace(const Namespace&) = delete;
    Namespace& operator=(const Namespace&) = delete;

    esp_err_t status() const { return status_; }
    nvs_handle_t handle() const { return handle_; }
    esp_err_t commit() const;
    void close();

private:
    nvs_handle_t handle_{};
    esp_err_t status_;
};

// Application owns schema, namespace and key. Each value is one NVS blob.
struct Record {
    const char* name_space;
    const char* key;
    std::size_t limit;
    bool (*valid)(const void*, std::size_t) = nullptr;
};
esp_err_t load(const Record& record, void* data, std::size_t& size);
// A validator is required for writes, including imports of backup data.
esp_err_t save(const Record& record, const void* data, std::size_t size);
}  // namespace pandacore::storage
