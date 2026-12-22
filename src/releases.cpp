#include "pandacore/releases.hpp"

#include <array>
#include <cstdint>

namespace pandacore::releases {
namespace {
bool parse(std::string_view text, std::array<uint32_t, 3>& version) {
    if (!text.empty() && text.front() == 'v') text.remove_prefix(1);
    for (size_t i = 0; i < version.size(); ++i) {
        const auto separator = text.find('.');
        if ((i + 1 == version.size()) != (separator == text.npos)) return false;
        const auto number = text.substr(0, separator);
        if (number.empty() || (number.size() > 1 && number.front() == '0')) return false;
        uint32_t part = 0;
        for (auto c : number) {
            if (c < '0' || c > '9') return false;
            const auto digit = static_cast<uint32_t>(c - '0');
            if (part > (UINT32_MAX - digit) / 10) return false;
            part = 10 * part + digit;
        }
        version[i] = part;
        if (separator != text.npos) text.remove_prefix(separator + 1);
    }
    return true;
}
}  // namespace

bool newer_stable(std::string_view offered, std::string_view installed) {
    std::array<uint32_t, 3> left{}, right{};
    return parse(offered, left) && parse(installed, right) && left > right;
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
