// fw 2.45: host tests for the small color panels' layout (the 128x64 status screen, scaled to fit and centered).
#include "../src/v4/minitft.h"
#include "../src/v4/minitouch.h"
#include <stdio.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
int main() {
    int s, x, y;
    tftLayout(160, 80, s, x, y); check(s == 1 && x == 16 && y == 8, "Wireless Tracker 160x80: 1x, centered");
    tftLayout(320, 170, s, x, y); check(s == 2 && x == 32 && y == 21, "T-Embed 320x170: 2x, centered");
    tftLayout(320, 240, s, x, y); check(s == 2 && x == 32 && y == 56, "2.4-2.8\" 320x240 add-on: 2x");
    tftLayout(240, 135, s, x, y); check(s == 1 && x == 56 && y == 35, "1.14\" 240x135: 1x");
    tftLayout(100, 50, s, x, y); check(s == 1 && x == 0 && y == 0, "smaller than the page: 1x, clipped at the edge");
    TftCfg c; check(!tftBegin(0, c), "an empty config is refused");
    // fw 2.47: touch
    TouchCfg t;
    check(touchParse("", t) && t.kind == 0, "no touch tail: no touch");
    check(touchParse(" TOUCH xpt 13 14 -1", t) && t.kind == 1 && t.a == 13 && t.b == 14 && t.c == -1, "resistive: MISO, CS, no IRQ");
    check(touchParse(" TOUCH cap 4 5 6 7", t) && t.kind == 2 && t.a == 4 && t.d == 7, "capacitive: SDA, SCL, RST, IRQ");
    check(!touchParse(" TOUCH cap 4 5", t), "capacitive needs RST and IRQ (-1 for none)");
    check(!touchParse(" TOUCH xpt 13 13 -1", t), "MISO and CS can't be one pin");
    check(!touchParse(" TOUCH pen 1 2 3", t) && !touchParse(" TOUCH xpt 99 2 3", t), "unknown kind or pin refused");
    check(!xptDown(0, 4095) && xptDown(900, 3400), "XPT2046: no finger, then a finger");
    check(capFingers(TC_CST, 1) == 1 && capFingers(TC_CST, 0) == 0 && capFingers(TC_CST, 0xFF) == 0, "CST816 fingers");
    check(capFingers(TC_FT, 0x01) == 1 && capFingers(TC_FT, 0x0F) == 0, "FT6336: noise reads as no finger");
    check(capFingers(TC_GT, 0x81) == 1 && capFingers(TC_GT, 0x80) == 0 && capFingers(TC_GT, 0x01) == -1, "GT911: only when its buffer is ready");
    check(!touchBegin(t, 1) && !touchDown(), "off the board: nothing to read");
    printf("screen tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
