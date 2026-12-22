#pragma once

#include <cstddef>
#include "esp_http_server.h"
#include "sdkconfig.h"

namespace pandacore::http {
using Authorize = bool (*)(httpd_req_t*, void*);
using Handler = esp_err_t (*)(httpd_req_t*, void*);
enum class Access { authorized, public_read };

struct Route {
    const char* path;
    httpd_method_t method;
    Handler handle;
    void* context = nullptr;
    Access access = Access::authorized;
    std::size_t body_limit = 0;
};

struct Config {
    const Route* routes;
    std::size_t count;
    Authorize authorize = nullptr;
    void* auth_context = nullptr;
    uint16_t port = 80;
    uint16_t control_port = ESP_HTTPD_DEF_CTRL_PORT;
};

class Server {
public:
    Server() = default;
    ~Server() { stop(); }
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    esp_err_t start(const Config& config);
    esp_err_t stop();

private:
    struct Binding { const Route* route; Server* server; };
    static esp_err_t dispatch(httpd_req_t* request);
    static constexpr std::size_t max_routes = 24;
    Binding bindings_[max_routes]{};
    httpd_handle_t server_{};
    Authorize authorize_{};
    void* auth_context_{};
};

// Start an existing application's HTTPD routes in order, preserving its request policies.
// The handle must be null. If registration fails, failed_path receives the URI when supplied.
// The handle stays live if stopping the partially configured server fails.
esp_err_t start_transport(httpd_handle_t& server, const httpd_config_t& config,
                          const httpd_uri_t* routes, std::size_t count,
                          const char** failed_path = nullptr);

// Reads exactly content_len bytes without sending a response or writing a terminator.
// Returns ESP_ERR_INVALID_SIZE for an insufficient buffer and ESP_FAIL for an incomplete read.
esp_err_t read_body_bytes(httpd_req_t* request, void* output, std::size_t capacity);

// Reads one bounded request body. Errors send an HTTP response and close the connection.
esp_err_t read_body(httpd_req_t* request, void* output, std::size_t capacity);
esp_err_t json(httpd_req_t* request, const char* body);
esp_err_t system_info(httpd_req_t* request, void* context);
#ifdef CONFIG_PANDACORE_WEB_ASSETS
// The route context may be an override URL path, e.g. "/index.html" for "/".
esp_err_t asset(httpd_req_t* request, void* context);
#endif
}  // namespace pandacore::http
