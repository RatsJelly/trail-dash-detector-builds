// fw 2.4: per-board checks on the host. Built once per board profile (-DTD_BOARD_<NAME>).
#include <functional>
#include <string>
#include <Arduino.h>
uint32_t simMs = 600000; SerialT Serial; FILE* simOut = stdout; int simHistFiles; unsigned long long simHistBytes;
#include <WiFi.h>
#include <SD.h>
#include <Wire.h>
WiFiT WiFi; SDT SD;
#include "main.cpp"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
int main() {
    simOut = fopen("/dev/null", "w");
    CHECK(strlen(TD_BOARD_ID) > 0);
    CHECK(sizeof(HOPS) >= 13);
    for (size_t i = 0; i < sizeof(HOPS); i++) CHECK(HOPS[i] >= 1 && HOPS[i] <= 165);
#if TD_TOUCH_PIXELS
    // a capacitive panel reads raw pixels, portrait; three taps at the targets (rotation 1: screen x = raw y,
    // screen y = 239 - raw x) must give a good calibration and map the targets back
    // raw (portrait pixels) for screen point (sx, sy) on a panel shown landscape at k = panel/320 times the UI
    const float kx = TD_PANEL_H / 320.0f, ky = TD_PANEL_W / 240.0f;   // each axis scales on its own (480x320: 1.5, 1.33)
    auto raw = [&](int i, int sx, int sy) { calRaw[i][0] = (int)lroundf(TD_PANEL_W - 1 - sy * ky); calRaw[i][1] = (int)lroundf(sx * kx); };
    raw(0, 20, 20); raw(1, 300, 20); raw(2, 20, 220);
    tcal.ok = 0; calFinish();
    CHECK(tcal.ok == 1); CHECK(tcal.swap == 1);
    auto map = [](int rx, int ry, int& x, int& y) {
        const int a = tcal.swap ? ry : rx, b = tcal.swap ? rx : ry;
        x = (int)((long)(a - tcal.x0) * 320 / (tcal.x1 - tcal.x0)); y = (int)((long)(b - tcal.y0) * 240 / (tcal.y1 - tcal.y0));
    };
    int x, y; map(TD_PANEL_W / 2 - 1, TD_PANEL_H / 2, x, y);   // the middle of the panel
    CHECK(abs(x - 160) <= 2 && abs(y - 120) <= 2);
    // and the default, before any calibration, already maps the same way
    TouchCal d = { 0, TD_PANEL_H, TD_PANEL_W - 1, -1, 1, 0 }; tcal = d; map(calRaw[0][0], calRaw[0][1], x, y);
    CHECK(abs(x - 20) <= 2 && abs(y - 20) <= 2);
#endif
#if TD_HAS_DISPLAY
    CHECK(TD_CANVAS == (TD_PANEL_W != 240 || TD_PANEL_H != 320));   // fw 2.5: only odd-sized panels scale
#endif
#if !TD_HAS_DISPLAY && !TD_HAS_OLED
    CHECK(TD_BL_PIN == -1); CHECK(LDR_PIN == -1);
#if !TD_HAS_LORA_RX
    CHECK(LED_R == -1);   // plain dev boards: no LED (fw 2.28: the LoRa boards have one)
#endif
    dimMode = Dim::AUTO; dimTick(1000); CHECK(!dimmed);   // no sensor: no auto-dim, no crash
#endif
#if TD_HAS_GPS
    {   // fw 2.28: the board's GPS reaches the app (phone linked) every 10 s
        static std::string got; sendHook = [](const char* l) { got = l; };
        gpsSetup(); serialCmdAt = simMs ? simMs : 1;
        const char* rmc = "$GNRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*74\r\n";
        for (const char* p = rmc; *p; p++) gpsSer.in.push_back((uint8_t)*p);
        static std::string all; sendHook = [](const char* l) { got = l; all += l; all += '\n'; };
        got.clear(); all.clear(); gpsTick(serialCmdAt); CHECK(got.rfind("TDD1,gps,48.11730,11.51667,", 0) == 0);
        CHECK(all.find("TDD1,gpsst,2\n") != std::string::npos && gpsState() == 2);   // fw 2.78: the fix shows on the app's row
        got.clear(); gpsTick(serialCmdAt + 1000); CHECK(got.empty());   // not again within 10 s
        sendHook = nullptr; serialCmdAt = 0;
    }
#endif
#if TD_BOARD_HELTEC_V4
    {   // fw 2.7: the Meshtastic link on the V4
        CHECK(TD_HAS_MESH == 1 && TD_MESH_TX == 4 && TD_MESH_RX == 33);
        static std::string got; sendHook = [](const char* l) { got = l; };
        meshSetup(); const size_t w0 = Serial1.written; meshLoop(simMs);
        CHECK(Serial1.written - w0 >= 36);   // wake + want_config
        got.clear(); char c1[] = "MSG 9 0 hello"; command(c1); CHECK(got == "TDD1,mesh,sent,9,fail");
        got.clear(); char c2[] = "MESHCFG 1,1,0,1,2"; command(c2); CHECK(got == "TDD1,mesh,cfg,1,1,0,1,2");
        CHECK(meshAlert.cfg.on && meshAlert.cfg.tracker && !meshAlert.cfg.attack && meshAlert.cfg.police && meshAlert.cfg.channel == 2);
        got.clear(); char c3[] = "MSG x"; command(c3); CHECK(got == "TDD1,mesh,sent,0,fail");
        const size_t w1 = Serial1.written; char c4[] = "MESHPOS 95,0,0,0"; command(c4); CHECK(Serial1.written == w1);
        // fw 2.9: the link check. Nothing has come back over the wires in the sim.
        got.clear(); char c5[] = "MESHDIAG?"; command(c5);
        CHECK(got.rfind("TDD1,mesh,diag,", 0) == 0);
        { int commas = 0; for (char ch : got) commas += ch == ','; CHECK(commas == 8); }
        CHECK(got.find(",-1") != std::string::npos);   // no byte ever received
        CHECK(statusInput(simMs + 20000).meshHint == 2);   // OLED: "Mesh: no data (wires)"
        // fw 2.10: where the node's position comes from (the case adds a GPS to the Meshtastic board)
        // fw 2.11: auto is the default (the board's GPS when it has a fresh fix, else the phone); the reply adds the source in use
        CHECK(meshGpsMode == GPS_AUTO);
        got.clear(); char g0[] = "MESHGPS?"; command(g0); CHECK(got == "TDD1,mesh,gps,auto,phone");   // no fix from the board yet
        got.clear(); char g1[] = "MESHGPS node"; command(g1); CHECK(got == "TDD1,mesh,gps,node,node"); CHECK(meshGpsMode == GPS_NODE);
        got.clear(); char g2[] = "MESHGPS?"; command(g2); CHECK(got == "TDD1,mesh,gps,node,node");
        got.clear(); char g3[] = "MESHGPS moon"; command(g3); CHECK(got == "TDD1,mesh,gps,node,node");   // unknown: unchanged, says the current
        got.clear(); char g4[] = "MESHGPS phone"; command(g4); CHECK(got == "TDD1,mesh,gps,phone,phone"); CHECK(meshGpsMode == GPS_PHONE);
        got.clear(); char g5[] = "MESHGPS auto"; command(g5); CHECK(got == "TDD1,mesh,gps,auto,phone"); CHECK(meshGpsMode == GPS_AUTO);
        // fw 2.11: which source auto picks (fresh board fix within 20 min, and within 500 m of a recent phone fix)
        CHECK(!gpsNodeInUse(simMs, false, 0, 0, 0, false, 0, 0, 0));                           // no board fix
        CHECK(gpsNodeInUse(simMs, true, 34.0, -116.0, simMs - 60000, false, 0, 0, 0));         // a fresh board fix, no phone
        CHECK(!gpsNodeInUse(simMs + 1300000, true, 34.0, -116.0, simMs, false, 0, 0, 0));      // 21+ min old
        CHECK(gpsNodeInUse(simMs, true, 34.0, -116.0, simMs - 1000, true, 34.003, -116.0, simMs - 1000));   // ~330 m apart
        CHECK(!gpsNodeInUse(simMs, true, 34.0, -116.0, simMs - 1000, true, 34.01, -116.0, simMs - 1000));   // ~1.1 km: a stale cached fix, use the phone
        CHECK(gpsNodeInUse(simMs, true, 34.0, -116.0, simMs - 1000, true, 34.01, -116.0, simMs - 300000));  // phone fix 5 min old: ignored
        // fw 2.10: the OLED blanks after 10 min with nothing new and wakes on news
        oledBegin(17, 18, 21, 0x3C); oledWake(simMs); oledTick(simMs + 1000); CHECK(oledIsOn());
        oledTick(simMs + 600500); CHECK(!oledIsOn());
        oledWake(simMs + 601000); oledTick(simMs + 602000); CHECK(oledIsOn());
        sendHook = nullptr;
    }
    {   // fw 2.7 review fixes: RX buffer, alerts only while linked, paced replay, decimal altitude, tracker table
        CHECK(Serial1.rxBuf >= 4096);
        static std::string all; sendHook = [](const char* l) { all += l; all += "\n"; };
        auto var = [](uint64_t v) { std::string o; do { uint8_t b = v & 0x7F; v >>= 7; o += (char)(b | (v ? 0x80 : 0)); } while (v); return o; };
        auto fv = [&](int f, uint64_t v) { return var((uint64_t)f << 3) + var(v); };
        auto fb = [&](int f, const std::string& d) { return var(((uint64_t)f << 3) | 2) + var(d.size()) + d; };
        auto ff = [&](int f, uint32_t v) { std::string o = var(((uint64_t)f << 3) | 5); for (int i = 0; i < 4; i++) o += (char)(v >> (8 * i)); return o; };
        auto frame = [](const std::string& pb) { std::string o = "\x94\xC3"; o += (char)(pb.size() >> 8); o += (char)pb.size(); return o + pb; };
        auto feed = [&](const std::string& b) { for (unsigned char c : b) meshLink.feed(c, simMs); };
        meshAlert.cfg.on = true; meshAlert.cfg.police = true; meshAlert.cfg.tracker = true;
        all.clear(); histAdd("TDD1,new,POLICE,aa:bb:cc:dd:ee:01,-60,6,WatchGuard");
        CHECK(all.find("mesh,alert") == std::string::npos);   // link down: nothing posted, window not used up
        // bring the link up: answer the last want_config the detector wrote
        uint32_t nonce = 0; const std::string& o = Serial1.out;
        for (size_t i = 0; i + 4 < o.size(); i++) if ((uint8_t)o[i] == 0x94 && (uint8_t)o[i + 1] == 0xC3 && (uint8_t)o[i + 4] == 0x18) {
            uint64_t r = 0; int sh = 0; size_t j = i + 5; while (j < o.size()) { uint8_t b = o[j++]; r |= (uint64_t)(b & 0x7F) << sh; if (!(b & 0x80)) break; sh += 7; } nonce = (uint32_t)r; }
        feed(frame(fb(3, fv(1, 0x0A0B0C0D)))); feed(frame(fv(7, nonce)));
        CHECK(meshLink.linked());
        all.clear(); histAdd("TDD1,new,POLICE,aa:bb:cc:dd:ee:01,-60,6,WatchGuard");
        CHECK(all.find("TDD1,mesh,alert,police,Trail Dash: police gear nearby (WatchGuard)") != std::string::npos);
        // paced MESHLOG? replay
        for (int i = 0; i < 20; i++) feed(frame(fb(2, ff(1, 5) + ff(2, 0xFFFFFFFF) + fv(3, 0) + fb(4, fv(1, 1) + fb(2, "m")) + ff(6, 900 + i))));
        meshLoop(simMs); all.clear();
        char lg[] = "MESHLOG?"; command(lg);
        auto lines = [&]() { int n = 0; size_t p = 0; while ((p = all.find("TDD1,mesh,msg,", p)) != std::string::npos) { n++; p++; } return n; };
        CHECK(lines() <= 6);
        for (int i = 0; i < 6; i++) meshLoop(simMs);
        CHECK(lines() == 20);
        // decimal altitude
        const size_t w2 = Serial1.written; char mp1[] = "MESHPOS 34.1,-116.5,123.4,1795800000"; command(mp1); CHECK(Serial1.written > w2);
        // a tracker that keeps getting pushed out of Recent still counts from when it was first heard
        const uint8_t tm[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
        auto row = [&](uint32_t first, uint32_t at) { recentN = 1; recent[0] = Recent{}; recent[0].kind = (uint8_t)Det::Kind::AIRTAG;
            memcpy(recent[0].mac, tm, 6); recent[0].hasMac = true; recent[0].first = first; recent[0].at = at; };
        const uint32_t t0 = 3000000;
        row(t0, t0); meshLoop(t0 + 30000);
        row(t0 + 10 * 60000, t0 + 10 * 60000); meshLoop(t0 + 10 * 60000 + 30000);   // pushed out and back: first reset in Recent
        all.clear(); row(t0 + 10 * 60000, t0 + 21 * 60000); meshLoop(t0 + 21 * 60000 + 30000);
        CHECK(all.find("TDD1,mesh,alert,tracker,") != std::string::npos);
        sendHook = nullptr; meshAlert.cfg.on = false;
    }
    {   // fw 2.7 (Gemini row 9): the SOS question shows on the OLED, and the LED blinks while it's open
        CHECK(oledBegin(TD_OLED_SDA, TD_OLED_SCL, TD_OLED_RST, TD_OLED_ADDR));
        sos = Sos::IDLE; oledTick(900000); uint8_t row0[128]; memcpy(row0, oledBuffer(), 128);
        sos = Sos::ASK_SEND; oledTick(900010);   // at once, not on the 1 s tick
        CHECK(memcmp(row0, oledBuffer(), 128) != 0);
        int on = 0, off = 0;
        for (uint32_t t = 900000; t < 900500; t += 25) { sosBlink(t); if (simPin[35] == TD_LED_ON) on++; else off++; }
        CHECK(on > 0 && off > 0);
        sos = Sos::IDLE; sosBlink(900600); CHECK(simPin[35] == TD_LED_OFF);
    }
#endif
#if TD_BOARD_CYD28_ILI9341
    CHECK(TD_HAS_MESH == 0);
    flash((uint8_t)Det::Kind::AIRTAG); CHECK(simPin[LED_B] == LOW && simPin[LED_R] == HIGH);   // RGB, lit LOW: blue
#endif
#if TD_BOARD_HEADLESS_C5
    bool five = false; for (size_t i = 0; i < sizeof(HOPS); i++) five |= HOPS[i] >= 36; CHECK(five == HAS_5G);
#endif
#if TD_BOARD_HELTEC_V4
    CHECK(strcmp(TD_BOARD_ID, "heltec_v4") == 0);
    CHECK(TD_HAS_OLED == 1 && TD_HAS_DISPLAY == 0);
    CHECK(TD_OLED_SDA == 17 && TD_OLED_SCL == 18 && TD_OLED_RST == 21 && TD_OLED_ADDR == 0x3C);
    CHECK(TD_VEXT_PIN == 36 && LED_R == 35 && LED_G == -1 && LED_B == -1 && BOOT_BTN == 0);
    CHECK(TD_HOLD_HIGH_1 == 8);
    // one white LED, lit HIGH: every kind of detection lights it, and the off level is LOW
    flash((uint8_t)Det::Kind::AIRTAG); CHECK(simPin[35] == HIGH);
    pinW(LED_R, TD_LED_OFF); CHECK(simPin[35] == LOW);
    flash((uint8_t)Det::Kind::VEHICLE); CHECK(simPin[35] == LOW);   // fw 2.8: vehicles are logged quietly
    flash((uint8_t)Det::Kind::FLOCK); CHECK(simPin[35] == HIGH);
    // the status page: a panel that doesn't answer is never written to; one that does shows the rows
    simWireNack = true; CHECK(!oledBegin(TD_OLED_SDA, TD_OLED_SCL, TD_OLED_RST, TD_OLED_ADDR));
    { unsigned long w = simWireWrites; oledTick(5000); CHECK(simWireWrites == w); }
    simWireNack = false; CHECK(oledBegin(TD_OLED_SDA, TD_OLED_SCL, TD_OLED_RST, TD_OLED_ADDR));
    recentN = 1; recent[0] = Recent{}; recent[0].kind = (uint8_t)Det::Kind::AIRTAG; recent[0].at = 1000;
    snprintf(recent[0].detail, sizeof recent[0].detail, "%s", "a very long detail ok");
    { unsigned long w = simWireWrites; oledTick(9000); CHECK(simWireWrites > w); }
    { int on = 0; for (int i = 128 * 2; i < 128 * 3; i++) on |= oledBuffer()[i]; CHECK(on); }   // row 2: the phone line
    // review #2-#4: Seen counts every detection (not capped at Recent's 12), Alerts only trackers, ago never wraps,
    // and Last skips the owner's known devices
    memset(counts, 0, sizeof counts); counts[(int)Det::Kind::AIRTAG] = 3; counts[(int)Det::Kind::CAMERA] = 20;
    recentN = 2; recent[0] = Recent{}; recent[1] = Recent{};
    recent[0].kind = (uint8_t)Det::Kind::AIRTAG; recent[0].hasMac = true; memcpy(recent[0].mac, "\x11\x22\x33\x44\x55\x66", 6);
    addKnown(recent[0].mac, recent[0].kind); recent[0].at = 50000;
    recent[1].kind = (uint8_t)Det::Kind::CAMERA; recent[1].at = 20000;
    { StatusIn in = statusInput(40000);
      CHECK(in.total == 23); CHECK(in.alerts == 0);   // fw 2.60: Alerts = warnings (a known AirTag and a camera aren't)
      CHECK(in.lastKind && strcmp(in.lastKind, "Wi-Fi camera") == 0); CHECK(in.lastAgoS == 20);
      recent[1].at = 40500; in = statusInput(40000); CHECK(in.lastAgoS == 0); }
    for (int p : {4, 33}) CHECK(p != TD_OLED_SDA && p != TD_OLED_SCL && p != TD_OLED_RST && p != LED_R);
#endif
#if TD_HAS_LORA_RX
    // fw 3.02: the MeshCore node: a Public channel text and a direct text from another node are shown, the direct one
    // ACKed; our own sends queue; a place goes out only in MCADV 1 from the app; a guest never gets direct texts
    {   static std::string all; sendHook = [](const char* l) { all += l; all += "\n"; };
        mc::load(); CHECK(mc::ready);
        uint8_t s2[32], p2[32]; for (int i = 0; i < 32; i++) s2[i] = (uint8_t)(i * 7 + 3); Ed25519::publicKey(p2, s2);
        uint8_t f[255]; size_t n = MeshCore::groupText(f, sizeof f, mc::ch[0].c, 1700000123u, "Trail", "camp at fork");
        mc::rx(f, n, -90, 6); CHECK(all.find("TDD1,mcmsg,0,1700000123,-90,6,0,Trail: camp at fork") != std::string::npos);
        all.clear(); mc::rx(f, n, -90, 6); CHECK(all.empty());   // heard twice: shown once
        n = MeshCore::advert(f, sizeof f, s2, p2, 1700000200u, MeshCore::K_CHAT, "Trail", false, 0, 0);
        simMs += 2000; mc::rx(f, n, -80, 5); CHECK(mc::conN == 1 && all.find("TDD1,mcadv,") != std::string::npos);
        uint8_t sec[32]; CHECK(Ed25519::shared(sec, s2, mc::pub));
        n = MeshCore::directText(f, sizeof f, sec, mc::pub[0], p2, 1700000300u, 0, "hello detector", nullptr, 0, nullptr);
        const int q0 = mc::qN; all.clear(); mc::rx(f, n, -70, 4);
        CHECK(all.find(",1700000300,-70,4,hello detector") != std::string::npos && mc::qN == q0 + 1);   // shown and ACK queued
        CHECK(!guestPermMay("TDD1,mcdm,aa,1,1,1,x"));
        char cmd[80]; char h[13]; mc::hex(p2, 6, h);
        all.clear(); snprintf(cmd, sizeof cmd, "MCDM %s 0000abcd hi back", h); mc::command(cmd);
        CHECK(mc::pend[0].live && mc::pend[0].tries == 1 && all.find("nocontact") == std::string::npos);
        mc::command("MCTX 3 0000abce hi"); CHECK(all.find("TDD1,mcsent,0000abce,nochannel") != std::string::npos);
        mc::command("MCCH 1 #offroad"); CHECK(mc::ch[1].used && all.find("TDD1,mcch,1,") != std::string::npos);
        mc::qN = 0; mc::command("MCADV 0"); CHECK(mc::qN == 1);
        { MeshCore::Packet pk; MeshCore::Advert a; simMs += 2000; CHECK(MeshCore::parse(mc::q[0].f, mc::q[0].n, pk) && MeshCore::openAdvert(pk, a) && !a.hasLoc); }
        mc::qN = 0; mc::command("MCADV 1 45123456 -122654321");
        { MeshCore::Packet pk; MeshCore::Advert a; CHECK(MeshCore::parse(mc::q[0].f, mc::q[0].n, pk) && MeshCore::openAdvert(pk, a) && a.hasLoc && a.lat6 == 45123456); }
        // nothing on its own carries a place
        mc::qN = 0; mc::advAt = 0; LoraRx::focus(3); mc::tick(simMs);
        { bool locAny = false; for (int i = 0; i < mc::qN; i++) { MeshCore::Packet pk; MeshCore::Advert a; simMs += 2000;
            if (MeshCore::parse(mc::q[i].f, mc::q[i].n, pk) && MeshCore::openAdvert(pk, a) && a.hasLoc) locAny = true; } CHECK(!locAny); }
        LoraRx::focus(1); mc::qN = 0; for (auto& d : mc::pend) d.live = false; sendHook = nullptr; }
#endif
    // fw 2.40: what a guest phone may see, and a guest that connected first moves to the guest slot
    CHECK(guestMay("TDD1,new,airtag,11:22:33:44:55:66,-60,0,separated") && guestMay("TDD1,campmsg,1,Sam,hi") && guestMay("TDD1,ltext,1,2,hi"));
    CHECK(!guestMay("TDD1,mesh,cfg,1,1,1,1,0") && !guestMay("TDD1,auth,ok") && !guestMay("TDD1,known,1") && !guestMay("TDD1,ota,ok")
          && !guestMay("TDD1,fleet,set") && !guestMay("TDD1,log,x") && !guestMay("TDD1,guest,list,1,a"));
    { uint8_t k[16]; for (int i = 0; i < 16; i++) k[i] = (uint8_t)(i + 1); owner.begin(k);
      connected = true; connHandle = 1; linkSecure = true; uint8_t n[16] = {0}; owner.onConnect(n); gslot::h = 0xFFFF;
      phoneCommand("GAUTH 00000000000000000000000000000000");
      CHECK(!connected && connHandle == 0xFFFF && gslot::h == 1 && !gslot::s.authed);   // moved, and the wrong key refused
      gslot::h = 0xFFFF; gslot::s = Guests::Session(); owner.begin(nullptr); }
    printf("%s: %s\n", TD_BOARD_ID, fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
