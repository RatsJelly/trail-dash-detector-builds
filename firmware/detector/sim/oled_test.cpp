// fw 2.6: the SSD1306 driver on the host: text lands in the right cells, clips at every edge, and an absent panel
// is never written to.
#include <stdio.h>
#include <string.h>
#include <Arduino.h>
uint32_t simMs = 0;
#include <Wire.h>
#include "v4/oled.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static void oled_text_sets_pixels() {
    simWireNack = false; CHECK(oledBegin(17, 18, 21, 0x3C)); CHECK(oledPresent());
    oledClear(); oledText(0, 0, "A");
    const uint8_t* b = oledBuffer(); int on = 0; for (int i = 0; i < 6; i++) on |= b[i]; CHECK(on);
    for (int i = 6; i < 1024; i++) if (b[i]) { CHECK(!"pixel outside the first cell"); break; }
}
static void oled_clip() {
    oledClear(); oledText(19, 0, "ABCDEFG"); oledText(0, 8, "X"); oledText(-3, -1, "X"); oledText(25, 2, "X");
    const uint8_t* b = oledBuffer();
    for (int i = 0; i < 1024; i++) if (b[i] && !(i >= 114 && i <= 127)) { CHECK(!"pixel outside row 0, cols 114-127"); break; }
    CHECK(b[128 * 7 + 127] == 0);
    oledText(-1, 0, "ZZ");   // starts off the left edge: the second char lands in column 0
    CHECK(b[0] | b[1] | b[2] | b[3] | b[4]);
}
static void oled_absent_no_draw() {
    simWireNack = true; CHECK(!oledBegin(17, 18, 21, 0x3C)); CHECK(!oledPresent());
    unsigned long w = simWireWrites; oledText(0, 0, "HI"); oledPush(); CHECK(simWireWrites == w);
    simWireNack = false;
}
static void oled_fail_after_boot() {   // review #1: a panel that stops answering is dropped, then found again
    simWireNack = false; CHECK(oledBegin(17, 18, 21, 0x3C));
    simWireNack = true; oledPush(); CHECK(!oledPresent());
    unsigned long w = simWireWrites; oledPush(); CHECK(simWireWrites == w);
    CHECK(!oledRetry()); simWireNack = false; CHECK(oledRetry()); CHECK(oledPresent());
}
static void oled_push_few_transactions() {   // review #5: one push is a handful of I2C transactions, not 65
    simWireNack = false; CHECK(oledBegin(17, 18, 21, 0x3C));
    unsigned long t = simWireTx; oledPush(); CHECK(simWireTx - t <= 20);
    t = simWireTx; oledPush(); CHECK(simWireTx == t);                       // fw 2.47 (Gemini 34): same frame, nothing sent
    oledText(0, 7, "X"); t = simWireTx; oledPush(); CHECK(simWireTx - t <= 3);   // one changed page: a window + 2 writes
}
static void oled_power_toggle() {   // fw 2.10: the screen saver turns the panel off (no burn-in) and back on
    simWireNack = false; CHECK(oledBegin(17, 18, 21, 0x3C)); CHECK(oledIsOn());
    unsigned long w = simWireWrites; oledPower(false); CHECK(!oledIsOn()); CHECK(simWireWrites > w);
    w = simWireWrites; oledPower(false); CHECK(simWireWrites == w);   // already off: nothing sent
    oledPower(true); CHECK(oledIsOn());
    oledPower(false); simWireNack = true; oledPush(); simWireNack = false; CHECK(oledRetry()); CHECK(oledIsOn());   // re-init turns it on
}
int main() {
    oled_text_sets_pixels(); oled_clip(); oled_absent_no_draw(); oled_fail_after_boot(); oled_push_few_transactions(); oled_power_toggle();
    printf("oled_test: %s\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
