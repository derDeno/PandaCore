#include "pandacore/http.hpp"
#include "pandacore/pandacore.hpp"
#include "json_string.hpp"

#include <cstring>

namespace pandacore::http {
namespace {
esp_err_t reject(httpd_req_t* request, const char* code, const char* message) {
    httpd_resp_send_custom_err(request, code, message);
    return ESP_FAIL;
}
}  // namespace

esp_err_t start_transport(httpd_handle_t& server, const httpd_config_t& config,
                          const httpd_uri_t* routes, size_t count, const char** failed_path) {
    if (failed_path) *failed_path = nullptr;
    if (server) return ESP_ERR_INVALID_STATE;
    if (!routes || !count || count > config.max_uri_handlers) return ESP_ERR_INVALID_ARG;
    const auto started = httpd_start(&server, &config);
    if (started != ESP_OK) return started;
    for (size_t i = 0; i < count; ++i) {
        const auto error = httpd_register_uri_handler(server, &routes[i]);
        if (error != ESP_OK) {
            if (failed_path) *failed_path = routes[i].uri;
            if (httpd_stop(server) == ESP_OK) server = nullptr;
            return error;
        }
    }
    return ESP_OK;
}

esp_err_t Server::start(const Config& config) {
    if (server_) return ESP_ERR_INVALID_STATE;
    if (!config.routes || !config.count || config.count > max_routes ||
        !config.port || !config.control_port) return ESP_ERR_INVALID_ARG;
    for (size_t i = 0; i < config.count; ++i) {
        const auto& route = config.routes[i];
        if (!route.path || route.path[0] != '/' || std::strpbrk(route.path, "?#* ") ||
            !route.handle || (route.access == Access::public_read
                ? route.method != HTTP_GET || route.body_limit != 0 : !config.authorize))
            return ESP_ERR_INVALID_ARG;
    }
    authorize_ = config.authorize;
    auth_context_ = config.auth_context;
    httpd_config_t settings = HTTPD_DEFAULT_CONFIG();
    settings.server_port = config.port;
    settings.ctrl_port = config.control_port;
    settings.max_uri_handlers = config.count;
    settings.stack_size = 8192;
    settings.lru_purge_enable = true;
    settings.recv_wait_timeout = 3;
    httpd_uri_t uris[max_routes]{};
    for (size_t i = 0; i < config.count; ++i) {
        const auto& route = config.routes[i];
        bindings_[i] = {&route, this};
        auto& uri = uris[i];
        uri.uri = route.path;
        uri.method = route.method;
        uri.handler = dispatch;
        uri.user_ctx = &bindings_[i];
    }
    return start_transport(server_, settings, uris, config.count);
}

esp_err_t Server::stop() {
    if (!server_) return ESP_OK;
    const auto error = httpd_stop(server_);
    if (error == ESP_OK) server_ = nullptr;
    return error;
}

esp_err_t Server::dispatch(httpd_req_t* request) {
    const auto& binding = *static_cast<const Binding*>(request->user_ctx);
    const auto& route = *binding.route;
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    if (request->content_len > route.body_limit)
        return reject(request, "413 Payload Too Large", "Request body exceeds route limit");
    if (route.access == Access::authorized &&
        !binding.server->authorize_(request, binding.server->auth_context_))
        return reject(request, "403 Forbidden", "Authorization required");
    return route.handle(request, route.context);
}

esp_err_t read_body_bytes(httpd_req_t* request, void* output, size_t capacity) {
    if (request->content_len > capacity || (!output && request->content_len))
        return ESP_ERR_INVALID_SIZE;
    auto* bytes = static_cast<char*>(output);
    const auto length = request->content_len;
    size_t read = 0;
    while (read < length) {
        const auto count = httpd_req_recv(request, bytes + read, length - read);
        if (count <= 0) return ESP_FAIL;
        read += static_cast<size_t>(count);
    }
    return ESP_OK;
}

esp_err_t read_body(httpd_req_t* request, void* output, size_t capacity) {
    const auto result = read_body_bytes(request, output, capacity);
    if (result == ESP_ERR_INVALID_SIZE)
        return reject(request, "413 Payload Too Large", "Request body exceeds buffer");
    if (result != ESP_OK)
        return reject(request, "408 Request Timeout", "Incomplete request body");
    return ESP_OK;
}

esp_err_t json(httpd_req_t* request, const char* body) {
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_sendstr(request, body);
}

esp_err_t system_info(httpd_req_t* request, void*) {
    const auto info = pandacore::system_info();
    std::string body = "{\"target\":";
    detail::append_json_string(body, info.target);
    body += ",\"idf_version\":";
    detail::append_json_string(body, info.idf_version);
    body += ",\"uptime_us\":" + std::to_string(info.uptime_us);
    body += ",\"free_heap\":" + std::to_string(info.free_heap);
    body += ",\"minimum_free_heap\":" + std::to_string(info.minimum_free_heap);
    body += ",\"boot_id\":" + std::to_string(info.boot_id) + '}';
    return json(request, body.c_str());
}

#ifdef CONFIG_PANDACORE_WEB_ASSETS
esp_err_t asset(httpd_req_t* request, void* context) {
    char path[128]{};
    const auto length = std::strcspn(request->uri, "?");
    if (length >= sizeof(path)) return reject(request, "414 URI Too Long", "Asset path too long");
    std::memcpy(path, request->uri, length);
    const auto* file = web::find(context ? static_cast<const char*>(context) : path);
    if (!file) return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Asset not found");
    httpd_resp_set_type(request, file->mime);
    httpd_resp_set_hdr(request, "Content-Encoding", "gzip");
    return httpd_resp_send(request, reinterpret_cast<const char*>(file->gzip), file->size);
}
#endif
}  // namespace pandacore::http
