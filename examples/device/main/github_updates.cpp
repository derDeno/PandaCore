#include "github_updates.hpp"
#include "pandacore/github_ota_http.hpp"
#include "sdkconfig.h"

namespace github_updates {
namespace {
pandacore::github_ota::HttpUpdates updates({CONFIG_PANDA_EXAMPLE_GITHUB_REPO,
                                          CONFIG_PANDA_EXAMPLE_OTA_PREFIX,
                                          CONFIG_PANDA_EXAMPLE_OTA_REGEX});
}  // namespace

void start_clock() { updates.start_clock(); }
bool installing() { return updates.installing(); }
esp_err_t status(httpd_req_t* request, void*) { return updates.status(request); }
esp_err_t install(httpd_req_t* request, void*) { return updates.install(request); }
}  // namespace github_updates
