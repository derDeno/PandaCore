#pragma once

namespace pandacore {
// Read the board identity on first use and cache it until reboot.
// The returned strings have static lifetime. An unavailable field is empty.
const char* pcb_serial();
const char* pcb_hw();
}  // namespace pandacore
