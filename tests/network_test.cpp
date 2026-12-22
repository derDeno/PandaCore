#include "../src/network_state.hpp"

#include <cassert>
#include <cstring>

using namespace pandacore::network;
using detail::Link;
using detail::ScanState;

struct Radio {
    Credentials requested{}, stored{};
    Link state = Link::failed;
    ScanState scan_result = ScanState::pending;
    unsigned attempts = 0, writes = 0, scan_stops = 0;
    bool writable = true;

    void disconnect() { state = Link::failed; }
    void connect(const Credentials& pair) {
        requested = pair;
        ++attempts;
        state = Link::pending;
    }
    Link link(const Credentials& pair) {
        assert(!std::strcmp(pair.ssid, requested.ssid));
        return state;
    }
    bool save(const Credentials& pair) {
        if (!writable) return false;
        stored = pair;
        ++writes;
        return true;
    }
    bool start_scan() { return true; }
    ScanState scan_state() { return scan_result; }
    void stop_scan() { ++scan_stops; }
};

using Controller = detail::Controller<Radio>;
constexpr Credentials home{"home", "previous"};
constexpr Credentials other{"other", "candidate"};

void provision() {
    Radio radio;
    Controller net(radio, 5000, 10000);
    net.begin({}, 0);
    assert(net.setup && !radio.attempts);
    assert(!net.test({"", "password"}, 0));
    assert(!net.test({"x", "short"}, 0));
    assert(!net.confirm(0));
    assert(net.scan(1));
    assert(!net.test(other, 2) && !net.scan(2));
    radio.scan_result = ScanState::complete;
    net.tick(3);
    assert(net.test(other, 4));
    assert(!net.scan(5) && !net.confirm(5));
    radio.state = Link::connected;
    net.tick(6);
    assert(net.phase == Phase::ready && net.setup && !radio.writes);
    assert(net.confirm(7) && !net.confirm(8));
    assert(net.phase == Phase::online && !net.setup && radio.writes == 1);
    assert(!std::strcmp(radio.stored.password, other.password));
    assert(!net.scan(10) && !net.test(home, 11));
    radio.state = Link::failed;
    net.tick(20);
    assert(net.phase == Phase::connecting && radio.attempts == 2);
    assert(!std::strcmp(radio.requested.ssid, other.ssid));
}

void reconnect() {
    Radio radio;
    Controller net(radio, 5000, 10000);
    net.begin(home, 0);
    assert(!net.setup && radio.attempts == 1);
    radio.state = Link::failed;
    net.tick(1499);
    assert(radio.attempts == 1);
    net.tick(1500);
    assert(radio.attempts == 2);
    net.tick(5000);
    assert(net.setup && net.phase == Phase::offline && net.error == Error::timeout);
    net.tick(14999);
    assert(radio.attempts == 2);
    net.tick(15000);
    assert(net.setup && net.phase == Phase::connecting && radio.attempts == 3);
    radio.state = Link::connected;
    net.tick(15001);
    assert(!net.setup && net.phase == Phase::online && !radio.writes);
}

void restore(Error reason) {
    Radio radio;
    radio.stored = home;
    Controller net(radio, 5000, 10000);
    net.begin(home, 0);
    radio.state = Link::connected;
    net.tick(1);
    assert(net.open_setup(2));
    assert(net.test(other, 3));
    if (reason == Error::timeout) {
        net.tick(5003);
    } else {
        radio.state = Link::connected;
        net.tick(4);
        assert(net.phase == Phase::ready);
        if (reason == Error::expired) assert(!net.confirm(60004));
        if (reason == Error::cancelled) assert(net.cancel(6));
        if (reason == Error::connection) {
            radio.state = Link::failed;
            assert(!net.confirm(7));
        }
        if (reason == Error::save) {
            radio.writable = false;
            assert(!net.confirm(8));
        }
    }
    assert(net.error == reason && net.phase == Phase::connecting);
    assert(!radio.writes && !std::strcmp(radio.requested.ssid, home.ssid));
    assert(!std::strcmp(radio.stored.password, home.password));
    radio.state = Link::connected;
    net.tick(reason == Error::expired ? 60005 : 5004);
    assert(net.phase == Phase::online);
}

void scans() {
    Radio radio;
    Controller net(radio, 5000, 10000);
    net.begin({}, 0);
    assert(net.scan(0));
    net.tick(10000);
    assert(net.error == Error::scan && radio.scan_stops == 1);
    assert(net.scan(10001) && net.cancel(10002));
    assert(radio.scan_stops == 2);
    Scan list;
    detail::add_network(list, "", -12, true);
    detail::add_network(list, "first", -20, false);
    detail::add_network(list, "first", -30, true);
    detail::add_network(list, "second", -62, true);
    assert(list.count == 2 && list.items[0].rssi == -20 && list.items[1].open);
}

void manual_setup() {
    Radio radio;
    Controller net(radio, 5000, 10000);
    net.begin(home, 0);
    radio.state = Link::connected;
    net.tick(1);
    assert(net.open_setup(2));
    assert(net.scan(3));
    radio.scan_result = ScanState::complete;
    net.tick(4);
    net.tick(30000);
    assert(net.phase == Phase::offline && net.setup && radio.attempts == 1);
    net.tick(180002);
    assert(net.phase == Phase::connecting && radio.attempts == 2);
}

int main() {
    using detail::HostAction;
    using detail::after_probe;
    assert(after_probe("device", "device", false) == HostAction::keep);
    assert(after_probe("device", "device-2", false) == HostAction::fallback);
    assert(after_probe("device-abc123", "device-abc123", true) == HostAction::keep);
    assert(after_probe("device-abc123", "device-abc123-2", true) == HostAction::withdraw);
    provision();
    reconnect();
    restore(Error::timeout);
    restore(Error::expired);
    restore(Error::cancelled);
    restore(Error::connection);
    restore(Error::save);
    scans();
    manual_setup();
}
