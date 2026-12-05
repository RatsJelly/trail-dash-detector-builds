// 0.0.17b (owner, Dec 4 2026 10:19-10:57 AM: the V4 screen redesign, "build that, transfer that menu style to the
// LilyGO T-Embed, offer the same menu items on the Heltec V4 touch kit"): where the one-button screen is, and what a
// key does there. The OLED boards' pages are stops on a strip down the left (Front, Nearby, LoRa, [Messages], [Scan],
// Menu, Power; the old About page is on Front now). Tap = Next, Tap x2 = Select, Hold 1 s = Back (core/button.h
// TapKey); a knob turns Next / Back and its press is Select. Pure: no hardware, no drawing (v4/oledui.cpp draws it),
// tested on the host (test_host/test_oledmenu.cpp).
#pragma once
#include <stdint.h>
#include <string.h>

namespace omenu {

enum class Key : uint8_t { NEXT, PREV, SELECT, BACK };
enum class Scr : uint8_t { CONTROLS, NOPHONE, PAGES, MENU, SOS_ASK, PAIRING, NEAR_LIST, NEAR_DETAIL, MSG_LIST, MSG_OPEN, FORGET_ASK };
/** What the detector must do after a key (the screen itself changes in Nav). */
enum class Act : uint8_t { NONE, SOS, CAMP, FLEET_POS, PAIR_OPEN, PAIR_CLOSE, POWER_OFF, RESTART, SCREEN_OFF, FORGET };

// 0.0.31b (owner Dec 5 1:00 PM: "for the menu, remove the hold 1 second to open and have the next button just cycle
// through those items until the next screen. Instead of hold 1s to open, put a forget phone under the pair a phone"):
// the Menu stop is the menu itself; Back is gone (Tap x2 is Back)
constexpr int MENU_ITEMS = 5;   // SOS, Camp watch, Fleet position, Pair a phone, Forget phone
enum MenuItem : uint8_t { M_SOS, M_CAMP, M_FLEETPOS, M_PAIR, M_FORGET };
constexpr int NEAR_MAX = 10;    // two screens of five (owner 10:51 AM)
constexpr int NEAR_PER = 5;
constexpr int MSG_MAX = 8;
constexpr int MSG_LINES = 4;    // an opened text: four lines a screen, "Tap: more"
constexpr int MSG_PER = 18;     // characters a line beside the strip
constexpr int POWER_ITEMS = 3;  // 0.0.19b (owner 2:59 PM): 1. Screen off 2. Restart 3. Power off
enum PowerItem : uint8_t { P_SCREEN_OFF, P_RESTART, P_POWER_OFF };

/** How many lines [t] wraps to at [per] characters (at spaces where it can). Shared with the drawing. */
inline int wrapLines(const char* t, int per) {
    if (!t || per < 1) return 0;
    int lines = 0;
    while (*t) {
        int n = (int)strlen(t);
        if (n > per) { n = per; while (n > 0 && t[n] != ' ') n--; if (n == 0) n = per; }
        t += n; while (*t == ' ') t++;
        lines++;
    }
    return lines;
}

/** The pages there are: [pages] from statusPages(); page 3 (About) has no stop of its own. */
struct Ctx {
    int pages = 4;        // statusPages(scan, msgs)
    bool msgs = false;    // a Messages page (statusKind 5 at page 4)
    int nearN = 0;        // finds on Nearby (up to NEAR_MAX)
    int msgN = 0;         // texts kept (up to MSG_MAX)
    int msgLines[MSG_MAX] = {};   // each text's wrapped lines
    bool claimed = true;  // a phone is paired
};

struct Nav {
    Scr scr = Scr::CONTROLS;   // power-on: the controls box first (owner 10:49 AM), then "No phone paired" if none
    int stop = 0;              // on the strip
    int sel = 0;               // the lit line (menu, power, a list)
    int item = 0;              // the open find or text
    int skip = 0;              // an open text's first line shown
    uint32_t keyAt = 0;

    static int stops(const Ctx& c) { return c.pages + 1; }       // the pages less About, then Menu and Power
    static int menuStop(const Ctx& c) { return c.pages - 1; }
    static int powerStop(const Ctx& c) { return c.pages; }
    /** The status page (uiStatus) a page stop shows; -1 for Menu and Power. */
    static int pageOf(int stop, const Ctx& c) { return stop >= c.pages - 1 ? -1 : stop < 3 ? stop : stop + 1; }
    static int stopOf(int page) { return page < 3 ? page : page == 3 ? 0 : page - 1; }
    static bool isNear(int stop, const Ctx& c) { return pageOf(stop, c) == 1; }
    static bool isMsgs(int stop, const Ctx& c) { return c.msgs && pageOf(stop, c) == 4; }

    void toPage(int s) { scr = Scr::PAGES; stop = s; sel = 0; }
    /** Keeps the lines in range when finds or texts come and go. */
    void clamp(const Ctx& c) {
        if (stop < 0 || stop >= stops(c)) stop = 0;
        if (scr == Scr::NEAR_LIST || scr == Scr::NEAR_DETAIL) {
            if (c.nearN <= 0) { toPage(stopOf(1)); return; }
            if (sel >= c.nearN) sel = c.nearN - 1;
            if (item >= c.nearN) item = c.nearN - 1;
        }
        if (scr == Scr::MSG_LIST || scr == Scr::MSG_OPEN) {
            if (c.msgN <= 0) { toPage(stop); return; }
            if (sel >= c.msgN) sel = c.msgN - 1;
            if (item >= c.msgN) { item = c.msgN - 1; skip = 0; }
        }
        if (scr == Scr::MENU) { scr = Scr::PAGES; stop = menuStop(c); }   // 0.0.31b: the menu is the Menu stop now
        if (scr == Scr::PAGES && stop == menuStop(c) && (sel < 0 || sel >= MENU_ITEMS)) sel = 0;
    }
    /** Power-on boxes done: the pages (or "No phone paired" first). */
    void boxesDone(const Ctx& c) { if (scr == Scr::CONTROLS && !c.claimed) { scr = Scr::NOPHONE; sel = 1; } else toPage(0); }   // 0.0.21b: Pair now lit
    /** A phone paired, or the window ran out, while "Pair a phone" was up. */
    void pairEnded(bool paired, const Ctx& c) { if (scr == Scr::PAIRING) { if (paired) toPage(0); else toMenu(c, M_PAIR); } }
    /** 0.0.31b: the Menu stop with [item] lit. */
    void toMenu(const Ctx& c, int item) { toPage(menuStop(c)); sel = item; }
    /** Nothing pressed for 2 min: a list, the menu or a question goes back to the front page. */
    void idle(uint32_t now) {
        if (now - keyAt < 120000) return;
        if (scr == Scr::PAGES || scr == Scr::CONTROLS || scr == Scr::NOPHONE || scr == Scr::PAIRING) { if (scr == Scr::PAGES && stop) toPage(0); return; }
        toPage(0);
    }

    // 0.0.19b (owner 2:53 PM): Tap = Next, Tap x2 = Back, Hold 1 s = Select (core/button.h); 2:54 PM: "if they click
    // next on the last item in the menu, it should progress to the next Left menu item": Next past the last line of
    // the menu, a list or the Power stop goes on to the next stop on the strip
    Act key(Key k, const Ctx& c, uint32_t now) {
        keyAt = now;
        clamp(c);
        const int n = stops(c);
        switch (scr) {
            case Scr::CONTROLS:
                if (k == Key::SELECT) boxesDone(c);   // owner 10:33 AM: "user must select okay to dismiss"
                return Act::NONE;
            case Scr::NOPHONE:   // 0.0.21b (owner 6:04-6:05 PM: "an ok to dismiss and a pair now button", "Ok and Pair now")
                if (k == Key::NEXT) { sel = sel ? 0 : 1; return Act::NONE; }
                if (k == Key::SELECT && sel == 1) { scr = Scr::PAIRING; return Act::PAIR_OPEN; }
                toPage(0);   // Ok, or Back
                return Act::NONE;
            case Scr::PAGES:
                if (stop == powerStop(c)) {   // Screen off / Restart / Power off: Next walks them, then on to the front page
                    if (k == Key::NEXT) { if (sel < POWER_ITEMS - 1) sel++; else toPage(0); return Act::NONE; }
                    if (k == Key::PREV) { if (sel > 0) sel--; else toMenu(c, MENU_ITEMS - 1); return Act::NONE; }   // 0.0.31b: onto Forget phone
                    if (k == Key::SELECT) return sel == P_SCREEN_OFF ? Act::SCREEN_OFF : sel == P_RESTART ? Act::RESTART : Act::POWER_OFF;
                    toPage(n - 2); return Act::NONE;   // Back
                }
                if (stop == menuStop(c)) {   // 0.0.31b: Next walks the menu's items, then on to the Power stop
                    if (k == Key::NEXT) { if (sel < MENU_ITEMS - 1) sel++; else toPage(powerStop(c)); return Act::NONE; }
                    if (k == Key::PREV) { if (sel > 0) sel--; else toPage(stop - 1); return Act::NONE; }
                    if (k == Key::BACK) { toPage(stop - 1); return Act::NONE; }
                    switch (sel) {
                        case M_SOS: scr = Scr::SOS_ASK; return Act::NONE;
                        case M_CAMP: return Act::CAMP;
                        case M_FLEETPOS: return Act::FLEET_POS;
                        case M_PAIR: scr = Scr::PAIRING; return Act::PAIR_OPEN;
                        default:   // Forget phone: asks first; with no phone paired, the "No phone paired yet" screen
                            if (c.claimed) scr = Scr::FORGET_ASK; else { scr = Scr::NOPHONE; sel = 1; }
                            return Act::NONE;
                    }
                }
                if (k == Key::NEXT) { toPage((stop + 1) % n); return Act::NONE; }
                if (k == Key::PREV) { toPage((stop + n - 1) % n); if (stop == powerStop(c)) sel = POWER_ITEMS - 1; else if (stop == menuStop(c)) sel = MENU_ITEMS - 1; return Act::NONE; }
                if (k == Key::BACK) { if (stop > 0) toPage(stop - 1); return Act::NONE; }
                // Select: into the list on Nearby and Messages (owner 10:36, 10:51 AM); the Menu stop anywhere else
                if (isNear(stop, c) && c.nearN > 0) { scr = Scr::NEAR_LIST; sel = 0; return Act::NONE; }
                if (isMsgs(stop, c) && c.msgN > 0) { scr = Scr::MSG_LIST; sel = 0; return Act::NONE; }
                toMenu(c, M_SOS); return Act::NONE;
            case Scr::MENU: toMenu(c, sel); return Act::NONE;   // (clamp moves it to the Menu stop)
            case Scr::FORGET_ASK:   // 0.0.31b: Hold: forget, then "No phone paired yet"; Tap or Tap x2: keep it
                if (k == Key::SELECT) { scr = Scr::NOPHONE; sel = 1; return Act::FORGET; }
                toMenu(c, M_FORGET); return Act::NONE;
            case Scr::SOS_ASK:   // owner 10:33 AM: "Send SOS with your exact location?" Hold 1 s: Send, Tap x2: back
                if (k == Key::SELECT) { toPage(0); return Act::SOS; }
                if (k == Key::BACK) toMenu(c, M_SOS);
                return Act::NONE;
            case Scr::PAIRING:   // Tap x2: stop
                if (k == Key::BACK) { toMenu(c, M_PAIR); return Act::PAIR_CLOSE; }
                return Act::NONE;
            case Scr::NEAR_LIST: {
                const int s0 = stopOf(1);
                if (k == Key::NEXT) { if (sel < c.nearN - 1) sel++; else toPage((s0 + 1) % n); return Act::NONE; }
                if (k == Key::PREV) { sel = (sel + c.nearN - 1) % c.nearN; return Act::NONE; }
                if (k == Key::BACK) { toPage(s0); return Act::NONE; }
                scr = Scr::NEAR_DETAIL; item = sel; return Act::NONE;
            }
            case Scr::NEAR_DETAIL:
                if (k == Key::NEXT) { if (item < c.nearN - 1) item = sel = item + 1; else toPage((stopOf(1) + 1) % n); return Act::NONE; }
                if (k == Key::PREV) { item = sel = (item + c.nearN - 1) % c.nearN; return Act::NONE; }
                if (k == Key::BACK) { scr = Scr::NEAR_LIST; sel = item; }
                return Act::NONE;
            case Scr::MSG_LIST:
                if (k == Key::NEXT) { if (sel < c.msgN - 1) sel++; else toPage((stop + 1) % n); return Act::NONE; }
                if (k == Key::PREV) { sel = (sel + c.msgN - 1) % c.msgN; return Act::NONE; }
                if (k == Key::BACK) { toPage(stop); return Act::NONE; }
                scr = Scr::MSG_OPEN; item = sel; skip = 0; return Act::NONE;
            case Scr::MSG_OPEN:   // Next: more of it, then the next text, then on to the next stop
                if (k == Key::NEXT) {
                    if (skip + MSG_LINES < c.msgLines[item]) skip += MSG_LINES;
                    else if (item < c.msgN - 1) { item = sel = item + 1; skip = 0; }
                    else toPage((stop + 1) % n);
                    return Act::NONE;
                }
                if (k == Key::PREV) { if (skip >= MSG_LINES) skip -= MSG_LINES; return Act::NONE; }
                if (k == Key::BACK) { scr = Scr::MSG_LIST; sel = item; }
                return Act::NONE;
        }
        return Act::NONE;
    }
};

}  // namespace omenu
