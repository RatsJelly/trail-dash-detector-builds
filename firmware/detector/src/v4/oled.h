// fw 2.6: a small SSD1306 (128x64, I2C) driver for the Heltec V4's status screen. Text only: a 21x8 grid of 6x8 cells.
// If the panel doesn't answer (at boot or any later write), it is dropped and every other call does nothing until
// oledRetry() finds it again.
#pragma once
#include <stdint.h>
#include "minitft.h"
bool oledBegin(int sda, int scl, int rst, uint8_t addr);
bool oledPresent();
bool oledRetry();   // after the panel stopped answering: probe and re-init it (no power or reset pulse)
void oledClear();
void oledText(int col, int row, const char* s);   // clipped at every edge; non-printable characters draw as '?'
// fw 2.55 (owner: "make the output on the v4 ... more presentable"): pixel drawing for the designed pages (oledui)
void oledPixel(int x, int y, bool on = true);
void oledFill(int x, int y, int w, int h, bool on = true);              // a filled box (on = lit, off = cleared)
void oledFrame(int x, int y, int w, int h);                             // a 1-px box outline
void oledHLine(int x, int y, int w, bool dotted = false);
int oledTextPx(int x, int y, const char* s, bool inv = false, int scale = 1, int maxW = 128);   // any y; returns its width
int oledTextW(const char* s, int scale = 1);                            // width a string would take (6 px per char at scale 1)
void oledIcon(int x, int y, const uint16_t* rows, int w, int h, bool inv = false);   // rows: one word per row, bit 15 = left (w <= 16)
void oledPush();
const uint8_t* oledBuffer();
void oledPower(bool on);   // fw 2.10: panel on/off (the screen saver); re-init turns it on
bool oledIsOn();
void oledDim(bool dim);   // fw 2.48: contrast low (dimmed) or normal                       // 1024 bytes, SSD1306 page order (8 pages of 128 columns)
// fw 2.45: other outputs for the same text screen (see oled.cpp)
bool oledBeginTft(const TftCfg& c);                            // the board's own small color panel
bool oledAddOled(int sda, int scl, uint8_t addr, bool sh1106); // an add-on I2C OLED (Wire1)
bool oledAddTft(const TftCfg& c);                              // an add-on SPI color panel
void oledRemoveAddons();
