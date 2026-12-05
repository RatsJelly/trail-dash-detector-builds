// fw 2.7: automatic mesh alerts (src/v4/meshalert.*): which detections post, the text, and the rate limits.
#include <stdio.h>
#include <string.h>
#include "v4/meshalert.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static const uint32_t MIN = 60000;
static char o[220]; static const char* k;
static MeshAlert on() { MeshAlert a; a.cfg.on = true; return a; }
static void alerts_off_by_default() { MeshAlert a; CHECK(!a.fromLine("TDD1,new,POLICE,aa:bb:cc:dd:ee:01,-60,6,WatchGuard", 1000, o, sizeof o, &k)); }
static void police_text_with_pos() {
    MeshAlert a = on(); a.setPosition(34.12346, -116.56789, 1000);
    CHECK(a.fromLine("TDD1,new,POLICE,aa:bb:cc:dd:ee:01,-60,6,WatchGuard", 2000, o, sizeof o, &k));
    CHECK(!strcmp(o, "Trail Dash: police gear nearby (WatchGuard) @ 34.1235,-116.5679")); CHECK(!strcmp(k, "police"));
}
static void pos_expires() {
    MeshAlert a = on(); a.setPosition(34.1, -116.5, 0);
    CHECK(a.fromLine("TDD1,seen,AXON,aa:bb:cc:dd:ee:02,-60,6,Axon", 10 * MIN + 1, o, sizeof o, &k)); CHECK(!strstr(o, " @ "));
}
static void known_ignored() { MeshAlert a = on(); CHECK(!a.fromLine("TDD1,known,AIRTAG,aa:bb:cc:dd:ee:03,-60,0,AirTag", 1000, o, sizeof o, &k)); }
static void camera_never() {
    MeshAlert a = on();
    CHECK(!a.fromLine("TDD1,new,CAMERA,aa:bb:cc:dd:ee:04,-60,6,V380", 1000, o, sizeof o, &k));
    CHECK(!a.fromLine("TDD1,new,FLOCK,aa:bb:cc:dd:ee:05,-60,6,Flock", 1000, o, sizeof o, &k));
    CHECK(!a.fromLine("TDD1,mesh,alert,police,Trail Dash: x", 1000, o, sizeof o, &k));
}
static void per_key_15min() {
    MeshAlert a = on(); const char* l = "TDD1,seen,POLICE,aa:bb:cc:dd:ee:06,-60,6,WatchGuard";
    CHECK(a.fromLine(l, 0, o, sizeof o, &k)); CHECK(!a.fromLine(l, 14 * MIN, o, sizeof o, &k)); CHECK(a.fromLine(l, 15 * MIN, o, sizeof o, &k));
}
static void alert_global_limit() {
    MeshAlert a = on(); int ok = 0; char l[80];
    for (int i = 0; i < 6; i++) { snprintf(l, sizeof l, "TDD1,new,POLICE,aa:bb:cc:dd:ee:%02x,-60,6,WatchGuard", 0x10 + i); if (a.fromLine(l, 1000 + i * 1000, o, sizeof o, &k)) ok++; }
    CHECK(ok == 4);
    CHECK(!a.fromLine("TDD1,new,POLICE,aa:bb:cc:dd:ee:30,-60,6,WatchGuard", 10 * MIN + 999, o, sizeof o, &k));
    CHECK(a.fromLine("TDD1,new,POLICE,aa:bb:cc:dd:ee:31,-60,6,WatchGuard", 10 * MIN + 1000, o, sizeof o, &k));
}
static void events_text() {
    MeshAlert a = on();
    CHECK(a.fromLine("TDD1,deauth,40,6", 0, o, sizeof o, &k)); CHECK(!strcmp(o, "Trail Dash: Wi-Fi deauth flood (ch 6)")); CHECK(!strcmp(k, "attack"));
    CHECK(a.fromLine("TDD1,beaconflood,300,11", 0, o, sizeof o, &k)); CHECK(!strcmp(o, "Trail Dash: beacon flood (ch 11)"));
    CHECK(a.fromLine("TDD1,blespam,25,-50", 0, o, sizeof o, &k)); CHECK(!strcmp(o, "Trail Dash: Bluetooth spam (25 fake devices)"));
    CHECK(a.fromLine("TDD1,quiet,1,2,40,3,50", 0, o, sizeof o, &k)); CHECK(!strcmp(o, "Trail Dash: radios went quiet, possible jamming"));
    MeshAlert b = on();
    CHECK(!b.fromLine("TDD1,quiet,0", 0, o, sizeof o, &k));
    CHECK(b.fromLine("TDD1,new,ROGUE_AP,aa:bb:cc:dd:ee:40,-60,6,open copy: Home", 0, o, sizeof o, &k)); CHECK(!strcmp(o, "Trail Dash: rogue hotspot (open copy: Home)"));
    CHECK(b.fromLine("TDD1,new,WIFI_ATTACK,aa:bb:cc:dd:ee:41,-60,6,Flipper Zero", 0, o, sizeof o, &k)); CHECK(!strcmp(o, "Trail Dash: Wi-Fi attack (Flipper Zero)"));
}
static void tracker_following_rule() {
    MeshAlert a = on();
    TrackSnap t{"AirTag Fox 7", "aa:bb:cc:dd:ee:50", false, 0, 20 * MIN};
    CHECK(a.fromTracker(t, 20 * MIN, o, sizeof o)); CHECK(!strcmp(o, "Trail Dash: AirTag Fox 7 following 20 min"));
    MeshAlert b = on();
    TrackSnap s{"AirTag Owl 1", "aa:bb:cc:dd:ee:51", false, 0, 17 * MIN}; CHECK(!b.fromTracker(s, 20 * MIN, o, sizeof o));
    TrackSnap kn{"AirTag Elk 2", "aa:bb:cc:dd:ee:52", true, 0, 20 * MIN}; CHECK(!b.fromTracker(kn, 20 * MIN, o, sizeof o));
    TrackSnap y{"Tile Elk 3", "aa:bb:cc:dd:ee:53", false, 0, 19 * MIN}; CHECK(!b.fromTracker(y, 19 * MIN, o, sizeof o));
    MeshAlert c; TrackSnap z{"Tile Elk 4", "aa:bb:cc:dd:ee:54", false, 0, 25 * MIN}; CHECK(!c.fromTracker(z, 25 * MIN, o, sizeof o));   // off
}
static void kind_switch() {
    MeshAlert a = on(); a.cfg.attack = false;
    CHECK(!a.fromLine("TDD1,deauth,40,6", 0, o, sizeof o, &k));
    CHECK(!a.fromLine("TDD1,new,ROGUE_AP,aa:bb:cc:dd:ee:60,-60,6,x", 0, o, sizeof o, &k));
    CHECK(a.fromLine("TDD1,new,POLICE,aa:bb:cc:dd:ee:61,-60,6,WatchGuard", 0, o, sizeof o, &k));
    a.cfg.tracker = false; TrackSnap t{"AirTag Fox 7", "aa:bb:cc:dd:ee:62", false, 0, 30 * MIN}; CHECK(!a.fromTracker(t, 30 * MIN, o, sizeof o));
}
static void small_buffer() {   // never writes past cap, always terminated
    MeshAlert a = on(); char s[12]; memset(s, 'Z', sizeof s);
    CHECK(a.fromLine("TDD1,new,POLICE,aa:bb:cc:dd:ee:70,-60,6,WatchGuard", 0, s, sizeof s, &k)); CHECK(memchr(s, 0, sizeof s) != nullptr);
}
int main() {
    alerts_off_by_default(); police_text_with_pos(); pos_expires(); known_ignored(); camera_never(); per_key_15min();
    alert_global_limit(); events_text(); tracker_following_rule(); kind_switch(); small_buffer();
    printf("meshalert_test: %s\n", fails ? "FAIL" : "ok"); return fails ? 1 : 0;
}
