#include "pandacore/ota.hpp"
#include "esp_image_format.h"
#include "esp_ota_ops.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>

namespace {
const esp_partition_t running{2048}, candidate{2048};
const esp_app_desc_t current{ESP_APP_DESC_MAGIC_WORD, "test_app", "2.0.0"};
const esp_partition_t* boot = &running;
std::vector<unsigned char> written;
bool aborted = false, begun = false;
esp_err_t device_result = ESP_OK, policy_result = ESP_OK;
esp_ota_img_states_t state = ESP_OTA_IMG_VALID;
unsigned approvals = 0, rejections = 0;

struct Stream {
    std::vector<unsigned char> data;
    size_t cursor = 0;
    explicit Stream(const esp_app_desc_t& identity, size_t offset = 0)
        : data(offset + 1200, 0) {
        data[offset] = ESP_IMAGE_HEADER_MAGIC;
        const auto header = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
        std::memcpy(data.data() + offset + header, &identity, sizeof(identity));
    }
};

int receive(void* context, void* output, size_t size) {
    auto& input = *static_cast<Stream*>(context);
    const auto count = std::min({size, input.data.size() - input.cursor, size_t(13)});
    std::memcpy(output, input.data.data() + input.cursor, count);
    input.cursor += count;
    return static_cast<int>(count);
}

esp_err_t validate(const esp_partition_t& target, const esp_app_desc_t&, void*) {
    assert(&target == &candidate && boot == &running);
    return policy_result;
}
}  // namespace

const esp_app_desc_t* esp_app_get_description() { return &current; }
const esp_partition_t* esp_ota_get_running_partition() { return &running; }
const esp_partition_t* esp_ota_get_boot_partition() { return boot; }
const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) { return &candidate; }
esp_err_t esp_ota_begin(const esp_partition_t* target, size_t size, esp_ota_handle_t* handle) {
    assert(target == &candidate && size == 1200);
    begun = true;
    *handle = 1;
    written.clear();
    return ESP_OK;
}
esp_err_t esp_ota_write(esp_ota_handle_t handle, const void* input, size_t size) {
    assert(handle == 1);
    auto* bytes = static_cast<const unsigned char*>(input);
    written.insert(written.end(), bytes, bytes + size);
    return ESP_OK;
}
esp_err_t esp_ota_abort(esp_ota_handle_t) { aborted = true; return ESP_OK; }
esp_err_t esp_ota_end(esp_ota_handle_t) { return device_result; }
esp_err_t esp_ota_set_boot_partition(const esp_partition_t* target) { boot = target; return ESP_OK; }
esp_err_t esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* output) {
    *output = state;
    return ESP_OK;
}
esp_err_t esp_ota_mark_app_valid_cancel_rollback() { ++approvals; return ESP_OK; }
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot() { ++rejections; return ESP_OK; }

int main() {
    using namespace pandacore::ota;
    Stream wrong({ESP_APP_DESC_MAGIC_WORD, "different", "2.0.0"});
    assert(install(receive, &wrong, wrong.data.size()) == ESP_ERR_OTA_VALIDATE_FAILED);
    assert(!begun && boot == &running);
    Stream wrong_version(current);
    Policy version_policy;
    version_policy.expected_version = "v3.0.0";
    assert(install_detailed(receive, &wrong_version, wrong_version.data.size(), version_policy).failure ==
           InstallFailure::wrong_version);
    assert(!begun && boot == &running);
    Stream raw(current);
    assert(install(receive, &raw, candidate.size + 1) == ESP_ERR_INVALID_SIZE && !begun);
    raw.data.resize(500);
    assert(install(receive, &raw, 1200) == ESP_ERR_INVALID_SIZE && aborted && boot == &running);

    raw = Stream(current);
    device_result = ESP_ERR_OTA_VALIDATE_FAILED;
    assert(install(receive, &raw, raw.data.size()) == device_result && boot == &running);
    device_result = ESP_OK;

    Policy policy;
    policy.expected_version = "v2.0.0";
    policy.application_offset = 0x20000;
    policy.validate = validate;
    Stream merged(current, policy.application_offset);
    policy_result = ESP_FAIL;
    assert(install(receive, &merged, merged.data.size(), policy) == ESP_FAIL && boot == &running);
    merged.cursor = 0;
    policy_result = ESP_OK;
    assert(install(receive, &merged, merged.data.size(), policy) == ESP_OK && boot == &candidate);
    assert(std::equal(written.begin(), written.end(), merged.data.begin() + policy.application_offset));
    assert(written.size() == 1200);
    assert(install(receive, &merged, merged.data.size(), policy) == ESP_ERR_INVALID_STATE);

    assert(!pending_verification() && confirm_running() == ESP_ERR_INVALID_STATE);
    state = ESP_OTA_IMG_PENDING_VERIFY;
    assert(pending_verification() && confirm_running() == ESP_OK && approvals == 1);
    assert(reject_running() == ESP_OK && rejections == 1);
}
