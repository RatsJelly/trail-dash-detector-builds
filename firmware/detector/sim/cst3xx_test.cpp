// fw 2.57: the Waveshare S3 2.8" touch decoders: CST328 (V1) and CST3530 (V2) reports to panel coordinates.
#include <stdio.h>
#include <string.h>
#include <Arduino.h>
uint32_t simMs = 0;
#include "v4/cst3xx.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
int main() {
    int x = -1, y = -1;
    // CST328: x = 0x0C8 (200), y = 0x12C (300): high bytes 0x0C / 0x12, low nibbles 8 / C in byte 3; 0xAB at byte 6
    uint8_t b[27] = { 0x06, 0x0C, 0x12, 0x8C, 0x20, 0x01, 0xAB };
    CHECK(cst::parse328(b, 1, x, y) && x == 200 && y == 300);
    CHECK(!cst::parse328(b, 0, x, y));                    // no finger
    b[6] = 0x00; CHECK(!cst::parse328(b, 1, x, y));       // not a report
    // CST3530: x = 0x0C8 (200), y = 0x12C (300): lows in 4 / 5, high nibbles in 7 (x low nibble, y high nibble)
    uint8_t c[9] = { 0, 0, 0x00, 0x01, 0xC8, 0x2C, 0x30, 0x10, 0x60 };
    CHECK(cst::parse3530(c, x, y) && x == 200 && y == 300);
    c[2] = 0xFF; CHECK(!cst::parse3530(c, x, y));         // busy
    c[2] = 0x00; c[3] = 0x00; CHECK(!cst::parse3530(c, x, y));   // no finger
    c[3] = 0x11; CHECK(!cst::parse3530(c, x, y));         // a key, not the screen
    printf("cst3xx_test: %s\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
