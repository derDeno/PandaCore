#include "pandacore/ota.hpp"

#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include <algorithm>
#include <cstring>
#include <mutex>
#include <string_view>

namespace pandacore::ota {
namespace {
std::mutex update_lock;
bool staged_this_boot = false;
constexpr size_t descriptor_offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
constexpr size_t header_size = descriptor_offset + sizeof(esp_app_desc_t);

bool read_exact(Read reader, void* stream, unsigned char* buffer, size_t count) {
    for (size_t pos = 0; pos < count;) {
        const int received = reader(stream, buffer + pos, count - pos);
        if (received <= 0 || static_cast<size_t>(received) > count - pos) return false;
        pos += static_cast<size_t>(received);
    }
    return true;
}

InstallResult write_image(Read read, void* stream, const esp_partition_t* target,
                          size_t size, unsigned char (&buffer)[1024]) {
    esp_ota_handle_t handle;
    auto error = esp_ota_begin(target, size, &handle);
    if (error != ESP_OK) return {error, InstallFailure::begin};
    error = esp_ota_write(handle, buffer, header_size);
    for (size_t remaining = size - header_size; remaining && error == ESP_OK;) {
        const auto count = std::min(remaining, sizeof(buffer));
        if (!read_exact(read, stream, buffer, count)) {
            esp_ota_abort(handle);
            return {ESP_ERR_INVALID_SIZE, InstallFailure::incomplete_upload};
        }
        error = esp_ota_write(handle, buffer, count);
        remaining -= count;
    }
    if (error != ESP_OK) {
        esp_ota_abort(handle);
        return {error, InstallFailure::write};
    }
    error = esp_ota_end(handle);
    return {error, error == ESP_OK ? InstallFailure::none : InstallFailure::validate};
}
}  // namespace

InstallResult install_detailed(Read read, void* stream, size_t total, const Policy& policy) {
    std::unique_lock<std::mutex> lock(update_lock, std::try_to_lock);
    if (!lock.owns_lock()) return {ESP_ERR_INVALID_STATE, InstallFailure::busy};
    if (!read) return {ESP_ERR_INVALID_ARG, InstallFailure::invalid_argument};
    if (policy.application_offset > total) return {ESP_ERR_INVALID_ARG, InstallFailure::invalid_size};
    const auto size = total - policy.application_offset;
    const auto* running = esp_ota_get_running_partition();
    const auto* target = esp_ota_get_next_update_partition(nullptr);
    if (!target || !running || target == running)
        return {ESP_ERR_INVALID_STATE, InstallFailure::no_target};
    if (esp_ota_get_boot_partition() != running && (staged_this_boot || !policy.allow_boot_mismatch))
        return {ESP_ERR_INVALID_STATE, InstallFailure::boot_pending};
    if (size < header_size || size > target->size)
        return {ESP_ERR_INVALID_SIZE, InstallFailure::invalid_size};

    unsigned char buffer[1024];
    static_assert(header_size <= sizeof(buffer));
    for (size_t skipped = 0; skipped < policy.application_offset;) {
        const auto count = std::min(policy.application_offset - skipped, sizeof(buffer));
        if (!read_exact(read, stream, buffer, count))
            return {ESP_ERR_INVALID_SIZE, InstallFailure::incomplete_upload};
        skipped += count;
    }
    if (!read_exact(read, stream, buffer, header_size))
        return {ESP_ERR_INVALID_SIZE, InstallFailure::incomplete_upload};

    esp_app_desc_t desc;
    std::memcpy(&desc, buffer + descriptor_offset, sizeof(desc));
    const auto* name = policy.project_name ? policy.project_name : esp_app_get_description()->project_name;
    if (buffer[0] != ESP_IMAGE_HEADER_MAGIC || desc.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        !std::memchr(desc.project_name, 0, sizeof(desc.project_name)) ||
        std::strncmp(desc.project_name, name, sizeof(desc.project_name)))
        return {ESP_ERR_OTA_VALIDATE_FAILED, InstallFailure::wrong_project};

    if (policy.expected_version) {
        const auto* end = static_cast<const char*>(std::memchr(desc.version, 0, sizeof(desc.version)));
        if (!end) return {ESP_ERR_OTA_VALIDATE_FAILED, InstallFailure::wrong_version};
        std::string_view actual(desc.version, end - desc.version);
        std::string_view expected(policy.expected_version);
        if (!actual.empty() && actual.front() == 'v') actual.remove_prefix(1);
        if (!expected.empty() && expected.front() == 'v') expected.remove_prefix(1);
        if (actual.empty() || actual != expected)
            return {ESP_ERR_OTA_VALIDATE_FAILED, InstallFailure::wrong_version};
    }

    const auto prepared = policy.prepare ? policy.prepare(desc, policy.context) : ESP_OK;
    auto result = prepared == ESP_OK ? write_image(read, stream, target, size, buffer)
                                     : InstallResult{prepared, InstallFailure::prepare};
    if (result.error == ESP_OK && policy.validate) {
        const auto error = policy.validate(*target, desc, policy.context);
        if (error != ESP_OK) result = {error, InstallFailure::validate};
    }
    if (result.error == ESP_OK) {
        const auto error = esp_ota_set_boot_partition(target);
        if (error != ESP_OK) result = {error, InstallFailure::select};
        else staged_this_boot = true;
    }
    if (policy.finished) policy.finished(result.error, policy.context);
    return result;
}

esp_err_t install(Read read, void* stream, size_t total, const Policy& policy) {
    return install_detailed(read, stream, total, policy).error;
}

bool pending_verification() {
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

esp_err_t confirm_running() {
    return pending_verification() ? esp_ota_mark_app_valid_cancel_rollback() : ESP_ERR_INVALID_STATE;
}

esp_err_t reject_running() {
    return pending_verification() ? esp_ota_mark_app_invalid_rollback_and_reboot() : ESP_ERR_INVALID_STATE;
}
}  // namespace pandacore::ota
