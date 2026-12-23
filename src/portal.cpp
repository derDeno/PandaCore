#include "portal.hpp"
#include "portal_form.hpp"
#include "portal_page.hpp"
#include "pandacore/captive_dns.hpp"

#include "esp_http_server.h"
#include "esp_idf_version.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include <cstdio>
#include <mutex>
#include <string>

namespace pandacore::network::portal {
namespace {
httpd_handle_t server;
esp_netif_t* interface;
ifreq device{};
esp_ip4_addr_t address{};
char host[16];
char url[32];
int dns = -1;
int64_t retry_at;

std::mutex guard;
View view;
Request pending;
int64_t process_at;

void rotate_token() {
    uint8_t bytes[16];
    esp_fill_random(bytes, sizeof(bytes));
    for (size_t i = 0; i < sizeof(bytes); ++i)
        std::snprintf(view.token + 2 * i, 3, "%02x", static_cast<unsigned>(bytes[i]));
}

uint32_t ipv4(const sockaddr_storage& socket) {
    if (socket.ss_family == AF_INET)
        return reinterpret_cast<const sockaddr_in*>(&socket)->sin_addr.s_addr;
#if CONFIG_LWIP_IPV6
    if (socket.ss_family == AF_INET6) {
        const auto& ip = reinterpret_cast<const sockaddr_in6*>(&socket)->sin6_addr;
        uint32_t v4 = 0;
        if (IN6_IS_ADDR_V4MAPPED(&ip)) std::memcpy(&v4, ip.s6_addr + 12, 4);
        return v4;
    }
#endif
    return 0;
}

// Older HTTP servers listen on both interfaces. Require an AP-local socket
// and a DHCP lease for a currently associated station on every request.
bool setup_client(httpd_req_t* req) {
    sockaddr_storage local{}, peer{};
    socklen_t len = sizeof(local);
    const int fd = httpd_req_to_sockfd(req);
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&local), &len) ||
        ipv4(local) != address.addr) return false;
    len = sizeof(peer);
    if (getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &len)) return false;
    wifi_sta_list_t clients{};
    if (esp_wifi_ap_get_sta_list(&clients) != ESP_OK) return false;
    for (int i = 0; i < clients.num; ++i) {
        esp_netif_pair_mac_ip_t lease{};
        std::memcpy(lease.mac, clients.sta[i].mac, sizeof(lease.mac));
        if (esp_netif_dhcps_get_clients_by_mac(interface, 1, &lease) == ESP_OK &&
            lease.ip.addr && lease.ip.addr == ipv4(peer)) return true;
    }
    return false;
}

Language request_language(httpd_req_t* req, std::string_view query) {
    if (const auto selected = language_override(query)) return *selected;
    constexpr char header[] = "Accept-Language";
    const auto length = httpd_req_get_hdr_value_len(req, header);
    if (!length) return Language::english;
    std::string value(length + 1, '\0');
    if (httpd_req_get_hdr_value_str(req, header, value.data(), value.size()) != ESP_OK) return Language::english;
    return preferred_language({value.data(), length});
}

esp_err_t send_error(httpd_req_t* req, const char* status, const char* message) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, message);
}

esp_err_t handle(httpd_req_t* req) {
    const std::string_view uri(req->uri);
    const auto path = uri.substr(0, uri.find('?'));
    const auto language = request_language(req, uri.substr(path.size()));
    const auto text = [language](const char* en, const char* de) { return translate(language, en, de); };
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Language", language_code(language));
    httpd_resp_set_hdr(req, "Vary", "Accept-Language");
    if (!setup_client(req))
        return send_error(req, "403 Forbidden", text("Setup network only", "Nur im Einrichtungsnetz verfügbar"));
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    char header[64]{};
    httpd_req_get_hdr_value_str(req, "Host", header, sizeof(header));
    const auto host_header = std::string_view(header);
    const bool local = host_header == host || host_header == std::string(host) + ":80";
    if (req->method == HTTP_GET) {
        char agent[128]{};
        httpd_req_get_hdr_value_str(req, "User-Agent", agent, sizeof(agent));
        const auto page = route(local, path, agent);
        if (page == Page::setup) {
            View snapshot;
            {
                std::lock_guard<std::mutex> lock(guard);
                snapshot = view;
            }
            const auto body = render(snapshot, language);
            return httpd_resp_send(req, body.data(), body.size());
        }
        if (page == Page::redirect) {
            httpd_resp_set_status(req, "302 Found");
            httpd_resp_set_hdr(req, "Location", url);
        }
        const auto body = render_redirect(url, language);
        return httpd_resp_send(req, body.data(), body.size());
    }

    char body[416];
    if (!local || !req->content_len || req->content_len > sizeof(body))
        return send_error(req, "400 Bad Request", text("Invalid form", "Ungültiges Formular"));
    for (size_t pos = 0; pos < req->content_len;) {
        const int n = httpd_req_recv(req, body + pos, req->content_len - pos);
        if (n <= 0) return ESP_FAIL;
        pos += n;
    }
    Request command;
    {
        std::lock_guard<std::mutex> lock(guard);
        if (view.busy || !parse({body, req->content_len}, view.token, command)) {
            command.action = Action::none;
        } else {
            pending = command;
            view.busy = true;
            process_at = esp_timer_get_time() + 300000;
            rotate_token();
        }
    }
    if (command.action == Action::none)
        return send_error(req, "400 Bad Request", text("Invalid or stale form. Reload setup.",
                                                      "Ungültiges oder veraltetes Formular. Lade die Einrichtung neu."));
    if (command.action == Action::confirm) {
        const auto body = render_saving(language);
        return httpd_resp_send(req, body.data(), body.size());
    }
    httpd_resp_set_status(req, "303 See Other");
    const auto destination = std::string(url) + language_query(language);
    httpd_resp_set_hdr(req, "Location", destination.c_str());
    return httpd_resp_send(req, nullptr, 0);
}

void process_request() {
    Request command;
    {
        std::lock_guard<std::mutex> lock(guard);
        if (view.busy && esp_timer_get_time() >= process_at) {
            command = pending;
            pending = {};
        }
    }
    switch (command.action) {
    case Action::none: break;
    case Action::test: test(command.credentials); break;
    case Action::confirm: confirm(); break;
    case Action::cancel: cancel(); break;
    case Action::scan: scan(); break;
    }
    std::lock_guard<std::mutex> lock(guard);
    if (command.action != Action::none) view.busy = false;
    const auto latest = status();
    // Background retries must not invalidate a form while the user is typing.
    // A confirmation, however, must always belong to the current trial.
    if ((latest.phase == Phase::ready) != (view.status.phase == Phase::ready)) rotate_token();
    view.status = latest;
    view.scan = results();
}

bool start_services(esp_netif_t* ap) {
    esp_netif_ip_info_t info{};
    if (!esp_netif_is_netif_up(ap) || esp_netif_get_ip_info(ap, &info) != ESP_OK ||
        !info.ip.addr || esp_netif_get_netif_impl_name(ap, device.ifr_name) != ESP_OK ||
        std::strncmp(device.ifr_name, "ap", 2)) return false;
    interface = ap;
    address = info.ip;
    std::snprintf(host, sizeof(host), IPSTR, IP2STR(&address));
    std::snprintf(url, sizeof(url), "http://%s/", host);

    const auto stopped = esp_netif_dhcps_stop(ap);
    if (stopped != ESP_OK && stopped != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) return false;
    esp_netif_dns_info_t dns_info{};
    dns_info.ip.type = ESP_IPADDR_TYPE_V4;
    dns_info.ip.u_addr.ip4 = address;
    uint8_t offer = 1;
    const bool configured = esp_netif_set_dns_info(ap, ESP_NETIF_DNS_MAIN, &dns_info) == ESP_OK &&
        esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER,
                               &offer, sizeof(offer)) == ESP_OK;
    if (esp_netif_dhcps_start(ap) != ESP_OK || !configured) return false;

    dns = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(53);
    local.sin_addr.s_addr = address.addr;
    if (dns < 0 || setsockopt(dns, SOL_SOCKET, SO_BINDTODEVICE, &device, sizeof(device)) ||
        bind(dns, reinterpret_cast<sockaddr*>(&local), sizeof(local))) return false;

    view.status = status();
    view.scan = results();
    rotate_token();
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.stack_size = 6144;
    config.max_open_sockets = 3;
    config.lru_purge_enable = true;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 1, 0)
    config.if_name = &device;
#endif
    if (httpd_start(&server, &config) != ESP_OK) return false;
    httpd_uri_t endpoint{};
    endpoint.uri = "/*";
    endpoint.method = HTTP_GET;
    endpoint.handler = handle;
    if (httpd_register_uri_handler(server, &endpoint) != ESP_OK) return false;
    endpoint.uri = "/setup";
    endpoint.method = HTTP_POST;
    return httpd_register_uri_handler(server, &endpoint) == ESP_OK;
}

void answer_dns() {
    uint8_t bytes[512];
    // Bound the work per poll so traffic cannot starve the connection timers.
    for (int i = 0; i < 4; ++i) {
        sockaddr_in peer{};
        socklen_t length = sizeof(peer);
        const int n = recvfrom(dns, bytes, sizeof(bytes), MSG_DONTWAIT,
                               reinterpret_cast<sockaddr*>(&peer), &length);
        if (n <= 0) return;
        const auto size = captive_dns::reply(bytes, n, sizeof(bytes),
                                             reinterpret_cast<const uint8_t*>(&address.addr));
        if (size) sendto(dns, bytes, size, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&peer), length);
    }
}
}  // namespace

bool poll(esp_netif_t* ap) {
    if (!server) {
        if (esp_timer_get_time() < retry_at) return false;
        if (!start_services(ap)) {
            stop();
            retry_at = esp_timer_get_time() + 2000000;
            return false;
        }
    }
    answer_dns();
    process_request();
    return true;
}

void stop() {
    if (server) httpd_stop(server);
    server = nullptr;
    if (dns >= 0) close(dns);
    dns = -1;
    pending = {};
    view = {};
    retry_at = 0;
}
}  // namespace pandacore::network::portal
