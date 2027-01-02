#include "pandacore/pcb_identity.hpp"

#include "esp_efuse.h"
#include "sdkconfig.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace pandacore {
namespace {
constexpr std::size_t record_bytes = 17;

struct Identity {
    char serial[record_bytes]{};
    char hardware[record_bytes]{};
};

bool valid_field(const char* field) {
    for (const char* p = field; *p; ++p) {
        if (*p < ' ' || *p > '~' || *p == '|') return false;
    }
    return true;
}

Identity read_identity() {
    char record[record_bytes + 1]{};
#ifdef CONFIG_IDF_TARGET_ESP32
    // PandaLED reads BLOCK3 as little-endian 32-bit words.
    std::uint32_t words[(record_bytes + 3) / 4]{};
    if (esp_efuse_read_block(EFUSE_BLK3, words, 0, sizeof(words) * 8) != ESP_OK) return {};
    for (std::size_t i = 0; i < record_bytes; ++i) {
        record[i] = static_cast<char>((words[i / 4] >> (8 * (i % 4))) & 0xff);
    }
#else
    // ESP32-C3, ESP32-S3 and ESP32-C6 expose user data in BLOCK3.
    if (esp_efuse_read_block(EFUSE_BLK3, record, 0, record_bytes * 8) != ESP_OK) return {};
#endif

    char* separator = std::strchr(record, '|');
    if (!separator) return {};
    *separator = '\0';

    Identity identity;
    if (valid_field(record)) std::strcpy(identity.serial, record);
    if (valid_field(separator + 1)) std::strcpy(identity.hardware, separator + 1);
    return identity;
}

const Identity& pcb_identity() {
    static const Identity identity = read_identity();
    return identity;
}
}  // namespace

const char* pcb_serial() { return pcb_identity().serial; }
const char* pcb_hw() { return pcb_identity().hardware; }
}  // namespace pandacore
