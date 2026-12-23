#include "pandacore/releases.hpp"

#include "release_version.hpp"

namespace pandacore::releases {
bool newer_stable(std::string_view offered, std::string_view installed) {
    std::array<uint32_t, 3> left{}, right{};
    return detail::parse(offered, left) && detail::parse(installed, right) && left > right;
}

bool applicable(const Offer& offer, std::string_view project, std::string_view hardware,
                std::string_view installed) {
    constexpr std::string_view scheme = "https://";
    if (project.empty() || hardware.empty() || offer.project != project ||
        offer.hardware != hardware || !newer_stable(offer.version, installed) ||
        offer.url.substr(0, scheme.size()) != scheme) return false;
    const auto host = offer.url.substr(scheme.size());
    const auto slash = host.find('/');
    return slash != host.npos && slash != 0 && slash + 1 < host.size() &&
           host.substr(0, slash).find_first_of("@?#") == host.npos &&
           host.find_first_of(" \t\r\n\\") == host.npos;
}
}  // namespace pandacore::releases
