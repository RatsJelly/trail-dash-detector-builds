// fw 2.3 (2.4: ST7789 panels, capacitive touch, no-screen builds): the drawing target for main.cpp. On the boards LovyanGFX drives (every board, from fw 2.3) `tft` is
// the panel itself on 320x240 boards (a full-colour off-screen copy doesn't fit the ESP32's memory next to Wi-Fi
// and Bluetooth); other sizes get a 320x240 canvas pushed scaled (later phases). The host render harness
// (TD_HOST) keeps its logging stub. Three helpers cover the calls that differ from TFT_eSPI.
#pragma once
#include <stdint.h>
#include "boards.h"

// colours used by name (TFT_eSPI's names clash with LovyanGFX's own)
constexpr uint16_t TD_BLACK = 0x0000, TD_WHITE = 0xFFFF, TD_RED = 0xF800, TD_DARKGREY = 0x7BEF;

#ifdef TD_HOST
#include <TFT_eSPI.h>
inline TFT_eSPI tft;
inline TFT_eSPI& touchDev() { return tft; }
inline void gfxBegin() { tft.init(); tft.setRotation(TD_ROTATION); }
inline void gfxPush() {}
inline int32_t textW(const char* s, uint8_t font) { return tft.textWidth(s, font); }
inline void arcTE(int32_t x, int32_t y, int32_t r, int32_t ir, uint32_t a0, uint32_t a1, uint16_t fg, uint16_t bg, bool smooth) {
    tft.drawArc(x, y, r, ir, a0, a1, fg, bg, smooth);
}
#else
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#if !TD_HAS_DISPLAY
// fw 2.4: no screen. Nothing draws (setup and loop skip the UI); the object only lets the UI code compile.
class TdLgfx : public lgfx::LGFX_Device {};
#else
class TdLgfx : public lgfx::LGFX_Device {
#if defined(TD_PANEL_ILI9341)
    lgfx::Panel_ILI9341 _panel;
#elif defined(TD_PANEL_ST7789)
    lgfx::Panel_ST7789 _panel;
#elif defined(TD_PANEL_ST7796)
    lgfx::Panel_ST7796 _panel;   // fw 2.5: 3.5" 320x480
#endif
    lgfx::Bus_SPI _bus;
#if defined(TD_TOUCH_CST816)
    lgfx::Touch_CST816S _touch;   // fw 2.4: CST820 panels speak the same protocol
#elif defined(TD_TOUCH_GT911)
    lgfx::Touch_GT911 _touch;
#elif defined(TD_TOUCH_FT6336)
    lgfx::Touch_FT5x06 _touch;   // fw 2.5: FT6336 (Freenove S3)
#elif TD_TOUCH_XPT_SPI
    lgfx::Touch_XPT2046 _touch;  // fw 2.5: on the screen's own SPI bus
#endif
 public:
    TdLgfx() {
        { auto c = _bus.config();
          c.spi_host = TD_SPI_HOST; c.spi_mode = 0; c.freq_write = TD_SPI_FREQ; c.freq_read = 16000000;
          c.spi_3wire = false; c.use_lock = true; c.dma_channel = SPI_DMA_CH_AUTO;
          c.pin_sclk = TD_LCD_SCLK; c.pin_mosi = TD_LCD_MOSI; c.pin_miso = TD_LCD_MISO; c.pin_dc = TD_LCD_DC;
          _bus.config(c); _panel.setBus(&_bus); }
        { auto c = _panel.config();
          c.pin_cs = TD_LCD_CS; c.pin_rst = TD_LCD_RST; c.pin_busy = -1;
          c.panel_width = TD_PANEL_W; c.panel_height = TD_PANEL_H; c.memory_width = TD_PANEL_W; c.memory_height = TD_PANEL_H;
          c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0; c.dummy_read_pixel = 8; c.dummy_read_bits = 1;
          c.readable = TD_LCD_MISO >= 0; c.invert = TD_INVERT; c.rgb_order = TD_RGB_ORDER; c.dlen_16bit = false;
          c.bus_shared = TD_SD_SHARED || TD_TOUCH_XPT_SPI;   // fw 2.5: microSD or touch on the same bus
          _panel.config(c); }
#if TD_TOUCH_XPT_SPI
        { auto c = _touch.config();
          c.x_min = 0; c.x_max = 4095; c.y_min = 0; c.y_max = 4095;
          c.pin_int = -1; c.bus_shared = true; c.offset_rotation = 0;
          c.spi_host = TD_SPI_HOST; c.freq = 1000000;
          c.pin_sclk = TD_LCD_SCLK; c.pin_mosi = TD_LCD_MOSI; c.pin_miso = TD_LCD_MISO; c.pin_cs = TD_T_CS;
          _touch.config(c); _panel.setTouch(&_touch); }
#elif TD_TOUCH_LGFX
        { auto c = _touch.config();
          c.x_min = 0; c.x_max = TD_PANEL_W - 1; c.y_min = 0; c.y_max = TD_PANEL_H - 1;
          c.pin_int = TD_TP_INT; c.pin_rst = TD_TP_RST; c.bus_shared = false; c.offset_rotation = 0;
          c.i2c_port = 0; c.i2c_addr = TD_TP_ADDR; c.pin_sda = TD_TP_SDA; c.pin_scl = TD_TP_SCL; c.freq = 400000;
          _touch.config(c); _panel.setTouch(&_touch); }
#endif
        setPanel(&_panel);   // the backlight stays with main.cpp's PWM (blBegin/blWrite), as before
    }
};
#endif
#if TD_CANVAS
// fw 2.5: the UI draws into a 320x240 canvas (`tft`); after each draw it's pushed to the panel (`lcd`) scaled to fill.
// 16-bit in PSRAM (S3 boards); 8-bit (RGB332, 77 KB) on an ESP32 without PSRAM, made before Wi-Fi and Bluetooth start.
inline TdLgfx lcd;
inline lgfx::LGFX_Sprite tft(&lcd);
inline TdLgfx& touchDev() { return lcd; }
inline bool gfxCanvasOk = false;
inline void gfxBegin() {
    lcd.init(); lcd.setRotation(TD_ROTATION); lcd.fillScreen(0);
    tft.setColorDepth(TD_PSRAM ? 16 : 8); tft.setPsram(TD_PSRAM);
    gfxCanvasOk = tft.createSprite(320, 240) != nullptr;
    if (!gfxCanvasOk) { lcd.setTextColor(0xFFFF); lcd.drawString("Not enough memory for the screen", 10, 10, 2); }
}
inline void gfxPush() {
    if (gfxCanvasOk) tft.pushRotateZoom(&lcd, lcd.width() / 2.0f, lcd.height() / 2.0f, 0.0f, lcd.width() / 320.0f, lcd.height() / 240.0f);
}
#else
inline TdLgfx tft;
inline TdLgfx& touchDev() { return tft; }
inline void gfxBegin() { if (TD_HAS_DISPLAY) { tft.init(); tft.setRotation(TD_ROTATION); } }
inline void gfxPush() {}   // drawn straight to the panel on this board
#endif
/** TFT_eSPI's textWidth(string, font number). */
inline int32_t textW(const char* s, uint8_t font) {
    const lgfx::IFont* was = tft.getFont();
    tft.setTextFont(font); const int32_t w = tft.textWidth(s); tft.setFont(was);
    return w;
}
/** TFT_eSPI's drawArc: outer radius r, inner ir, angles from 6 o'clock clockwise, start may be past the end
 *  (wraps). LovyanGFX counts from 3 o'clock clockwise: +90. */
inline void arcTE(int32_t x, int32_t y, int32_t r, int32_t ir, uint32_t a0, uint32_t a1, uint16_t fg, uint16_t, bool) {
    float s = (float)a0 + 90.0f, e = (float)a1 + 90.0f;
    if (a1 <= a0) e += 360.0f;
    tft.fillArc(x, y, ir, r, s, e, fg);
}
#endif
