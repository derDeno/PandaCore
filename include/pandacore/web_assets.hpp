#pragma once

#include <cstddef>
#include <cstdint>

namespace pandacore::web {
struct Asset {
    const char* path;
    const char* mime;
    const std::uint8_t* gzip;
    std::size_t size;
};

// Exact URL path without query string. A missing path returns nullptr.
const Asset* find(const char* path);
}  // namespace pandacore::web
