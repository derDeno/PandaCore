#include "pandacore/hostname.hpp"
#include <cassert>
#include <cstring>

int main() {
    using pandacore::fallback_hostname;
    const std::uint8_t mac[] = {1, 2, 3, 5, 0x37, 0xd4};
    char output[64];
    assert(fallback_hostname("device", mac, output, 14));
    assert(std::strcmp(output, "device-0537d4") == 0);
    assert(!fallback_hostname("device", mac, output, 13));
    assert(!fallback_hostname("-invalid", mac, output, sizeof(output)));
    assert(!fallback_hostname("invalid-", mac, output, sizeof(output)));
    assert(!fallback_hostname("bad.local", mac, output, sizeof(output)));
    char base[58]{};
    std::memset(base, 'a', 57);
    assert(!fallback_hostname(base, mac, output, sizeof(output)));
    base[56] = 0;
    assert(fallback_hostname(base, mac, output, sizeof(output)));
    assert(std::strlen(output) == 63);
}
