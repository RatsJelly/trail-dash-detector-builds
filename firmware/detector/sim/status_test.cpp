// fw 2.6: the V4 OLED status page text: rows fit 21 columns, units for "ago", phone state, empty history.
#include <stdio.h>
#include <string.h>
#include "v4/status.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static StatusIn base() { StatusIn s{}; s.fw = "2.6"; return s; }
static void status_waiting() {
    char o[6][22]; StatusIn s = base(); statusLines(s, o);
    CHECK(strcmp(o[0], "Dash Detector v2.6") == 0);
    CHECK(strcmp(o[1], "Phone: not connected") == 0); CHECK(strcmp(o[3], "Last: none") == 0);
    CHECK(o[4][0] == 0 && o[5][0] == 0);
}
static void status_linked_counts() {
    char o[6][22]; StatusIn s = base(); s.phone = true; s.total = 1234; s.alerts = 7; statusLines(s, o);
    CHECK(strcmp(o[1], "Phone: connected") == 0); CHECK(strcmp(o[2], "Heard 1234  Alerts 7") == 0);
}
static void status_truncates_long_detail() {
    char o[6][22]; memset(o, 'Z', sizeof o);
    StatusIn s = base(); s.lastKind = "AirTag with an extremely long name indeed"; s.lastAgoS = 5;
    s.lastDetail = "012345678901234567890123456789012345678901234567890123456789"; statusLines(s, o);
    CHECK(strlen(o[4]) == 21);
    for (int r = 0; r < 6; r++) CHECK(memchr(o[r], 0, 22) != nullptr);
    CHECK(strlen(o[3]) <= 21);
}
static void status_long_kind() {   // fw 2.39: a long app name drops "Last: " instead of being cut
    char o[6][22]; StatusIn s = base(); s.lastKind = "Possible card skimmer"; s.lastDetail = ""; statusLines(s, o);
    CHECK(strcmp(o[3], "Possible card skimmer") == 0);
    s.lastKind = "Wi-Fi camera"; statusLines(s, o); CHECK(strcmp(o[3], "Last: Wi-Fi camera") == 0);
}
static void status_signal_words() {   // fw 2.39 (owner): near/far words on the summary
    char o[6][22]; StatusIn s = base(); s.lastKind = "Wi-Fi camera"; s.lastDetail = ""; s.lastSignal = "Close"; s.lastAgoS = 5;
    statusLines(s, o); CHECK(strcmp(o[4], "Close") == 0); CHECK(strcmp(o[5], "5s ago") == 0);
    s.lastDetail = "owner not nearby"; statusLines(s, o); CHECK(strcmp(o[4], "owner not nearby") == 0); CHECK(strcmp(o[5], "Close, 5s ago") == 0);
    s.lastDetail = "Hikvision"; statusLines(s, o); CHECK(strcmp(o[4], "Close, Hikvision") == 0);
}
static void status_ago_units() {
    char o[6][22]; StatusIn s = base(); s.lastKind = "Tile"; s.lastDetail = "";
    s.lastAgoS = 59; statusLines(s, o); CHECK(strcmp(o[5], "59s ago") == 0);
    s.lastAgoS = 61; statusLines(s, o); CHECK(strcmp(o[5], "1m ago") == 0);
    s.lastAgoS = 7300; statusLines(s, o); CHECK(strcmp(o[5], "2h ago") == 0);
}
static void oled_saver() {   // fw 2.10: blank without anything new; wake on news (fw 2.48: after 3 min, was 10)
    OledSaver v; v.wake(0);
    CHECK(!v.blank(179999)); CHECK(v.blank(180000));
    v.wake(700000); CHECK(!v.blank(700000)); CHECK(!v.blank(879999)); CHECK(v.blank(880000));
    OledSaver w; w.wake(4294000000u); CHECK(!w.blank(4294000000u + 100000u)); CHECK(w.blank(4294000000u + 180000u));
    CHECK(!w.dim(4294000000u + 30000u) && w.dim(4294000000u + 60000u) && !w.dim(4294000000u + 180000u));   // fw 2.48: dim, then off   // millis wrap
    OledSaver x; x.wake(1000); CHECK(!x.blank(990));   // the phone task woke it a moment after the loop read the clock
}
static void status_mesh_row() {   // fw 2.7
    char o[6][22]; StatusIn s = base(); s.mesh = 1; s.meshNodes = 7; s.meshUnread = 2; statusLines(s, o);
    CHECK(strcmp(o[5], "Mesh: 7 nodes, 2 new") == 0);
    s.meshUnread = 0; statusLines(s, o); CHECK(strcmp(o[5], "Mesh: 7 nodes") == 0);
    s.mesh = 0; s.meshUnread = 0; statusLines(s, o); CHECK(strcmp(o[5], "Mesh: not connected") == 0);
    s.meshHint = 1; statusLines(s, o); CHECK(strcmp(o[5], "Mesh: connecting") == 0);   // fw 2.9: wiring hints
    s.meshHint = 2; statusLines(s, o); CHECK(strcmp(o[5], "Mesh: no data (wires)") == 0);
    s.meshHint = 3; statusLines(s, o); CHECK(strcmp(o[5], "Mesh: check mode/baud") == 0);
    s.meshHint = 4; statusLines(s, o); CHECK(strcmp(o[5], "Mesh: no config yet") == 0);
    for (int h = 0; h <= 4; h++) { s.meshHint = (uint8_t)h; statusLines(s, o); CHECK(strlen(o[5]) <= 21); }
    s = base(); s.lastKind = "Tile"; s.lastDetail = ""; s.lastAgoS = 59; statusLines(s, o); CHECK(strcmp(o[5], "59s ago") == 0);
}
// fw 2.17: PRG steps through pages: recent finds, LoRa, this detector
static void status_pages() {
    char o[6][22]; StatusIn s = base();
    statusLines(s, o, 1); CHECK(strcmp(o[0], "Heard nearby") == 0); CHECK(strcmp(o[1], "Nothing yet") == 0);
    s.recent[0] = "AirTag Fox 7 Close"; s.recent[2] = "Flock camera with a very long name here";
    statusLines(s, o, 1); CHECK(strcmp(o[1], "AirTag Fox 7 Close") == 0); CHECK(strlen(o[2]) == 21 && o[3][0] == 0);
    statusLines(s, o, 2); CHECK(strcmp(o[1], "Not on this board") == 0);
    s.lora = 1; s.loraMesh = 3; s.jam = true; statusLines(s, o, 2);
    CHECK(strcmp(o[1], "Meshtastic: 3") == 0); CHECK(strcmp(o[4], "900 MHz: jamming") == 0); CHECK(strcmp(o[5], "FPV drone link: none") == 0);
    s.id = "TD-1381"; s.upS = 3 * 3600 + 25 * 60; statusLines(s, o, 3);
    CHECK(strcmp(o[1], "TD-1381") == 0); CHECK(strcmp(o[3], "Up 3h 25m") == 0); CHECK(strcmp(o[5], "Hold 1 s: screen off") == 0);
    for (int pg = 0; pg < STATUS_PAGES; pg++) { statusLines(s, o, pg); for (int r = 0; r < 6; r++) CHECK(strlen(o[r]) <= 21); }
}
int main() {
    status_waiting(); status_linked_counts(); status_long_kind(); status_signal_words(); status_truncates_long_detail(); status_ago_units(); status_mesh_row(); oled_saver(); status_pages();
    printf("status_test: %s\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
