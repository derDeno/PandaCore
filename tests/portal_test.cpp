#include "../src/portal_form.hpp"
#include "../src/portal_page.hpp"

#include <cassert>
#include <string>

using namespace pandacore::network;
using namespace pandacore::network::portal;

void language_selection() {
    assert(preferred_language("") == Language::english);
    assert(preferred_language("fr-CA, fr;q=0.8, *;q=0.1") == Language::english);
    assert(preferred_language("de-CH,de;q=0.9,en-US;q=0.8") == Language::german);
    assert(preferred_language("FR, DE-at ; Q = 0.750, en;q=0.7") == Language::german);
    assert(preferred_language("de;q=0.2,en-US;q=0.9") == Language::english);
    assert(preferred_language("de;q=0,en;q=0.8") == Language::english);
    assert(preferred_language("de;q=0.5,en;q=0.500") == Language::german);
    assert(preferred_language("en;q=0.5,de;q=0.500") == Language::english);
    assert(preferred_language("de;q=1.001, de;q=0.0000, de;q=bad, de-, de-a-, deu") == Language::english);
    assert(preferred_language("de;q=0,en;q=0") == Language::english);
    assert(language_override("?lang=de") == Language::german);
    assert(language_override("?lang=en") == Language::english);
    assert(!language_override(""));
    assert(!language_override("?lang=fr"));
}

void localized_pages() {
    View view;
    std::strcpy(view.token, "token");
    std::strcpy(view.scan.items[0].ssid, "WLAN \"A&B\"");
    view.scan.count = 1;

    const auto german = render(view, preferred_language("de-DE"));
    const auto english = render(view, preferred_language("fr-FR"));
    assert(german.find("<html lang=\"de\">") != std::string::npos);
    assert(german.find("<title>WLAN-Einrichtung</title>") != std::string::npos);
    assert(german.find("href=\"/?lang=de\" lang=\"de\" aria-current=\"true\">Deutsch") != std::string::npos);
    assert(german.find("href=\"/?lang=en\" lang=\"en\">English") != std::string::npos);
    assert(german.find("<form method=post action=\"/setup?lang=de\">") != std::string::npos);
    assert(german.find("Netzwerkname") != std::string::npos);
    assert(german.find("Verbindung testen") != std::string::npos);
    assert(english.find("<html lang=\"en\">") != std::string::npos);
    assert(english.find("<title>Wi-Fi setup</title>") != std::string::npos);
    assert(english.find("href=\"/?lang=en\" lang=\"en\" aria-current=\"true\">English") != std::string::npos);
    assert(english.find("<form method=post action=\"/setup?lang=en\">") != std::string::npos);
    for (const auto* page : {&german, &english}) {
        assert(page->find("name=token value=token") != std::string::npos);
        assert(page->find("WLAN &quot;A&amp;B&quot;") != std::string::npos);
        assert(page->find("<script") == std::string::npos);
    }

    view.status.phase = Phase::scanning;
    auto page = render(view, Language::german);
    assert(page.find("WLAN-Netze werden gesucht") != std::string::npos);
    assert(page.find("http-equiv=refresh content='2;url=/?lang=de'") != std::string::npos);
    assert(page.find("href=\"/?lang=de\">Aktualisieren</a>") != std::string::npos);
    assert(page.find("value=cancel>Abbrechen") != std::string::npos);
    view.status.phase = Phase::testing;
    assert(render(view, Language::german).find("Verbindung wird geprüft") != std::string::npos);
    view.status.phase = Phase::ready;
    assert(render(view, Language::german).find("value=confirm>Verbindung speichern") != std::string::npos);
    view.status.phase = Phase::offline;
    view.status.error = Error::connection;
    assert(render(view, Language::german).find("Die Verbindung ist fehlgeschlagen.") != std::string::npos);
    assert(render(view, Language::english).find("Connection failed.") != std::string::npos);
    assert(render_saving(Language::german).find("<a href=\"/?lang=de\">Status prüfen</a>") != std::string::npos);
    assert(render_redirect("http://192.168.4.1/", Language::german)
        .find("<a href='http://192.168.4.1/'>WLAN-Einrichtung</a>") != std::string::npos);
}

int main() {
    language_selection();
    localized_pages();
    Request request;
    assert(parse("action=test&ssid=My+Wi%26Fi&password=%40secure%2B1&token=token", "token", request));
    assert(request.action == Action::test);
    assert(!std::strcmp(request.credentials.ssid, "My Wi&Fi"));
    assert(!std::strcmp(request.credentials.password, "@secure+1"));
    assert(parse("token=token&ssid=open&password=&action=test", "token", request));
    assert(!detail::valid(request.credentials, false));
    assert(!parse("action=confirm", "token", request));
    assert(!parse("action=confirm&token=old", "new", request));
    assert(!parse("action=confirm&token=token&password=x", "token", request));
    assert(!parse("action=test&token=token&ssid=x&ssid=y&password=", "token", request));
    assert(!parse("action=test&token=token&ssid=x&password=bad", "token", request));
    assert(!parse("action=scan&action=cancel&token=token", "token", request));
    for (const char* invalid : {"", "%", "%1", "%00", "%of", "%fa%00", "123456789012345678901234567890123"}) {
        assert(!parse(std::string("token=t&action=test&password=&ssid=") + invalid, "t", request));
    }
    assert(parse("token=t&action=test&password=&ssid=12345678901234567890123456789012", "t", request));
    assert(parse("token=t&action=confirm", "t", request) && request.action == Action::confirm);
    assert(!std::strcmp(escaped('"'), "&quot;") && !std::strcmp(escaped('<'), "&lt;"));
    assert(route(true, "/", "") == Page::setup);
    assert(route(false, "/", "") == Page::redirect);
    assert(route(false, "/generate_204", "") == Page::redirect);
    assert(route(false, "/connecttest.txt", "") == Page::redirect);
    assert(route(false, "/hotspot-detect.html", "") == Page::apple);
    assert(route(false, "/anything", "CaptiveNetworkSupport/1.0") == Page::apple);
}
