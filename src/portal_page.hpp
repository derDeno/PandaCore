#pragma once

#include "pandacore/network.hpp"
#include <optional>
#include <string>
#include <string_view>

namespace pandacore::network::portal {
enum class Language { english, german };

struct View {
    Status status{};
    Scan scan{};
    char token[33]{};
    bool busy = false;
};

Language preferred_language(std::string_view accept_language);

constexpr const char* translate(Language language, const char* english, const char* german) {
    return language == Language::german ? german : english;
}

constexpr const char* language_code(Language language) {
    return translate(language, "en", "de");
}

constexpr const char* language_query(Language language) {
    return translate(language, "?lang=en", "?lang=de");
}

constexpr std::optional<Language> language_override(std::string_view query) {
    if (query == language_query(Language::english)) return Language::english;
    if (query == language_query(Language::german)) return Language::german;
    return std::nullopt;
}

std::string render(const View& state, Language language);
std::string render_redirect(const char* url, Language language);
std::string render_saving(Language language);
}  // namespace pandacore::network::portal
