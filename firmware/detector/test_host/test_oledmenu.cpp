// 0.0.17b: the one-button screen menu (src/core/oledmenu.h). 0.0.19b (owner 2:53-2:59 PM): Tap = Next, Tap x2 = Back,
// Hold 1 s = Select; Power is Screen off, Restart, Power off; Next past the last line goes on to the next strip stop.
#include <stdio.h>
#include "../src/core/oledmenu.h"
using namespace omenu;
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }

int main() {
    Ctx c; c.pages = 5; c.msgs = true; c.nearN = 7; c.msgN = 3; c.msgLines[0] = 9; c.msgLines[1] = 2; c.msgLines[2] = 1; c.claimed = false;
    Nav v;
    check(Nav::stops(c) == 6 && Nav::menuStop(c) == 4 && Nav::powerStop(c) == 5, "Front, Nearby, LoRa, Messages, Menu, Power");
    check(Nav::pageOf(0, c) == 0 && Nav::pageOf(2, c) == 2 && Nav::pageOf(3, c) == 4 && Nav::pageOf(4, c) == -1, "About has no stop");
    // power-on: controls box, then "No phone paired" (owner 10:49 AM), each only gone with Select
    check(v.scr == Scr::CONTROLS, "controls first");
    v.key(Key::NEXT, c, 1); v.key(Key::BACK, c, 2); check(v.scr == Scr::CONTROLS, "only OK closes the controls");
    v.key(Key::SELECT, c, 3); check(v.scr == Scr::NOPHONE, "then no phone paired");
    check(v.sel == 1, "Pair now is lit first");
    v.key(Key::NEXT, c, 4); check(v.scr == Scr::NOPHONE && v.sel == 0, "tap moves to Ok");
    v.key(Key::NEXT, c, 4); check(v.sel == 1, "and back to Pair now");
    { Nav p = v; check(p.key(Key::SELECT, c, 5) == Act::PAIR_OPEN && p.scr == Scr::PAIRING, "Pair now opens pairing"); }
    v.key(Key::NEXT, c, 4);
    v.key(Key::SELECT, c, 5); check(v.scr == Scr::PAGES && v.stop == 0, "then the front page");
    { Nav p; Ctx k = c; k.claimed = true; p.key(Key::SELECT, k, 1); check(p.scr == Scr::PAGES, "paired: straight to the pages"); }
    // the strip
    v.key(Key::NEXT, c, 6); check(v.stop == 1, "tap: next");
    v.key(Key::BACK, c, 7); check(v.stop == 0, "tap x2: back");
    v.key(Key::BACK, c, 8); check(v.stop == 0, "back on the front page stays");
    v.key(Key::PREV, c, 9); check(v.stop == 5 && v.sel == P_POWER_OFF, "knob back from Front: Power, Power off lit");
    v.key(Key::PREV, c, 10); v.key(Key::PREV, c, 10); check(v.stop == 5 && v.sel == P_SCREEN_OFF, "then up to Screen off");
    v.key(Key::PREV, c, 11); check(v.stop == 4, "then Menu");
    // Power (owner 2:59 PM): 1. Screen off 2. Restart 3. Power off
    v.key(Key::NEXT, c, 12); check(v.stop == 5 && v.sel == P_SCREEN_OFF, "Power: Screen off lit first");
    check(v.key(Key::SELECT, c, 13) == Act::SCREEN_OFF, "hold 1 s: screen off");
    v.key(Key::NEXT, c, 14); check(v.sel == P_RESTART && v.key(Key::SELECT, c, 15) == Act::RESTART, "tap: Restart");
    v.key(Key::NEXT, c, 16); check(v.sel == P_POWER_OFF && v.key(Key::SELECT, c, 17) == Act::POWER_OFF, "tap: Power off");
    v.key(Key::NEXT, c, 18); check(v.stop == 0, "tap past Power off: the front page");
    { Nav b = v; b.toPage(5); b.key(Key::BACK, c, 18); check(b.stop == 4, "tap x2 on Power: Menu"); }
    // 0.0.31b (owner 1:00 PM): the Menu stop is the menu; Next walks its items, then on to Power; Forget phone under Pair
    const int M = Nav::menuStop(c);
    v.key(Key::SELECT, c, 19); check(v.scr == Scr::PAGES && v.stop == M && v.sel == M_SOS, "hold 1 s on Front: the Menu stop, SOS lit");
    v.key(Key::NEXT, c, 20); check(v.key(Key::SELECT, c, 21) == Act::CAMP && v.stop == M && v.sel == M_CAMP, "camp watch toggles, menu stays");
    v.key(Key::NEXT, c, 22); check(v.key(Key::SELECT, c, 23) == Act::FLEET_POS, "fleet position toggles");
    v.key(Key::NEXT, c, 24); check(v.key(Key::SELECT, c, 25) == Act::PAIR_OPEN && v.scr == Scr::PAIRING, "pair a phone opens the window");
    v.key(Key::NEXT, c, 26); v.key(Key::SELECT, c, 26); check(v.scr == Scr::PAIRING, "tap or hold leave it open");
    check(v.key(Key::BACK, c, 27) == Act::PAIR_CLOSE && v.scr == Scr::PAGES && v.stop == M && v.sel == M_PAIR, "tap x2 stops it");
    v.key(Key::SELECT, c, 28); v.pairEnded(true, c); check(v.scr == Scr::PAGES && v.stop == 0, "paired: front page");
    { Nav b; b.scr = Scr::PAIRING; b.pairEnded(false, c); check(b.scr == Scr::PAGES && b.stop == M && b.sel == M_PAIR, "window ran out: back on Pair a phone"); }
    v.toPage(M - 1); v.key(Key::NEXT, c, 29); check(v.scr == Scr::PAGES && v.stop == M && v.sel == M_SOS, "tap onto the Menu stop: SOS lit, no hold to open");
    for (int i = 0; i < 4; i++) v.key(Key::NEXT, c, 30);
    check(v.stop == M && v.sel == M_FORGET, "down to Forget phone");
    v.key(Key::NEXT, c, 31); check(v.scr == Scr::PAGES && v.stop == M + 1 && v.sel == 0, "past Forget phone: on to Power");
    v.key(Key::PREV, c, 32); check(v.stop == M && v.sel == M_FORGET, "knob back from Power: Forget phone lit");
    v.toPage(M); v.key(Key::PREV, c, 32); check(v.stop == M - 1, "knob back past SOS: the stop before");
    v.toPage(M); v.key(Key::BACK, c, 34); check(v.scr == Scr::PAGES && v.stop == M - 1, "tap x2 on the menu: the stop before");
    // Forget phone: asks, then "No phone paired yet"
    { Ctx k = c; k.claimed = true; Nav f; f.toMenu(k, M_FORGET);
      check(f.key(Key::SELECT, k, 34) == Act::NONE && f.scr == Scr::FORGET_ASK, "forget asks first");
      f.key(Key::NEXT, k, 34); check(f.scr == Scr::PAGES && f.stop == M && f.sel == M_FORGET, "tap: keep it");
      f.key(Key::SELECT, k, 34); check(f.key(Key::SELECT, k, 34) == Act::FORGET && f.scr == Scr::NOPHONE && f.sel == 1, "hold: forgotten, then No phone paired yet");
      k.claimed = false; f.key(Key::SELECT, k, 34); check(f.scr == Scr::PAIRING, "Pair now from there"); }
    { Ctx u = c; u.claimed = false; Nav b; b.toMenu(u, M_FORGET); b.key(Key::SELECT, u, 1); check(b.scr == Scr::NOPHONE, "no phone paired: straight to No phone paired yet"); }
    { Nav b; b.scr = Scr::MENU; b.sel = M_PAIR; b.clamp(c); check(b.scr == Scr::PAGES && b.stop == M && b.sel == M_PAIR, "old menu screen maps to the Menu stop"); }
    // SOS: a question first
    v.toMenu(c, M_SOS); check(v.key(Key::SELECT, c, 36) == Act::NONE && v.scr == Scr::SOS_ASK, "SOS asks");
    v.key(Key::NEXT, c, 37); check(v.scr == Scr::SOS_ASK, "tap doesn't send or leave");
    v.key(Key::BACK, c, 38); check(v.scr == Scr::PAGES && v.stop == M && v.sel == M_SOS, "tap x2: back to the menu");
    v.key(Key::SELECT, c, 39); check(v.key(Key::SELECT, c, 40) == Act::SOS && v.scr == Scr::PAGES, "hold 1 s: send");
    // Nearby: into the list, two screens, detail, past the last on to LoRa
    v.toPage(1); v.key(Key::SELECT, c, 41); check(v.scr == Scr::NEAR_LIST && v.sel == 0, "Nearby: pick a find");
    for (int i = 0; i < 6; i++) { v.key(Key::NEXT, c, 42); }
    check(v.sel == 6, "past the fifth: the second screen");
    { Nav b = v; b.key(Key::NEXT, c, 43); check(b.scr == Scr::PAGES && b.stop == 2, "past the last find: on to LoRa"); }
    { Nav b = v; b.sel = 0; b.key(Key::PREV, c, 43); check(b.sel == 6, "knob back wraps in the list"); }
    v.sel = 1; v.key(Key::SELECT, c, 44); check(v.scr == Scr::NEAR_DETAIL && v.item == 1, "opens it");
    v.key(Key::NEXT, c, 45); check(v.item == 2, "next find");
    { Nav b = v; b.item = 6; b.key(Key::NEXT, c, 45); check(b.scr == Scr::PAGES && b.stop == 2, "past the last detail: on to LoRa"); }
    v.key(Key::BACK, c, 46); check(v.scr == Scr::NEAR_LIST && v.sel == 2, "back to the list on it");
    v.key(Key::BACK, c, 47); check(v.scr == Scr::PAGES && v.stop == 1, "back to the page");
    { Ctx e = c; e.nearN = 0; Nav p; p.toPage(1); p.key(Key::SELECT, e, 1); check(p.scr == Scr::PAGES && p.stop == Nav::menuStop(e), "nothing near: the menu"); }
    // a find drops out while it's open
    v.key(Key::SELECT, c, 48); v.sel = 6; v.key(Key::SELECT, c, 49); { Ctx s = c; s.nearN = 3; v.clamp(s); check(v.item == 2, "stays in range"); s.nearN = 0; v.clamp(s); check(v.scr == Scr::PAGES && v.stop == 1, "none left: the page"); }
    // Messages
    v.toPage(3); v.key(Key::SELECT, c, 50); check(v.scr == Scr::MSG_LIST, "Messages: pick a text");
    { Nav b = v; b.key(Key::NEXT, c, 50); b.key(Key::NEXT, c, 50); b.key(Key::NEXT, c, 50); check(b.scr == Scr::PAGES && b.stop == 4, "past the last text: on to Menu"); }
    v.key(Key::SELECT, c, 51); check(v.scr == Scr::MSG_OPEN && v.item == 0 && v.skip == 0, "open");
    v.key(Key::NEXT, c, 52); check(v.skip == 4, "tap: more");
    v.key(Key::NEXT, c, 53); check(v.skip == 8, "more");
    v.key(Key::PREV, c, 54); check(v.skip == 4, "knob back: up");
    { Nav b = v; b.key(Key::NEXT, c, 55); b.key(Key::NEXT, c, 55); check(b.scr == Scr::MSG_OPEN && b.item == 1 && b.skip == 0, "then the next text");
      b.key(Key::NEXT, c, 55); check(b.item == 2, "and the next"); b.key(Key::NEXT, c, 55); check(b.scr == Scr::PAGES && b.stop == 4, "past the last: on to Menu"); }
    v.key(Key::BACK, c, 56); check(v.scr == Scr::MSG_LIST, "tap x2: the list");
    v.key(Key::BACK, c, 57); check(v.scr == Scr::PAGES && v.stop == 3, "tap x2: the page");
    // idle
    v.key(Key::SELECT, c, 1000); v.idle(60000); check(v.scr == Scr::MSG_LIST, "1 min: still picking");
    v.idle(121001); check(v.scr == Scr::PAGES && v.stop == 0, "2 min: front page");
    { Nav p; p.idle(500000); check(p.scr == Scr::CONTROLS, "the controls box waits for OK"); }
    // no messages page, scan page
    { Ctx s; s.pages = 5; s.msgs = false; check(Nav::pageOf(3, s) == 4 && !Nav::isMsgs(3, s), "Scan page"); }
    // with a Scan page after Messages, a list's next stop is Scan
    { Ctx s = c; s.pages = 6; Nav p; p.toPage(3); p.key(Key::SELECT, s, 1); p.sel = 2; p.key(Key::NEXT, s, 1); check(p.scr == Scr::PAGES && p.stop == 4, "Messages, then Scan"); }
    check(wrapLines("Amazing that you can do this without cellphone service! New user here!", 18) == 5, "wraps at spaces");
    check(wrapLines("", 18) == 0 && wrapLines(nullptr, 18) == 0 && wrapLines("abcdefghijklmnopqrstuvwxyzabcdefghijklmno", 18) == 3, "empty, and no spaces");
    printf("oledmenu tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
