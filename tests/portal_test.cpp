#include "../src/portal_form.hpp"

#include <cassert>
#include <string>

using namespace pandacore::network;
using namespace pandacore::network::portal;

int main() {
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
