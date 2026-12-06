// fw 2.55: see oledui.h. Drawn into the OLED buffer with oled.h's pixel calls; oledPush() sends it.
#include "oledui.h"
#include "core/lowbatt.h"   // fw 2.78: battPctOf; fw 2.83: same form as the other files (the build script maps "core/...")
#include "oled.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace {
constexpr int W = 128, BAR = 11;   // the title bar: rows 0-10, light with dark letters
// 0.0.17b (owner 10:26 AM: "add menu images on the far left that get scrolled through"): a strip of page (or menu
// item) icons down the left edge, the current one lit; the page's own lines start at L
constexpr int RAIL = 12;
int L = 0;
int TX = 2;
int BX = 0;
// 0.0.17b (owner 10:20 AM): a knob board (T-Embed) turns to move and presses to pick; the others tap
bool knobUi = false;
const char* SEL() { return knobUi ? "Press" : "Hold 1 s"; }   // owner 2:53 PM: Tap Next, Tap x2 Back, Hold 1 s Select
const char* BK() { return knobUi ? "Hold 1 s" : "Tap x2"; }   // 0.0.19b: Back
// 8x8 icons, one word per row (bit 15 = left)
const uint16_t I_HOME[8]  = { 0x3C00, 0x7E00, 0xFF00, 0xE700, 0xE700, 0x7E00, 0x3C00, 0x1800 };   // the detector's shield
const uint16_t I_NEAR[8]  = { 0x3C00, 0x4200, 0x9900, 0xA500, 0xA500, 0x9900, 0x4200, 0x3C00 };   // a target
const uint16_t I_LORA[8]  = { 0x4200, 0x8100, 0x9900, 0x1800, 0x1800, 0x1800, 0x3C00, 0x6600 };   // a mast with waves
const uint16_t I_ABOUT[8] = { 0x1800, 0x0000, 0x3800, 0x1800, 0x1800, 0x1800, 0x3C00, 0x0000 };   // an "i"
const uint16_t I_MAIL[8]  = { 0xFF00, 0xC300, 0xA500, 0x9900, 0x8100, 0x8100, 0xFF00, 0x0000 };   // an envelope
const uint16_t I_SCAN[8]  = { 0x7E00, 0x8100, 0xBD00, 0xA500, 0xA500, 0xBD00, 0x8100, 0x7E00 };   // a card
const uint16_t I_TENT[8]  = { 0x1800, 0x2400, 0x4200, 0x9900, 0x9900, 0x9900, 0xFF00, 0x0000 };   // camp watch
const uint16_t I_PIN[8]   = { 0x3C00, 0x6600, 0x5A00, 0x6600, 0x3C00, 0x1800, 0x1800, 0x0000 };   // fleet position
const uint16_t I_MOON[8]  = { 0x3800, 0x7000, 0xE000, 0xE000, 0xE000, 0x7000, 0x3800, 0x0000 };   // screen off
const uint16_t I_POWER[8] = { 0x1800, 0x5A00, 0x9900, 0x9900, 0x8100, 0x4200, 0x3C00, 0x0000 };   // turn off
const uint16_t I_BACK[8]  = { 0x1000, 0x3000, 0x7F00, 0xFF00, 0x7F00, 0x3000, 0x1000, 0x0000 };   // back
const uint16_t I_MENU_FWD[8] = { 0x0000, 0xFF00, 0x0000, 0xFF00, 0x0000, 0xFF00, 0x0000, 0x0000 };   // menu (three bars)
/** The left strip: up to 5 icons, 10 px apart under the title bar; [sel] lit. More than 5 scroll so [sel] stays in view. */
bool railOutline = false;   // mock: the strip's icon only outlined while the selection is on the right side
void rail(const uint16_t* const* icons, int n, int sel, bool underBar = false) {
    // mock: pages run from the top row down (6 fit); the menu's icons stay under the bar, in line with their lines
    const int slots = underBar ? 5 : 6;
    int first = sel - 2; if (first > n - slots) first = n - slots; if (first < 0) first = 0;
    for (int k = 0; k < slots && first + k < n; k++) {
        const int i = first + k, y = underBar ? BAR + 2 + k * 10 : 2 + k * 10 + (k > 0 ? 1 : 0);
        if (i == sel && railOutline) { oledFrame(0, y - 1, RAIL - 1, 10); oledIcon(1, y, icons[i], 8, 8); }
        else if (i == sel) { oledFill(0, y - 1, RAIL - 1, 10); oledIcon(1, y, icons[i], 8, 8, true); }
        else oledIcon(1, y, icons[i], 8, 8);
    }
    if (first > 0) oledPixel(5, 0);                             // more above
    if (first + slots < n) oledPixel(5, 63);                    // more below
    for (int y = BAR + 1; y < 64; y += 2) oledPixel(RAIL - 1, y);   // a dotted line between the strip and the page
}

// 16-px-wide icons, one word per row (bit 15 = left)
const uint16_t PHONE[8] = { 0x7000, 0x8800, 0xF800, 0xF800, 0xF800, 0x8800, 0xA800, 0x7000 };          // 5x8, the screen filled
const uint16_t MESH[7]  = { 0x1000, 0x2800, 0x4400, 0x4400, 0x8200, 0x8200, 0xFE00 };                    // 7x7 triangle of nodes
// fw 2.78 (owner: "show a gps signal in the status bar if the board supports it"): a 7x7 target, filled with a fix,
// an empty ring while it's still looking
const uint16_t GPSFIX[7]  = { 0x3800, 0x4400, 0x9200, 0xBA00, 0x9200, 0x4400, 0x3800 };
const uint16_t GPSOPEN[7] = { 0x3800, 0x4400, 0x8200, 0x8200, 0x8200, 0x4400, 0x3800 };
const uint16_t MAIL[6]  = { 0xFE00, 0xC600, 0xAA00, 0x9200, 0x8200, 0xFE00 };                            // 7x6
const uint16_t SHIELD[20] = { 0x0180, 0x0FF0, 0x7FFE, 0xFFFF, 0xF00F, 0xE7E7, 0xCFF3, 0xD81B, 0xF3CF, 0xF7EF,
                              0xFE7F, 0xFE7F, 0xFFFF, 0x7FFE, 0x7FFE, 0x3FFC, 0x1FF8, 0x0FF0, 0x07E0, 0x0180 };   // 16x20, Wi-Fi arcs cut out

/** Text that fits [maxW]: cut short with ".." when it doesn't. Returns its width. */
int fit(int x, int y, const char* s, int maxW, bool inv = false) {
    if (!s) return 0;
    if (oledTextW(s) <= maxW) return oledTextPx(x, y, s, inv);
    char b[24]; int n = (maxW + 1) / 6 - 2; if (n < 1) n = 1; if (n > 21) n = 21;
    snprintf(b, sizeof b, "%.*s..", n, s);
    return oledTextPx(x, y, b, inv);
}
void right(int xr, int y, const char* s, bool inv = false) { oledTextPx(xr - oledTextW(s), y, s, inv); }
// 0.0.33b: never starts left of the page (a line too long for it no longer runs under the icon strip)
void centre(int y, const char* s, bool inv = false, int scale = 1) { const int x = L + (W - L - oledTextW(s, scale)) / 2; oledTextPx(x < L ? L : x, y, s, inv, scale); }

/** The title bar: the title on the left; battery, phone, mesh and page dots on the right (drawn dark on the light bar). */
void bar(const char* title, const StatusIn* in, int page, int pages, const char* shortTitle = nullptr) {
    oledFill(BX, 0, W - BX, BAR);
    int xr = W - 2;   // packed tight so "Dash Detector" still fits beside every icon
    if (pages > 1) {   // the page dots: the current one a square, the others a single dot
        for (int p = pages - 1; p >= 0; p--) {
            if (p == page) oledFill(xr - 3, 4, 3, 3, false); else oledPixel(xr - 2, 5, false);
            xr -= 3 + (p == page || p == page + 1 ? 1 : 0);
        }
        xr -= 3;
    }
    if (in) {
        if (in->battPct >= 0) {   // battery: an outline with a nub, filled to its charge
            const int bx = xr - 12;
            oledFill(bx, 2, 11, 1, false); oledFill(bx, 8, 11, 1, false); oledFill(bx, 2, 1, 7, false); oledFill(bx + 10, 2, 1, 7, false);
            oledFill(bx + 11, 4, 1, 3, false);
            const int f = (in->battPct * 7 + 50) / 100;
            if (f > 0) oledFill(bx + 2, 4, f, 3, false);
            xr -= 15;
        }
        if (in->mesh > 0) { oledIcon(xr - 7, 2, in->meshUnread ? MAIL : MESH, 7, in->meshUnread ? 6 : 7, true); xr -= 10; }
        if (in->gps) { oledIcon(xr - 7, 2, in->gps == 2 ? GPSFIX : GPSOPEN, 7, 7, true); xr -= 10; }   // fw 2.78 (owner)
        if (in->phone) { oledIcon(xr - 5, 2, PHONE, 5, 8, true); xr -= 8; }   // fw 2.71 (owner): a phone when a phone is connected (was the Bluetooth rune)
        if (in->dual == 2) { fit(xr - 13, 2, "DB", 12, true); xr -= 15; }   // fw 2.62 (owner): a dual-boot board says so
    }
    fit(TX, 2, shortTitle && oledTextW(title) > xr - TX - 2 ? shortTitle : title, xr - TX - 2, true);   // the short title when the icons need the room
}
void ago(char* b, int n, uint32_t s) {
    if (s < 60) snprintf(b, n, "%lus", (unsigned long)s);
    else if (s < 3600) snprintf(b, n, "%lum", (unsigned long)(s / 60));
    else if (s < 86400) snprintf(b, n, "%luh", (unsigned long)(s / 3600));
    else snprintf(b, n, "%lud", (unsigned long)(s / 86400));
}
void count(char* b, int n, uint32_t v) {
    if (v < 100000) snprintf(b, n, "%lu", (unsigned long)v); else snprintf(b, n, "%luk", (unsigned long)(v / 1000));
}
/** A label and a value on one line, the value on the right (lit box behind it when [hot]). */
void row(int y, const char* label, const char* value, bool hot = false) {
    const int vw = oledTextW(value);
    fit(L + 2, y, label, W - L - vw - 10);
    if (hot) { oledFill(W - vw - 4, y - 1, vw + 4, 9); right(W - 2, y, value, true); }
    else right(W - 2, y, value);
}

/** fw 2.60: a count in big digits when it fits between [x0] and [x1] (right-aligned when [alignRight]), else small. */
void bigCount(int x0, int x1, uint32_t v, bool inv, bool alignRight) {
    char b[12]; count(b, sizeof b, v);
    const int w2 = oledTextW(b, 2), w1 = oledTextW(b);
    if (w2 <= x1 - x0) oledTextPx(alignRight ? x1 - w2 : x0, 12, b, inv, 2);
    else oledTextPx(alignRight ? x1 - w1 : x0, 16, b, inv);
}
void summary(const StatusIn& in) {
    // fw 2.60 (owner: "make it a little smaller, north to south, so that you can see more lines of what is being
    // heard"; "each individual item should only be on one line ... at least 3 tags on the front page"): both counts on
    // one short row (label, then the big number), then up to four finds, one line each: a plain name and Close / Near / Far
    // 0.0.17b: from L (the icon strip beside it)
    oledTextPx(L + 2, 16, "Heard");
    bigCount(L + 33, L + 56, in.total, false, false);
    if (in.alerts) oledFill(L + 59, 11, W - L - 59, 16);
    oledTextPx(L + 62, 16, "Alerts", in.alerts > 0);
    bigCount(L + 99, 126, in.alerts, in.alerts > 0, true);
    if (!in.alerts) for (int y = 12; y < 26; y += 2) oledPixel(L + 58, y);
    oledHLine(L, 27, W - L, true);
    // mock (owner 10:38 AM: "front page lets try to combine the heard/alerts with the about page, they can see nearby
    // on the next page"): under the counts, what the About page had (the name is the title)
    char v[24]; int y = 29;
    row(y, "ID", in.id ? in.id : "-"); y += 9;
    snprintf(v, sizeof v, "%s%s", in.fw && isalpha((unsigned char)in.fw[0]) ? "" : "v", in.fw ? in.fw : "?"); row(y, "Firmware", v); y += 9;
    snprintf(v, sizeof v, "%luh %lum", (unsigned long)(in.upS / 3600), (unsigned long)(in.upS / 60 % 60)); row(y, "Running", v); y += 9;
    if (in.battPct >= 0) { snprintf(v, sizeof v, "%d%%", in.battPct); row(y, "Battery", v, in.battPct <= 15); }
}
/** 0.0.17b: 0-4 bars on a 10-px line at [x] (unlit bars a dot on the baseline). */
void barsAt(int x, int y, int bars, bool inv) {
    static const int8_t H[4] = { 2, 4, 6, 8 };
    for (int b = 0; b < 4; b++) {
        if (b < bars) oledFill(x + b * 3, y + 8 - H[b], 2, H[b], !inv);
        else oledFill(x + b * 3, y + 7, 2, 1, !inv);
    }
}
/** 0.0.17b (owner 10:39-10:53 AM: "clean up the nearby page to present information in an easy to understand at a
 *  glance", "less text"): one find a line: "!" for a real warning, the kind in one short word, and 4 bars for how
 *  close (more bars = closer). [sel] lit (-1: none, only once you're picking: owner 10:53 AM). [first] the line on top. */
void nearRows(const StatusIn& in, int first, int sel) {
    for (int k = 0; k < 5 && first + k < in.nearN; k++) {
        const int i = first + k, y = BAR + 2 + k * 10;
        const bool hi = i == sel, warn = in.nearWarn[i];
        if (hi) oledFill(L, y - 1, W - L, 10);
        if (warn) fit(L + 2, y, "!", 6, hi);
        fit(L + (warn ? 9 : 2), y, in.nearKind[i] ? in.nearKind[i] : "?", W - L - (warn ? 9 : 2) - 18, hi);
        barsAt(W - 14, y, in.nearBars[i] < 0 ? 0 : in.nearBars[i], hi);
    }
}
void recentPage(const StatusIn& in) {
    if (!in.nearN) { centre(26, "Nothing yet"); centre(38, in.phone ? "Listening..." : "Phone not connected"); return; }
    nearRows(in, 0, -1);
}
/** fw 2.91 (owner: read-only messages on the OLED boards, like the app's chat): the two newest texts, each its sender
 *  and how long ago on one line, the text under it (two lines when it's the only one). Replies are made in the app. */
void msgPage(const StatusIn& in) {
    if (in.composing) {   // fw 2.91: the newest text, who it goes to, and the draft (its end, with a cursor), as the app's compose row
        int y = 13;
        if (in.msgN) { char l[40]; snprintf(l, sizeof l, "%s: %s", in.msgWho[0] ? in.msgWho[0] : "?", in.msgText[0] ? in.msgText[0] : "");
            fit(L + 2, y, l, W - L - 4); }
        else centre(y, "No messages yet");
        y += 11;
        char to[32]; snprintf(to, sizeof to, "To %s", in.toLabel ? in.toLabel : "");
        fit(L + 2, y, in.note && in.note[0] ? in.note : to, W - L - 4); y += 11;
        oledFill(L, y - 2, W - L, 12);   // the draft box, lit
        const char* d = in.draft ? in.draft : ""; const size_t n = strlen(d);
        char b[24]; snprintf(b, sizeof b, "%s_", n > 17 ? d + n - 17 : d);
        oledTextPx(L + 2, y, b, true); y += 12;
        fit(L + 2, y, "Enter: send  Sym+Del: x", W - L - 4);
        return;
    }
    if (!in.msgN) { centre(26, "No messages yet"); centre(38, "Texts heard show here"); return; }
    const int shown = in.msgN >= 2 ? 2 : 1;
    int y = 13;
    for (int i = 0; i < shown; i++) {
        const char* who = in.msgWho[i] ? in.msgWho[i] : "?"; const char* ago = in.msgAgo[i] ? in.msgAgo[i] : "";
        const int aw = oledTextW(ago);
        oledFill(L, y - 1, W - L, 9);   // the sender line lit, like the app's name over the bubble
        fit(L + 2, y, who, W - L - aw - 8, true); if (aw) oledTextPx(W - 2 - aw, y, ago, true);
        y += 10;
        const char* t = in.msgText[i] ? in.msgText[i] : "";
        char a[32], b[32]; const int per = (W - L - 4) / 6;
        snprintf(a, sizeof a, "%.*s", per, t);
        fit(L + 2, y, a, W - L - 4); y += 10;
        if (shown == 1 && strlen(t) > (size_t)per) { snprintf(b, sizeof b, "%.*s", per, t + per); fit(L + 2, y, b, W - L - 4); y += 10; }
        y += 2;
    }
}
void loraPage(const StatusIn& in) {
    if (in.lora < 0) { centre(30, "Not on this board"); return; }
    if (in.lora == 0) { centre(30, "LoRa radio not found"); return; }
    char v[12];
    count(v, sizeof v, in.loraMesh); row(14, "Meshtastic", v);
    count(v, sizeof v, in.loraCore); row(24, "MeshCore", v);
    count(v, sizeof v, in.loraWan); row(34, "LoRaWAN", v);
    row(44, "900 MHz", in.jam ? "Jamming" : "Normal", in.jam);
    row(54, "FPV drone", in.fpv ? "Heard" : "None", in.fpv);   // mock (owner 10:40 AM: "clean up the FPV drone line")
}
void detectorPage(const StatusIn& in) {
    char v[24]; int y = 14, rows = 0;
    if (in.name && in.name[0]) { row(y, "Name", in.name); y += 10; rows++; }   // fw 2.60
    row(y, "ID", in.id ? in.id : "-"); y += 10; rows++;
    snprintf(v, sizeof v, "%s%s%s", in.fw && isalpha((unsigned char)in.fw[0]) ? "" : "v", in.fw ? in.fw : "?", in.dual == 2 ? " dual" : ""); row(y, "Firmware", v); y += 10; rows++;   // fw 2.62
    snprintf(v, sizeof v, "%luh %lum", (unsigned long)(in.upS / 3600), (unsigned long)(in.upS / 60 % 60)); row(y, "Running", v); y += 10; rows++;
    if (in.battPct >= 0) { snprintf(v, sizeof v, "%d%%", in.battPct); row(y, "Battery", v, in.battPct <= 15); y += 10; rows++; }
    if (in.mesh >= 0) {
        static const char* const HINT[] = { "Not connected", "Connecting", "No data", "Check baud", "No config" };   // fw 2.9's checks, short
        if (in.mesh > 0) snprintf(v, sizeof v, "%u nodes", (unsigned)in.meshNodes);
        else snprintf(v, sizeof v, "%s", HINT[in.meshHint < 5 ? in.meshHint : 0]);
        row(y, "Mesh", v, in.mesh == 0 && in.meshHint >= 2); y += 10; rows++;
    }
    (void)rows;
}
/** fw 2.66 (owner chose a scan page on the T-Embed CC1101's screen, with card types): the newest card or tag and the
 *  newest remote press. The reader looks all the time; this page just shows what it found. */
void scanPage(const StatusIn& in) {
    char a[8];
    int y = 14;
    if (in.scan & 1) {
        if (in.nfcAgoS < 0) { fit(L + 2, y, "Card: none yet", W - L - 4); y += 10; }
        else {
            if (in.nfcAgoS < 3) snprintf(a, sizeof a, "now"); else ago(a, sizeof a, (uint32_t)in.nfcAgoS);
            row(y, in.nfcType ? in.nfcType : "Card", a, in.nfcAgoS < 3); y += 10;
            char u[28]; snprintf(u, sizeof u, "ID %s", in.nfcUid ? in.nfcUid : "-"); fit(L + 2, y, u, W - L - 4); y += 10;
        }
    }
    if (in.scan & 2) {
        if (in.irAgoS < 0) fit(L + 2, y, "Remote: none yet", W - L - 4);
        else { if (in.irAgoS < 3) snprintf(a, sizeof a, "now"); else ago(a, sizeof a, (uint32_t)in.irAgoS); row(y, in.ir ? in.ir : "Remote", a, in.irAgoS < 3); }
    }
    oledHLine(L, 44, W - L, true);
    // 0.0.33b (owner 3:07 PM, T-Embed photo: the hint ran under the icon strip and off the edge): shorter lines that fit
    // the page beside the strip (115 px, 19 characters)
    centre(48, (in.scan & 1) ? "Hold a card to back" : "Point a remote here");
    if ((in.scan & 3) == 3) centre(57, "or press a remote");
}
}  // namespace

int uiBattPct(uint32_t mV) {
    // fw 2.56 (Detector Gemini 45): the app's DetectorHealth.percent() table; fw 2.78: shared with the colour header
    return battPctOf(mV);
}

void uiStatus(const StatusIn& in, int page) {
    oledClear();
    static const char* const TITLE[STATUS_PAGES] = { "Dash Detector", "Nearby", "LoRa listening", "This detector", "NFC & IR scan", "Messages" };
    static const char* const SHORT[STATUS_PAGES] = { "Detector", "Nearby", "LoRa", "About", "Scan", "Texts" };
    const int pages = statusPages(in.scan != 0, in.msgs);   // fw 2.66; fw 2.91 Messages
    if (page < 0 || page >= pages) page = 0;
    const int kind = statusKind(page, in.msgs);
    // fw 2.60 (owner): a detector named in the app shows that name as its front page's title
    const bool named = page == 0 && in.name && in.name[0];
    char nt[16]; snprintf(nt, sizeof nt, "Nearby %u", (unsigned)in.nearN);
    char mt[20]; if (kind == 5 && in.msgUnread) snprintf(mt, sizeof mt, "Messages %u", (unsigned)(in.msgUnread > 99 ? 99 : in.msgUnread));
    // 0.0.17b (owner 10:26 AM): the page icons down the left instead of the page dots in the bar
    // mock (owner 10:38 AM): About is on the front page now, so it has no stop of its own on the strip
    const uint16_t* icons[8]; int nP = 0, litP = 0;
    for (int p = 0; p < pages && nP < 7; p++) { const int k = statusKind(p, in.msgs); if (k == 3) continue;
        if (p == page) litP = nP;
        icons[nP++] = k == 0 ? I_HOME : k == 1 ? I_NEAR : k == 2 ? I_LORA : k == 5 ? I_MAIL : I_SCAN; }
    TX = RAIL + 3; BX = RAIL;   // mock: the title lines up with the page's lines, past the icon strip
    bar(named ? in.name : kind == 5 && in.msgUnread ? mt : kind == 1 && in.nearN ? nt : TITLE[kind], &in, page, 1, named ? in.name : SHORT[kind]);
    TX = 2; BX = 0;
    // mock (owner 10:32 AM): the Menu icon is the strip's last stop on every page
    int nIc = nP; icons[nIc++] = I_MENU_FWD; icons[nIc++] = I_POWER;   // mock (owner 10:41 AM): Power is the last stop
    rail(icons, nIc, litP);
    L = RAIL + 1;
    if (kind == 5) msgPage(in);
    else if (kind == 4) scanPage(in);
    else if (page == 1) recentPage(in);
    else if (page == 2) loraPage(in);
    else if (page == 3) detectorPage(in);
    else summary(in);
    L = 0;
}
// ---------------------------------------------------------------- 0.0.17b: the one-button menu screens
// (owner, Dec 4 10:19-10:57 AM, drawn on the mock-up first: "do this on the mock up before the code")
namespace {
const uint16_t I_SOS[8]     = { 0x1800, 0x1800, 0x3C00, 0x2400, 0x6600, 0x6600, 0xFF00, 0x1800 };   // a warning triangle
const uint16_t I_PHONE8[8]  = { 0x3C00, 0x2400, 0x2400, 0x2400, 0x2400, 0x3C00, 0x3C00, 0x0000 };   // pair a phone
/** The strip on a page stop: the page icons (no About), then Menu and Power; [lit] the stop. */
void pageRail(const StatusIn& in, int lit, bool outline = false) {
    const uint16_t* icons[10]; int n = 0;
    const int pages = statusPages(in.scan != 0, in.msgs);
    for (int p = 0; p < pages && n < 7; p++) { const int k = statusKind(p, in.msgs); if (k == 3) continue;
        icons[n++] = k == 0 ? I_HOME : k == 1 ? I_NEAR : k == 2 ? I_LORA : k == 5 ? I_MAIL : I_SCAN; }
    icons[n++] = I_MENU_FWD; icons[n++] = I_POWER;
    railOutline = outline; rail(icons, n, lit); railOutline = false;
}
int stopCount(const StatusIn& in) { return statusPages(in.scan != 0, in.msgs) + 1; }
int nearStop() { return 1; }
int msgStop() { return 3; }
/** The title bar past the strip (a page or a list beside it). */
void stripBar(const char* title, const StatusIn* in) { TX = RAIL + 3; BX = RAIL; bar(title, in, 0, 1); TX = 2; BX = 0; }
}  // namespace

void uiSetKnob(bool knob) { knobUi = knob; }

void uiMenu(int sel, bool campOn, bool fleetPosOn) {
    oledClear();
    TX = RAIL + 3; bar("Menu", nullptr, 0, 1); TX = 2;
    char pk[16]; snprintf(pk, sizeof pk, "%s: Pick", knobUi ? "Press" : "Hold"); right(W - 2, 2, pk, true);
    static const char* const ITEM[UI_MENU_ITEMS] = { "SOS", "Camp watch", "Fleet position", "Pair a phone", "Forget phone" };
    const uint16_t* const icons[UI_MENU_ITEMS] = { I_SOS, I_TENT, I_PIN, I_PHONE8, I_PHONE8 };
    if (sel < 0 || sel >= UI_MENU_ITEMS) sel = 0;
    rail(icons, UI_MENU_ITEMS, sel, true);
    L = RAIL + 1;
    for (int i = 0; i < UI_MENU_ITEMS; i++) {
        const int y = BAR + 2 + i * 10;
        const char* v = i == 1 ? (campOn ? "On" : "Off") : i == 2 ? (fleetPosOn ? "On" : "Off") : (i == 0 || i == 3) ? ">" : "";
        if (i == sel) oledFill(L, y - 1, W - L, 10);
        fit(L + 2, y, ITEM[i], W - L - oledTextW(v) - 8, i == sel);
        if (v[0]) right(W - 2, y, v, i == sel);
    }
    L = 0;
}
// 0.0.31b (owner 1:00 PM: "remove the hold 1 second to open and have the next button just cycle through those items
// until the next screen. Instead of hold 1s to open, put a forget phone under the pair a phone"): the Menu stop is the
// menu: Tap lights the next item (past Forget phone: the Power stop), Hold picks it; the lit line says how
void uiMenuStop(const StatusIn& in, int sel, bool campOn, bool fleetPosOn, bool claimed) {
    oledClear();
    stripBar("Menu", &in);
    pageRail(in, stopCount(in) - 2);
    L = RAIL + 1;
    static const char* const ITEM[UI_MENU_ITEMS] = { "SOS", "Camp watch", "Fleet position", "Pair a phone", "Forget phone" };
    if (sel < 0 || sel >= UI_MENU_ITEMS) sel = 0;
    const char* pick = knobUi ? "Press" : "Hold";
    for (int i = 0; i < UI_MENU_ITEMS; i++) {
        const int y = BAR + 2 + i * 10;
        const char* v = i == 1 ? (campOn ? "On" : "Off") : i == 2 ? (fleetPosOn ? "On" : "Off") : i == 4 && !claimed ? "None" : i == sel ? pick : ">";
        if (i == sel) oledFill(L, y - 1, W - L, 10);
        fit(L + 2, y, ITEM[i], W - L - oledTextW(v) - 8, i == sel);
        right(W - 2, y, v, i == sel);
    }
    L = 0;
}
void uiForgetAsk() {   // 0.0.31b: forgetting can't be undone from here, so it asks once
    oledClear();
    TX = RAIL + 3; bar("Forget phone", nullptr, 0, 1); TX = 2;
    centre(15, "Forget this phone?");
    centre(25, "Pair again to use it");
    oledHLine(0, 37, W, true);
    char sd[16]; snprintf(sd, sizeof sd, "%s: Forget", knobUi ? "Press" : "Hold");   // fits the line (no "1 s")
    oledFill(4, 41, W - 8, 10); centre(42, sd, true);
    char bk[20]; snprintf(bk, sizeof bk, "%s: keep it", knobUi ? "Turn" : "Tap"); centre(54, bk);
}
void uiPowerPage(const StatusIn& in, int sel) {   // owner 2:53 PM: Screen off moved here (the 3 s hold is gone)
    oledClear();
    stripBar("Power", &in);
    pageRail(in, stopCount(in) - 1);
    L = RAIL + 1;
    static const char* const ITEM[3] = { "Screen off", "Restart", "Power off" };   // owner 2:59 PM: this order
    for (int i = 0; i < 3; i++) {
        const int y = BAR + 3 + i * 11;
        if (i == sel) oledFill(L, y - 1, W - L, 10);
        fit(L + 2, y, ITEM[i], W - L - 4, i == sel);
        if (i == sel) right(W - 2, y, knobUi ? "Press" : "Hold", true);   // the lit line says how to do it
    }
    oledHLine(L, 49, W - L, true);
    centre(53, knobUi ? "Press to wake it" : "Tap to wake it");
    L = 0;
}
void uiBoot(const char* fw) {
    oledClear();
    oledIcon(6, 14, SHIELD, 16, 20);
    oledTextPx(30, 12, "Dash", false, 2);
    oledTextPx(30, 30, "Detector", false, 2);
    char b[32]; snprintf(b, sizeof b, "Rockcat Labs %s%s", fw && isalpha((unsigned char)fw[0]) ? "" : "v", fw ? fw : "");
    oledHLine(0, 51, W, true);
    centre(55, b);
}
void uiSos(UiSos s, const char* status) {
    oledClear();
    if (s == UiSos::ACTIVE) {   // the whole screen lit: it can't be missed
        oledFill(0, 0, W, 64);
        centre(4, "SOS", true, 2);
        centre(26, status && status[0] ? status : "Waiting for phone", true);
        oledFill(8, 40, W - 16, 1, false);
        centre(46, "Cancel it in", true); centre(55, "Trail Dash", true);
        return;
    }
    const bool send = s == UiSos::ASK_SEND;
    bar(send ? "Send SOS?" : "Cancel SOS?", nullptr, 0, 1);
    centre(20, "Hold PRG 3 s", false, 1);
    centre(30, send ? "to send it" : "to cancel it");
    oledHLine(0, 44, W, true);
    centre(50, send ? "Press to back out" : "Press to keep it");
}
void uiNotice(const char* title, const char* l1, const char* l2, const char* l3) {
    oledClear();
    bar(title, nullptr, 0, 1);
    if (l1) centre(22, l1);
    if (l2) centre(34, l2);
    if (l3) centre(50, l3);
}
void uiControlsToast() {   // owner 10:33-10:34 AM: the controls, OK to close
    oledClear();
    oledFrame(0, 0, W, 64);
    oledFill(1, 1, W - 2, 10); centre(2, knobUi ? "Knob" : "PRG button", true);
    if (knobUi) {
        oledTextPx(4, 14, "Turn");      right(W - 4, 14, "Next / Back");
        oledTextPx(4, 25, "Press");     right(W - 4, 25, "Select");
    } else {
        oledTextPx(4, 14, "Tap");       right(W - 4, 14, "Next");
        oledTextPx(4, 25, "Hold 1 s");  right(W - 4, 25, "Select");
    }
    oledTextPx(4, 36, BK());        right(W - 4, 36, "Back");
    char o[20]; snprintf(o, sizeof o, "OK  (%s)", SEL());
    oledFill(20, 49, 88, 11); centre(51, o, true);
}
void uiSosAsk() {   // owner 10:33 AM: a plain question first; it sends this detector's exact place
    oledClear();
    TX = RAIL + 3; bar("SOS", nullptr, 0, 1); TX = 2;
    centre(15, "Send SOS with your");
    centre(25, "exact location?");
    oledHLine(0, 37, W, true);
    char sd[16]; snprintf(sd, sizeof sd, "%s: Send", SEL());
    oledFill(4, 41, W - 8, 10); centre(42, sd, true);
    char bk[16]; snprintf(bk, sizeof bk, "%s: back", BK()); centre(54, bk);
}
void uiMsgList(const StatusIn& in, int sel) {   // owner 10:36 AM: pick a text on the right, the strip icon outlined
    oledClear();
    char t[20]; if (in.msgUnread) snprintf(t, sizeof t, "Messages %u", (unsigned)(in.msgUnread > 99 ? 99 : in.msgUnread)); else snprintf(t, sizeof t, "Messages");
    stripBar(t, &in);
    pageRail(in, msgStop(), true);
    L = RAIL + 1;
    const int n = in.msgN > 8 ? 8 : in.msgN;
    if (sel < 0) sel = 0;
    if (sel >= n) sel = n ? n - 1 : 0;
    int first = sel - 2; if (first > n - 5) first = n - 5; if (first < 0) first = 0;
    for (int k = 0; k < 5 && first + k < n; k++) {
        const int i = first + k, y = BAR + 2 + k * 10;
        const char* ago = in.msgAgo[i] ? in.msgAgo[i] : "";
        const int aw = oledTextW(ago);
        if (i == sel) oledFill(L, y - 1, W - L, 10);
        if (in.msgNew[i]) oledFill(L + 1, y + 2, 2, 3, i != sel);   // not read yet
        fit(L + 5, y, in.msgWho[i] ? in.msgWho[i] : "?", W - L - aw - 10, i == sel);
        right(W - 2, y, ago, i == sel);
    }
    L = 0;
}
void uiMsgOpen(const StatusIn& in, int i, int skip) {   // the whole text, four lines a screen
    oledClear();
    if (i < 0 || i >= in.msgN || i >= 8) i = 0;
    stripBar(in.msgWho[i] ? in.msgWho[i] : "?", nullptr);
    if (in.msgAgo[i]) right(W - 2, 2, in.msgAgo[i], true);
    pageRail(in, msgStop(), true);
    L = RAIL + 1;
    const int per = (W - L - 4) / 6;
    const char* p = in.msgText[i] ? in.msgText[i] : ""; int y = BAR + 3, lines = 0, line = 0; bool more = false;
    while (*p) {
        int n = (int)strlen(p); if (n > per) { n = per; while (n > 0 && p[n] != ' ') n--; if (n == 0) n = per; }
        if (line >= skip && lines < 4) { char b[24]; snprintf(b, sizeof b, "%.*s", n, p); oledTextPx(L + 2, y, b); y += 10; lines++; }
        else if (line >= skip) more = true;
        p += n; while (*p == ' ') p++; line++;
    }
    oledHLine(L, 53, W - L, true);
    char ft[28]; snprintf(ft, sizeof ft, "%s%s: back", more ? (knobUi ? "Turn: more  " : "Tap: more  ") : "", knobUi ? "Hold" : "2x");
    centre(55, ft);
    L = 0;
}
void uiPairing(int secsLeft, const char* code, const char* id) {   // owner 10:44 AM: pairing only while this is open
    oledClear();
    TX = RAIL + 3; bar("Pair a phone", nullptr, 0, 1); TX = 2;
    if (secsLeft < 0) secsLeft = 0;
    char t[12]; snprintf(t, sizeof t, "%d:%02d", secsLeft / 60, secsLeft % 60); right(W - 2, 2, t, true);
    // 0.0.33b (owner 2:51 PM: "be sure the Detector ID shows so its easy to tell which to pair with"): this detector's
    // ID, the same one the phone shows ("Dash Detector TD-xxxx")
    char who[24]; snprintf(who, sizeof who, "Pair %s", id && id[0] ? id : "this detector");
    centre(14, who);
    centre(23, "Type code when asked");
    oledHLine(0, 33, W, true);
    const char* c = code ? code : "";
    oledTextPx((W - oledTextW(c, 2)) / 2, 38, c, false, 2);
    char st[16]; snprintf(st, sizeof st, "%s: stop", BK()); centre(56, st);
}
void uiNoPhone(int sel) {   // owner 10:46-10:48 AM: after the controls, until OK
    oledClear();
    static const uint16_t BIGPHONE[16] = { 0x3FC0, 0x2040, 0x2F40, 0x2940, 0x2940, 0x2940, 0x2940, 0x2940,
                                           0x2940, 0x2F40, 0x2040, 0x2040, 0x2640, 0x2040, 0x3FC0, 0x0000 };
    oledIcon(4, 4, BIGPHONE, 16, 16);
    oledTextPx(26, 4, "No phone", false, 2);
    oledTextPx(26, 21, "paired yet");
    oledHLine(0, 31, W, true);
    // 0.0.21b (owner 6:04-6:05 PM): Ok dismisses, Pair now opens pairing; Tap moves, Hold 1 s picks
    // owner 6:07 PM: "Tap: Next Hold: Select"
    centre(33, knobUi ? "Turn: Next" : "Tap: Next"); centre(42, "Hold: Select");
    const int bw = 52, by = 51, bh = 13, x0 = 8, x1 = W - 8 - bw;
    const char* lab[2] = { "Ok", "Pair now" };
    for (int i = 0; i < 2; i++) {
        const int x = i ? x1 : x0;
        if (i == sel) oledFill(x, by, bw, bh);
        else { oledHLine(x, by, bw); oledHLine(x, by + bh - 1, bw); for (int y = by; y < by + bh; y++) { oledPixel(x, y, true); oledPixel(x + bw - 1, y, true); } }
        oledTextPx(x + (bw - oledTextW(lab[i])) / 2, by + 3, lab[i], i == sel);
        if (i == sel) for (int k = 0; k < 4; k++) oledFill(x - 6 + k, by + 6 - (3 - k), 1, 2 * (3 - k) + 1);   // owner 6:07 PM: an arrow at the pick
    }
}
void uiNearList(const StatusIn& in, int sel) {   // owner 10:51 AM: pick a find; past five, a second screen
    oledClear();
    const int n = in.nearN > 10 ? 10 : in.nearN;
    if (sel < 0) sel = 0;
    if (sel >= n) sel = n ? n - 1 : 0;
    const int screen = sel / 5, screens = (n + 4) / 5;
    char t[16]; snprintf(t, sizeof t, "Nearby %d", n);
    stripBar(t, nullptr);
    if (screens > 1) { char s[8]; snprintf(s, sizeof s, "%d/%d", screen + 1, screens); right(W - 2, 2, s, true); }
    pageRail(in, nearStop(), true);
    L = RAIL + 1;
    nearRows(in, screen * 5, sel);
    L = 0;
}
void uiNearDetail(const StatusIn& in, int i) {   // owner 10:54 AM: "clean up the page when you enter a nearby item"
    oledClear();
    if (i < 0 || i >= in.nearN || i >= 10) i = 0;
    stripBar(in.nearKind[i] ? in.nearKind[i] : "?", nullptr);
    if (in.nearWarn[i]) right(W - 2, 2, "! Alert", true);
    pageRail(in, nearStop(), true);
    L = RAIL + 1;
    fit(L + 2, 14, in.nearName[i] ? in.nearName[i] : "", W - L - 4);
    static const int8_t H[4] = { 4, 8, 12, 16 };
    const int bars = in.nearBars[i] < 0 ? 0 : in.nearBars[i];
    for (int b = 0; b < 4; b++) {
        if (b < bars) oledFill(L + 3 + b * 6, 41 - H[b], 4, H[b]);
        else oledFill(L + 3 + b * 6, 40, 4, 1);
    }
    const char* sg = in.nearSig[i] ? in.nearSig[i] : "";
    const int sc = oledTextW(sg, 2) <= W - L - 34 ? 2 : 1;
    fit(L + 32, sc == 2 ? 26 : 30, sg, W - L - 34);
    if (sc == 2) { oledFill(L + 32, 24, W - L - 32, 18, false); oledTextPx(L + 32, 26, sg, false, 2); }
    oledHLine(L, 44, W - L, true);
    row(47, "Heard for", in.nearDur[i] ? in.nearDur[i] : "-");
    // the mock's "Heard by N devices": the detector doesn't keep which others heard it, so when it was first heard
    // (once the phone has set the clock), else how many times
    char v[12];
    if (in.nearAt[i]) row(56, "First heard", in.nearAt[i]);
    else { snprintf(v, sizeof v, "%ux", (unsigned)in.nearHits[i]); row(56, "Heard", v); }
    L = 0;
}
