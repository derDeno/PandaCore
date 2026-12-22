#pragma once

#include <string>
#include <string_view>

namespace pandacore::detail {
inline void append_json_string(std::string& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output += '"';
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') {
            output += '\\';
            output += static_cast<char>(c);
        } else if (c < 0x20) {
            output += "\\u00";
            output += hex[c >> 4];
            output += hex[c & 15];
        } else output += static_cast<char>(c);
    }
    output += '"';
}
}  // namespace pandacore::detail
