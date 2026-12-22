#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace pandacore::captive_dns {
// Reply in place to a single DNS question; unsupported record types get no answers.
size_t reply(uint8_t *packet, size_t length, size_t capacity, const uint8_t address[4]);
}  // namespace pandacore::captive_dns
