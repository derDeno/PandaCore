#pragma once

#include <cstdint>
#include <mutex>
#include <string_view>

namespace pandacore {
class Sessions {
public:
    using Token = char[33];
    // Call only after application authentication. Expiration uses monotonic time.
    bool issue(uint32_t lifetime_seconds, Token& token);
    bool valid(std::string_view token);
    void revoke(std::string_view token);
    void clear();

private:
    struct Entry { Token token{}; int64_t expires = 0; };
    Entry entries_[4];
    std::mutex lock_;
};
}  // namespace pandacore
