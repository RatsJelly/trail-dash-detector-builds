// fw 2.47: see minitouch.h.
#include "minitouch.h"
#include <stdio.h>
#include <string.h>

bool touchParse(const char* tail, TouchCfg& t) {
    t = TouchCfg();
    while (tail && *tail == ' ') tail++;
    if (!tail || !*tail) return true;
    char kind[8] = ""; long v[4] = {-1, -1, -1, -1};
    const int n = sscanf(tail, "TOUCH %7s %ld %ld %ld %ld", kind, &v[0], &v[1], &v[2], &v[3]);
    if (strcmp(kind, "xpt") == 0) {
        if (n < 4) return false;   // MISO, CS and IRQ (-1 when not wired)
        t.kind = 1;
    } else if (strcmp(kind, "cap") == 0) {
        if (n < 5) return false;   // SDA, SCL, RST and IRQ (-1 when not wired)
        t.kind = 2;
    } else return false;
    for (long x : v) if (x < -1 || x > 48) return false;
    t.a = (int8_t)v[0]; t.b = (int8_t)v[1]; t.c = (int8_t)v[2]; t.d = (int8_t)v[3];
    if (t.a < 0 || t.b < 0 || t.a == t.b) return false;
    return true;
}

bool xptDown(uint16_t z1, uint16_t z2) {
    const int z = (int)z1 + 4095 - (int)z2;   // as TFT_eSPI and LovyanGFX read it
    return z1 > 0 && z > 350;
}

int capFingers(TouchChip chip, uint8_t s) {
    switch (chip) {
        case TC_CST: return s <= 1 ? s : 0;                          // register 0x02: 0 or 1 finger
        case TC_FT:  { const int n = s & 0x0F; return n <= 2 ? n : 0; }   // TD_STATUS: up to 2; anything else is noise
        case TC_GT:  return (s & 0x80) ? (s & 0x0F) : -1;            // 0x814E: buffer-ready bit, then the count
        default: return 0;
    }
}

#if defined(ESP_PLATFORM)
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
void* tftBus(int slot);   // minitft.cpp

namespace {
TouchCfg cfg; TouchChip chip = TC_NONE; bool on = false; SPIClass* spi = nullptr;
uint8_t addr = 0; bool last = false;

bool rd(uint8_t a, uint16_t reg, bool wide, uint8_t* b, int n) {
    Wire1.beginTransmission(a);
    if (wide) Wire1.write((uint8_t)(reg >> 8));
    Wire1.write((uint8_t)reg);
    if (Wire1.endTransmission(false) != 0) return false;
    if (Wire1.requestFrom((int)a, n) != n) return false;
    for (int i = 0; i < n; i++) b[i] = (uint8_t)Wire1.read();
    return true;
}
void wr(uint8_t a, uint16_t reg, bool wide, uint8_t v) {
    Wire1.beginTransmission(a);
    if (wide) Wire1.write((uint8_t)(reg >> 8));
    Wire1.write((uint8_t)reg); Wire1.write(v); Wire1.endTransmission();
}
void probe() {
    uint8_t b[1];
    if (rd(0x38, 0x02, false, b, 1)) { chip = TC_FT; addr = 0x38; return; }
    if (rd(0x5D, 0x814E, true, b, 1)) { chip = TC_GT; addr = 0x5D; return; }
    if (rd(0x14, 0x814E, true, b, 1)) { chip = TC_GT; addr = 0x14; return; }
    if (rd(0x15, 0x02, false, b, 1)) { chip = TC_CST; addr = 0x15; wr(0x15, 0xFE, false, 0x01); return; }   // stay awake
    chip = TC_NONE; addr = 0x15;   // a CST816 asleep doesn't answer until touched: keep asking it
}
}

bool touchBegin(const TouchCfg& t, int tftSlot) {
    touchEnd();
    cfg = t; chip = TC_NONE; last = false;
    if (t.kind == 1) {
        spi = (SPIClass*)tftBus(tftSlot);
        if (!spi) return false;
        pinMode(t.b, OUTPUT); digitalWrite(t.b, HIGH);
        if (t.c >= 0) pinMode(t.c, INPUT_PULLUP);
        chip = TC_XPT; on = true;
        return true;
    }
    if (t.kind == 2) {
        if (t.c >= 0) { pinMode(t.c, OUTPUT); digitalWrite(t.c, LOW); delay(10); digitalWrite(t.c, HIGH); delay(60); }
        if (t.d >= 0) pinMode(t.d, INPUT);
        Wire1.begin(t.a, t.b); Wire1.setClock(400000); Wire1.setTimeOut(10);
        on = true; probe();
        return true;
    }
    return false;
}

bool touchDown() {
    if (!on) return false;
    if (chip == TC_XPT) {
        if (cfg.c >= 0 && digitalRead(cfg.c) == HIGH) return false;   // IRQ high: no finger, no bus traffic
        spi->beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
        digitalWrite(cfg.b, LOW);
        spi->transfer(0xB1);                                   // Z1
        const uint16_t z1 = spi->transfer16(0xC0) >> 3;       // Z2, then power down with the IRQ on
        const uint16_t z2 = spi->transfer16(0x00) >> 3;
        digitalWrite(cfg.b, HIGH);
        spi->endTransaction();
        return xptDown(z1, z2);
    }
    if (chip == TC_NONE) {   // a sleeping CST816 answers once touched
        uint8_t b[1];
        if (!rd(0x15, 0x02, false, b, 1)) return false;
        chip = TC_CST; addr = 0x15; wr(0x15, 0xFE, false, 0x01);
        return capFingers(TC_CST, b[0]) > 0;
    }
    uint8_t s[1];
    const bool gt = chip == TC_GT;
    if (!rd(addr, gt ? 0x814E : 0x02, gt, s, 1)) return chip == TC_CST ? false : last;
    const int n = capFingers(chip, s[0]);
    if (gt && n >= 0) wr(addr, 0x814E, true, 0);   // GT911: clear the buffer-ready bit
    if (n >= 0) last = n > 0;
    return last;
}
TouchChip touchChip() { return on ? chip : TC_NONE; }
void touchEnd() {
    if (on && cfg.kind == 2) Wire1.end();
    on = false; chip = TC_NONE; spi = nullptr; cfg = TouchCfg();
}
#else
bool touchBegin(const TouchCfg&, int) { return false; }
bool touchDown() { return false; }
TouchChip touchChip() { return TC_NONE; }
void touchEnd() {}
#endif
