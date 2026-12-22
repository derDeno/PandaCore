#include "pandacore/sessions.hpp"
#include "pandacore/storage.hpp"
#include "nvs.h"

#include <cassert>
#include <cstring>
#include <vector>

namespace {
std::vector<unsigned char> record, staged;
int64_t now = 0;
unsigned calls = 0, random = 0;
bool deny_commit = false;

bool valid_record(const void* data, size_t size) {
    return size == 2 && static_cast<const unsigned char*>(data)[0] == 1;
}
}

void esp_fill_random(void* out, size_t size) { std::memset(out, ++random, size); }
int64_t esp_timer_get_time() { return now; }
esp_err_t nvs_open(const char*, nvs_open_mode_t mode, nvs_handle_t* handle) {
    ++calls;
    *handle = 1;
    return mode == NVS_READONLY && record.empty() ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char*, void* data, size_t* size) {
    if (*size < record.size()) return ESP_ERR_INVALID_SIZE;
    *size = record.size();
    std::memcpy(data, record.data(), *size);
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char*, const void* data, size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    staged.assign(bytes, bytes + size);
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t) {
    if (deny_commit) return ESP_FAIL;
    record = staged;
    return ESP_OK;
}
void nvs_close(nvs_handle_t) { staged.clear(); }

int main() {
    namespace storage = pandacore::storage;
    const storage::Record settings{"app", "backup", 2, valid_record};
    const unsigned char valid[] = {1, 42}, invalid[] = {2, 0}, replacement[] = {1, 24};
    unsigned char restored[2]{};
    size_t size = sizeof(restored);
    assert(storage::load(settings, restored, size) == ESP_ERR_NVS_NOT_FOUND);
    assert(storage::save(settings, valid, sizeof(valid)) == ESP_OK);
    const auto before = calls;
    assert(storage::save(settings, invalid, sizeof(invalid)) == ESP_ERR_INVALID_ARG);
    assert(storage::save(settings, valid, 3) == ESP_ERR_INVALID_SIZE);
    assert(calls == before);
    deny_commit = true;
    assert(storage::save(settings, replacement, sizeof(replacement)) == ESP_FAIL);
    assert(storage::load(settings, restored, size) == ESP_OK);
    assert(size == 2 && restored[0] == 1 && restored[1] == 42);
    record[0] = 2;
    assert(storage::load(settings, restored, size) == ESP_ERR_INVALID_RESPONSE);

    pandacore::Sessions sessions;
    pandacore::Sessions::Token tokens[5]{};
    assert(!sessions.issue(0, tokens[0]));
    for (unsigned i = 0; i < 4; ++i) assert(sessions.issue(1, tokens[i]));
    assert(!sessions.issue(1, tokens[4]));
    assert(sessions.valid(tokens[0]) && !sessions.valid("unknown"));
    sessions.revoke(tokens[0]);
    assert(!sessions.valid(tokens[0]) && sessions.issue(2, tokens[4]));
    now = 1000000;
    assert(!sessions.valid(tokens[1]) && sessions.valid(tokens[4]));
    sessions.clear();
    assert(!sessions.valid(tokens[4]));
}
