#include <functional>
#include <string>
#include <Arduino.h>
uint32_t simMs = 600000; SerialT Serial; FILE* simOut = stdout; int simHistFiles; unsigned long long simHistBytes;
#include <WiFi.h>
#include <SD.h>
WiFiT WiFi; SDT SD;
#include "main.cpp"
static void frame(const char* name, void(*f)()) {
    char p[128]; snprintf(p, sizeof p, "out/%s.ops", name); simOut = fopen(p, "w"); detectFull = true; f(); fclose(simOut);
}
// fw 1.7: like frame() but does NOT force a full repaint: what the board really does between screens
static bool frameRaw(const char* name) {
    char p[128]; snprintf(p, sizeof p, "out/%s.ops", name); simOut = fopen(p, "w"); draw(); fclose(simOut);
    FILE* f = fopen(p, "r"); char l[96] = ""; fgets(l, sizeof l, f); fclose(f);
    char full[32]; snprintf(full, sizeof full, "fillRect 0 0 %d %d", TD_UI_W, TD_UI_H);
    return strncmp(l, full, strlen(full)) == 0;   // the screen was cleared first
}
static void rec(Det::Kind k, const char* mac, const char* det, int rssi, int hits, uint32_t ageS, uint8_t ch = 0) {
    pushRecent((uint8_t)k, mac, det, rssi, ch);
    recent[0].hits = hits; recent[0].at = simMs - ageS * 1000; recent[0].first = recent[0].at - hits * 60000;
}
static void reset() { over = Over::NONE; page = Page::DETECT; sos = Sos::IDLE; dashFull = true; detectFull = true; }
int main(int argc, char** argv) {
    ui::init(); dash::colors(); snprintf(devId, sizeof devId, "TD-1AAB");
    { FILE* z = fopen("out/_size", "w"); fprintf(z, "%d %d\n", TD_UI_W, TD_UI_H); fclose(z); }   // fw 2.65: render.py draws this size
    const char* only = argc > 1 ? argv[1] : nullptr; (void)only;
    // empty Detect
    reset(); frame("detect_empty", draw);
    // populated
    connected = true; campOn = true;
    counts[(int)Det::Kind::AIRTAG] = 3; counts[(int)Det::Kind::TILE] = 1; counts[(int)Det::Kind::DRONE] = 1;
    counts[(int)Det::Kind::CAMERA] = 14; counts[(int)Det::Kind::FLOCK] = 2;
    rec(Det::Kind::CAMERA, "a4:14:37:22:10:9f", "Hikvision", -78, 1, 900, 6);
    rec(Det::Kind::FLOCK, "b8:27:eb:11:22:33", "Penguin-3391", -71, 2, 400, 11);
    rec(Det::Kind::DRONE, "60:60:1f:aa:bb:cc", "", -82, 1, 200);
    rec(Det::Kind::TILE, "c1:22:33:44:55:66", "", -66, 1, 95);
    rec(Det::Kind::CAMERA, "9c:8e:cd:01:02:03", "Ring", -59, 5, 40, 1);
    rec(Det::Kind::AIRTAG, "d4:11:22:33:44:55", "separated", -52, 7, 4);
    frame("detect", draw);
    reset(); recentN = 0; memset(counts, 0, sizeof counts);
    counts[(int)Det::Kind::GLASSES] = 1; counts[(int)Det::Kind::BLE_SPAM] = 1; counts[(int)Det::Kind::ROGUE_AP] = 1; counts[(int)Det::Kind::FLEET] = 2;
    counts[(int)Det::Kind::QUIET] = 1; counts[(int)Det::Kind::ARRIVAL] = 1; counts[(int)Det::Kind::DRONE] = 1;
    rec(Det::Kind::FLEET, "00:30:44:01:02:03", "UNIT 42", -70, 1, 3000, 11);
    rec(Det::Kind::DRONE, "60:60:1f:01:02:03", "DJI DroneID", -74, 3, 2000, 6);
    rec(Det::Kind::QUIET, "quiet", "BT 4% Wi-Fi 6%", 0, 1, 1500);
    rec(Det::Kind::ROGUE_AP, "02:99:88:01:01:01", "open copy: HomeNet", -48, 1, 600, 6);
    rec(Det::Kind::BLE_SPAM, "popups", "34 fake devices", 0, 1, 50);
    rec(Det::Kind::GLASSES, "7c:01:02:03:04:05", "Ray-Ban Meta", -61, 2, 20);
    rec(Det::Kind::ARRIVAL, "arrival", "lights + 2 devices", 0, 1, 10);
    frame("detect_new", draw);
    over = Over::DETAIL; detailIdx = 1; frame("detail_glasses", draw);
    detailIdx = -1; detailKind = (uint8_t)Det::Kind::WIFI_ATTACK; frame("detail_alerts", draw);
    detailIdx = 0; frame("detail_arrival", draw);
    reset(); recentN = 0; memset(counts, 0, sizeof counts);
    counts[(int)Det::Kind::AIRTAG] = 3; counts[(int)Det::Kind::TILE] = 1; counts[(int)Det::Kind::DRONE] = 1;
    counts[(int)Det::Kind::CAMERA] = 14; counts[(int)Det::Kind::FLOCK] = 2;
    rec(Det::Kind::CAMERA, "a4:14:37:22:10:9f", "Hikvision", -78, 1, 900, 6);
    rec(Det::Kind::FLOCK, "b8:27:eb:11:22:33", "Penguin-3391", -71, 2, 400, 11);
    rec(Det::Kind::DRONE, "60:60:1f:aa:bb:cc", "", -82, 1, 200);
    rec(Det::Kind::TILE, "c1:22:33:44:55:66", "", -66, 1, 95);
    rec(Det::Kind::CAMERA, "9c:8e:cd:01:02:03", "Ring", -59, 5, 40, 1);
    rec(Det::Kind::AIRTAG, "d4:11:22:33:44:55", "separated", -52, 7, 4);
    // detail of a row
    over = Over::DETAIL; detailIdx = 0; detailKind = recent[0].kind; frame("detail_row", draw);
    detailIdx = -1; detailKind = (uint8_t)Det::Kind::FLOCK; frame("detail_group", draw);
    over = Over::SETTINGS; frame("settings", draw);
    over = Over::KNOWN; frame("known_empty", draw);
    uint8_t m1[6] = {0xd4,0x11,0x22,0x33,0x44,0x55}, m2[6] = {0xe0,0x01,0x02,0x03,0x04,0x05};
    addKnown(m1, (uint8_t)Det::Kind::AIRTAG); addKnown(m2, (uint8_t)Det::Kind::TILE);
    frame("known", draw);
    over = Over::DETAIL; detailIdx = 0; frame("detail_known", draw);
    over = Over::NONE; detectFull = true; frame("detect_known", draw);
    forgetKnown(0); forgetKnown(0);
    {   // fw 2.66: Nearby Wi-Fi (empty, then a few networks), and the radios line on the Detect page
        reset(); over = Over::NETS; netsPage = 0; frame("nets_empty", draw);
        const char* names[6] = { "Campground Guest", "", "TP-Link_5G3A", "Ranger Station", "DIRECT-roku-112", "4Runner Hotspot" };
        for (int i = 0; i < 6; i++) { uint8_t m[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, (uint8_t)i }; wifiNets.add(m, names[i], (uint8_t)(1 + i * 2), -45 - i * 9, i % 3 != 0, millis()); }
        frame("nets", draw);
        quiet.lastBle = 40; quiet.lastWifi = 0; over = Over::NONE; detectFull = true; frame("detect_radios", draw);
    }
    over = Over::CAL; calStep = 0; frame("cal", draw);
    // Dash: waiting, full, simple 4/3/2/1
    reset(); page = Page::DASH; frame("dash_wait", draw);
    command("DASH2 4.2|-7.5|274|0|1|42|42|10|SPEED,47,mph,0,100,0,|RPM,2150,rpm,0,7000,0,5500-6200:1/6200-7000:2|FUEL,62,%,0,100,0,0-12:1/0-6:2");
    command("DASH3 MPG,17.8,,0|TRANS,182,F,1|COOL,196,F,0|VOLTS,14.1,V,0|");
    dashFull = true; frame("dash_full", draw);
    command("DASH3 MPG,17.8,,0|TRANS,182,F,1|COOL,196,F,0|VOLTS,14.1,V,0|Trans temp high: ease off");
    dashFull = true; frame("dash_alert", draw);
    command("DASH4 4|TRANS,182,F,100,260,1|COOLANT,196,F,100,260,0|BATTERY,12.6,V,11,15,0|FUEL,62,%,0,100,0");
    dashFull = true; frame("dash4", draw);
    command("DASH4 3|TRANS,182,F,100,260,1|COOLANT,196,F,100,260,0|SPEED,47,mph,0,100,0");
    dashFull = true; frame("dash3", draw);
    command("DASH4 2|TRANS,182,F,100,260,2|HOUSE,13.2,V,11,15,0");
    dashFull = true; frame("dash2", draw);
    command("DASH4 1|SPEED,47,mph,0,100,0");
    dashFull = true; frame("dash1", draw);
    command("DASH4 0|");
    // fw 1.6: many tags
    reset(); recentN = 0;
    rec(Det::Kind::AIRTAG, "d4:11:22:33:44:01", "", -60, 3, 5);
    rec(Det::Kind::AIRTAG, "d4:11:22:33:44:02", "separated", -70, 1, 20);
    rec(Det::Kind::GOOGLE_TAG, "e1:11:22:33:44:03", "", -66, 2, 30);
    frame("detect_tags", draw);
    over = Over::DETAIL; detailIdx = 0; frame("detail_tag", draw);
    // fw 1.3: learn
    reset(); sdOk = true; histFiles = 12; histBytes = 1288490ULL; over = Over::SETTINGS; frame("settings13", draw);
    over = Over::LEARN; learnDone = false; learning = false; learnFull = true; frame("learn_start", draw);
    learning = true; learnMin = 5; learnStart = simMs - 100000; learnUntil = learnStart + 300000;
    { uint8_t a[6] = {0x00,0x11,0x22,0x33,0x44,0x55}; learnHeard(a, (uint8_t)Det::Kind::NEARBY, -50);
      uint8_t b[6] = {0xd4,0x99,0x22,0x33,0x44,0x56}; learnHeard(b, (uint8_t)Det::Kind::AIRTAG, -60);
      uint8_t c[6] = {0x00,0x30,0x44,0x01,0x02,0x03}; learnHeard(c, (uint8_t)Det::Kind::FLEET, -65);
      uint8_t d[6] = {0xc4,0x01,0x02,0x03,0x04,0x05}; learnHeard(d, (uint8_t)Det::Kind::NEARBY, -90); }
    learnFull = true; frame("learn_run", draw);
    learnFinish(true); learnFull = true; frame("learn_done", draw);
    over = Over::KNOWN; frame("known13", draw);
    // SOS
    reset(); sos = Sos::ASK_SEND; frame("sos_ask", draw);
    sos = Sos::ACTIVE; snprintf(sosStatus, sizeof sosStatus, "Beacon sent by Trail Dash"); frame("sos_active", draw);
    // fw 1.7 regression: leaving a page over Detect/Dash must clear the screen (owner photo: Detect drawn over a details page)
    {
        int bad = 0;
        reset(); recentN = 0; sosStatus[0] = 0;
        rec(Det::Kind::GOOGLE_TAG, "e1:11:22:33:44:03", "", -66, 2, 30);
        frameRaw("r_detect");
        onTap(ui::UW / 2, REC_Y + 5); frameRaw("r_detail");                       // open a Recent row
        onTap(20, 10);  if (!frameRaw("r_back_tap")) { printf("FAIL back tap from details\n"); bad++; }
        onTap(160, TILE_Y + 5); frameRaw("r_group");                       // a group chip
        onSwipe(80, 0); if (!frameRaw("r_back_swipe")) { printf("FAIL back swipe from group page\n"); bad++; }
        onTap(ui::UW - 20, ui::UH - 15); frameRaw("r_settings");                           // Settings
        onTap(20, 10);  if (!frameRaw("r_settings_back")) { printf("FAIL back from Settings to Detect\n"); bad++; }
        openPage(Page::DASH); frameRaw("r_dash");
        onTap(ui::UW - 20, ui::UH - 15); frameRaw("r_settings2");
        onTap(20, 10);  if (!frameRaw("r_settings_back_dash")) { printf("FAIL back from Settings to Dash\n"); bad++; }
        // fw 1.9: the 3 s age ticker must not draw over a page that covers Detect (owner photo: ages on Settings)
        {
            const Over pages[] = {Over::SETTINGS, Over::DETAIL, Over::KNOWN, Over::LEARN};
            const char* names[] = {"Settings", "details", "Known", "Learn"};
            for (int k = 0; k < 4; k++) {
                reset(); recentN = 0; rec(Det::Kind::AIRTAG, "d4:11:22:33:44:01", "", -60, 3, 5);
                over = pages[k]; redraw = false;
                simOut = fopen("out/r_tick.ops", "w"); ageTick(simMs + 10000000u + (uint32_t)k * 5000u); fclose(simOut);
                FILE* f = fopen("out/r_tick.ops", "r"); char l[96]; const bool drew = fgets(l, sizeof l, f) != nullptr; fclose(f);
                if (drew) { printf("FAIL age ticker drew over %s\n", names[k]); bad++; }
            }
            reset(); recentN = 0; rec(Det::Kind::AIRTAG, "d4:11:22:33:44:01", "", -60, 3, 5); redraw = false;
            simOut = fopen("out/r_tick.ops", "w"); ageTick(simMs + 20000000u); fclose(simOut);
            FILE* f = fopen("out/r_tick.ops", "r"); char l[96]; const bool drew = fgets(l, sizeof l, f) != nullptr; fclose(f);
            if (!drew) { printf("FAIL age ticker no longer updates the Detect page\n"); bad++; }
        }
        // fw 2.0: phone commands are queued by the Bluetooth task and run only by the main loop
        {
            if (!cmds) cmds = xQueueCreate(6, sizeof(Cmd));
            NimBLECharacteristic ch; NimBLEConnInfo ci;
            long before = epochBase = 0;
            ch.simValue = "TIME 1795737600\n";
            static_cast<NimBLECharacteristicCallbacks&>(cmdCb).onWrite(&ch, ci);
            if (epochBase != before) { printf("FAIL command ran on the Bluetooth task\n"); bad++; }
            Cmd in; int got = 0;
            while (xQueueReceive(cmds, &in, 0) == pdTRUE) { command(in.c); got++; }
            if (got != 1 || epochBase == 0) { printf("FAIL queued TIME (with its newline) not applied by the loop\n"); bad++; }
            std::string longCmd = "DASH3 ";   // longer than the old 200-byte limit
            for (int i = 0; i < 4; i++) longCmd += "Coolant temperature,212,F,1|";
            longCmd += "ALERT END";
            ch.simValue = longCmd; static_cast<NimBLECharacteristicCallbacks&>(cmdCb).onWrite(&ch, ci);
            if (xQueueReceive(cmds, &in, 0) != pdTRUE || strlen(in.c) != longCmd.size()) { printf("FAIL long command cut (%zu of %zu)\n", strlen(in.c), longCmd.size()); bad++; }
            for (int i = 0; i < 10; i++) static_cast<NimBLECharacteristicCallbacks&>(cmdCb).onWrite(&ch, ci);   // a burst while the loop is busy: dropped, counted, no crash
            int q = 0; while (xQueueReceive(cmds, &in, 0) == pdTRUE) q++;
            if (q != 10) printf("note: harness queue has no limit (%d queued)\n", q);
        }
        // fw 2.0: refresh timing: the Dash 100 ms, other pages 250 ms (was 500 ms everywhere)
        {
            reset(); page = Page::DASH; if (drawGap() != 100) { printf("FAIL dash gap %u\n", (unsigned)drawGap()); bad++; }
            page = Page::DETECT; if (drawGap() != 250) { printf("FAIL detect gap\n"); bad++; }
            page = Page::DASH; over = Over::SETTINGS; if (drawGap() != 250) { printf("FAIL settings over dash gap\n"); bad++; }
            over = Over::NONE; sos = Sos::ASK_SEND; if (drawGap() != 250) { printf("FAIL sos gap\n"); bad++; }
            reset();
        }
        // fw 2.1 (owner: a flicker every 3-5 s): a repeat sighting (hits, signal) and the 3 s age tick must not wipe and
        // repaint a Recent row or the age column: only the changed text is drawn over, padded, in one pass
        {
            auto ops = [&](const char* name, std::function<void()> fn) {
                char p[64]; snprintf(p, sizeof p, "out/%s.ops", name); simOut = fopen(p, "w"); fn(); fclose(simOut);
                std::string all; FILE* f = fopen(p, "r"); char l[160]; while (fgets(l, sizeof l, f)) all += l; fclose(f); return all;
            };
            reset(); recentN = 0; sosStatus[0] = 0;
            rec(Det::Kind::GOOGLE_TAG, "6d:f7:0f:96:30:d2", "Find My Device", -66, 0, 20);
            rec(Det::Kind::AIRTAG, "d4:11:22:33:44:01", "", -60, 1, 5);
            detectFull = true; ops("f_full", [] { draw(); });
            char wipe[32]; snprintf(wipe, sizeof wipe, "frrect 6 %d %d", REC_Y, ui::UW - 12);   // fw 2.65 layout
            recent[0].hits += 1; recent[0].rssi = -50; recent[0].at = simMs;   // the newest row heard again, stronger
            std::string a = ops("f_repeat", [] { draw(); });
            if (a.find(wipe) != std::string::npos) { printf("FAIL a repeat sighting wipes and repaints the whole row\n"); bad++; }
            if (a.find("Very close") == std::string::npos) { printf("FAIL the stronger signal was not redrawn\n"); bad++; }   // fw 2.65: the app's words
            std::string b = ops("f_ages", [] { drawAges(simMs + 7000); });
            if (b.find("fillRect 258") != std::string::npos) { printf("FAIL the age tick blanks the age column before drawing\n"); bad++; }
            if (b.find("fcircle 16") == std::string::npos) { printf("FAIL the age tick drew no activity dots\n"); bad++; }   // fw 2.65
            reset();
        }
        // fw 2.17 (owner: detector only, no gauges): the old app's gauge feed is ignored and never opens a Dash page
        {
            reset(); page = Page::DETECT; picksSet = false; glist.n = 0; glist.complete = false;
            command((char*)"DASH4 4|TRANS,172,F,100,260,0|COOLANT,195,F,100,260,0|VOLTS,14.1,V,11,15,0|MPG,17.2,mpg,0,40,0");
            command((char*)"GLIST 1/1 rpm,RPM,rpm|speed,Speed,mph");
            if (page != Page::DETECT || glist.n != 0) { printf("FAIL fw 2.17: DASH/GLIST should be ignored (page %d, list %d)\n", (int)page, glist.n); bad++; }
            onSwipe(-80, 0); if (page != Page::DETECT) { printf("FAIL fw 2.17: a swipe opened another page\n"); bad++; }
            reset(); page = Page::DETECT;
        }
        printf(bad ? "REGRESSION: %d failing\n" : "REGRESSION: all pass\n", bad);
    }
    return 0;
}
