// fw 2.62: the Heltec V4 touch kit's CHSC6x frame decoder.
#include <stdio.h>
#include <string.h>
#include <Arduino.h>
uint32_t simMs = 0;
#include "v4/chsc6x.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
int main() {
    int x = -1, y = -1;
    // x = 0x0C8 (200), y = 0x12C (300): count 1, contact event (2) in byte 3's top bits
    uint8_t f[16] = { 0x00, 0x00, 0x01, 0x80, 0xC8, 0x01, 0x2C, 0x0D, 0x10 };
    CHECK(chs::parse(f, 16, x, y) && x == 200 && y == 300);
    f[3] = 0x00; CHECK(chs::parse(f, 16, x, y) && x == 200);       // press-down event
    f[3] = 0x40; CHECK(!chs::parse(f, 16, x, y));                  // lifted
    f[3] = 0xC0; CHECK(!chs::parse(f, 16, x, y));                  // no event
    f[3] = 0x80; f[2] = 0x00; CHECK(!chs::parse(f, 16, x, y));     // no finger
    f[2] = 0x01; CHECK(!chs::parse(f, 6, x, y));                   // short read
    uint8_t z[16] = {}; CHECK(!chs::parse(z, 16, x, y));           // all zeros
    memset(z, 0xFF, sizeof z); CHECK(!chs::parse(z, 16, x, y));    // all ones
    // byte 0 is always 0 on this chip: the old 5-byte reading saw that as "no finger" every time
    CHECK(f[0] == 0 && chs::parse(f, 16, x, y));
    printf("chsc6x_test: %s\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
