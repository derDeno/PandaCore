#include "github_updates.hpp"
#include "esp_app_desc.h"
#include "pandacore/discovery.hpp"
#include "pandacore/github_ota_http.hpp"
#include "sdkconfig.h"

namespace github_updates {
namespace {
pandacore::github_ota::HttpUpdates updates({CONFIG_PANDA_EXAMPLE_GITHUB_REPO,
                                          CONFIG_PANDA_EXAMPLE_OTA_PREFIX,
                                          CONFIG_PANDA_EXAMPLE_OTA_REGEX});

const std::string& release_page() {
    static const auto url = pandacore::github_ota::releases_url(CONFIG_PANDA_EXAMPLE_GITHUB_REPO);
    return url;
}
}  // namespace

void start_clock() { updates.start_clock(); }
bool enabled() { return !release_page().empty(); }
bool installing() { return updates.installing(); }

std::string firmware_state() {
    const auto status = updates.update_status();
    return pandacore::discovery::firmware_state({esp_app_get_description()->version,
                                               status.latest_version, release_page(), {}, status.installing});
}

esp_err_t status(httpd_req_t* request, void*) { return updates.status(request); }
esp_err_t install(httpd_req_t* request, void*) { return updates.install(request); }
}  // namespace github_updates
