#include "portal_page.hpp"
#include "portal_form.hpp"

namespace pandacore::network::portal {
namespace {
std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

// Parse a quality value in thousandths. Invalid weights are ignored.
int quality(std::string_view parameter) {
    const auto equal = parameter.find('=');
    if (equal == std::string_view::npos) return 0;
    const auto name = trim(parameter.substr(0, equal));
    if (name != "q" && name != "Q") return 0;
    const auto value = trim(parameter.substr(equal + 1));
    if (value.empty() || (value.front() != '0' && value.front() != '1')) return 0;
    const int whole = (value.front() - '0') * 1000;
    if (value.size() == 1) return whole;
    if (value[1] != '.' || value.size() > 5) return 0;

    int fraction = 0;
    int scale = 100;
    for (char digit : value.substr(2)) {
        if (digit < '0' || digit > '9') return 0;
        fraction += (digit - '0') * scale;
        scale /= 10;
    }
    return whole + fraction <= 1000 ? whole + fraction : 0;
}

const char* title(Language language) {
    return translate(language, "Wi-Fi setup", "WLAN-Einrichtung");
}

std::string page_head(Language language) {
    std::string html = "<!doctype html><html lang=\"";
    html += language_code(language);
    html += R"("><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>)";
    html += title(language);
    html += "</title>";
    return html;
}

void start_body(std::string& html, Language language) {
    html += R"(<style>
body{font:1rem system-ui;max-width:24rem;margin:3rem auto;padding:0 1rem;color:#153342}
.languages{display:flex;justify-content:flex-end;gap:.35rem}
.languages a{color:#153342;padding:.35rem .55rem;border-radius:.35rem}
.languages [aria-current]{background:#e8f1f3;font-weight:bold;text-decoration:none}
input,button{box-sizing:border-box;font:inherit;width:100%;margin:.4rem 0 1rem;padding:.7rem;border:1px solid #79919c;border-radius:.5rem}
button{color:white;background:#096b62;border:none}button.secondary{color:#153342;background:#e8f1f3}
</style></head><body><main><nav class="languages" aria-label=")";
    html += translate(language, "Language", "Sprache");
    html += "\">";
    const auto link = [&](Language target, const char* name) {
        html += "<a href=\"/";
        html += language_query(target);
        html += "\" lang=\"";
        html += language_code(target);
        html += "\"";
        if (target == language) html += " aria-current=\"true\"";
        html += ">";
        html += name;
        html += "</a>";
    };
    link(Language::german, "Deutsch");
    link(Language::english, "English");
    html += "</nav>";
}
}  // namespace

Language preferred_language(std::string_view accept_language) {
    auto preferred = Language::english;
    int best_weight = 0;
    while (!accept_language.empty()) {
        const auto end = accept_language.find(',');
        const auto entry = accept_language.substr(0, end);
        accept_language = end == std::string_view::npos ? std::string_view{} : accept_language.substr(end + 1);

        const auto semicolon = entry.find(';');
        const auto tag = trim(entry.substr(0, semicolon));
        const auto primary = tag.substr(0, tag.find('-'));
        if (primary.size() != 2 || tag.back() == '-' || tag.find("--") != std::string_view::npos ||
            tag.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-") != std::string_view::npos)
            continue;

        const bool german = (primary[0] == 'd' || primary[0] == 'D') && (primary[1] == 'e' || primary[1] == 'E');
        const bool english = (primary[0] == 'e' || primary[0] == 'E') && (primary[1] == 'n' || primary[1] == 'N');
        if (!german && !english) continue;

        const int weight = semicolon == std::string_view::npos ? 1000 : quality(entry.substr(semicolon + 1));
        if (weight > best_weight) {
            preferred = german ? Language::german : Language::english;
            best_weight = weight;
        }
    }
    return preferred;
}

std::string render(const View& state, Language language) {
    const auto text = [language](const char* en, const char* de) { return translate(language, en, de); };
    const auto phase = state.status.phase;
    const bool waiting = state.busy || phase == Phase::testing || phase == Phase::scanning;
    const auto query = language_query(language);
    auto html = page_head(language);
    if (waiting) {
        html += "<meta http-equiv=refresh content='2;url=/";
        html += query;
        html += "'>";
    }
    start_body(html, language);
    html += "<h1>";
    html += title(language);
    html += "</h1>";

    const auto form = [&]() {
        html += "<form method=post action=\"/setup";
        html += query;
        html += "\"><input type=hidden name=token value=";
        html += state.token;
        html += ">";
    };
    const auto paragraph = [&](const char* message) {
        html += "<p>";
        html += message;
        html += "</p>";
    };
    if (waiting) {
        paragraph(phase == Phase::scanning ? text("Searching for networks...", "WLAN-Netze werden gesucht …")
                                          : text("Checking connection...", "Verbindung wird geprüft …"));
        html += "<a href=\"/";
        html += query;
        html += "\">";
        html += text("Refresh", "Aktualisieren");
        html += "</a>";
    } else if (phase == Phase::ready) {
        paragraph(text("The device has an IP address. Save within 60 seconds. Saving closes this hotspot.",
                       "Das Gerät hat eine IP-Adresse. Speichere die Verbindung innerhalb von 60 Sekunden. "
                       "Beim Speichern wird dieser Hotspot geschlossen."));
        form();
        html += "<button name=action value=confirm>";
        html += text("Save connection", "Verbindung speichern");
        html += "</button></form>";
    } else {
        switch (state.status.error) {
        case Error::save:
            paragraph(text("Settings could not be saved.", "Die Einstellungen konnten nicht gespeichert werden."));
            break;
        case Error::scan:
            paragraph(text("Scan failed. Enter the network name manually.",
                           "Die WLAN-Suche ist fehlgeschlagen. Gib den Netzwerknamen manuell ein."));
            break;
        case Error::expired:
            paragraph(text("The test expired. Please try again.", "Der Verbindungstest ist abgelaufen. Versuche es erneut."));
            break;
        case Error::timeout:
        case Error::connection:
            paragraph(text("Connection failed. Check the network and password.",
                           "Die Verbindung ist fehlgeschlagen. Prüfe das WLAN und das Passwort."));
            break;
        default: break;
        }
        form();
        html += "<button class=secondary name=action value=scan>";
        html += text("Scan networks", "WLAN-Netze suchen");
        html += "</button></form>";
        form();
        html += "<label>";
        html += text("Network name", "Netzwerkname");
        html += "<input name=ssid required maxlength=32 list=networks></label><datalist id=networks>";
        for (size_t i = 0; i < state.scan.count; ++i) {
            html += "<option value=\"";
            for (const char* c = state.scan.items[i].ssid; *c; ++c) {
                if (auto* escape = escaped(*c)) html += escape;
                else html += *c;
            }
            html += "\"></option>";
        }
        html += "</datalist><label>";
        html += text("Password", "Passwort");
        html += "<input type=password name=password minlength=8 maxlength=63 autocomplete=off></label><small>";
        html += text("Leave blank for an open network.", "Bei einem offenen WLAN leer lassen.");
        html += "</small><button name=action value=test>";
        html += text("Test connection", "Verbindung testen");
        html += "</button></form>";
    }
    if (!state.busy && (phase == Phase::testing || phase == Phase::ready || phase == Phase::scanning)) {
        form();
        html += "<button class=secondary name=action value=cancel>";
        html += text("Cancel", "Abbrechen");
        html += "</button></form>";
    }
    return html + "</main></body></html>";
}

std::string render_redirect(const char* url, Language language) {
    auto html = page_head(language);
    html += "<meta http-equiv=refresh content='0;url=";
    html += url;
    html += "'></head><body><a href='";
    html += url;
    html += "'>";
    html += title(language);
    return html + "</a></body></html>";
}

std::string render_saving(Language language) {
    auto html = page_head(language);
    start_body(html, language);
    html += translate(language,
        "<p>Saving. If this network stays available, ",
        "<p>Die Verbindung wird gespeichert. Wenn dieses WLAN verfügbar bleibt, kannst du den ");
    html += "<a href=\"/";
    html += language_query(language);
    html += "\">";
    html += translate(language, "check status", "Status prüfen");
    return html + "</a>.</p></main></body></html>";
}
}  // namespace pandacore::network::portal
