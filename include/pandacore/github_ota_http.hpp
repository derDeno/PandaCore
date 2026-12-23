#pragma once

#include "github_ota.hpp"
#include "esp_http_server.h"
#include <cstdint>
#include <mutex>

namespace pandacore::github_ota {
// An application supplies its own route access controls and restart behavior.
class HttpUpdates {
public:
    explicit HttpUpdates(Config config, ota::Policy policy = {}) : config_(config), policy_(policy) {}
    void start_clock();
    bool installing();
    struct UpdateStatus {
        std::string latest_version;
        bool installing;
    };
    // Shares the Web UI refresh schedule and returns without waiting for GitHub.
    // latest_version is empty when there is no compatible newer offer.
    UpdateStatus update_status();
    esp_err_t status(httpd_req_t* request, bool force_check = false);
    esp_err_t install(httpd_req_t* request);

private:
    enum class State { idle, checking, available, current, no_release, no_asset, check_failed,
                       installing, install_failed, staged };
    static const char* status_name(State state);
    void refresh_locked(bool force_check);
    void check_release();
    void stage_release();
    template<void (HttpUpdates::*Work)()> bool start_worker(State next);

    Config config_;
    ota::Policy policy_;
    std::mutex lock_;
    State state_ = State::idle;
    Release offer_;
    bool reinstall_ = false;
    bool started_clock_ = false;
    int64_t check_after_ = 0;
};
}  // namespace pandacore::github_ota
