#include <string.h>
#include "../src/core/classify.h"
#include "../src/core/camera_oui.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>
static int fails = 0, passes = 0;
static void check(bool c, const char* what) { if (c) passes++; else { fails++; printf("FAIL %s\n", what); } }
int main() {
    const uint8_t mac[6] = {0xC1, 2, 3, 4, 5, 6};
    // Apple offline finding (OpenHaystack's template)
    uint8_t apple[31] = {0x1e, 0xff, 0x4c, 0x00, 0x12, 0x19, 0x00};
    auto a = Det::classifyBle(apple, 31, mac);
    check(a.kind == Det::Kind::AIRTAG && a.separated, "apple offline finding");
    // Apple's other adverts (proximity pairing 0x07) are not trackers
    uint8_t applePair[] = {0x0a, 0xff, 0x4c, 0x00, 0x07, 0x19, 1, 2, 3, 4, 5};
    check(Det::classifyBle(applePair, sizeof applePair, mac).kind == Det::Kind::NONE, "apple pairing ignored");
    // Google FMDN: service data FEAA, frame 0x41
    uint8_t g[] = {0x02, 0x01, 0x06, 0x18, 0x16, 0xAA, 0xFE, 0x41, 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21};
    auto gr = Det::classifyBle(g, sizeof g, mac);
    check(gr.kind == Det::Kind::GOOGLE_TAG && gr.separated, "google fmdn 0x41");
    // Eddystone URL (0x10) on FEAA is not a tracker
    uint8_t ed[] = {0x06, 0x16, 0xAA, 0xFE, 0x10, 0x00, 0x01};
    check(Det::classifyBle(ed, sizeof ed, mac).kind == Det::Kind::NONE, "eddystone url ignored");
    // DULT 0xFCB2, near-owner bit 1 then 0
    uint8_t d1[] = {0x05, 0x16, 0xB2, 0xFC, 0x02, 0x01};
    auto r1 = Det::classifyBle(d1, sizeof d1, mac);
    check(r1.kind == Det::Kind::TRACKER && !r1.separated, "dult near owner");
    uint8_t d0[] = {0x05, 0x16, 0xB2, 0xFC, 0x02, 0x00};
    check(Det::classifyBle(d0, sizeof d0, mac).separated, "dult separated");
    // Samsung and Tile by service data or UUID list; DULT + Samsung stays Samsung
    uint8_t s[] = {0x04, 0x16, 0x5A, 0xFD, 0x10, 0x05, 0x16, 0xB2, 0xFC, 0x03, 0x00};
    auto sr = Det::classifyBle(s, sizeof s, mac);
    check(sr.kind == Det::Kind::SAMSUNG_TAG && sr.separated, "samsung + dult");
    uint8_t t[] = {0x03, 0x03, 0xED, 0xFE};
    check(Det::classifyBle(t, sizeof t, mac).kind == Det::Kind::TILE, "tile uuid list");
    // Remote ID over Bluetooth
    uint8_t rid[] = {0x05, 0x16, 0xFA, 0xFF, 0x0D, 0x01};
    check(Det::classifyBle(rid, 6, mac).kind == Det::Kind::DRONE, "remote id ble");
    // Camera names
    uint8_t nm[] = {0x08, 0x09, 'P', 'e', 'n', 'g', 'u', 'i', 'n'};
    auto nr = Det::classifyBle(nm, sizeof nm, mac);
    check(nr.kind == Det::Kind::FLOCK && strcmp(nr.detail, "Penguin") == 0, "penguin name");
    // Axon by address block
    const uint8_t ax[6] = {0x00, 0x25, 0xDF, 1, 2, 3};
    check(Det::classifyBle(nullptr, 0, ax).kind == Det::Kind::AXON, "axon oui");
    // Wi-Fi: Flock SSID, Remote ID vendor element, nothing
    check(Det::classifyWifi("Flock-A1B2", nullptr, 0, mac).kind == Det::Kind::FLOCK, "flock ssid");
    uint8_t ie[] = {0, 3, 'a', 'b', 'c', 221, 6, 0xFA, 0x0B, 0xBC, 0x0D, 0x01, 0x02};
    check(Det::classifyWifi("abc", ie, sizeof ie, mac).kind == Det::Kind::DRONE, "remote id wifi");
    check(Det::classifyWifi("HomeNet", ie, 5, mac).kind == Det::Kind::NONE, "plain wifi");
    // A truncated advert doesn't read past its end
    uint8_t bad[] = {0x1e, 0xff, 0x4c};
    check(Det::classifyBle(bad, sizeof bad, mac).kind == Det::Kind::NONE, "truncated");
    // Line
    char line[96]; Det::formatLine(line, sizeof line, true, a, mac, -61, 0);
    check(strcmp(line, "TDD1,new,AIRTAG,c1:02:03:04:05:06,-61,0,separated") == 0, "line");
    Det::formatLine(line, sizeof line, false, nr, mac, -70, 0);
    check(strcmp(line, "TDD1,seen,FLOCK,c1:02:03:04:05:06,-70,0,Penguin") == 0, "line detail");
    // Camp watch detail
    uint8_t ph[] = {0x02, 0x01, 0x06, 0x05, 0xff, 0x4c, 0x00, 0x10, 0x05, 0x07, 0x09, 'P', 'i', 'x', 'e', 'l', ','};
    char nd[40]; Det::nearbyDetail(nd, sizeof nd, ph, sizeof ph, true);
    check(strcmp(nd, "R/004c/Pixel ") == 0, "nearby detail");
    Det::nearbyDetail(nd, sizeof nd, nullptr, 0, false);
    check(strcmp(nd, "P/-/") == 0, "nearby empty");
    // fw 2.15: Wi-Fi probe requests for camp watch (the asked-for name hashed, never sent)
    Det::probeDetail(nd, sizeof nd, "", true);
    check(strcmp(nd, "R/w/") == 0, "probe broadcast");
    Det::probeDetail(nd, sizeof nd, "HomeNet", true);
    check(strlen(nd) == 12 && strncmp(nd, "R/w/", 4) == 0 && strstr(nd, "Home") == nullptr, "probe hashed");
    char nd2[40]; Det::probeDetail(nd2, sizeof nd2, "HomeNet", false);
    check(nd2[0] == 'P' && strcmp(nd + 1, nd2 + 1) == 0, "probe same hash");
        // Remote ID: Bluetooth service data FFFA, app code 0D, counter, a 25-byte message
    {
        uint8_t b[31] = { 30, 0x16, 0xFA, 0xFF, 0x0D, 7 }; b[6] = 0x10;   // message type 1 (location)
        const uint8_t* m = nullptr; size_t n = 0;
        check(Det::ridBle(b, sizeof b, &m, &n) && n == 25 && m[0] == 0x10, "rid ble message");
        check(!Det::ridBle(b, 20, &m, &n), "rid ble truncated");
        // Beacon with the vendor element: header 24 + fixed 12, then DD len FA0BBC 0D counter pack
        uint8_t f[36 + 2 + 5 + 3] = {0x80}; uint8_t* e = f + 36;
        e[0] = 221; e[1] = 5 + 3; e[2] = 0xFA; e[3] = 0x0B; e[4] = 0xBC; e[5] = 0x0D; e[6] = 9; e[7] = 0xF1; e[8] = 25; e[9] = 0;
        check(Det::ridWifi(f, sizeof f, &m, &n) && n == 3 && m[0] == 0xF1, "rid beacon pack");
        // NAN service discovery action frame
        uint8_t a[24 + 6 + 13 + 4] = {0xD0}; const uint8_t da[6] = {0x51, 0x6F, 0x9A, 0x01, 0, 0}; memcpy(a + 4, da, 6);
        const uint8_t hd[6] = {4, 9, 0x50, 0x6F, 0x9A, 0x13}; memcpy(a + 24, hd, 6);
        uint8_t* d = a + 30; d[0] = 3; const uint8_t sid[6] = {0x88, 0x69, 0x19, 0x9D, 0x92, 0x09}; memcpy(d + 3, sid, 6);
        d[9] = 1; d[11] = 0x10; d[12] = 4; d[13] = 5; d[14] = 0xF1;
        check(Det::ridWifi(a, sizeof a, &m, &n) && n == 3 && m[0] == 0xF1, "rid nan");
        a[4] = 0xFF; check(!Det::ridWifi(a, sizeof a, &m, &n), "nan other address");
    }
    // Sensor hub
    {
        const uint8_t ruuvi[] = { 3, 0xFF, 0x99, 0x04 }; check(Det::hubSensor(ruuvi, sizeof ruuvi), "hub ruuvi");
        const uint8_t gv[] = { 8, 0x09, 'G', 'V', 'H', '5', '0', '7', '5' }; check(Det::hubSensor(gv, sizeof gv), "hub govee name");
        const uint8_t ap[] = { 3, 0xFF, 0x4C, 0x00 }; check(!Det::hubSensor(ap, sizeof ap), "hub not apple");
        char line[80]; const uint8_t mac[6] = {1, 2, 3, 4, 5, 6}; const uint8_t d[2] = {0xAB, 0x01};
        Det::formatRaw(line, sizeof line, "sen", mac, -60, 0, d, 2);
        check(strcmp(line, "TDD1,sen,01:02:03:04:05:06,-60,0,ab01") == 0, "raw line");
        check(Det::formatRaw(line, 20, "sen", mac, -60, 0, d, 2) == 0, "raw too long");
    }
    // Cameras by maker prefix (Hikvision 00:BC:99, Ring 00:B4:63), not a random address, not on a plain prefix
    {
        const uint8_t hik[6] = {0x00, 0xBC, 0x99, 1, 2, 3}, ring[6] = {0x00, 0xB4, 0x63, 1, 2, 3}, other[6] = {0x00, 0x11, 0x22, 1, 2, 3};
        const Det::Result h = Det::classifyWifi("", nullptr, 0, hik);
        check(h.kind == Det::Kind::CAMERA && strcmp(h.detail, "Hikvision") == 0, "camera hikvision");
        check(Det::cameraMaker(ring) >= 0 && strcmp(Det::cameraMakerName(Det::cameraMaker(ring)), "Ring") == 0, "camera ring");
        check(Det::cameraMaker(other) < 0, "not a camera");
        uint8_t rnd[6] = {0x02, 0xBC, 0x99, 1, 2, 3}; check(Det::cameraMaker(rnd) < 0, "random address");
        for (int k = 1; k < Det::CAMERA_OUI_N; k++) if (Det::CAMERA_OUIS[k].oui <= Det::CAMERA_OUIS[k - 1].oui) { check(false, "oui sorted"); break; }
    }
    // Deauth flood: 12 in a dwell alerts, once per cooldown
    {
        Det::DeauthMeter d;
        for (int k = 0; k < 3; k++) d.add();
        check(!d.dwellEnd(1000, 10, 30000), "few deauths");
        for (int k = 0; k < 12; k++) d.add();
        check(d.dwellEnd(2000, 10, 30000), "deauth flood");
        // 0.0.30b: the busiest sender, its network, its target and its share are kept for the report
        Det::DeauthMeter m;
        const uint8_t ap[6] = {0xAC,0x3A,0x67,0x5D,0xDE,0x01}, other[6] = {0x02,0,0,0,0,9}, all[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}, cli[6] = {0x10,1,2,3,4,5};
        for (int i = 0; i < 30; i++) m.add(ap, ap, all, -60 - (i % 5));
        for (int i = 0; i < 5; i++) m.add(other, other, cli, -80);
        check(m.dwellEnd(3000, 10, 30000), "sender flood alerts");
        check(memcmp(m.topTx, ap, 6) == 0 && m.topN == 30 && m.senders == 2 && m.lastBcast == 30 && m.topRssi == -60, "busiest sender kept");
        for (int i = 0; i < 400; i++) m.add(i % 2 ? ap : other, ap, cli, -70);
        m.add(cli, cli, cli, -50); m.add(all, all, all, -40); m.add(cli, all, cli, -30); m.add(other, all, all, -20);
        m.dwellEnd(100000, 10, 30000);
        check(m.senders <= Det::DeauthMeter::S && m.last == 404, "sender table bounded");
        check(m.sn == 0 && m.bcast == 0, "dwell cleared");
        for (int k = 0; k < 12; k++) d.add();
        check(!d.dwellEnd(3000, 10, 30000), "flood cooldown");
        for (int k = 0; k < 12; k++) d.add();
        check(d.dwellEnd(40000, 10, 30000), "flood again later");
    }
    // Skimmer module names (BLE) and the Pwnagotchi beacon address
    {
        const uint8_t mac[6] = {0xC1, 2, 3, 4, 5, 6};
        const uint8_t jdy[] = { 7, 0x09, 'J', 'D', 'Y', '-', '0', '8' };
        const Det::Result j = Det::classifyBle(jdy, sizeof jdy, mac);
        check(j.kind == Det::Kind::SKIMMER && strcmp(j.detail, "JDY-08") == 0, "skimmer jdy");
        const uint8_t sp[] = { 8, 0x09, 'S', 'p', 'e', 'a', 'k', 'e', 'r' };
        check(Det::classifyBle(sp, sizeof sp, mac).kind == Det::Kind::NONE, "speaker isn't a skimmer");
        // fw 2.37: more LE names, and Wi-Fi skimmer modules' network names
        const uint8_t hm[] = { 7, 0x09, 'H', 'M', 'S', 'o', 'f', 't' };
        const uint8_t cc[] = { 7, 0x09, 'C', 'C', '4', '1', '-', 'A' };
        check(Det::classifyBle(hm, sizeof hm, mac).kind == Det::Kind::SKIMMER && Det::classifyBle(cc, sizeof cc, mac).kind == Det::Kind::SKIMMER, "skimmer more LE names");
        const uint8_t wm[6] = {0x5C, 0xCF, 0x7F, 1, 2, 3};
        check(Det::classifyWifi("HC-25", nullptr, 0, wm).kind == Det::Kind::SKIMMER, "skimmer wifi hc-25");
        check(Det::classifyWifi("ESP_1A2B3C", nullptr, 0, wm).kind == Det::Kind::SKIMMER, "skimmer wifi esp default");
        check(Det::classifyWifi("ESP_Kitchen", nullptr, 0, wm).kind != Det::Kind::SKIMMER, "named esp net isn't a skimmer");
        check(Det::classifyWifi("AI-THINKER_A1B2C3", nullptr, 0, wm).kind == Det::Kind::SKIMMER, "skimmer wifi ai-thinker");
        const uint8_t pwn[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0xDE, 0xAD};
        check(Det::classifyWifi("{\"name\":\"x\"}", nullptr, 0, pwn).kind == Det::Kind::WIFI_ATTACK, "pwnagotchi");
        int ones = 0; for (uint8_t c : Det::HOP_ORDER) { if (c == 1) ones++; check(c >= 1 && c <= 13, "hop channel"); }
        check(ones == 5 && sizeof(Det::HOP_ORDER) == 25, "hop order");
    }
    {   // fw 1.0: glasses, Flipper, police and fleet gear, DJI, spy cams
        const uint8_t mac[6] = {0xC1, 2, 3, 4, 5, 6};
        const uint8_t rb[] = {0x05, 0xFF, 0x53, 0x0D, 0x01, 0x02};
        auto g = Det::classifyBle(rb, sizeof rb, mac);
        check(g.kind == Det::Kind::GLASSES && strcmp(g.detail, "Ray-Ban Meta") == 0, "ray-ban meta 0x0D53");
        const uint8_t meta[] = {0x03, 0x03, 0x5F, 0xFD};
        check(Det::classifyBle(meta, sizeof meta, mac).kind == Det::Kind::GLASSES, "meta service fd5f");
        const uint8_t snap[] = {0x04, 0xFF, 0xC2, 0x03, 0x00};
        check(Det::classifyBle(snap, sizeof snap, mac).kind == Det::Kind::GLASSES, "snap spectacles");
        const uint8_t tagAndMeta[] = {0x1e, 0xff, 0x4c, 0x00, 0x12, 0x19, 0x00, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
        check(Det::classifyBle(tagAndMeta, sizeof tagAndMeta, mac).kind == Det::Kind::AIRTAG, "airtag not glasses");
        const uint8_t fz[] = {0x03, 0x03, 0x82, 0x30};
        auto f = Det::classifyBle(fz, sizeof fz, mac);
        check(f.kind == Det::Kind::WIFI_ATTACK && strcmp(f.detail, "Flipper Zero") == 0, "flipper uuid");
        const uint8_t fn[] = {0x0e, 0x09, 'F','l','i','p','p','e','r',' ','U','w','u','n','a'};
        check(Det::classifyBle(fn, sizeof fn, mac).kind == Det::Kind::WIFI_ATTACK, "flipper name");
        const uint8_t wg[6] = {0x00, 0x1D, 0x96, 1, 2, 3}, da[6] = {0x00, 0x23, 0xBD, 1, 2, 3};
        check(Det::classifyWifi("", nullptr, 0, wg).kind == Det::Kind::POLICE, "watchguard wifi");
        check(Det::classifyBle(fz, 0, da).kind == Det::Kind::POLICE, "digital ally ble");
        const uint8_t cp[6] = {0x00, 0x30, 0x44, 9, 9, 9}, sw[6] = {0x84, 0xDB, 0x2F, 1, 1, 1};
        auto c = Det::classifyWifi("UNIT 42", nullptr, 0, cp);
        check(c.kind == Det::Kind::FLEET && strcmp(c.detail, "UNIT 42") == 0, "cradlepoint ssid");
        check(Det::classifyWifi("", nullptr, 0, sw).kind == Det::Kind::FLEET, "sierra wireless");
        const uint8_t dji[6] = {0x60, 0x60, 0x1F, 1, 2, 3};
        check(Det::classifyWifi("Mavic-12", nullptr, 0, dji).kind == Det::Kind::DRONE, "dji oui");
        const uint8_t ie[] = {221, 6, 0x26, 0x37, 0x12, 0x58, 0x10, 0x01};
        auto dd = Det::classifyWifi("x", ie, sizeof ie, mac);
        check(dd.kind == Det::Kind::DRONE && strcmp(dd.detail, "DJI DroneID") == 0, "dji droneid ie");
        check(Det::classifyWifi("V380_ABC123", nullptr, 0, mac).kind == Det::Kind::CAMERA, "spy cam v380");
        check(Det::classifyWifi("HDWiFiCam-77", nullptr, 0, mac).kind == Det::Kind::CAMERA, "spy cam hdwificam");
        check(Det::classifyWifi("Starbucks WiFi", nullptr, 0, mac).kind == Det::Kind::NONE, "ordinary ssid");
        check(strcmp(Det::name(Det::Kind::ARRIVAL), "ARRIVAL") == 0 && strcmp(Det::name(Det::Kind::BLE_SPAM), "BLE_SPAM") == 0, "new names");
    }
    {   // popups and the spam meter
        const uint8_t ap[] = {0x0a, 0xff, 0x4c, 0x00, 0x0F, 0x05, 1, 2, 3, 4, 5};
        const uint8_t fp[] = {0x06, 0x16, 0x2C, 0xFE, 0x00, 0x01, 0x02};
        const uint8_t ms[] = {0x06, 0xff, 0x06, 0x00, 0x03, 0x00, 0x80};
        const uint8_t sa[] = {0x06, 0xff, 0x75, 0x00, 0x42, 0x09, 0x81};
        const uint8_t no[] = {0x02, 0x01, 0x06};
        check(Det::popupType(ap, sizeof ap) == 1 && Det::popupType(fp, sizeof fp) == 2 && Det::popupType(sa, sizeof sa) == 3 &&
              Det::popupType(ms, sizeof ms) == 4 && Det::popupType(no, sizeof no) == 0, "popup types");
        Det::SpamMeter m;
        uint8_t a[6] = {0x42, 0, 0, 0, 0, 0};
        for (int i = 0; i < 6; i++) { a[5] = 1; m.add(a, -50, 1000 + i * 100); }   // one pair of earbuds, repeating
        check(!m.check(2000, 20, 10000, 60000), "one device is not spam");
        for (int i = 0; i < 30; i++) { a[5] = (uint8_t)(10 + i); m.add(a, -45, 2000 + i * 200); }
        check(m.check(8000, 20, 10000, 60000) && m.last >= 20, "spam burst");
        check(!m.check(9000, 20, 10000, 60000), "spam cooldown");
        check(!m.check(40000, 20, 10000, 60000) && m.last == 0, "spam window passes");
    }
    {   // beacon flood
        Det::FloodMeter f; uint8_t a[6] = {0x02, 0x11, 0, 0, 0, 0};
        for (int i = 0; i < 30; i++) { a[5] = (uint8_t)i; f.add(a, -40 - (i % 6)); }
        check(f.dwellEnd(1000, 15, 60000) && f.last >= 15, "beacon flood");
        uint8_t real[6] = {0x00, 0x11, 0, 0, 0, 0};   // makers' addresses at all strengths: a busy street
        for (int i = 0; i < 40; i++) { real[5] = (uint8_t)i; f.add(real, -40 - i); }
        check(!f.dwellEnd(100000, 15, 60000), "busy street isn't a flood");
        for (int i = 0; i < 30; i++) { a[5] = (uint8_t)i; f.add(a, -30 - i * 2); }   // random addresses but spread out
        check(!f.dwellEnd(200000, 15, 60000), "spread signals aren't one transmitter");
    }
    {   // evil twin and KARMA
        Det::RogueMeter r; const uint8_t home[6] = {0x00, 0x11, 0x22, 1, 1, 1}, evil[6] = {0x02, 0x99, 0x88, 1, 1, 1};
        const uint8_t mesh[6] = {0x00, 0x11, 0x22, 1, 1, 2};
        check(r.beacon("HomeNet", 7, home, true, false, 0, 4, 60000) == 0, "first sighting");
        check(r.beacon("HomeNet", 7, mesh, true, false, 10, 4, 60000) == 0, "mesh node same security");
        check(r.beacon("HomeNet", 7, evil, false, false, 20, 4, 60000) == 1, "open copy is an evil twin");
        check(r.beacon("HomeNet", 7, evil, false, false, 30, 4, 60000) == 0, "evil twin told once");
        check(r.beacon("Cafe", 4, home, false, false, 40, 4, 60000) == 0, "open network alone is fine");
        const uint8_t pine[6] = {0x00, 0x13, 0x37, 5, 5, 5};
        const char* names[4] = { "attwifi", "xfinitywifi", "Starbucks", "linksys" };
        int res = 0; for (int i = 0; i < 4; i++) res = r.beacon(names[i], strlen(names[i]), pine, false, true, 100 + i, 4, 60000);
        check(res == 2, "karma: one address, many names");
        check(r.beacon("netgear", 7, pine, false, true, 200, 4, 60000) == 0, "karma told once");
        const uint8_t ap2[6] = {0x00, 0x13, 0x37, 6, 6, 6};
        res = 0; for (int i = 0; i < 4; i++) res |= r.beacon(names[i], strlen(names[i]), ap2, false, true, 100 + i * 70000, 4, 60000);
        check(res == 0, "names spread over hours aren't karma");
    }
    {   // quiet (jamming) and arrival
        Det::QuietMeter q; int r = 0;
        for (int b = 0; b < 20; b++) { for (int i = 0; i < 100; i++) q.ble(); for (int i = 0; i < 300; i++) q.wifi(); r |= q.bucket(); }
        check(r == 0, "steady is not quiet");
        for (int i = 0; i < 5; i++) q.ble();
        for (int i = 0; i < 10; i++) q.wifi();
        check(q.bucket() == 1, "both dropped together");
        check(q.bucket() == 0, "stays quiet once");
        for (int i = 0; i < 90; i++) q.ble();
        for (int i = 0; i < 280; i++) q.wifi();
        check(q.bucket() == 2, "came back");
        Det::QuietMeter q2;
        for (int b = 0; b < 20; b++) { for (int i = 0; i < 100; i++) q2.ble(); for (int i = 0; i < 300; i++) q2.wifi(); q2.bucket(); }
        for (int i = 0; i < 5; i++) q2.ble();
        for (int i = 0; i < 280; i++) q2.wifi();
        check(q2.bucket() == 0, "only Bluetooth quiet isn't jamming");
        Det::QuietMeter q3; for (int b = 0; b < 4; b++) q3.bucket();
        check(q3.bucket() == 0, "too quiet to tell");
        Det::ArrivalMeter a; uint32_t t = 0;
        for (int i = 0; i < 50; i++) { t += 500; check(!a.light(2000, 800, t, 300000), "dark night"); }
        t += 500; check(!a.light(300, 800, t, 300000), "lights alone");
        t += 4000; check(a.device(t, 300000) && a.drop > 50, "lights then a new device: arrival");
        t += 1000; check(!a.device(t, 300000), "arrival cooldown");
        Det::ArrivalMeter day; uint32_t u = 0;
        for (int i = 0; i < 50; i++) { u += 500; day.light(200, 800, u, 300000); }
        u += 500; day.light(50, 800, u, 300000);
        check(!day.device(u + 1000, 300000), "daylight: no arrival");
    }
    {   // fw 2.8: vehicles and WiFi Pineapple
        auto nameAdv = [](const char* n, uint8_t* buf) { size_t l = strlen(n); buf[0] = (uint8_t)(l + 1); buf[1] = 0x09; memcpy(buf + 2, n, l); return l + 2; };
        uint8_t b[40]; size_t n;
        const uint8_t pm[6] = {0x40, 2, 3, 4, 5, 6};
        for (const char* ok : {"S0f7885c2af1a6ef9C", "S0f7885c2af1a6ef9D", "S0f7885c2af1a6ef9P", "S0f7885c2af1a6ef9R"}) {
            n = nameAdv(ok, b); auto r = Det::classifyBle(b, n, pm); check(r.kind == Det::Kind::VEHICLE && !strcmp(r.detail, "Tesla 0f7885c2af1a6ef9"), ok);
        }
        for (const char* bad : {"S0f7885c2af1a6ef9", "S0f7885c2af1a6ef9aC", "S0F7885C2AF1A6EF9C", "X0f7885c2af1a6ef9C", "S0f7885c2af1a6ef9Z"}) {
            n = nameAdv(bad, b); check(Det::classifyBle(b, n, pm).kind != Det::Kind::VEHICLE, bad);
        }
        const uint8_t am[6] = {0x00, 0x11, 0x22, 3, 4, 5};
        auto v = Det::classifyWifi("myChevrolet 4821", nullptr, 0, am); check(v.kind == Det::Kind::VEHICLE && !strcmp(v.detail, "myChevrolet 4821"), "gm hotspot");
        check(Det::classifyWifi("MYGMC", nullptr, 0, am).kind == Det::Kind::VEHICLE, "gm upper");
        check(Det::classifyWifi("myCadillac", nullptr, 0, am).kind == Det::Kind::VEHICLE, "cadillac");
        check(Det::classifyWifi("myBuick", nullptr, 0, am).kind == Det::Kind::VEHICLE, "buick");
        check(Det::classifyWifi("my Chevy", nullptr, 0, am).kind != Det::Kind::VEHICLE, "not gm");
        const uint8_t pin[6] = {0x00, 0x13, 0x37, 0xaa, 0xbb, 0xcc}, pinL[6] = {0x02, 0x13, 0x37, 0xaa, 0xbb, 0xcc};
        auto p = Det::classifyWifi("Free WiFi", nullptr, 0, pin); check(p.kind == Det::Kind::WIFI_ATTACK && !strcmp(p.detail, "WiFi Pineapple"), "pineapple oui");
        check(Det::classifyWifi("Free WiFi", nullptr, 0, pinL).kind == Det::Kind::NONE, "local addr not pineapple");
        check((int)Det::Kind::ARRIVAL == 20 && (int)Det::Kind::VEHICLE == 21, "kind numbers kept");
        check(!strcmp(Det::name(Det::Kind::VEHICLE), "VEHICLE") && !Det::isTracker(Det::Kind::VEHICLE), "vehicle name");
        check(Det::wakesScreen(Det::Kind::AIRTAG) && Det::wakesScreen(Det::Kind::DRONE) && Det::wakesScreen(Det::Kind::SKIMMER), "fw 2.48: trackers, drones, skimmers wake the screen");
        check(!Det::wakesScreen(Det::Kind::CAMERA) && !Det::wakesScreen(Det::Kind::VEHICLE) && !Det::wakesScreen(Det::Kind::MESH_NODE) && !Det::wakesScreen(Det::Kind::FLOCK), "routine finds don't");
        // multi-SSID meter
        const uint8_t bs[6] = {0x00, 0x13, 0x37, 1, 2, 3}, bs2[6] = {0x00, 0x24, 0x01, 1, 2, 3}, rnd[6] = {0x02, 0x24, 0x01, 1, 2, 3};
        Det::MultiSsidMeter m; uint32_t t = 1000;
        check(!m.add(bs, "Home", t) && !m.add(bs, "Home-Guest", t + 100), "multi_ssid_two_is_quiet");
        check(!m.add(bs, "Home", t + 200), "same name again");
        check(m.add(bs, "Starbucks", t + 300), "multi_ssid_three_fires");
        check(!m.add(bs, "Airport", t + 400), "fires once");
        check(!m.add(bs, "Hotel", t + 5 * 60000), "quiet for 10 min");
        check(m.add(bs, "X1", t + 11 * 60000) || m.add(bs, "X2", t + 11 * 60000 + 1) || m.add(bs, "X3", t + 11 * 60000 + 2), "fires again after 10 min");
        Det::MultiSsidMeter e;
        check(!e.add(bs2, "", 0) && !e.add(bs2, "", 1) && !e.add(bs2, "A", 2) && !e.add(bs2, "B", 3), "multi_ssid_ignores_empty");
        check(!e.add(rnd, "A", 4) && !e.add(rnd, "B", 5) && !e.add(rnd, "C", 6), "random bssid ignored");
        Det::MultiSsidMeter w;
        check(!w.add(bs2, "A", 0) && !w.add(bs2, "B", 15000) && !w.add(bs2, "C", 31000), "multi_ssid_window");
    }
    printf("detector tests: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
