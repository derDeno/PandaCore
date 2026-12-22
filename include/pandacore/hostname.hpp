#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace pandacore {
// Reserve seven characters for the dash and the final three MAC octets.
inline bool fallback_hostname(const char* base, const std::uint8_t (&mac)[6],
                              char* output, std::size_t capacity) {
    if (!base || !output || !*base || *base == '-') return false;
    std::size_t length = 0;
    for (; base[length]; ++length) {
        const auto c = base[length];
        if (length >= 56 || !(('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') ||
                              ('0' <= c && c <= '9') || c == '-')) return false;
    }
    if (base[length - 1] == '-' || capacity < length + 8) return false;
    return std::snprintf(output, capacity, "%s-%02x%02x%02x", base,
                         static_cast<unsigned>(mac[3]), static_cast<unsigned>(mac[4]),
                         static_cast<unsigned>(mac[5])) == static_cast<int>(length + 7);
}
}  // namespace pandacore
