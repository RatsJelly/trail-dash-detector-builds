// fw 2.45: see minitft.h.
#include "minitft.h"
#include <string.h>

void tftLayout(uint16_t w, uint16_t h, int& scale, int& x0, int& y0) {
    scale = (int)(w / 128) < (int)(h / 64) ? (int)(w / 128) : (int)(h / 64);
    if (scale < 1) scale = 1;
    x0 = ((int)w - 128 * scale) / 2; if (x0 < 0) x0 = 0;
    y0 = ((int)h - 64 * scale) / 2; if (y0 < 0) y0 = 0;
}

#if defined(ESP_PLATFORM)
#include <Arduino.h>
#include <SPI.h>

namespace {
struct Slot {
    TftCfg c; bool ready = false; bool lit = false;
    SPIClass* spi = nullptr; uint8_t last[1024]; bool drawn = false;
};
Slot slots[2];
SPIClass* ownSpi = nullptr;   // made on first use: FSPI (the LoRa radios use HSPI; a board whose FSPI is busy refuses an add-on panel)
// 0.0.17b (owner 10:19 AM: the LilyGO's screen "in the color scheme of the website"): the Rockcat Labs site's colours:
// its night-blue background (#0b1220), ink (#e8edf7) and orange accent (#ffa726). The title bar and the icon strip
// down the left in the accent, the rest in ink.
const uint16_t BG = 0x0884, FG = 0xEF7E, ACCENT = 0xFD24;

void cmd(Slot& s, uint8_t c, const uint8_t* d = nullptr, int n = 0) {
    s.spi->beginTransaction(SPISettings(s.c.kind == 1 ? 27000000 : 40000000, MSBFIRST, SPI_MODE0));
    digitalWrite(s.c.cs, LOW);
    digitalWrite(s.c.dc, LOW); s.spi->transfer(c);
    if (n) { digitalWrite(s.c.dc, HIGH); for (int i = 0; i < n; i++) s.spi->transfer(d[i]); }
    digitalWrite(s.c.cs, HIGH);
    s.spi->endTransaction();
}
void window(Slot& s, uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    const uint16_t x1 = x + s.c.xoff, y1 = y + s.c.yoff, x2 = x1 + w - 1, y2 = y1 + h - 1;
    const uint8_t ca[] = {(uint8_t)(x1 >> 8), (uint8_t)x1, (uint8_t)(x2 >> 8), (uint8_t)x2};
    const uint8_t ra[] = {(uint8_t)(y1 >> 8), (uint8_t)y1, (uint8_t)(y2 >> 8), (uint8_t)y2};
    cmd(s, 0x2A, ca, 4); cmd(s, 0x2B, ra, 4);
}
void pixels(Slot& s, const uint16_t* px, int n) {
    s.spi->beginTransaction(SPISettings(s.c.kind == 1 ? 27000000 : 40000000, MSBFIRST, SPI_MODE0));
    digitalWrite(s.c.cs, LOW);
    digitalWrite(s.c.dc, LOW); s.spi->transfer(0x2C); digitalWrite(s.c.dc, HIGH);
    for (int i = 0; i < n; i++) { s.spi->transfer((uint8_t)(px[i] >> 8)); s.spi->transfer((uint8_t)px[i]); }
    digitalWrite(s.c.cs, HIGH);
    s.spi->endTransaction();
}
void fill(Slot& s, uint16_t color) {
    static uint16_t line[480];
    for (int i = 0; i < 480; i++) line[i] = color;
    for (uint16_t y = 0; y < s.c.h; y++) { window(s, 0, y, s.c.w, 1); pixels(s, line, s.c.w > 480 ? 480 : s.c.w); }
}
}

bool tftBegin(int slot, const TftCfg& c) {
    if (slot < 0 || slot > 1) return false;
    Slot& s = slots[slot]; s = Slot(); s.c = c;
    if (c.kind < 1 || c.kind > 4 || c.cs < 0 || c.dc < 0 || c.sck < 0 || c.mosi < 0 || c.w == 0 || c.h == 0 || c.w > 480 || c.h > 480) return false;   // fw 2.61: ST7796, up to 480
    if (c.power >= 0) { pinMode(c.power, OUTPUT); digitalWrite(c.power, c.powerHigh ? HIGH : LOW); delay(30); }
    pinMode(c.cs, OUTPUT); digitalWrite(c.cs, HIGH);
    pinMode(c.dc, OUTPUT);
    if (c.bl >= 0) { pinMode(c.bl, OUTPUT); digitalWrite(c.bl, c.blHigh ? LOW : HIGH); }
    if (!c.sharedSpi && !ownSpi) ownSpi = new SPIClass(FSPI);
    s.spi = c.sharedSpi ? &SPI : ownSpi;
    s.spi->begin(c.sck, c.miso, c.mosi, -1);
    if (c.rst >= 0) { pinMode(c.rst, OUTPUT); digitalWrite(c.rst, LOW); delay(10); digitalWrite(c.rst, HIGH); delay(120); }
    else { cmd(s, 0x01); delay(150); }                       // software reset
    cmd(s, 0x11); delay(120);                                // sleep out
    if (c.kind == 4) {                                       // fw 2.61: ST7796: unlock its extra command set (as its makers' drivers do)
        const uint8_t a = 0xC3, b = 0x96; cmd(s, 0xF0, &a, 1); cmd(s, 0xF0, &b, 1);
    }
    if (c.kind == 1) {                                       // ST7735S: frame rate and power as the 0.96" panels want
        const uint8_t fr[] = {0x01, 0x2C, 0x2D}; cmd(s, 0xB1, fr, 3);
        const uint8_t pw[] = {0xA2, 0x02, 0x84}; cmd(s, 0xC0, pw, 3);
    }
    const uint8_t pix = 0x55; cmd(s, 0x3A, &pix, 1);         // 16 bits per pixel
    cmd(s, 0x36, &c.madctl, 1);
    cmd(s, c.invert ? 0x21 : 0x20);
    cmd(s, 0x13); cmd(s, 0x29); delay(20);                   // normal mode, display on
    s.ready = true;
    fill(s, BG);
    s.lit = true; tftBacklight(slot, true);   // already awake: just the backlight
    return true;
}

void tftPushMono(int slot, const uint8_t* fb) {
    if (slot < 0 || slot > 1) return;
    Slot& s = slots[slot]; if (!s.ready || !fb) return;
    if (s.drawn && memcmp(s.last, fb, 1024) == 0) return;
    int sc, x0, y0; tftLayout(s.c.w, s.c.h, sc, x0, y0);
    static uint16_t line[480];   // fw 2.61: a 480-wide panel at 3x
    // 0.0.17b: the icon strip (its dotted edge at x 11, rows 12, 14, 16) is drawn in the accent; a box without it isn't
    auto at = [&](int x, int y) { return (fb[(y >> 3) * 128 + x] >> (y & 7)) & 1; };
    const bool strip = at(11, 12) && !at(11, 13) && at(11, 14) && !at(11, 15) && at(11, 16);
    static bool stripWas = false;
    if (strip != stripWas) { stripWas = strip; s.drawn = false; }   // the colours change: draw every row
    const int lw = 128 * sc;
    for (int y = 0; y < 64; y++) {
        const int page = y >> 3, bit = y & 7;
        if (s.drawn) {   // fw 2.47 (Detector Gemini 38): only the pixel rows that changed
            bool same = true;
            for (int x = 0; x < 128 && same; x++) same = !(((fb[page * 128 + x] ^ s.last[page * 128 + x]) >> bit) & 1);
            if (same) continue;
        }
        const uint16_t on = y < 11 ? ACCENT : FG;   // fw 2.55: the title bar (rows 0-10) in the accent colour
        for (int x = 0; x < 128; x++) {
            const uint16_t c = (fb[page * 128 + x] >> bit) & 1 ? (strip && x < 12 ? ACCENT : on) : BG;   // 0.0.17b: the strip too
            for (int k = 0; k < sc; k++) line[x * sc + k] = c;
        }
        for (int k = 0; k < sc; k++) { window(s, (uint16_t)x0, (uint16_t)(y0 + y * sc + k), (uint16_t)lw, 1); pixels(s, line, lw); }
    }
    memcpy(s.last, fb, 1024); s.drawn = true;
}

void tftBacklight(int slot, bool on) {
    if (slot < 0 || slot > 1) return;
    Slot& s = slots[slot]; if (!s.ready) return;
    const bool was = s.lit; s.lit = on;
    // fw 2.47 (Detector Gemini 38): off = backlight off, then display off and sleep in, so the driver stops scanning;
    // on = sleep out (ST7735 wants 120 ms, the others 5 ms), display on, then the backlight. RAM keeps the picture.
    if (on && !was) { cmd(s, 0x11); delay(s.c.kind == 1 ? 120 : 10); cmd(s, 0x29); }
    if (s.c.bl >= 0) digitalWrite(s.c.bl, (on == s.c.blHigh) ? HIGH : LOW);
    if (!on && was) { cmd(s, 0x28); cmd(s, 0x10); }
}
bool tftReady(int slot) { return slot >= 0 && slot <= 1 && slots[slot].ready; }
void* tftBus(int slot) { return tftReady(slot) ? (void*)slots[slot].spi : nullptr; }   // fw 2.47: a resistive touch chip on the same wires
void tftEnd(int slot) {
    if (slot < 0 || slot > 1) return;
    Slot& s = slots[slot]; if (!s.ready) return;
    tftBacklight(slot, false); s.ready = false;
}
#else
bool tftBegin(int, const TftCfg&) { return false; }
void tftPushMono(int, const uint8_t*) {}
void tftBacklight(int, bool) {}
bool tftReady(int) { return false; }
void tftEnd(int) {}
#endif
