#include "pandacore/storage.hpp"

#include <algorithm>
#include <mutex>

namespace pandacore::storage {
namespace {
std::mutex lock;
}  // namespace

Namespace::Namespace(const char* name, nvs_open_mode_t mode)
    : status_(nvs_open(name, mode, &handle_)) {}

esp_err_t Namespace::commit() const {
    return status_ == ESP_OK ? nvs_commit(handle_) : status_;
}

void Namespace::close() {
    if (status_ != ESP_OK) return;
    nvs_close(handle_);
    handle_ = {};
    status_ = ESP_ERR_INVALID_STATE;
}

esp_err_t load(const Record& record, void* data, size_t& size) {
    if (!record.name_space || !record.key || !data || !record.limit) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(lock);
    Namespace settings(record.name_space, NVS_READONLY);
    if (settings.status() != ESP_OK) return settings.status();
    size = std::min(size, record.limit);
    const auto error = nvs_get_blob(settings.handle(), record.key, data, &size);
    settings.close();
    if (error == ESP_OK && record.valid && !record.valid(data, size)) return ESP_ERR_INVALID_RESPONSE;
    return error;
}

esp_err_t save(const Record& record, const void* data, size_t size) {
    if (!record.name_space || !record.key || !data || !record.valid)
        return ESP_ERR_INVALID_ARG;
    if (!size || size > record.limit) return ESP_ERR_INVALID_SIZE;
    std::lock_guard<std::mutex> guard(lock);
    if (!record.valid(data, size)) return ESP_ERR_INVALID_ARG;
    Namespace settings(record.name_space, NVS_READWRITE);
    if (settings.status() != ESP_OK) return settings.status();
    const auto error = nvs_set_blob(settings.handle(), record.key, data, size);
    return error == ESP_OK ? settings.commit() : error;
}
}  // namespace pandacore::storage
