#pragma once

#include "pandacore/network.hpp"
#include <cstring>

namespace pandacore::network::detail {
inline bool valid(const Credentials& pair, bool allow_open = true) {
    if (!pair.ssid[0] || !std::memchr(pair.ssid, 0, sizeof(pair.ssid)) ||
        !std::memchr(pair.password, 0, sizeof(pair.password))) return false;
    return (allow_open && !pair.password[0]) || std::strlen(pair.password) >= 8;
}

inline void add_network(Scan& scan, const char* ssid, int rssi, bool open) {
    if (!ssid[0] || scan.count == max_networks || std::strlen(ssid) > 32) return;
    for (size_t i = 0; i < scan.count; ++i) {
        if (!std::strcmp(ssid, scan.items[i].ssid)) return;
    }
    auto& item = scan.items[scan.count++];
    std::strcpy(item.ssid, ssid);
    item.rssi = rssi;
    item.open = open;
}

enum class Link { pending, failed, connected };
enum class ScanState { pending, failed, complete };
enum class HostAction { keep, fallback, withdraw };

inline HostAction after_probe(const char* expected, const char* actual, bool using_fallback) {
    if (!std::strcmp(expected, actual)) return HostAction::keep;
    return using_fallback ? HostAction::withdraw : HostAction::fallback;
}

// The caller owns the radio and advances this state machine from a single task.
template<class Radio>
class Controller {
public:
    Controller(Radio& driver, uint32_t timeout, uint32_t retry)
        : radio(driver), timeout_ms(timeout), retry_ms(retry) {}

    void begin(const Credentials& initial, uint64_t now) {
        saved = initial;
        if (saved.ssid[0]) connect_saved(now);
        else setup = true;
    }

    void tick(uint64_t now) {
        switch (phase) {
        case Phase::offline:
            if (saved.ssid[0] && now >= next_attempt) connect_saved(now);
            break;
        case Phase::scanning: {
            const auto outcome = radio.scan_state();
            if (outcome == ScanState::pending && now < deadline) break;
            if (outcome != ScanState::complete) {
                radio.stop_scan();
                error = Error::scan;
            }
            idle(now);
            break;
        }
        case Phase::connecting:
        case Phase::testing: {
            const bool trial = phase == Phase::testing;
            const auto link = radio.link(trial ? candidate : saved);
            if (link == Link::connected && now < deadline) {
                if (trial) {
                    phase = Phase::ready;
                    deadline = now + 60000;
                } else {
                    phase = Phase::online;
                    setup = false;
                    error = Error::none;
                }
            } else if (now >= deadline) {
                if (trial) restore(now, Error::timeout);
                else fallback(now, Error::timeout);
            } else if (link == Link::failed && now >= next_attempt) {
                // A failed association can precede a router becoming available.
                radio.connect(trial ? candidate : saved);
                next_attempt = now + 1500;
            }
            break;
        }
        case Phase::ready:
            if (now >= deadline) restore(now, Error::expired);
            else if (radio.link(candidate) != Link::connected) restore(now, Error::connection);
            break;
        case Phase::online:
            if (radio.link(saved) != Link::connected) connect_saved(now);
            break;
        }
    }

    bool open_setup(uint64_t now) {
        if (phase != Phase::online) return false;
        radio.disconnect();
        setup = true;
        idle(now);
        // A deliberate switch needs time to join the AP and complete the form.
        manual_until = now + 180000;
        next_attempt = manual_until;
        return true;
    }

    bool scan(uint64_t now) {
        if (!available()) return false;
        if (phase == Phase::connecting) radio.disconnect();
        if (!radio.start_scan()) {
            idle(now);
            error = Error::scan;
            return false;
        }
        phase = Phase::scanning;
        error = Error::none;
        deadline = now + 10000;
        return true;
    }

    bool test(const Credentials& pair, uint64_t now) {
        if (!available() || !valid(pair)) return false;
        if (phase == Phase::connecting) radio.disconnect();
        candidate = pair;
        phase = Phase::testing;
        error = Error::none;
        deadline = now + timeout_ms;
        next_attempt = now + 1500;
        radio.connect(candidate);
        return true;
    }

    bool confirm(uint64_t now) {
        if (phase != Phase::ready) return false;
        if (now >= deadline || radio.link(candidate) != Link::connected) {
            restore(now, now >= deadline ? Error::expired : Error::connection);
            return false;
        }
        if (!radio.save(candidate)) {
            restore(now, Error::save);
            return false;
        }
        saved = candidate;
        candidate = {};
        manual_until = 0;
        phase = Phase::online;
        setup = false;
        error = Error::none;
        return true;
    }

    bool cancel(uint64_t now) {
        if (!setup) return false;
        if (phase == Phase::scanning) radio.stop_scan();
        restore(now, Error::cancelled);
        return true;
    }

    Phase phase = Phase::offline;
    Error error = Error::none;
    bool setup = false;

private:
    bool available() const {
        return setup && (phase == Phase::offline || phase == Phase::connecting);
    }
    void idle(uint64_t now) {
        phase = Phase::offline;
        next_attempt = now + retry_ms;
        if (next_attempt < manual_until) next_attempt = manual_until;
    }
    void fallback(uint64_t now, Error why) {
        radio.disconnect();
        setup = true;
        error = why;
        idle(now);
    }
    void restore(uint64_t now, Error why) {
        manual_until = 0;
        fallback(now, why);
        candidate = {};
        if (saved.ssid[0]) connect_saved(now);
    }
    void connect_saved(uint64_t now) {
        phase = Phase::connecting;
        deadline = now + timeout_ms;
        next_attempt = now + 1500;
        radio.connect(saved);
    }

    Radio& radio;
    const uint32_t timeout_ms, retry_ms;
    Credentials saved{}, candidate{};
    uint64_t deadline = 0, next_attempt = 0, manual_until = 0;
};
}  // namespace pandacore::network::detail
