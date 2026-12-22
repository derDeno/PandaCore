#pragma once

#include "../ota_fake/esp_err.h"
#include <cstddef>
#include <cstdint>

enum httpd_method_t { HTTP_GET, HTTP_POST };
enum httpd_err_code_t { HTTPD_404_NOT_FOUND };
constexpr uint16_t ESP_HTTPD_DEF_CTRL_PORT = 32768;
struct httpd_req_t {
    std::size_t content_len;
    void* user_ctx;
};
using httpd_handle_t = void*;
struct httpd_config_t {
    uint16_t server_port, ctrl_port;
    std::size_t max_uri_handlers, stack_size;
    bool lru_purge_enable;
    unsigned recv_wait_timeout;
};
struct httpd_uri_t {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t*);
    void* user_ctx;
};
#define HTTPD_DEFAULT_CONFIG() {}
esp_err_t httpd_start(httpd_handle_t*, const httpd_config_t*);
esp_err_t httpd_stop(httpd_handle_t);
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t*);
esp_err_t httpd_resp_send_custom_err(httpd_req_t*, const char*, const char*);
esp_err_t httpd_resp_set_hdr(httpd_req_t*, const char*, const char*);
int httpd_req_recv(httpd_req_t*, char*, std::size_t);
esp_err_t httpd_resp_set_type(httpd_req_t*, const char*);
esp_err_t httpd_resp_sendstr(httpd_req_t*, const char*);
