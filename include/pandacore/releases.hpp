#pragma once

#include <string_view>

namespace pandacore::releases {
// Compare stable major.minor.patch releases. An optional leading v is accepted.
// A provider can use this for update notices independently of OTA transport.
bool newer_stable(std::string_view offered, std::string_view installed);

struct Offer {
    std::string_view project;
    std::string_view hardware;
    std::string_view version;
    std::string_view url;
};

// Use metadata obtained from the application's trusted release provider.
bool applicable(const Offer& offer, std::string_view project, std::string_view hardware,
                std::string_view installed);
}  // namespace pandacore::releases
