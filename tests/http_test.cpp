#include "pandacore/http.hpp"
#include "pandacore/pandacore.hpp"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace {
std::vector<httpd_uri_t> routes;
unsigned stops = 0, calls = 0;
std::string code, response;
std::string_view input;

bool authorize(httpd_req_t*, void* context) {
    return *static_cast<bool*>(context);
}

esp_err_t apply(httpd_req_t* request, void*) {
    ++calls;
    char data[3]{};
    return pandacore::http::read_body(request, data, sizeof(data));
}
}  // namespace

esp_err_t httpd_start(httpd_handle_t* result, const httpd_config_t*) {
    *result = &routes;
    return ESP_OK;
}
esp_err_t httpd_stop(httpd_handle_t) { routes.clear(); ++stops; return ESP_OK; }
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t* uri) {
    for (const auto& route : routes)
        if (!std::strcmp(route.uri, uri->uri) && route.method == uri->method) return ESP_FAIL;
    routes.push_back(*uri);
    return ESP_OK;
}
esp_err_t httpd_resp_send_custom_err(httpd_req_t*, const char* status, const char*) {
    code = status;
    return ESP_OK;
}
esp_err_t httpd_resp_set_hdr(httpd_req_t*, const char*, const char*) { return ESP_OK; }
esp_err_t httpd_resp_set_type(httpd_req_t*, const char*) { return ESP_OK; }
esp_err_t httpd_resp_sendstr(httpd_req_t*, const char* body) {
    response = body;
    return ESP_OK;
}
int httpd_req_recv(httpd_req_t*, char* data, size_t count) {
    const auto size = std::min({count, input.size(), size_t(1)});
    if (size) std::memcpy(data, input.data(), size);
    input.remove_prefix(size);
    return static_cast<int>(size);
}

pandacore::SystemInfo pandacore::system_info() { return {"esp32", "test", 42, 500, 300, 123}; }

int main() {
    using namespace pandacore::http;
    Server server;
    const Route endpoints[] = {
        {"/write", HTTP_POST, apply, nullptr, Access::authorized, 3},
        {"/info", HTTP_GET, system_info, nullptr, Access::public_read},
    };
    bool allowed = false;
    assert(server.start({endpoints, 2}) == ESP_ERR_INVALID_ARG);
    assert(server.start({endpoints, 2, authorize, &allowed}) == ESP_OK);
    httpd_req_t request{3, routes[0].user_ctx};
    assert(routes[0].handler(&request) == ESP_FAIL && code == "403 Forbidden" && calls == 0);
    allowed = true;
    request.content_len = 4;
    assert(routes[0].handler(&request) == ESP_FAIL && code == "413 Payload Too Large" && calls == 0);
    request.content_len = 3;
    input = "ab";
    assert(routes[0].handler(&request) == ESP_FAIL && code == "408 Request Timeout" && calls == 1);
    input = "abc";
    assert(routes[0].handler(&request) == ESP_OK && input.empty() && calls == 2);
    allowed = false;
    httpd_req_t info{0, routes[1].user_ctx};
    assert(routes[1].handler(&info) == ESP_OK && response.find("\"uptime_us\":42") != std::string::npos);
    assert(server.stop() == ESP_OK);
    const Route repeated[]{endpoints[0], endpoints[0]};
    assert(server.start({repeated, 2, authorize, &allowed}) == ESP_FAIL && routes.empty() && stops == 2);
    const Route unsafe{"/write", HTTP_POST, apply, nullptr, Access::public_read};
    assert(server.start({&unsafe, 1}) == ESP_ERR_INVALID_ARG);
}
