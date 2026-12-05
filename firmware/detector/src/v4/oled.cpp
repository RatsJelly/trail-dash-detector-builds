// fw 2.6: SSD1306 128x64 over I2C. See oled.h.
#include "oled.h"
#include <Arduino.h>
#include <Wire.h>
#include <string.h>
#include "boards.h"
#include "minitft.h"

namespace {
uint8_t fb[1024];
// 5x7 font, ASCII 32-126, one byte per column (bit 0 at the top)
const uint8_t FONT[95 * 5] = {
0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x5F,0x00,0x00, 0x00,0x07,0x00,0x07,0x00, 0x14,0x7F,0x14,0x7F,0x14,
0x24,0x2A,0x7F,0x2A,0x12, 0x23,0x13,0x08,0x64,0x62, 0x36,0x49,0x56,0x20,0x50, 0x00,0x08,0x07,0x03,0x00,
0x00,0x1C,0x22,0x41,0x00, 0x00,0x41,0x22,0x1C,0x00, 0x2A,0x1C,0x7F,0x1C,0x2A, 0x08,0x08,0x3E,0x08,0x08,
0x00,0x80,0x70,0x30,0x00, 0x08,0x08,0x08,0x08,0x08, 0x00,0x00,0x60,0x60,0x00, 0x20,0x10,0x08,0x04,0x02,
0x3E,0x51,0x49,0x45,0x3E, 0x00,0x42,0x7F,0x40,0x00, 0x72,0x49,0x49,0x49,0x46, 0x21,0x41,0x49,0x4D,0x33,
0x18,0x14,0x12,0x7F,0x10, 0x27,0x45,0x45,0x45,0x39, 0x3C,0x4A,0x49,0x49,0x31, 0x41,0x21,0x11,0x09,0x07,
0x36,0x49,0x49,0x49,0x36, 0x46,0x49,0x49,0x29,0x1E, 0x00,0x00,0x14,0x00,0x00, 0x00,0x40,0x34,0x00,0x00,
0x00,0x08,0x14,0x22,0x41, 0x14,0x14,0x14,0x14,0x14, 0x00,0x41,0x22,0x14,0x08, 0x02,0x01,0x59,0x09,0x06,
0x3E,0x41,0x5D,0x59,0x4E, 0x7C,0x12,0x11,0x12,0x7C, 0x7F,0x49,0x49,0x49,0x36, 0x3E,0x41,0x41,0x41,0x22,
0x7F,0x41,0x41,0x41,0x3E, 0x7F,0x49,0x49,0x49,0x41, 0x7F,0x09,0x09,0x09,0x01, 0x3E,0x41,0x41,0x51,0x73,
0x7F,0x08,0x08,0x08,0x7F, 0x00,0x41,0x7F,0x41,0x00, 0x20,0x40,0x41,0x3F,0x01, 0x7F,0x08,0x14,0x22,0x41,
0x7F,0x40,0x40,0x40,0x40, 0x7F,0x02,0x1C,0x02,0x7F, 0x7F,0x04,0x08,0x10,0x7F, 0x3E,0x41,0x41,0x41,0x3E,
0x7F,0x09,0x09,0x09,0x06, 0x3E,0x41,0x51,0x21,0x5E, 0x7F,0x09,0x19,0x29,0x46, 0x26,0x49,0x49,0x49,0x32,
0x03,0x01,0x7F,0x01,0x03, 0x3F,0x40,0x40,0x40,0x3F, 0x1F,0x20,0x40,0x20,0x1F, 0x3F,0x40,0x38,0x40,0x3F,
0x63,0x14,0x08,0x14,0x63, 0x03,0x04,0x78,0x04,0x03, 0x61,0x59,0x49,0x4D,0x43, 0x00,0x7F,0x41,0x41,0x41,
0x02,0x04,0x08,0x10,0x20, 0x00,0x41,0x41,0x41,0x7F, 0x04,0x02,0x01,0x02,0x04, 0x40,0x40,0x40,0x40,0x40,
0x00,0x03,0x07,0x08,0x00, 0x20,0x54,0x54,0x78,0x40, 0x7F,0x28,0x44,0x44,0x38, 0x38,0x44,0x44,0x44,0x28,
0x38,0x44,0x44,0x28,0x7F, 0x38,0x54,0x54,0x54,0x18, 0x00,0x08,0x7E,0x09,0x02, 0x18,0xA4,0xA4,0x9C,0x78,
0x7F,0x08,0x04,0x04,0x78, 0x00,0x44,0x7D,0x40,0x00, 0x20,0x40,0x40,0x3D,0x00, 0x7F,0x10,0x28,0x44,0x00,
0x00,0x41,0x7F,0x40,0x00, 0x7C,0x04,0x78,0x04,0x78, 0x7C,0x08,0x04,0x04,0x78, 0x38,0x44,0x44,0x44,0x38,
0xFC,0x18,0x24,0x24,0x18, 0x18,0x24,0x24,0x18,0xFC, 0x7C,0x08,0x04,0x04,0x08, 0x48,0x54,0x54,0x54,0x24,
0x04,0x04,0x3F,0x44,0x24, 0x3C,0x40,0x40,0x20,0x7C, 0x1C,0x20,0x40,0x20,0x1C, 0x3C,0x40,0x30,0x40,0x3C,
0x44,0x28,0x10,0x28,0x44, 0x4C,0x90,0x90,0x90,0x7C, 0x44,0x64,0x54,0x4C,0x44, 0x00,0x08,0x36,0x41,0x00,
0x00,0x00,0x77,0x00,0x00, 0x00,0x41,0x36,0x08,0x00, 0x02,0x01,0x02,0x04,0x02
};
// fw 2.45 (owner: every board gets some screen): the same 128x64 text buffer can go to up to four outputs: the board's
// own I2C OLED (Wire), the board's own small color panel (minitft slot 0), an add-on I2C OLED (Wire1) and an add-on
// color panel (slot 1), the add-ons set from the app (DISP). Each is dropped quietly if it stops answering.
struct Mono { TwoWire* w = nullptr; uint8_t addr = 0x3C; bool sh1106 = false; bool present = false; bool on = false;
              uint8_t last[1024]; bool drawn = false; };   // fw 2.47 (Detector Gemini 34/37): what the panel shows now
Mono mono[2];   // 0 the board's own, 1 the add-on
bool tftOwn = false, tftAdd = false;

bool cmds(Mono& m, const uint8_t* c, size_t n) {
    m.w->beginTransmission(m.addr); m.w->write((uint8_t)0x00);
    for (size_t i = 0; i < n; i++) m.w->write(c[i]);
    return m.w->endTransmission() == 0;
}
const uint8_t INIT[] = { 0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00,
                         0xA1, 0xC8, 0xDA, 0x12, 0x81, 0x7F, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0x2E, 0xAF };
bool probeAndInit(Mono& m) {
    if (!m.w) return false;
    m.w->beginTransmission(m.addr);
    if (m.w->endTransmission() != 0) return false;
    m.on = cmds(m, INIT, sizeof INIT);   // INIT ends with 0xAF: display on
    m.drawn = false;
    return m.on;
}
/** fw 2.47 (Detector Gemini 34/37): only the 128-byte pages that changed go over I2C; nothing when the frame is the same. */
void pushMono(Mono& m) {
    if (!m.present) return;
    bool dirty[8]; bool any = false;
    for (int pg = 0; pg < 8; pg++) { dirty[pg] = !m.drawn || memcmp(m.last + pg * 128, fb + pg * 128, 128) != 0; any |= dirty[pg]; }
    if (!any) return;
    memcpy(m.last, fb, sizeof m.last); m.drawn = true;
    if (m.sh1106) {   // fw 2.28 (T-Beam Supreme): an SH1106 has 132 columns (the panel starts at column 2) and only page addressing
        for (int pg = 0; pg < 8; pg++) {
            if (!dirty[pg]) continue;
            const uint8_t at[] = { (uint8_t)(0xB0 | pg), 0x02, 0x10 };
            if (!cmds(m, at, sizeof at)) { m.present = false; m.drawn = false; return; }
            for (int i = 0; i < 128; i += 64) {
                m.w->beginTransmission(m.addr); m.w->write((uint8_t)0x40); m.w->write(fb + pg * 128 + i, 64);
                if (m.w->endTransmission() != 0) { m.present = false; m.drawn = false; return; }
            }
        }
        return;
    }
    int first = 0, lastPg = 7;
    while (!dirty[first]) first++;
    while (!dirty[lastPg]) lastPg--;
    const uint8_t win[] = { 0x21, 0, 127, 0x22, (uint8_t)first, (uint8_t)lastPg };   // columns 0-127, the changed pages
    if (!cmds(m, win, sizeof win)) { m.present = false; m.drawn = false; return; }
    for (int i = first * 128; i < (lastPg + 1) * 128; i += 64) {   // 64 data bytes + the 0x40 prefix fit the 128-byte Wire buffer
        m.w->beginTransmission(m.addr); m.w->write((uint8_t)0x40); m.w->write(fb + i, 64);
        if (m.w->endTransmission() != 0) { m.present = false; m.drawn = false; return; }   // stopped answering: drop it, keep the loop moving
    }
}
void powerMono(Mono& m, bool on) {
    if (!m.present || on == m.on) return;
    const uint8_t c = on ? 0xAF : 0xAE;
    if (!cmds(m, &c, 1)) { m.present = false; return; }
    m.on = on;
}
bool lit = true;
}

bool oledBegin(int sda, int scl, int rst, uint8_t addr) {
    memset(fb, 0, sizeof fb);
    if (TD_VEXT_PIN >= 0) { pinMode(TD_VEXT_PIN, OUTPUT); digitalWrite(TD_VEXT_PIN, TD_VEXT_ON); delay(50); }   // Vext on (fw 2.28: its level from the board)
    if (sda < 0 || scl < 0) return false;   // fw 2.45: no built-in OLED (an add-on or a color panel instead)
    if (rst >= 0) { pinMode(rst, OUTPUT); digitalWrite(rst, LOW); delay(10); digitalWrite(rst, HIGH); delay(10); }
    Wire.begin(sda, scl); Wire.setClock(400000);
    Wire.setTimeOut(10);   // a stuck bus costs at most 10 ms per transaction, and the panel is then dropped
    mono[0].w = &Wire; mono[0].addr = addr; mono[0].sh1106 = TD_OLED_SH1106;
    mono[0].present = probeAndInit(mono[0]);   // nobody at the address: stay silent from here on
    if (mono[0].present) lit = true;
    return mono[0].present;
}
bool oledBeginTft(const TftCfg& c) { tftOwn = tftBegin(0, c); return tftOwn; }
bool oledAddOled(int sda, int scl, uint8_t addr, bool sh1106) {
    mono[1] = Mono();
    if (sda < 0 || scl < 0 || sda == scl) return false;
    Wire1.begin(sda, scl); Wire1.setClock(400000); Wire1.setTimeOut(10);
    mono[1].w = &Wire1; mono[1].addr = addr; mono[1].sh1106 = sh1106;
    mono[1].present = probeAndInit(mono[1]);
    return mono[1].present;
}
bool oledAddTft(const TftCfg& c) { tftAdd = tftBegin(1, c); return tftAdd; }
void oledRemoveAddons() {
    if (mono[1].present) powerMono(mono[1], false);
    mono[1] = Mono();
    if (tftAdd) { tftEnd(1); tftAdd = false; }
}

bool oledRetry() {
    for (auto& m : mono) if (m.w && !m.present && (m.present = probeAndInit(m))) lit = true;   // re-init turns it on
    return oledPresent();
}

bool oledPresent() { return mono[0].present || mono[1].present || tftOwn || tftAdd; }
void oledClear() { memset(fb, 0, sizeof fb); }
const uint8_t* oledBuffer() { return fb; }

void oledText(int col, int row, const char* s) {
    if (!s || row < 0 || row >= 8) return;
    for (int c = col; *s; s++, c++) {
        if (c < 0) continue;
        if (c >= 21) break;
        unsigned char ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) ch = '?';
        uint8_t* dst = fb + row * 128 + c * 6;
        memcpy(dst, FONT + (ch - 32) * 5, 5);
        dst[5] = 0;
    }
}

// ---------------------------------------------------------------- fw 2.55: pixel drawing (oledui's pages)
void oledPixel(int x, int y, bool on) {
    if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
    uint8_t& b = fb[(y >> 3) * 128 + x];
    if (on) b |= (uint8_t)(1 << (y & 7)); else b &= (uint8_t)~(1 << (y & 7));
}
void oledFill(int x, int y, int w, int h, bool on) {
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) oledPixel(x + i, y + j, on);
}
void oledFrame(int x, int y, int w, int h) {
    for (int i = 0; i < w; i++) { oledPixel(x + i, y); oledPixel(x + i, y + h - 1); }
    for (int j = 0; j < h; j++) { oledPixel(x, y + j); oledPixel(x + w - 1, y + j); }
}
void oledHLine(int x, int y, int w, bool dotted) { for (int i = 0; i < w; i++) if (!dotted || !(i & 1)) oledPixel(x + i, y); }
int oledTextW(const char* s, int scale) { int n = s ? (int)strlen(s) : 0; return n ? (n * 6 - 1) * scale : 0; }
int oledTextPx(int x, int y, const char* s, bool inv, int scale, int maxW) {
    if (!s) return 0;
    if (scale < 1) scale = 1;
    const int x0 = x;
    for (; *s; s++) {
        if (x - x0 + 5 * scale > maxW) break;   // whole characters only: never half a letter
        unsigned char ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const uint8_t* g = FONT + (ch - 32) * 5;
        for (int c = 0; c < 5; c++) for (int r = 0; r < 8; r++) {
            const bool lit = (g[c] >> r) & 1;
            if (lit) oledFill(x + c * scale, y + r * scale, scale, scale, !inv);
        }
        x += 6 * scale;
    }
    return x - x0 - (x > x0 ? scale : 0);
}
void oledIcon(int x, int y, const uint16_t* rows, int w, int h, bool inv) {
    for (int j = 0; j < h; j++) for (int i = 0; i < w && i < 16; i++) if ((rows[j] >> (15 - i)) & 1) oledPixel(x + i, y + j, !inv);
}

void oledPush() {
    pushMono(mono[0]); pushMono(mono[1]);
    if (tftOwn) tftPushMono(0, fb);
    if (tftAdd) tftPushMono(1, fb);
}

/** fw 2.48 (owner chose, Detector Gemini 34): the I2C OLEDs at half contrast (0x7F, was 0xCF), and very low (0x10) once
 *  dimmed. Color panels keep their backlight (on or off). */
void oledDim(bool dim) {
    const uint8_t c[] = { 0x81, (uint8_t)(dim ? 0x10 : 0x7F) };
    for (Mono& m : mono) if (m.present && m.on) { if (!cmds(m, c, sizeof c)) m.present = false; }
}
void oledPower(bool on) {   // fw 2.10
    lit = on;
    powerMono(mono[0], on); powerMono(mono[1], on);
    if (tftOwn) tftBacklight(0, on);
    if (tftAdd) tftBacklight(1, on);
}
bool oledIsOn() { return oledPresent() && lit; }
