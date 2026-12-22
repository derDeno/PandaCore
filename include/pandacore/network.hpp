#pragma once

#include <cstddef>
#include <cstdint>

namespace pandacore::network {
struct Credentials {
    char ssid[33]{};
    char password[64]{};
};

struct Config {
    const char* hostname;
    Credentials saved{};
    Credentials setup_ap{};
    // Commit both fields together. Return false to restore the previous network.
    bool (*save)(const Credentials&) = nullptr;
};

enum class Phase { offline, connecting, online, scanning, testing, ready };
enum class Error { none, connection, timeout, scan, save, cancelled, expired };

struct Status {
    Phase phase;
    Error error;
    bool setup_active;
    bool portal_active;
    bool mdns_active;
    char hostname[64];
};

struct AccessPoint {
    char ssid[33];
    int rssi;
    bool open;
};

constexpr std::size_t max_networks = 12;
struct Scan {
    AccessPoint items[max_networks]{};
    std::size_t count = 0;
};

// Call from one application task. The driver owns the default Wi-Fi interfaces.
bool start(const Config& config);
void poll();
Status status();
bool open_setup();
bool scan();
const Scan& results();
bool test(const Credentials& candidate);
bool confirm();
bool cancel();
}  // namespace pandacore::network
