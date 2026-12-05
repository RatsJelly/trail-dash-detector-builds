// 0.0.1b: the direct Wi-Fi hop (core/wifilink.h) with real sealed Detector Fleet messages.
#include "../src/core/wifilink.h"
#include "../src/core/fleetlora.h"
#include <cstdio>
#include <cstring>
static int fails = 0, passes = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } else passes++; } while (0)
int main() {
    uint8_t fleet[16]; for (int i = 0; i < 16; i++) fleet[i] = (uint8_t)(i * 5 + 3);
    FleetLora::Keys k; FleetLora::derive(fleet, k);
    const uint8_t body[] = { 4, 'S', 'a', 'm', 'i', 'h', 'i' };   // a camp text: name length, name, text
    uint8_t m[64]; const size_t mn = FleetLora::seal(k, FleetLora::CAMP, 0x11223344, 500, body, sizeof body, m, sizeof m);
    CHECK(mn > 0);
    // framing round trip; strangers' frames refused
    uint8_t f[256]; const size_t fn = WifiLink::frame(WifiLink::DATA, m, mn, f, sizeof f);
    CHECK(fn == WifiLink::HEAD + mn);
    uint8_t kind = 0; const uint8_t* pm = nullptr; size_t pn = 0;
    CHECK(WifiLink::parse(f, fn, kind, pm, pn) && kind == WifiLink::DATA && pn == mn && memcmp(pm, m, mn) == 0);
    f[0] = 'X'; CHECK(!WifiLink::parse(f, fn, kind, pm, pn)); f[0] = 'T';
    f[3] = 2; CHECK(!WifiLink::parse(f, fn, kind, pm, pn)); f[3] = WifiLink::VER;
    f[4] = 9; CHECK(!WifiLink::parse(f, fn, kind, pm, pn)); f[4] = WifiLink::DATA;
    CHECK(!WifiLink::parse(f, WifiLink::HEAD, kind, pm, pn));
    CHECK(WifiLink::frame(3, m, mn, f, sizeof f) == 0 && WifiLink::frame(WifiLink::DATA, m, mn, f, 20) == 0);
    // the clear header names the sender and counter; the message itself still opens
    uint8_t ty; uint32_t fr, c; CHECK(WifiLink::idOf(pm, pn, ty, fr, c) && ty == FleetLora::CAMP && fr == 0x11223344 && c == 500);
    FleetLora::Replay rp; uint8_t out[64]; size_t on = 0; uint8_t t2; uint32_t f2, c2;
    CHECK(FleetLora::open(k, pm, pn, t2, f2, c2, out, on, rp) && on == sizeof body && memcmp(out, body, on) == 0);
    // receipts
    uint8_t ab[8]; CHECK(WifiLink::putAck(0x11223344, 500, ab, sizeof ab) == 8);
    uint32_t af, ac; CHECK(WifiLink::getAck(ab, 8, af, ac) && af == 0x11223344 && ac == 500);
    CHECK(!WifiLink::getAck(ab, 7, af, ac));
    {   // 0.0.14b (Gemini 228): capabilities in a 9-byte receipt; an old 8-byte one reads as all
        uint8_t a9[12]; CHECK(WifiLink::putAck(0x11223344, 501, WifiLink::CAP_LORA, a9, sizeof a9) == 9);
        uint8_t cp = 0; CHECK(WifiLink::getAck(a9, 9, af, ac, cp) && ac == 501 && cp == WifiLink::CAP_LORA);
        CHECK(WifiLink::getAck(ab, 8, af, ac, cp) && cp == WifiLink::CAP_ALL);
        CHECK(!WifiLink::getAck(a9, 9, af, ac) );   // the old reader still wants exactly 8
        // 0.0.14b (Gemini 227): 15-75 ms, repeatable, and different nodes usually differ
        bool inRange = true; int same = 0;
        for (uint32_t c = 0; c < 200; c++) { uint32_t d = WifiLink::ackDelay(0x9253a435, c); if (d < 15 || d > 75) inRange = false;
            if (d == WifiLink::ackDelay(0x92551381, c)) same++; }
        CHECK(inRange && WifiLink::ackDelay(1, 2) == WifiLink::ackDelay(1, 2) && same < 20);
    }
    // the outbox: a try every GAP ms until a receipt or LIMIT ms
    WifiLink::Out o; CHECK(!o.busy());
    CHECK(o.add(m, mn, 7, 1000) && o.busy());
    CHECK(o.due(1000) == 0 && o.due(1050) == -1 && o.due(1100) == 0);
    CHECK(o.expired(1000 + WifiLink::Out::LIMIT - 1) == -1 && o.expired(1000 + WifiLink::Out::LIMIT) == 0 && o.s[0].tag == 7 && o.s[0].tries == 2);
    o.drop(0); CHECK(!o.busy());
    CHECK(o.add(m, mn, 1, 5000)); CHECK(!o.ack(0x11223344, 499) && o.busy()); CHECK(o.ack(0x11223344, 500) && !o.busy());
    for (int i = 0; i < WifiLink::Out::N; i++) CHECK(o.add(m, mn, 0, 6000));
    CHECK(!o.add(m, mn, 0, 6000));   // full
    uint8_t shortm[5] = {1, 2, 3, 4, 5}; WifiLink::Out o2; CHECK(!o2.add(shortm, 5, 0, 0));   // not a sealed message
    CHECK(o.due(6000 + WifiLink::Out::LIMIT) == -1);   // nothing is sent once its time is up
    // millis() wrapping round
    WifiLink::Out o3; CHECK(o3.add(m, mn, 0, 0xFFFFFF00u)); CHECK(o3.due(0xFFFFFF00u) == 0 && o3.due(0x00000010u) == 0 && o3.expired(0x00000010u) == -1);
    CHECK(o3.expired(0xFFFFFF00u + WifiLink::Out::LIMIT) == 0);
    // delivered once, whichever way it came
    WifiLink::Seen sn; const uint32_t h = WifiLink::contentHash(FleetLora::CAMP, 0x11223344, body, sizeof body);
    CHECK(sn.fresh(h, 100) && !sn.fresh(h, 200) && sn.fresh(h, 101 + WifiLink::Seen::KEEP));
    CHECK(WifiLink::contentHash(FleetLora::CAMP, 0x11223345, body, sizeof body) != h && WifiLink::contentHash(FleetLora::EVENT, 0x11223344, body, sizeof body) != h);
    printf("wifilink tests: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
