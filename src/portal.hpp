#pragma once
#include "esp_netif.h"

namespace pandacore::network::portal {
bool poll(esp_netif_t* ap);
void stop();
}  // namespace pandacore::network::portal
