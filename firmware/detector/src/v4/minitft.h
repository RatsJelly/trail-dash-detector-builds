// fw 2.45 (owner: "I want all of the devices to support some sort of screen output"): a small SPI color panel driver
// (ST7735, ST7789, ILI9341) that shows the status pages (the 128x64 text screen, see oled.h) scaled up, in color:
// the Heltec Wireless Tracker's built-in 0.96" ST7735, the T-Embed CC1101's built-in 1.9" ST7789, and an add-on panel
// wired to any board with its pins set from the app. Pins are given at run time; no library needed.
#pragma once
#include <stdint.h>

struct TftCfg {
    uint8_t kind = 0;          // 1 ST7735, 2 ST7789, 3 ILI9341, 4 ST7796 (fw 2.61)
    int8_t sck = -1, mosi = -1, miso = -1, cs = -1, dc = -1, rst = -1, bl = -1;
    bool blHigh = true;        // backlight on when the pin is HIGH
    uint16_t w = 0, h = 0;     // as shown (landscape)
    uint8_t xoff = 0, yoff = 0;
    uint8_t madctl = 0x60;     // rotation / color order bits (landscape, RGB by default)
    bool invert = false;
    bool sharedSpi = false;    // the board's main SPI bus (shared with a radio or card): Arduino's SPI object
    int8_t power = -1; bool powerHigh = true;   // a pin that powers the panel (the Tracker's Vext)
};

/** Starts the panel; false if the config is unusable. */
bool tftBegin(int slot, const TftCfg& c);
/** Draws the 128x64 page-order buffer, scaled to fit and centered; row 0 (the title) in the accent color. Only redraws
 *  when it changed. */
void tftPushMono(int slot, const uint8_t* fb);
void tftBacklight(int slot, bool on);
bool tftReady(int slot);
void tftEnd(int slot);
/** Picks the whole-number scale and margins for a w x h panel (exposed for the host test). */
void tftLayout(uint16_t w, uint16_t h, int& scale, int& x0, int& y0);
