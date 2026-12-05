// fw 2.62: see chsc6x.h.
#include "chsc6x.h"
#include <Arduino.h>
#include <Wire.h>

namespace chs {
namespace {
constexpr uint8_t ADDR = 0x2E;
constexpr int FRAME = 16;   // the whole frame, as the maker's own driver reads it
}

bool parse(const uint8_t* f, int n, int& x, int& y) {
    if (n < 7) return false;
    bool zeros = true, ones = true;   // all-0x00 / all-0xFF frames are bus glitches
    for (int i = 0; i < 7; i++) { zeros &= f[i] == 0x00; ones &= f[i] == 0xFF; }
    if (zeros || ones) return false;
    const int count = f[2] & 0x0F;
    if (count < 1 || count > 2) return false;                // no finger (or nonsense)
    const int event = f[3] >> 6;
    if (event == 1 || event == 3) return false;              // lifted, or no event
    x = ((f[3] & 0x0F) << 8) | f[4];
    y = ((f[5] & 0x0F) << 8) | f[6];
    return true;
}

void begin(int sda, int scl, int rst) {
    if (rst >= 0) { pinMode(rst, OUTPUT); digitalWrite(rst, LOW); delay(10); digitalWrite(rst, HIGH); delay(100); }
    Wire.begin(sda, scl); Wire.setClock(400000); Wire.setTimeOut(10);
}

bool read(int& x, int& y) {
    Wire.beginTransmission(ADDR); Wire.write((uint8_t)0x00);
    if (Wire.endTransmission(false) != 0) return false;      // no answer (no finger, or asleep)
    uint8_t f[FRAME];
    const int n = Wire.requestFrom((int)ADDR, FRAME);
    for (int i = 0; i < n && i < FRAME; i++) f[i] = (uint8_t)Wire.read();
    return parse(f, n, x, y);
}
}  // namespace chs
