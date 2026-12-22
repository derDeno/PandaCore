#include "pandacore/sessions.hpp"

#include "esp_random.h"
#include "esp_timer.h"
#include <cstring>

namespace pandacore {
namespace {
bool matches(std::string_view token, const Sessions::Token& stored) {
    if (token.size() != sizeof(stored) - 1) return false;
    unsigned difference = 0;
    for (size_t i = 0; i < token.size(); ++i)
        difference |= static_cast<unsigned char>(token[i] ^ stored[i]);
    return difference == 0;
}
}  // namespace

bool Sessions::issue(uint32_t lifetime_seconds, Token& token) {
    token[0] = 0;
    if (!lifetime_seconds) return false;
    std::lock_guard<std::mutex> guard(lock_);
    const auto now = esp_timer_get_time();
    for (auto& entry : entries_) {
        if (entry.expires > now) continue;
        constexpr char hex[] = "0123456789abcdef";
        unsigned char bytes[16];
        esp_fill_random(bytes, sizeof(bytes));
        for (size_t i = 0; i < sizeof(bytes); ++i) {
            entry.token[2 * i] = hex[bytes[i] >> 4];
            entry.token[2 * i + 1] = hex[bytes[i] & 15];
        }
        entry.expires = now + static_cast<int64_t>(lifetime_seconds) * 1000000;
        std::memcpy(token, entry.token, sizeof(Token));
        return true;
    }
    return false;
}

bool Sessions::valid(std::string_view token) {
    std::lock_guard<std::mutex> guard(lock_);
    const auto now = esp_timer_get_time();
    for (const auto& entry : entries_)
        if (entry.expires > now && matches(token, entry.token)) return true;
    return false;
}

void Sessions::revoke(std::string_view token) {
    std::lock_guard<std::mutex> guard(lock_);
    for (auto& entry : entries_)
        if (matches(token, entry.token)) entry = {};
}

void Sessions::clear() {
    std::lock_guard<std::mutex> guard(lock_);
    for (auto& entry : entries_) entry = {};
}
}  // namespace pandacore
