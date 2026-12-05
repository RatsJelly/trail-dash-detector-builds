// fw 2.57: see cst3xx.h.
#include "cst3xx.h"
#include <Arduino.h>
#include <Wire.h>

namespace cst {
namespace {
Chip found = Chip::NONE;
uint32_t lookAt = 0;
constexpr uint8_t A328 = 0x1A, A3530 = 0x58;
bool ack(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }
bool rd16(uint16_t reg, uint8_t* b, int n) {   // CST328: register high byte first, then a repeated-start read
    Wire.beginTransmission(A328); Wire.write((uint8_t)(reg >> 8)); Wire.write((uint8_t)reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)A328, n) != n) return false;
    for (int i = 0; i < n; i++) b[i] = (uint8_t)Wire.read();
    return true;
}
bool wr16(uint16_t reg, const uint8_t* b, int n) {
    Wire.beginTransmission(A328); Wire.write((uint8_t)(reg >> 8)); Wire.write((uint8_t)reg);
    for (int i = 0; i < n; i++) Wire.write(b[i]);
    return Wire.endTransmission() == 0;
}
bool cmd32(uint32_t c, uint8_t* b, int n) {   // CST3530: a 4-byte command word, high byte first, then (optionally) a read
    Wire.beginTransmission(A3530);
    for (int s = 24; s >= 0; s -= 8) Wire.write((uint8_t)(c >> s));
    if (Wire.endTransmission(n == 0) != 0) return false;
    if (!n) return true;
    if (Wire.requestFrom((int)A3530, n) != n) return false;
    for (int i = 0; i < n; i++) b[i] = (uint8_t)Wire.read();
    return true;
}
void look() {
    if (ack(A328)) { found = Chip::CST328; wr16(0xD109, nullptr, 0); }   // normal (reporting) mode
    else if (ack(A3530)) found = Chip::CST3530;
}
}  // namespace

bool parse328(const uint8_t* b, int count, int& x, int& y) {
    if ((count & 0x0F) == 0 || b[6] != 0xAB) return false;   // no finger, or not a report (0xAB marks one)
    x = (b[1] << 4) | (b[3] >> 4);
    y = (b[2] << 4) | (b[3] & 0x0F);
    return true;
}
bool parse3530(const uint8_t* b, int& x, int& y) {
    if (b[2] == 0xFF || (b[3] & 0x0F) == 0 || (b[3] >> 4) != 0) return false;   // busy, no finger, or a key report
    x = b[4] | ((b[7] & 0x0F) << 8);
    y = b[5] | ((b[7] & 0xF0) << 4);
    return true;
}

void begin(int sda, int scl, int rst) {
    Wire.begin(sda, scl); Wire.setClock(400000); Wire.setTimeOut(10);
    if (rst >= 0) { pinMode(rst, OUTPUT); digitalWrite(rst, HIGH); delay(10); digitalWrite(rst, LOW); delay(10); digitalWrite(rst, HIGH); delay(200); }
    look();
}
Chip chip() { return found; }
bool read(int& x, int& y) {
    if (found == Chip::NONE) {   // not answering yet: look again, at most every 2 s
        const uint32_t now = millis();
        if (now - lookAt < 2000) return false;
        lookAt = now; look();
        if (found == Chip::NONE) return false;
    }
    if (found == Chip::CST328) {
        uint8_t n = 0, b[27];
        if (!rd16(0xD005, &n, 1)) return false;
        bool ok = (n & 0x0F) && rd16(0xD000, b, sizeof b) && parse328(b, n, x, y);
        const uint8_t zero = 0; wr16(0xD005, &zero, 1);   // ready for the next report
        return ok;
    }
    uint8_t b[9];
    if (!cmd32(0xD0070000u, b, sizeof b)) return false;
    const bool ok = parse3530(b, x, y);
    cmd32(0xD00002ABu, nullptr, 0);   // acknowledge the report
    return ok;
}
}  // namespace cst
