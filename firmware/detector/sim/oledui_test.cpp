// fw 2.55: the designed OLED pages: every page draws inside the screen with any input, the title bar is lit, the
// alerts tile lights only with alerts, long names are cut (never drawn past the edge), and the battery curve.
#include <stdio.h>
#include <string.h>
#include <Arduino.h>
uint32_t simMs = 0;
#include "v4/oled.h"
#include "v4/oledui.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static bool px(int x, int y) { return (oledBuffer()[(y >> 3) * 128 + x] >> (y & 7)) & 1; }
static void pages_draw_any_input() {
    const char* LONG = "An extremely long tracker name that goes on and on and on forever and ever";
    StatusIn s{}; s.fw = "2.55"; s.phone = true; s.total = 4000000000u; s.alerts = 99999; s.mesh = 1; s.meshNodes = 65535; s.meshUnread = 9;
    s.battPct = 100; s.lastKind = LONG; s.lastDetail = LONG; s.lastSignal = LONG; s.lastAgoS = 4000000000u; s.lastAlert = true;
    for (int i = 0; i < 5; i++) { s.recentName[i] = LONG; s.recentSig[i] = LONG; s.recentAlert[i] = i & 1; s.brief[i] = LONG; s.briefNear[i] = LONG; s.briefBars[i] = (int8_t)(i * 3 - 2); s.briefDur[i] = LONG; s.briefAt[i] = LONG; }
    s.id = LONG; s.upS = 4000000000u; s.lora = 1; s.loraMesh = s.loraCore = s.loraWan = 4000000000u; s.jam = s.fpv = true;
    for (int p = -1; p <= STATUS_PAGES; p++) { uiStatus(s, p); CHECK(px(13, 0) && px(127, 0)); }   // the bar spans past the icon strip (0.0.17b)
    StatusIn e{}; for (int p = 0; p < STATUS_PAGES; p++) uiStatus(e, p);   // all empty / null: no crash
    uiBoot(nullptr); uiBoot(LONG); uiSos(UiSos::ASK_SEND, nullptr); uiSos(UiSos::ACTIVE, LONG); uiNotice(LONG, LONG, LONG, LONG);
}
// fw 2.91 (owner: read-only messages on the OLED boards): the Messages page shows the two newest texts; written to
// out/oled_messages.pbm to look at
static void messages_page() {
    StatusIn s{}; s.fw = "2.91"; s.msgs = true; s.msgUnread = 2; s.msgN = 2;
    s.msgWho[0] = "Ridge Truck"; s.msgText[0] = "Gate is closed at the fork, taking the long way"; s.msgAgo[0] = "1 min";
    s.msgWho[1] = "Base Camp"; s.msgText[1] = "Made it to camp"; s.msgAgo[1] = "14 min";
    CHECK(statusPages(false, true) == 5 && statusKind(4, true) == 5 && statusKind(4, false) == 4 && statusKind(5, true) == 4);
    uiStatus(s, 4);
    int lit = 0; for (int x = 0; x < 128; x++) lit += px(x, 14);   // the first sender line is lit
    CHECK(lit > 90);
    FILE* f = fopen("out/oled_messages.pbm", "w");
    if (f) { fprintf(f, "P1\n128 64\n"); for (int y = 0; y < 64; y++) { for (int x = 0; x < 128; x++) fputc(px(x, y) ? '1' : '0', f); fputc('\n', f); } fclose(f); }
    StatusIn e{}; e.msgs = true; uiStatus(e, 4);   // none yet: no crash
    s.composing = true; s.draft = "On my way, about twenty minutes out from the fork"; s.toLabel = "#LongFast"; uiStatus(s, 4);   // fw 2.91: the Pager typing
    { FILE* g = fopen("out/oled_compose.pbm", "w"); if (g) { fprintf(g, "P1\n128 64\n"); for (int y = 0; y < 64; y++) { for (int x = 0; x < 128; x++) fputc(px(x, y) ? '1' : '0', g); fputc('\n', g); } fclose(g); } }
    e.composing = true; uiStatus(e, 4);   // typing with nothing set: no crash
}
static void alerts_tile_lights() {
    StatusIn s{}; s.fw = "2.55"; s.alerts = 0; uiStatus(s, 0); CHECK(!px(90, 25));
    s.alerts = 3; uiStatus(s, 0); CHECK(px(90, 25));
}
// fw 2.60 (owner): four finds on the front page, one line each, nothing drawn below the screen
static void front_page_rows() {
    StatusIn s{}; s.fw = "2.60"; s.total = 6; s.alerts = 5;
    const char* n[5] = { "Google tag", "Apple tag", "Tile", "Drone", "Camera" };
    const char* d[5] = { "Far", "Close", "Near", "Far", "Close" };
    for (int i = 0; i < 5; i++) { s.brief[i] = n[i]; s.briefNear[i] = d[i]; s.briefBars[i] = (int8_t)(i % 5); }
    uiStatus(s, 0);
    int rows = 0; for (int y : { 29, 38, 47, 56 }) { bool on = false; for (int x = 10; x < 70; x++) for (int dy = 0; dy < 7; dy++) on |= px(x, y + dy); rows += on; }
    CHECK(rows == 4);
}
static void title_fits_or_shortens() {
    StatusIn s{}; s.fw = "2.55"; uiStatus(s, 0);   // no icons: the full title, its letters dark on the bar
    int dark = 0; for (int x = 2; x < 80; x++) for (int y = 2; y < 9; y++) dark += !px(x, y);
    CHECK(dark > 60);
}
static void batt_curve() {
    // fw 2.56 (Detector Gemini 45): the app's table, value for value
    CHECK(uiBattPct(0) == -1); CHECK(uiBattPct(2499) == -1); CHECK(uiBattPct(3200) == 0); CHECK(uiBattPct(4200) == 100);
    CHECK(uiBattPct(4300) == 100); CHECK(uiBattPct(3750) == 40); CHECK(uiBattPct(3800) == 50); CHECK(uiBattPct(3900) == 70);
    CHECK(uiBattPct(3550) == 15);
}
// 0.0.17b (owner, Dec 4 10:19-10:57 AM): the strip and menu screens draw with any input, and are written to out/ to look at
static void shot(const char* name) {
    char path[64]; snprintf(path, sizeof path, "out/v4_%s.pbm", name);
    FILE* f = fopen(path, "w"); if (!f) return;
    fprintf(f, "P1\n128 64\n"); for (int y = 0; y < 64; y++) { for (int x = 0; x < 128; x++) fputc(px(x, y) ? '1' : '0', f); fputc('\n', f); } fclose(f);
}
static void menu_screens() {
    StatusIn s{}; s.fw = "0.0.17b"; s.phone = true; s.battPct = 82; s.total = 36; s.alerts = 1; s.id = "TD-1381"; s.upS = 5400; s.name = "On me";
    s.lora = 1; s.loraMesh = 12; s.loraCore = 3; s.fpv = false; s.msgs = true;
    static const char* K[8] = { "AirTag", "Google tag", "AirTag", "Router", "Google tag", "Tile", "SmartTag", "Drone" };
    static const char* N[8] = { "AirTag Orange Jay", "Google Black Zebra", "AirTag Black Raven", "Fleet router FC14", "Google Teal Lark", "Tile Red Fox", "SmartTag Blue Owl", "DJI Mini 4" };
    static const int8_t B[8] = { 1, 3, 1, 0, 4, 2, 1, 2 };
    for (int i = 0; i < 8; i++) { s.nearKind[i] = K[i]; s.nearName[i] = N[i]; s.nearBars[i] = B[i]; s.nearSig[i] = B[i] == 4 ? "Very close" : B[i] == 3 ? "Close" : B[i] == 2 ? "Nearby" : "Far";
        s.nearDur[i] = "12m"; s.nearHits[i] = 40; s.nearWarn[i] = i == 0 || i == 7; }
    s.nearN = 8; s.nearAt[0] = "10:41a";
    s.msgN = 3; s.msgUnread = 1; s.msgWho[0] = "Ridge Truck"; s.msgAgo[0] = "2m"; s.msgNew[0] = true;
    s.msgText[0] = "Amazing that you can do this without cellphone service! New user here!";
    s.msgWho[1] = "Base Camp"; s.msgAgo[1] = "31m"; s.msgText[1] = "Made it to camp"; s.msgWho[2] = "Meshtastic 9f20"; s.msgAgo[2] = "1h"; s.msgText[2] = "Anyone on the summit?";
    uiStatus(s, 0); shot("front"); uiStatus(s, 1); shot("nearby"); uiStatus(s, 2); shot("lora"); uiStatus(s, 4); shot("messages");
    uiMenuStop(s, 0, false, true); shot("menustop"); uiMenuStop(s, 4, false, true); shot("menustop_forget"); uiForgetAsk(); shot("forget_ask"); uiPowerPage(s, 1); shot("power");
    uiMenu(0, true, false); shot("menu"); for (int i = -3; i < 9; i++) uiMenu(i, i & 1, i & 2);
    uiControlsToast(); shot("controls"); uiNoPhone(); shot("nophone"); uiSosAsk(); shot("sos");
    uiPairing(105, "482913", "TD-1381"); shot("pairing"); uiPairing(-5, nullptr);
    { StatusIn sc{}; sc.scan = 3; sc.nfcAgoS = -1; sc.irAgoS = -1; char nm[16];   // 0.0.33b: the NFC & IR page on every page index
      for (int pg = 0; pg <= STATUS_PAGES; pg++) { uiStatus(sc, pg); snprintf(nm, sizeof nm, "scan_p%d", pg); shot(nm); } }
    uiNearList(s, 0); shot("nearlist"); uiNearList(s, 6); shot("nearlist2"); uiNearDetail(s, 0); shot("neardetail"); uiNearDetail(s, 4); shot("neardetail2");
    uiMsgList(s, 0); shot("msglist"); uiMsgOpen(s, 0, 0); shot("msgopen"); uiMsgOpen(s, 0, 4); shot("msgopen2");
    for (int i = -2; i < 12; i++) { uiNearList(s, i); uiNearDetail(s, i); uiMsgList(s, i); uiMsgOpen(s, i, i); }   // out of range: no crash
    StatusIn e{}; uiNearList(e, 0); uiNearDetail(e, 0); uiMsgList(e, 0); uiMsgOpen(e, 0, 0); uiMenuStop(e, 9, false, false, false); uiPowerPage(e, 0);   // all empty
    uiSetKnob(true); uiControlsToast(); shot("controls_knob"); uiSetKnob(false);
}
int main() {
    menu_screens();
    pages_draw_any_input(); messages_page(); alerts_tile_lights(); front_page_rows(); title_fits_or_shortens(); batt_curve();
    printf("oledui_test: %s\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
