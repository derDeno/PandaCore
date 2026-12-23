#include "github_updates.hpp"
#include "pandacore/pandacore.hpp"

#include "cJSON.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <memory>
#include <mutex>
#include <utility>

namespace github_updates {
namespace {
namespace github = pandacore::github_ota;
constexpr github::Config config{CONFIG_PANDA_EXAMPLE_GITHUB_REPO, CONFIG_PANDA_EXAMPLE_OTA_PREFIX,
                                 CONFIG_PANDA_EXAMPLE_OTA_REGEX};
enum class State { idle, checking, available, current, no_release, no_asset, check_failed,
                   installing, install_failed, staged };

std::mutex lock;
State state = State::idle;
github::Release offer;
int64_t check_after = 0;

void check_release() {
    github::Release release;
    const auto result = github::check(config, esp_app_get_description()->version, release);
    const std::lock_guard<std::mutex> guard(lock);
    offer = std::move(release);
    check_after = esp_timer_get_time() + 600000000;
    switch (result) {
        case github::Check::available: state = State::available; break;
        case github::Check::current: state = State::current; break;
        case github::Check::no_release: state = State::no_release; break;
        case github::Check::no_asset: state = State::no_asset; break;
        case github::Check::invalid_config: state = State::check_failed; break;
        case github::Check::failed:
            state = State::check_failed;
            check_after = esp_timer_get_time() + 30000000;
            break;
    }
}

void stage_release() {
    // The HTTP handlers can read this offer while installing. Only the worker
    // that checks releases can replace it, and that worker is excluded here.
    const auto error = github::install(config, offer);
    const std::lock_guard<std::mutex> guard(lock);
    state = error == ESP_OK ? State::staged : State::install_failed;
}

template<void (*Work)()>
bool start_worker(State next) {
    state = next;
    return xTaskCreate([](void*) {
        Work();
        vTaskDelete(nullptr);
    }, "github-ota", 8192, nullptr, 2, nullptr) == pdPASS;
}

const char* status_name(State value) {
    switch (value) {
        case State::idle: return "idle";
        case State::checking: return "checking";
        case State::available: return "available";
        case State::current: return "current";
        case State::no_release: return "no_release";
        case State::no_asset: return "no_asset";
        case State::check_failed: return "check_failed";
        case State::installing: return "installing";
        case State::install_failed: return "install_failed";
        case State::staged: return "staged";
    }
    return "check_failed";
}
} // namespace

void start_clock() {
    static bool started = false;
    if (config.repository.empty() || started) return;
    const esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    started = esp_netif_sntp_init(&sntp) == ESP_OK;
}

bool installing() {
    const std::lock_guard<std::mutex> guard(lock);
    return state == State::installing;
}

esp_err_t status(httpd_req_t* request, void*) {
    if (config.repository.empty()) return pandacore::http::json(request, "{\"state\":\"disabled\"}");
    const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> reply(cJSON_CreateObject(), cJSON_Delete);
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (state != State::checking && state != State::installing && state != State::staged &&
            esp_timer_get_time() >= check_after && !start_worker<check_release>(State::checking)) {
            state = State::check_failed;
            check_after = esp_timer_get_time() + 30000000;
        }
        if (!reply || !cJSON_AddStringToObject(reply.get(), "state", status_name(state)) ||
            ((state == State::available || state == State::install_failed) &&
             (!cJSON_AddStringToObject(reply.get(), "tag", offer.tag.c_str()) ||
              !cJSON_AddStringToObject(reply.get(), "notes", offer.notes.c_str()))))
            return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Update status unavailable");
    }
    const std::unique_ptr<char, decltype(&cJSON_free)> body(cJSON_PrintUnformatted(reply.get()), cJSON_free);
    if (!body) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Update status unavailable");
    return pandacore::http::json(request, body.get());
}

esp_err_t install(httpd_req_t* request, void*) {
    char tag[34];
    const auto size = request->content_len;
    if (!size || size >= sizeof(tag))
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Expected the release tag");
    if (pandacore::http::read_body(request, tag, sizeof(tag)) != ESP_OK) return ESP_FAIL;
    const char* error = nullptr;
    {
        const std::lock_guard<std::mutex> guard(lock);
        if ((state != State::available && state != State::install_failed) ||
            offer.tag != std::string_view(tag, size)) error = "The selected release is no longer available";
        else if (!start_worker<stage_release>(State::installing)) {
            state = State::install_failed;
            error = "Could not start the download";
        }
    }
    if (error) return httpd_resp_send_custom_err(request, "409 Conflict", error);
    return pandacore::http::json(request, "{\"state\":\"installing\"}");
}
} // namespace github_updates
