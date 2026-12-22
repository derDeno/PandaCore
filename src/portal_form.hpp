#pragma once

#include "network_state.hpp"
#include <string_view>

namespace pandacore::network::portal {
enum class Action { none, scan, test, confirm, cancel };
struct Request {
    Action action = Action::none;
    Credentials credentials{};
};

inline int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

template<size_t N>
bool decode(std::string_view input, char (&output)[N]) {
    size_t written = 0;
    while (!input.empty()) {
        char c = input.front();
        input.remove_prefix(1);
        if (c == '+') c = ' ';
        else if (c == '%') {
            if (input.size() < 2 || hex(input[0]) < 0 || hex(input[1]) < 0) return false;
            c = static_cast<char>(hex(input[0]) * 16 + hex(input[1]));
            input.remove_prefix(2);
        }
        if (!c || written >= N - 1) return false;
        output[written++] = c;
    }
    output[written] = 0;
    return true;
}

inline bool parse(std::string_view body, std::string_view token, Request& result) {
    Request request;
    bool authenticated = false, ssid = false, password = false;
    while (!body.empty()) {
        const auto end = body.find('&');
        const auto field = body.substr(0, end);
        const auto equal = field.find('=');
        if (equal == std::string_view::npos) return false;
        const auto key = field.substr(0, equal);
        const auto value = field.substr(equal + 1);
        if (key == "token" && !authenticated && !token.empty() && token == value) {
            authenticated = true;
        } else if (key == "ssid" && !ssid && decode(value, request.credentials.ssid)) {
            ssid = true;
        } else if (key == "password" && !password && decode(value, request.credentials.password)) {
            password = true;
        } else if (key == "action" && request.action == Action::none) {
            if (value == "scan") request.action = Action::scan;
            else if (value == "test") request.action = Action::test;
            else if (value == "confirm") request.action = Action::confirm;
            else if (value == "cancel") request.action = Action::cancel;
            else return false;
        } else return false;
        if (end == std::string_view::npos) break;
        body.remove_prefix(end + 1);
    }
    if (!authenticated || request.action == Action::none) return false;
    if (request.action == Action::test) {
        if (!ssid || !password || !detail::valid(request.credentials)) return false;
    } else if (ssid || password) return false;
    result = request;
    return true;
}

inline const char* escaped(char c) {
    switch (c) {
    case '<': return "&lt;";
    case '>': return "&gt;";
    case '&': return "&amp;";
    case '"': return "&quot;";
    case '\'': return "&#39;";
    default: return nullptr;
    }
}

enum class Page { setup, apple, redirect };
inline Page route(bool local, std::string_view path, std::string_view agent) {
    if (local && (path == "/" || path == "/captive")) return Page::setup;
    if (path == "/hotspot-detect.html" || path == "/library/test/success.html" ||
        agent.find("CaptiveNetworkSupport") == 0) return Page::apple;
    return Page::redirect;
}
}  // namespace pandacore::network::portal
