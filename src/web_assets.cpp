#include "pandacore/web_assets.hpp"

#include <cstring>

namespace pandacore::web {
namespace {
#include "assets.inc"
}

const Asset* find(const char* path) {
    if (!path) return nullptr;
    for (const auto& asset : assets) {
        if (std::strcmp(asset.path, path) == 0) return &asset;
    }
    return nullptr;
}
}  // namespace pandacore::web
