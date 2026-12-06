// fw 2.3 (owner: run on a variety of ESP32 boards): the board profile. One build flag picks the board
// (-DTD_BOARD_<NAME>, set by tools/build_all); with none, the owner's CYD 2.8" ILI9341. Each profile gives the
// board's name and id (for Settings and the web flasher), its screen (the LovyanGFX setup is in gfx.h) and pins,
// and -1 for anything the board doesn't have.
#pragma once

#if !defined(TD_BOARD_CYD28_ILI9341) && !defined(TD_BOARD_CYD28_ST7789) && !defined(TD_BOARD_JC2432W328C) && \
    !defined(TD_BOARD_CYD32C) && !defined(TD_BOARD_HEADLESS_ESP32) && !defined(TD_BOARD_HEADLESS_S3) && \
    !defined(TD_BOARD_HEADLESS_C3) && !defined(TD_BOARD_HEADLESS_C5) && !defined(TD_BOARD_PHANTOM24) && \
    !defined(TD_BOARD_AWOK24) && !defined(TD_BOARD_FNK0103) && !defined(TD_BOARD_CYD35R) && \
    !defined(TD_BOARD_CYD35C) && !defined(TD_BOARD_FNK0104) && !defined(TD_BOARD_WAVESHARE_S3_28) && !defined(TD_BOARD_TDECKPLUS) && \
    !defined(TD_BOARD_HELTEC_V4) && !defined(TD_BOARD_HELTEC_V4_TFT) && !defined(TD_BOARD_HELTEC_V3) && !defined(TD_BOARD_HELTEC_TRACKER) && !defined(TD_BOARD_HELTEC_TRACKER_V2) && \
    !defined(TD_BOARD_TBEAM_SUPREME) && !defined(TD_BOARD_TBEAM12) && !defined(TD_BOARD_VISION_T190) && !defined(TD_BOARD_TBEAM_1W) && !defined(TD_BOARD_TLORA_PAGER) && !defined(TD_BOARD_T3S3) && !defined(TD_BOARD_TEMBED_CC1101) && \
    !defined(TD_BOARD_HELTEC_V4R8) && !defined(TD_BOARD_HELTEC_V4R8_TFT) && !defined(TD_BOARD_TDECK) && !defined(TD_BOARD_VM_E290)
#define TD_BOARD_CYD28_ILI9341 1   // the default (the owner's board; the reference build)
#endif

#if defined(TD_BOARD_CYD28_ILI9341)
// ESP32-2432S028R, older batch: ILI9341 240x320 on HSPI, XPT2046 resistive touch (bit-banged), RGB LED, light
// sensor, microSD on VSPI. Tested.
#define TD_BOARD_ID "cyd28_ili9341"
#define TD_BOARD_NAME "CYD 2.8\" ILI9341"
#define TD_IMU_SDA 27   // fw 2.22 (owner: the detector as a tilt sensor): an optional I2C accelerometer on CN1 (27 SDA, 22 SCL)
#define TD_IMU_SCL 22
#define TD_PANEL_ILI9341 1
#define TD_PANEL_W 240            // the panel as built (portrait); shown landscape
#define TD_PANEL_H 320
#define TD_ROTATION 1
#define TD_INVERT 0
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST      // HSPI
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 14
#define TD_LCD_MOSI 13
#define TD_LCD_MISO 12
#define TD_LCD_DC 2
#define TD_LCD_CS 15
#define TD_LCD_RST -1
#define TD_BL_PIN 21
#define TD_TOUCH_XPT_BITBANG 1
#define TD_T_CLK 25
#define TD_T_MOSI 32
#define TD_T_MISO 39
#define TD_T_CS 33
#define TD_LED_R 4
#define TD_LED_G 16
#define TD_LED_B 17
#define TD_LDR_PIN 34
#define TD_BOOT_PIN 0
#define TD_SD_CS 5                 // on VSPI's own pins (18, 19, 23)
#define TD_SD_VSPI 1
#endif

// fw 2.4 (phase 2): the other 320x240 ESP32 boards. Pins from the makers' and community pinouts (Beta until someone
// runs them): the 2.8" CYD's 2-USB batch (ST7789), the Guition JC2432W328C and the Sunton ESP32-2432S032C.
#if defined(TD_BOARD_CYD28_ST7789)
// ESP32-2432S028R v3, USB-C + micro USB: the same board as the original with an ST7789 panel.
#define TD_BOARD_ID "cyd28_st7789"
#define TD_BOARD_NAME "CYD 2.8\" ST7789"
#define TD_IMU_SDA 27   // fw 2.22: optional I2C accelerometer on CN1
#define TD_IMU_SCL 22
#define TD_PANEL_ST7789 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 1
#define TD_INVERT 0
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 14
#define TD_LCD_MOSI 13
#define TD_LCD_MISO 12
#define TD_LCD_DC 2
#define TD_LCD_CS 15
#define TD_LCD_RST -1
#define TD_BL_PIN 21
#define TD_TOUCH_XPT_BITBANG 1
#define TD_T_CLK 25
#define TD_T_MOSI 32
#define TD_T_MISO 39
#define TD_T_CS 33
#define TD_LED_R 4
#define TD_LED_G 16
#define TD_LED_B 17
#define TD_LDR_PIN 34
#define TD_BOOT_PIN 0
#define TD_SD_CS 5
#define TD_SD_VSPI 1
#endif

#if defined(TD_BOARD_JC2432W328C) || defined(TD_BOARD_CYD32C)
// Guition JC2432W328C (2.8", CST820) and Sunton ESP32-2432S032C (3.2", GT911): ST7789 IPS on HSPI, backlight 27,
// capacitive touch on I2C (SDA 33, SCL 32, INT 21, RST 25), RGB LED 4/16/17, light sensor 34, microSD on VSPI.
#if defined(TD_BOARD_JC2432W328C)
#define TD_BOARD_ID "jc2432w328c"
#define TD_BOARD_NAME "JC2432W328C 2.8\""
#define TD_TOUCH_CST816 1          // the CST820 speaks the CST816 protocol
#define TD_TP_ADDR 0x15
#else
#define TD_BOARD_ID "cyd32c"
#define TD_BOARD_NAME "CYD 3.2\" capacitive"
#define TD_TOUCH_GT911 1
#define TD_TP_ADDR 0x5D
#endif
#define TD_PANEL_ST7789 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 1
#define TD_INVERT 1                // IPS panels
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 14
#define TD_LCD_MOSI 13
#define TD_LCD_MISO 12
#define TD_LCD_DC 2
#define TD_LCD_CS 15
#define TD_LCD_RST -1
#define TD_BL_PIN 27
#define TD_TOUCH_LGFX 1
#define TD_TP_SDA 33
#define TD_TP_SCL 32
#define TD_TP_INT 21
#define TD_TP_RST 25
#define TD_LED_R 4
#define TD_LED_G 16
#define TD_LED_B 17
#define TD_LDR_PIN 34
#define TD_BOOT_PIN 0
#define TD_SD_CS 5
#define TD_SD_VSPI 1
#endif

// fw 2.5 (phase 3, and the three held back in 2.4 once their pins were confirmed). Beta.
#if defined(TD_BOARD_PHANTOM24) || defined(TD_BOARD_FNK0103) || defined(TD_BOARD_CYD35R) || defined(TD_BOARD_CYD35C)
// Sunton-style ESP32 boards with the screen on HSPI (SCLK 14, MOSI 13, MISO 12, CS 15, DC 2) and microSD on VSPI (CS 5).
#if defined(TD_BOARD_PHANTOM24)
// RL Phantom 2.4" = Sunton ESP32-2432S024R: ILI9341, backlight 27, XPT2046 touch on the screen's bus (CS 33).
#define TD_BOARD_ID "phantom24"
#define TD_BOARD_NAME "Phantom 2.4\""
#define TD_PANEL_ILI9341 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_INVERT 0
#define TD_TOUCH_XPT_SPI 1
#define TD_LED_R 4
#define TD_LED_G 16
#define TD_LED_B 17
#define TD_LDR_PIN 34
#elif defined(TD_BOARD_FNK0103)
// Freenove ESP32 Display 3.2" (FNK0103L): ST7789 IPS, backlight 27, XPT2046 on the screen's bus, RGB LED 22/16/17.
#define TD_BOARD_ID "fnk0103"
#define TD_BOARD_NAME "Freenove 3.2\""
#define TD_PANEL_ST7789 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_INVERT 1
#define TD_TOUCH_XPT_SPI 1
#define TD_LED_R 22
#define TD_LED_G 16
#define TD_LED_B 17
#else
// Sunton ESP32-3248S035R / C: 3.5" ST7796 320x480, backlight 27, light sensor 34. R: XPT2046 on the screen's bus
// (CS 33). C: GT911 on I2C (SDA 33, SCL 32, INT 21, RST 25). Drawn at 320x240 and scaled 1.5x.
#if defined(TD_BOARD_CYD35R)
#define TD_BOARD_ID "cyd35r"
#define TD_BOARD_NAME "CYD 3.5\" resistive"
#define TD_TOUCH_XPT_SPI 1
#else
#define TD_BOARD_ID "cyd35c"
#define TD_BOARD_NAME "CYD 3.5\" capacitive"
#define TD_TOUCH_GT911 1
#define TD_TP_ADDR 0x5D
#define TD_TP_SDA 33
#define TD_TP_SCL 32
#define TD_TP_INT 21
#define TD_TP_RST 25
#endif
#define TD_PANEL_ST7796 1
#define TD_PANEL_W 320
#define TD_PANEL_H 480
#define TD_INVERT 0
#define TD_LDR_PIN 34
#endif
#define TD_ROTATION 1
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 14
#define TD_LCD_MOSI 13
#define TD_LCD_MISO 12
#define TD_LCD_DC 2
#define TD_LCD_CS 15
#define TD_LCD_RST -1
#define TD_BL_PIN 27
#if TD_TOUCH_XPT_SPI
#define TD_T_CS 33
#endif
#define TD_BOOT_PIN 0
#define TD_SD_CS 5
#define TD_SD_VSPI 1
#endif

#if defined(TD_BOARD_AWOK24)
// AWOK Dual Touch 2.4" (runs Marauder v6.1 firmware): ILI9341 on VSPI (SCLK 18, MOSI 23, MISO 19, CS 17, DC 16,
// RST 5), backlight 32, XPT2046 on the same bus (CS 21), microSD on the same bus (CS 14).
#define TD_BOARD_ID "awok24"
#define TD_BOARD_NAME "AWOK 2.4\""
#define TD_PANEL_ILI9341 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 1
#define TD_INVERT 0
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI3_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 18
#define TD_LCD_MOSI 23
#define TD_LCD_MISO 19
#define TD_LCD_DC 16
#define TD_LCD_CS 17
#define TD_LCD_RST 5
#define TD_BL_PIN 32
#define TD_TOUCH_XPT_SPI 1
#define TD_T_CS 21
#define TD_BOOT_PIN 0
#define TD_SD_CS 14
#define TD_SD_SHARED 1             // on the screen's bus
#endif

#if defined(TD_BOARD_FNK0104)
// Freenove ESP32-S3 Display 2.8" (FNK0104B): ILI9341 (SCLK 12, MOSI 11, MISO 13, CS 10, DC 46), backlight 45, FT6336
// capacitive touch (SDA 16, SCL 15, INT 17, RST 18, 0x38). fw 2.29: its card slot is SDMMC, used 1-bit (CLK 38,
// CMD 40, D0 39, as Freenove's own SD sketch).
#define TD_BOARD_ID "fnk0104"
// fw 2.92 (owner picked "Any touch board + LoRa add-on"): an SX1262 module wired to free pins, set from the app (LORAPINS);
// with one answering, the Mesh tab appears, laid out like the app
#define TD_LORA_ADDON 1
#define TD_HAS_LORA_RX 1
#define TD_MESH_UI 1
#define TD_BOARD_NAME "Freenove S3 2.8\""
#define TD_PANEL_ILI9341 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 1
#define TD_INVERT 0
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 12
#define TD_LCD_MOSI 11
#define TD_LCD_MISO 13
#define TD_LCD_DC 46
#define TD_LCD_CS 10
#define TD_LCD_RST -1
#define TD_BL_PIN 45
#define TD_TOUCH_FT6336 1
#define TD_TP_ADDR 0x38
#define TD_TP_SDA 16
#define TD_TP_SCL 15
#define TD_TP_INT 17
#define TD_TP_RST 18
#define TD_BOOT_PIN 0
#define TD_SD_MMC 1
#define TD_SD_CLK 38
#define TD_SD_CMD 40
#define TD_SD_D0 39
#endif

#if defined(TD_BOARD_WAVESHARE_S3_28)
// fw 2.57 (owner chose it as a Basic board: detection only, no LoRa): Waveshare ESP32-S3-Touch-LCD-2.8 (ESP32-S3R8,
// 16 MB flash, 8 MB octal PSRAM). ST7789 240x320 on SPI (SCLK 40, MOSI 45, CS 42, DC 41, RST 39), backlight 5;
// capacitive touch on its own I2C (SDA 1, SCL 3, INT 4, RST 2): a CST328 on V1 boards, a CST3530 on V2 (cst3xx finds
// which). Pins from Waveshare's wiki. Its IMU (QMI8658), RTC and audio aren't used. Beta: untested on hardware.
#define TD_BOARD_ID "waveshare_s3_28"
// fw 2.92 (owner picked "Any touch board + LoRa add-on"): an SX1262 module wired to free pins, set from the app (LORAPINS);
// with one answering, the Mesh tab appears, laid out like the app
#define TD_LORA_ADDON 1
#define TD_HAS_LORA_RX 1
#define TD_MESH_UI 1
#define TD_BOARD_NAME "Waveshare S3 2.8\""
#define TD_PANEL_ST7789 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 1
#define TD_INVERT 1
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 40
#define TD_LCD_MOSI 45
#define TD_LCD_MISO -1
#define TD_LCD_DC 41
#define TD_LCD_CS 42
#define TD_LCD_RST 39
#define TD_BL_PIN 5
#define TD_TOUCH_CST3XX 1
#define TD_TP_SDA 1
#define TD_TP_SCL 3
#define TD_TP_INT 4
#define TD_TP_RST 2
#define TD_BOOT_PIN 0
#define TD_PSRAM 1
#endif

#if defined(TD_BOARD_TDECKPLUS) || defined(TD_BOARD_TDECK)
// fw 2.64 (owner chose): the original T-Deck uses the same pins (Meshtastic builds one t-deck image for both); it has
// no GPS of its own (one on the Grove port is heard if fitted). Beta.
// LilyGO T-Deck Plus: ESP32-S3, ST7789 IPS 320x240 (SCLK 40, MOSI 41, MISO 38, CS 12, DC 11), backlight 42 (on/off:
// its driver counts pulses, so no PWM), GT911 (SDA 18, SCL 8, INT 16). GPIO 10 powers the screen, touch and keyboard;
// the SD card (CS 39) and LoRa radio (CS 9) share the screen's bus. The trackball's press is BOOT (SOS).
#define TD_BOOT_NAME "the trackball"   // fw 2.78 (blind review): its BOOT is the trackball press
#if defined(TD_BOARD_TDECK)
#define TD_BOARD_ID "tdeck"
#define TD_BOARD_NAME "T-Deck"
#else
#define TD_BOARD_ID "tdeckplus"
#define TD_BOARD_NAME "T-Deck Plus"
#endif
#define TD_PANEL_ST7789 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 1
#define TD_INVERT 1
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 40
#define TD_LCD_MOSI 41
#define TD_LCD_MISO 38
#define TD_LCD_DC 11
#define TD_LCD_CS 12
#define TD_LCD_RST -1
#define TD_BL_PIN 42
#define TD_BL_ONOFF 1
#define TD_POWER_PIN 10
#define TD_HOLD_HIGH_1 9           // LoRa CS off the bus
#define TD_TOUCH_GT911 1
#define TD_TP_ADDR 0x5D
#define TD_TP_SDA 18
#define TD_TP_SCL 8
#define TD_TP_INT 16
#define TD_TP_RST -1
#define TD_BOOT_PIN 0
#define TD_SD_CS 39
#define TD_SD_SHARED 1
// fw 2.31 (owner: every supported board with a LoRa radio listens): the T-Deck Plus's SX1262 (pins from Meshtastic's
// t-deck variant: CS 9, RST 17, BUSY 13, DIO1 45, TCXO 1.8 V on DIO3, DIO2 as the RF switch). It sits on the screen's
// SPI bus, so it uses that bus (the Arduino SPI object, like the SD card) between screen updates. Listen only.
#define TD_HAS_LORA_RX 1
#define TD_LORA_SHARED_BUS 1
#define TD_LORA_NSS 9
#define TD_LORA_SCK 40
#define TD_LORA_MOSI 41
#define TD_LORA_MISO 38
#define TD_LORA_RST 17
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 45
#define TD_TBALL_UP 3             // fw 2.47: the trackball (LilyGO's pin map; its press is BOOT)
#define TD_TBALL_DOWN 15
#define TD_TBALL_LEFT 1
#define TD_TBALL_RIGHT 2
#define TD_MESH_UI 1               // fw 2.49 (owner): the on-screen mesh pages (messages, nodes, map)
#define TD_KB_ADDR 0x55            // fw 2.49: the keyboard (an ESP32-C3 on the touch bus; one ASCII byte per key, 0 = none)
// fw 2.51 (owner): the battery, halved by a divider on GPIO 4 (Meshtastic's t-deck map: x2.11)
#define TD_BAT_ADC 4
#define TD_BAT_MUL 2110
#endif

#if defined(TD_BOARD_HELTEC_V4_TFT)
// fw 2.52 (owner: "I have one of these and I want to be able to use the screen and use this as a detector"): the Heltec
// WiFi LoRa 32 V4 in Heltec's Expansion Kit with the 2.8" touch screen. ST7789 240x320 on its own SPI bus (SCLK 17,
// MOSI 33, CS 15, DC 16, RST 18, backlight 21) and a CHSC6X touch controller (I2C 0x2E on SDA 47 / SCL 48, INT 45,
// RST 44); GPIO 36 LOW powers both (pins from the expansion board's schematic, as the open RNode V4 TFT port lists
// them). No OLED, so no wired Meshtastic UART (33 is the screen's data line). fw 2.54: its DA217 accelerometer on SDA 4 / SCL 3.
// The rest is the V4: SX1262 listen only, the L76K GNSS socket, the battery divider. Beta.
#define TD_BOARD_ID "heltec_v4_tft"
#define TD_BOARD_NAME "Heltec V4 touch kit"
#define TD_PANEL_ST7789 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 0             // fw 2.65: portrait
#define TD_UI_PORTRAIT 1
#define TD_INVERT 1
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST      // the LoRa radio keeps HSPI
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 17
#define TD_LCD_MOSI 33
#define TD_LCD_MISO -1
#define TD_LCD_DC 16
#define TD_LCD_CS 15
#define TD_LCD_RST 18
#define TD_BL_PIN 21
#define TD_POWER_PIN 36
#define TD_POWER_ON LOW            // Vext: LOW powers the screen and touch
#define TD_TOUCH_CHSC6X 1          // fw 2.62: read by the firmware's own driver (v4/chsc6x), not LovyanGFX
#define TD_MESH_UI 1               // fw 2.90 (owner): the Mesh tab, laid out like the app, with a pop-up keyboard
#define TD_TP_ADDR 0x2E
#define TD_TP_SDA 47
#define TD_TP_SCL 48
#define TD_TP_INT -1               // polled (the kit's INT line isn't needed)
#define TD_TP_RST 44
#define TD_BOOT_PIN 0
#define TD_LED_R 35
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH
#define TD_LED_OFF LOW
#define TD_HOLD_HIGH_1 8           // SX1262 NSS: off the bus
#define TD_PSRAM 1
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
#define TD_LORA_PA_POWER 7
#define TD_LORA_PA_EN 2
#define TD_LORA_PA_MODE 46
#define TD_LORA_PA_CTX 5
#define TD_HAS_GPS 1
#define TD_GPS_RX 39
#define TD_GPS_TX 38
#define TD_GPS_BAUD 9600
#define TD_IMU_SDA 4               // fw 2.54: the kit's DA217 accelerometer (tilt for the app)
#define TD_IMU_SCL 3
#define TD_IMU_WIRE Wire1          // the touch panel holds Wire (I2C port 0)
#define TD_GPS_EN 34
#define TD_GPS_RESET 42
#define TD_GPS_WAKE 40
#define TD_BAT_ADC 1
#define TD_BAT_MUL 5120
#define TD_BAT_CTRL 37
#define TD_BAT_CTRL_ON HIGH
#endif

// fw 2.64 (owner chose 2026-12-01): more Heltec boards, Beta. Pins from Meshtastic's variants
// (variants/esp32s3/heltec_v4_r8, heltec_vision_master_e290). SX1262 listen only, TCXO 1.8 V, DIO2 the RF switch.
#if defined(TD_BOARD_HELTEC_V4R8) || defined(TD_BOARD_HELTEC_V4R8_TFT)
// Heltec WiFi LoRa 32 V4-R8 (ESP32-S3R8, 8 MB PSRAM): KCT8103L front end (power 7, enable 2, CTX 5, held for receive),
// Vext on GPIO 40 (LOW), the L76K GNSS socket (enable 42 LOW), the battery divider on GPIO 1 (x4.9 x1.035).
#if defined(TD_BOARD_HELTEC_V4R8_TFT)
// Kit V2: ST7789 240x320 (SCK 16, MOSI 15, MISO 45, DC 48, CS 47, RST 21, backlight 44) and a CHSC6X touch chip
// (0x2E on SDA 17 / SCL 18, no reset line)
#define TD_BOARD_ID "heltec_v4r8_tft"
#define TD_BOARD_NAME "Heltec V4-R8 touch kit"
#define TD_PANEL_ST7789 1
#define TD_PANEL_W 240
#define TD_PANEL_H 320
#define TD_ROTATION 0             // fw 2.65: portrait, like the V4 kit
#define TD_UI_PORTRAIT 1
#define TD_INVERT 1
#define TD_RGB_ORDER 0
#define TD_SPI_HOST SPI2_HOST
#define TD_SPI_FREQ 40000000
#define TD_LCD_SCLK 16
#define TD_LCD_MOSI 15
#define TD_LCD_MISO 45
#define TD_LCD_DC 48
#define TD_LCD_CS 47
#define TD_LCD_RST 21
#define TD_BL_PIN 44
#define TD_POWER_PIN 40
#define TD_POWER_ON LOW
#define TD_TOUCH_CHSC6X 1
#define TD_MESH_UI 1               // fw 2.90 (owner): the Mesh tab, laid out like the app, with a pop-up keyboard
#define TD_TP_ADDR 0x2E
#define TD_TP_SDA 17
#define TD_TP_SCL 18
#define TD_TP_INT -1
#define TD_TP_RST -1
#else
#define TD_BOARD_ID "heltec_v4r8"
#define TD_BOARD_NAME "Heltec V4-R8 (OLED)"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SDA 17
#define TD_OLED_SCL 18
#define TD_IMU_SHARED 1
#define TD_OLED_RST 21
#define TD_OLED_ADDR 0x3C
#define TD_VEXT_PIN 40             // LOW powers the OLED (Vext)
#define TD_LED_R 46
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH
#define TD_LED_OFF LOW
#endif
#define TD_BOOT_PIN 0
#define TD_PSRAM 1
#define TD_HOLD_HIGH_1 8           // SX1262 NSS: off the bus
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
#define TD_LORA_PA_POWER 7
#define TD_LORA_PA_EN 2
#define TD_LORA_PA_CTX 5
#define TD_HAS_GPS 1
#define TD_GPS_RX 39
#define TD_GPS_TX 38
#define TD_GPS_BAUD 9600
#define TD_GPS_EN 42               // LOW powers the module
#define TD_BAT_ADC 1
#define TD_BAT_MUL 5071
#elif defined(TD_BOARD_VM_E290)
// Heltec Vision Master E290: ESP32-S3R8, 2.9" e-ink (296x128). Beta: the app is the screen for now (the e-ink status
// page comes next); battery on GPIO 7 (x4.9 x1.03, switched by GPIO 46 HIGH), white LED 45, buttons 0 and 21.
#define TD_BOARD_ID "vm_e290"
#define TD_BOARD_NAME "Vision Master E290"
#define TD_HAS_DISPLAY 0
#define TD_BOOT_PIN 0
#define TD_PSRAM 1
#define TD_LED_R 45
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH
#define TD_LED_OFF LOW
#define TD_HOLD_HIGH_1 8
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
#define TD_BAT_ADC 7
#define TD_BAT_MUL 5047
#define TD_BAT_CTRL 46
#define TD_BAT_CTRL_ON HIGH
#endif

// No screen: any ESP32 / ESP32-S3 / ESP32-C3 / ESP32-C5 dev board. Scans and sends to the phone; the app is the
// screen. BOOT is the SOS button. (ESP32-C5: also hops 5 GHz Wi-Fi.) fw 2.45: the S3 one takes an add-on screen.
#if defined(TD_BOARD_HEADLESS_ESP32)
#define TD_BOARD_ID "headless_esp32"
#define TD_BOARD_NAME "ESP32 (no screen)"
#define TD_HAS_DISPLAY 0
#define TD_BOOT_PIN 0
#elif defined(TD_BOARD_HEADLESS_S3)
#define TD_BOARD_ID "headless_s3"
#define TD_BOARD_NAME "ESP32-S3 (no screen)"
#define TD_HAS_DISPLAY 0
#define TD_BOOT_PIN 0
// fw 2.45 (owner: every board shows something): no screen of its own, but an add-on I2C OLED or SPI color panel set
// from the app (DISP) shows the status pages
#define TD_HAS_OLED 1
#define TD_OLED_SDA -1
#define TD_OLED_SCL -1
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#elif defined(TD_BOARD_HEADLESS_C3)
#define TD_BOARD_ID "headless_c3"
#define TD_BOARD_NAME "ESP32-C3 (no screen)"
#define TD_HAS_DISPLAY 0
#define TD_BOOT_PIN 9
#elif defined(TD_BOARD_HEADLESS_C5)
#define TD_BOARD_ID "headless_c5"
#define TD_BOARD_NAME "ESP32-C5 (no screen)"
#define TD_HAS_DISPLAY 0
#define TD_BOOT_PIN 28
#elif defined(TD_BOARD_TEMBED_CC1101)
// fw 2.34 (owner: "be sure we have firmware for LILYGO T-Embed CC1101"): ESP32-S3 (16 MB flash, 8 MB PSRAM). Pins from
// LilyGO's T-Embed-CC1101 README: GPIO 15 powers the peripherals; the 1.9" ST7789 (170x320: CS 41, DC 16, backlight
// 21) and the CC1101 (CS 12) and microSD (CS 13) share SPI (SCK 11, MOSI 9, MISO 10). The screen isn't used yet (this
// firmware's screens are 320x240; the app is the screen) so its backlight stays off; the CC1101 is a sub-GHz radio,
// not LoRa, so it's held off the bus (this firmware never transmits). The encoder's press (GPIO 0) is the button. The
// card slot keeps the catch-up log. Beta, untested on hardware.
#define TD_BOARD_ID "tembed_cc1101"
#define TD_BOARD_NAME "T-Embed CC1101"
#define TD_HAS_DISPLAY 0
// fw 2.45 (owner chose: use the built-in screens): the 1.9" ST7789 (170x320, shown 320x170) shows the status pages
// at twice the OLED's size, on the bus it shares with the CC1101 and card; the knob's press turns the pages
#define TD_HAS_OLED 1
#define TD_OLED_SDA -1
#define TD_OLED_SCL -1
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_STATUS_TFT 2            // ST7789
#define TD_STFT_SCK 11
#define TD_STFT_MOSI 9
#define TD_STFT_MISO 10
#define TD_STFT_CS 41
#define TD_STFT_DC 16
#define TD_STFT_RST -1             // software reset (no reset line used)
#define TD_STFT_BL 21
#define TD_STFT_W 320
#define TD_STFT_H 170
#define TD_STFT_XOFF 0
#define TD_STFT_YOFF 35
#define TD_STFT_MADCTL 0x60        // landscape
#define TD_STFT_INVERT 1
#define TD_STFT_SHARED 1
#define TD_POWER_PIN 15
#define TD_POWER_SETTLE_MS 150     // fw 2.36 (Gemini): the CC1101, PN532 and card get time to come up before the bus is used
#define TD_HOLD_HIGH_1 12          // CC1101 off the bus
#define TD_HOLD_HIGH_2 41          // the screen off the bus
#define TD_HOLD_LOW_1 21           // backlight off
#define TD_RESERVED_1 14           // fw 2.63 (Detector Gemini 54): the WS2812 LED ring and the IR emitter's enable are
#define TD_RESERVED_2 2            // never claimed by button auto-learn (no pull-up put on them)
// 0.0.43b (owner 6:20 AM video: 090D's menu stepping down on its own once connected; it had learned "17:page" on Dec 3
// and Dec 5): GPIO 17 is driven by a board part, so its pulses turned pages. Left alone, and the knob and side key are
// this board's buttons, so button auto-learn is off here
#define TD_RESERVED_3 17
#define TD_NO_KEY_LEARN 1
#define TD_BOOT_PIN 0
#define TD_SD_CS 13
#define TD_SD_SCK 11
#define TD_SD_MISO 10
#define TD_SD_MOSI 9
// fw 2.36 (owner picked the T-Embed detections): its add-on receivers, listen only (v4/addons.*). Any other board
// that wires a CC1101, a PN532 or an IR receiver gets the same by defining these with its own pins.
#define TD_HAS_CC1101 1
#define TD_CC1101_CS 12
#define TD_CC1101_GDO0 3
#define TD_CC1101_SCK 11
#define TD_CC1101_MISO 10
#define TD_CC1101_MOSI 9
#define TD_CC1101_SW0 48           // antenna band switch
#define TD_CC1101_SW1 47
#define TD_HAS_PN532 1
#define TD_PN532_SDA 8
#define TD_PN532_SCL 18
#define TD_BAT_BQ27220 1           // fw 2.63 (owner chose Detector Gemini 53): its fuel gauge (0x55) on the same bus
#define TD_BAT_SDA 8
#define TD_BAT_SCL 18
#define TD_PN532_RST 45            // held high (running)
#define TD_IR_RX 1
// fw 2.47 (owner: program the boards' own buttons): the knob's A / B and the side key (LilyGO's pin map; Beta)
#define TD_KNOB_A 4
#define TD_KNOB_B 5
#define TD_SIDE_KEY 6
#elif defined(TD_BOARD_HELTEC_V4)
// fw 2.6: Heltec WiFi LoRa 32 V4 (ESP32-S3R2, 2 MB PSRAM, SX1262, 0.96" SSD1306 OLED). Beta. No main screen:
// a status page on the OLED. The SX1262 is held off the SPI bus (NSS high) and never transmits from this firmware.
// GPIO 4 and 33 are kept free for the Meshtastic UART (phase 2).
#define TD_BOARD_ID "heltec_v4"
#define TD_BOARD_NAME "Heltec V4 (OLED)"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SDA 17
#define TD_OLED_SCL 18
#define TD_IMU_SHARED 1   // fw 2.22: an optional I2C accelerometer shares the OLED's bus (SDA 17, SCL 18)
#define TD_OLED_RST 21
#define TD_OLED_ADDR 0x3C
#define TD_VEXT_PIN 36             // LOW powers the OLED (Vext)
#define TD_BOOT_PIN 0
#define TD_LED_R 35                // the white user LED
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH             // lit HIGH (the CYDs' RGB LEDs are lit LOW)
#define TD_LED_OFF LOW
#define TD_HOLD_HIGH_1 8           // SX1262 NSS: off the bus
#define TD_HAS_MESH 1              // fw 2.7: a stock Meshtastic node on UART1 (its Serial module in PROTO mode, RX 33 TX 4)
#define TD_MESH_TX 4
#define TD_MESH_RX 33
#define TD_MESH_BAUD 115200
// fw 2.16 (owner): the SX1262 listens (never transmits) for Meshtastic and LoRaWAN; pins from Heltec's and
// Meshtastic's V4 maps (GC1109 front end: power 7, enable 2, mode 46; not the V4-R8)
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
#define TD_LORA_PA_POWER 7
#define TD_LORA_PA_EN 2
#define TD_LORA_PA_MODE 46
// fw 2.17 (v2.16 review): V4.3 boards have a KCT8103L front end instead: same power (7) and enable (2), but its
// transmit line is GPIO5 (CTX; CPS is on the SX1262's DIO2). Both lines are held low, so one image listens on either.
#define TD_LORA_PA_CTX 5
// fw 2.29 (owner): Heltec's optional GPS module (L76K, V4 expansion kit, 9600 baud) on the 8-pin GNSS socket; pins
// from Meshtastic's V4 map. Nothing plugged in: nothing is heard, nothing changes.
#define TD_HAS_GPS 1
#define TD_GPS_RX 39               // the ESP32's receive pin (the GPS's transmit)
#define TD_GPS_TX 38
#define TD_GPS_BAUD 9600
#define TD_GPS_EN 34               // LOW powers the module
#define TD_GPS_RESET 42            // low = reset: held high
#define TD_GPS_WAKE 40             // high = awake
// fw 2.51 (owner: each detector's battery in the app): the battery divider, as Meshtastic's map (x4.9, trimmed 1.045)
#define TD_BAT_ADC 1
#define TD_BAT_MUL 5120            // millivolts read x this / 1000
#define TD_BAT_CTRL 37             // switches the divider on (HIGH) while reading
#define TD_BAT_CTRL_ON HIGH
#endif

// fw 2.28 (owner chose 2026-11-29): more ESP32 LoRa boards, Beta. Pins from each maker's map as used by Meshtastic's
// variants (variants/esp32s3/heltec_v3, heltec_wireless_tracker, tbeam-s3-core, tlora_t3s3_v1; variants/esp32/tbeam).
// All SX1262, listen only, TCXO 1.8 V on DIO3, DIO2 as the RF switch. No Meshtastic UART on these.
#if defined(TD_BOARD_HELTEC_V3)
// Heltec WiFi LoRa 32 V3: ESP32-S3FN8 (8 MB, no PSRAM), SSD1306 OLED, SX1262 with no external front end.
#define TD_BOARD_ID "heltec_v3"
#define TD_BOARD_NAME "Heltec V3 (OLED)"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SDA 17
#define TD_OLED_SCL 18
#define TD_OLED_RST 21
#define TD_OLED_ADDR 0x3C
#define TD_VEXT_PIN 36             // LOW powers the OLED (Vext)
#define TD_BOOT_PIN 0
#define TD_LED_R 35
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH
#define TD_LED_OFF LOW
#define TD_HOLD_HIGH_1 8
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
// fw 2.78 (blind review, owner picked "Battery on V3, Tracker V2"): the battery divider, as Meshtastic's heltec_v3 map
// (GPIO 1, x4.9 trimmed 1.045; GPIO 37 switches the divider on when LOW on this board)
#define TD_BAT_ADC 1
#define TD_BAT_MUL 5120
#define TD_BAT_CTRL 37
#define TD_BAT_CTRL_ON LOW
#elif defined(TD_BOARD_HELTEC_TRACKER)
// Heltec Wireless Tracker V1.1: ESP32-S3FN8, SX1262, UC6580 GPS (115200 baud), 0.96" ST7735 TFT (not used yet: the
// app is the screen). Vext (GPIO 3) is HIGH to power the GPS and screen; the GPS reset (35) is held high.
#define TD_BOARD_ID "heltec_tracker"
#define TD_BOARD_NAME "Heltec Wireless Tracker"
#define TD_HAS_DISPLAY 0
// fw 2.45 (owner chose: use the built-in screens): the 0.96" ST7735 (160x80) shows the status pages (pins from Heltec's
// map: MOSI 42, SCK 41, DC 40, RST 39, CS 38, backlight 21; Vext 3 powers it; offsets 1/26 as Heltec's driver)
#define TD_HAS_OLED 1
#define TD_OLED_SDA -1
#define TD_OLED_SCL -1
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_STATUS_TFT 1            // ST7735
#define TD_STFT_SCK 41
#define TD_STFT_MOSI 42
#define TD_STFT_MISO -1
#define TD_STFT_CS 38
#define TD_STFT_DC 40
#define TD_STFT_RST 39
#define TD_STFT_BL 21
#define TD_STFT_W 160
#define TD_STFT_H 80
#define TD_STFT_XOFF 1
#define TD_STFT_YOFF 26
#define TD_STFT_MADCTL 0xA8        // MY | MV | BGR: landscape, as Heltec's ST7735 driver
#define TD_STFT_INVERT 1
#define TD_STFT_SHARED 0
#define TD_VEXT_PIN 3
#define TD_VEXT_ON HIGH
#define TD_BOOT_PIN 0
#define TD_LED_R 18
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH
#define TD_LED_OFF LOW
#define TD_HOLD_HIGH_1 8
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
#define TD_HAS_GPS 1
#define TD_GPS_RX 33               // the ESP32's receive pin (the GPS's transmit)
#define TD_GPS_TX 34
#define TD_GPS_BAUD 115200
#define TD_GPS_RESET 35            // low = reset: held high
// fw 2.51 (owner: each detector's battery in the app): the battery divider, as Meshtastic's map (x4.9, trimmed 1.045)
#define TD_BAT_ADC 1
#define TD_BAT_MUL 5120            // millivolts read x this / 1000
#define TD_BAT_CTRL 2              // switches the divider on (HIGH) while reading
#define TD_BAT_CTRL_ON HIGH
#elif defined(TD_BOARD_HELTEC_TRACKER_V2)
// fw 2.33 (owner): Heltec Wireless Tracker V2: ESP32-S3FN8, SX1262 behind a KCT8103L front end (power 7, chip enable
// CSD 4, CTX 5: low = receive through the LNA; this firmware never transmits), UC6580 GPS (115200 baud), 0.96" ST7735
// TFT (not used yet: the app is the screen). Vext (GPIO 3, HIGH) powers the GPS, the LNA and the screen, so it's on
// before the radio starts. Pins from Meshtastic's heltec_wireless_tracker_v2 variant. Beta.
#define TD_BOARD_ID "heltec_tracker_v2"
#define TD_BOARD_NAME "Heltec Wireless Tracker V2"
#define TD_HAS_DISPLAY 0
// fw 2.45 (owner chose: use the built-in screens): the 0.96" ST7735 (160x80) shows the status pages (pins from Heltec's
// map: MOSI 42, SCK 41, DC 40, RST 39, CS 38, backlight 21; Vext 3 powers it; offsets 1/26 as Heltec's driver)
#define TD_HAS_OLED 1
#define TD_OLED_SDA -1
#define TD_OLED_SCL -1
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_STATUS_TFT 1            // ST7735
#define TD_STFT_SCK 41
#define TD_STFT_MOSI 42
#define TD_STFT_MISO -1
#define TD_STFT_CS 38
#define TD_STFT_DC 40
#define TD_STFT_RST 39
#define TD_STFT_BL 21
#define TD_STFT_W 160
#define TD_STFT_H 80
#define TD_STFT_XOFF 1
#define TD_STFT_YOFF 26
#define TD_STFT_MADCTL 0xA8        // MY | MV | BGR: landscape, as Heltec's ST7735 driver
#define TD_STFT_INVERT 1
#define TD_STFT_SHARED 0
#define TD_VEXT_PIN 3
#define TD_VEXT_ON HIGH
#define TD_BOOT_PIN 0
#define TD_LED_R 18
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH
#define TD_LED_OFF LOW
#define TD_HOLD_HIGH_1 8
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
#define TD_LORA_VEXT 1             // the front end's LNA runs off Vext
#define TD_LORA_PA_POWER 7
#define TD_LORA_PA_EN 4            // KCT8103L CSD
#define TD_LORA_PA_CTX 5
#define TD_HAS_GPS 1
#define TD_GPS_RX 33               // the ESP32's receive pin (the GPS's transmit)
#define TD_GPS_TX 34
#define TD_GPS_BAUD 115200
#define TD_GPS_RESET 35            // low = reset: held high
// fw 2.78 (blind review, owner picked "Battery on V3, Tracker V2"): the battery divider, as Meshtastic's
// heltec_wireless_tracker_v2 map (GPIO 1, x4.9 trimmed 1.045, GPIO 2 HIGH switches it on, read at 2.5 dB)
#define TD_BAT_ADC 1
#define TD_BAT_MUL 5120
#define TD_BAT_CTRL 2
#define TD_BAT_CTRL_ON HIGH
#elif defined(TD_BOARD_TBEAM_SUPREME)
// LilyGO T-Beam Supreme: ESP32-S3 (8 MB flash, 8 MB PSRAM), SX1262, L76K GPS (9600 baud), SH1106 OLED (I2C 17/18),
// AXP2101 power chip on I2C 42/41 (its rails must be switched on: ALDO1 OLED/sensors, ALDO2 I2C, ALDO3 LoRa, ALDO4
// GPS, BLDO1 microSD), microSD on its own SPI bus (SCK 36, MISO 37, MOSI 35, CS 47).
#define TD_BOARD_ID "tbeam_supreme"
#define TD_BOARD_NAME "T-Beam Supreme"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SH1106 1
#define TD_OLED_SDA 17
#define TD_OLED_SCL 18
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_BOOT_PIN 0
#define TD_PMU_SDA 42
#define TD_PMU_SCL 41
#define TD_PMU_WIRE1 1
#define TD_PMU_RAILS (PMU_ALDO1 | PMU_ALDO2 | PMU_ALDO3 | PMU_ALDO4 | PMU_BLDO1)
#define TD_HOLD_HIGH_1 10
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 10
#define TD_LORA_SCK 12
#define TD_LORA_MOSI 11
#define TD_LORA_MISO 13
#define TD_LORA_RST 5
#define TD_LORA_BUSY 4
#define TD_LORA_DIO1 1
#define TD_HAS_GPS 1
#define TD_GPS_RX 9
#define TD_GPS_TX 8
#define TD_GPS_BAUD 9600
#define TD_GPS_WAKE 7              // high = awake
#define TD_SD_CS 47
#define TD_SD_SCK 36
#define TD_SD_MISO 37
#define TD_SD_MOSI 35
#elif defined(TD_BOARD_VISION_T190)
// fw 2.58 (owner chose it): Heltec Vision Master T190: ESP32-S3R8, SX1262, 1.9" ST7789 colour screen (320x170). The
// screen shows the status pages like the T-Embed's (same panel size). Vext (5, HIGH) powers the board's extras; the
// panel's own power switch (7) is on when LOW; backlight 17. Pins from Meshtastic's heltec_vision_master_t190 variant.
// No GPS, no LED. Beta until run on hardware.
#define TD_BOARD_ID "vision_t190"
#define TD_BOARD_NAME "Heltec Vision Master T190"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SDA -1
#define TD_OLED_SCL -1
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_STATUS_TFT 2            // ST7789
#define TD_STFT_SCK 38
#define TD_STFT_MOSI 48
#define TD_STFT_MISO -1
#define TD_STFT_CS 39
#define TD_STFT_DC 47
#define TD_STFT_RST 40
#define TD_STFT_BL 17
#define TD_STFT_W 320
#define TD_STFT_H 170
#define TD_STFT_XOFF 0
#define TD_STFT_YOFF 35
#define TD_STFT_MADCTL 0x60        // landscape
#define TD_STFT_INVERT 1
#define TD_STFT_SHARED 0           // its own bus (the radio is on 8-11)
#define TD_STFT_PWR 7              // the panel's power switch
#define TD_STFT_PWR_ON LOW
#define TD_VEXT_PIN 5
#define TD_VEXT_ON HIGH
#define TD_BOOT_PIN 0
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 8
#define TD_LORA_SCK 9
#define TD_LORA_MOSI 10
#define TD_LORA_MISO 11
#define TD_LORA_RST 12
#define TD_LORA_BUSY 13
#define TD_LORA_DIO1 14
#define TD_BAT_ADC 6               // Meshtastic's map: x4.9, trimmed 1.03
#define TD_BAT_MUL 5047
#define TD_BAT_CTRL 46
#define TD_BAT_CTRL_ON HIGH
#define TD_PSRAM 1
#elif defined(TD_BOARD_TBEAM_1W)
// fw 2.58 (owner chose it): LilyGO T-Beam 1W: ESP32-S3, SX1262 behind a 1 W amplifier (power switch 40 HIGH; DIO2
// switches transmit; RXEN 21 turns the receive amplifier on while listening), 3.0 V TCXO, L76K GPS, 1.3" SH1106 OLED,
// cooling fan (41). This firmware only transmits when the user presses Send, at the radio's 10 dBm into the amplifier
// (about the same as the other boards' 20 dBm out, not the full watt) until it's been measured on hardware. The fan
// runs while sending and for a minute after. Pins from LilyGO's/MeshCore's map. Battery (2S pack) not read yet. Beta.
#define TD_BOARD_ID "tbeam_1w"
#define TD_BOARD_NAME "T-Beam 1W"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SH1106 1
#define TD_OLED_SDA 8
#define TD_OLED_SCL 9
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_BOOT_PIN 0
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 15
#define TD_LORA_SCK 13
#define TD_LORA_MOSI 11
#define TD_LORA_MISO 12
#define TD_LORA_RST 3
#define TD_LORA_BUSY 38
#define TD_LORA_DIO1 1
#define TD_LORA_PA_POWER 40
#define TD_LORA_RXEN 21
#define TD_LORA_TCXO 0x06          // 3.0 V
#define TD_LORA_TX_DBM 10
#define TD_FAN_PIN 41
#define TD_HAS_GPS 1
#define TD_GPS_RX 6                // the ESP32's receive pin (the GPS's transmit)
#define TD_GPS_TX 5
#define TD_GPS_BAUD 9600
#define TD_GPS_EN 16
#define TD_GPS_EN_ON HIGH
#elif defined(TD_BOARD_TLORA_PAGER)
// fw 2.61 (owner chose "Pager board + SX1262 / CC1101"): LilyGO T-Lora Pager: ESP32-S3 (16 MB flash, 8 MB PSRAM),
// 2.33" ST7796 IPS (480x222) showing the status pages, rotary encoder, MIA-M10Q GPS, microSD, and one radio module:
// SX1262 (LoRa listening, as the V4) or CC1101 (sub-GHz remotes, fobs and tire sensors, as the T-Embed), found at
// start (the LoRa chip is tried first; the CC1101 only when it didn't answer). The LR1121 / SX1280 modules aren't
// driven yet. An XL9555 expander on I2C (SDA 3 / SCL 2) powers the radio, GPS, NFC, keyboard and card: every power
// and reset line it has is driven high at start (LilyGO's two pin maps disagree on which is which). All parts share
// one SPI bus (SCK 35, MOSI 34, MISO 33). Pins from LilyGO's wiki; TCXO voltage, screen offset and colour order
// unverified. Beta.
#define TD_BOARD_ID "tlora_pager"
#define TD_BOARD_NAME "T-Lora Pager"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SDA -1
#define TD_OLED_SCL -1
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_STATUS_TFT 4            // ST7796
#define TD_STFT_SCK 35
#define TD_STFT_MOSI 34
#define TD_STFT_MISO 33
#define TD_STFT_CS 38
#define TD_STFT_DC 37
#define TD_STFT_RST -1             // no reset line: software reset
#define TD_STFT_BL 42              // AW9364 LED driver enable (full brightness)
#define TD_STFT_W 480
#define TD_STFT_H 222
#define TD_STFT_XOFF 0
#define TD_STFT_YOFF 49            // the 222 visible rows sit in the middle of the controller's 320
#define TD_STFT_MADCTL 0x28        // landscape, BGR
#define TD_STFT_INVERT 1
#define TD_STFT_SHARED 1
#define TD_XL9555_ADDR 0x20        // fw 2.61: the power expander
#define TD_XL9555_SDA 3
#define TD_XL9555_SCL 2
// fw 2.86 (owner: battery on more boards): its TI BQ27220 fuel gauge (0x55) shares this I2C bus (SDA 3 / SCL 2), per
// LilyGO's T-LoRa Pager pin map and parts list
#define TD_BAT_BQ27220 1
#define TD_BAT_SDA 3
#define TD_BAT_SCL 2
#define TD_XL9555_HIGH 0x44BC      // pins 2,3,4,5,7,10,14 high: keyboard, radio, GPS, NFC power and resets, card power
#define TD_HOLD_HIGH_1 21          // microSD off the bus
#define TD_HOLD_HIGH_2 39          // NFC off the bus
#define TD_BOOT_PIN 0
#define TD_KB_TCA8418 1            // fw 2.91 (owner): its keyboard, a TCA8418 (0x34) on the expander's I2C bus (SDA 3 / SCL 2)
#define TD_KNOB_A 40
#define TD_KNOB_B 41
#define TD_SIDE_KEY 7              // the encoder's press
#define TD_SD_CS 21
#define TD_SD_SCK 35
#define TD_SD_MISO 33
#define TD_SD_MOSI 34
#define TD_HAS_LORA_RX 1
#define TD_LORA_SHARED_BUS 1
#define TD_LORA_NSS 36
#define TD_LORA_SCK 35
#define TD_LORA_MOSI 34
#define TD_LORA_MISO 33
#define TD_LORA_RST 47
#define TD_LORA_BUSY 48
#define TD_LORA_DIO1 14
#define TD_HAS_CC1101 1            // the CC1101 module, in the same socket (used only when no LoRa chip answered)
#define TD_CC1101_IF_NO_LORA 1
#define TD_CC1101_CS 36
#define TD_CC1101_GDO0 14
#define TD_CC1101_SCK 35
#define TD_CC1101_MISO 33
#define TD_CC1101_MOSI 34
#define TD_HAS_GPS 1
#define TD_GPS_RX 12               // the ESP32's receive pin (the GPS's transmit)
#define TD_GPS_TX 4
#define TD_GPS_BAUD 38400          // u-blox M10 default
#define TD_PSRAM 1
#elif defined(TD_BOARD_TBEAM12)
// LilyGO T-Beam v1.2 (SX1262 version): ESP32 (4 MB flash, 8 MB PSRAM), NEO-6M/M8N GPS (9600 baud), optional SSD1306
// OLED and the AXP2101 power chip both on I2C 21/22 (ALDO2 LoRa, ALDO3 GPS; a v1.1's AXP192 is handled too: LDO2
// LoRa, LDO3 GPS). The middle button is GPIO 38. The SX1276 version's radio isn't supported (listening stays off).
#define TD_BOARD_ID "tbeam12"
#define TD_BOARD_NAME "T-Beam v1.2"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SDA 21
#define TD_OLED_SCL 22
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_BOOT_PIN 38
#define TD_LED_R 4
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON LOW
#define TD_LED_OFF HIGH
#define TD_PMU_SDA 21
#define TD_PMU_SCL 22
#define TD_PMU_RAILS (PMU_ALDO2 | PMU_ALDO3)
#define TD_HOLD_HIGH_1 18
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 18
#define TD_LORA_SCK 5
#define TD_LORA_MOSI 27
#define TD_LORA_MISO 19
#define TD_LORA_RST 23
#define TD_LORA_BUSY 32
#define TD_LORA_DIO1 33
#define TD_HAS_GPS 1
#define TD_GPS_RX 34
#define TD_GPS_TX 12
#define TD_GPS_BAUD 9600
#elif defined(TD_BOARD_T3S3)
// LilyGO T3-S3 (SX1262 version): ESP32-S3 (4 MB flash, 2 MB PSRAM), SSD1306 OLED on I2C 18/17, LED 37, microSD on
// its own SPI bus (SCK 14, MISO 2, MOSI 11, CS 13).
#define TD_BOARD_ID "t3s3"
#define TD_BOARD_NAME "LilyGO T3-S3"
#define TD_HAS_DISPLAY 0
#define TD_HAS_OLED 1
#define TD_OLED_SDA 18
#define TD_OLED_SCL 17
#define TD_OLED_RST -1
#define TD_OLED_ADDR 0x3C
#define TD_BOOT_PIN 0
#define TD_LED_R 37
#define TD_LED_G -1
#define TD_LED_B -1
#define TD_LED_ON HIGH
#define TD_LED_OFF LOW
#define TD_HOLD_HIGH_1 7
#define TD_HAS_LORA_RX 1
#define TD_LORA_NSS 7
#define TD_LORA_SCK 5
#define TD_LORA_MOSI 6
#define TD_LORA_MISO 3
#define TD_LORA_RST 8
#define TD_LORA_BUSY 34
#define TD_LORA_DIO1 33
#define TD_SD_CS 13
#define TD_SD_SCK 14
#define TD_SD_MISO 2
#define TD_SD_MOSI 11
// fw 2.51 (owner): the battery, halved by a divider on GPIO 1 (Meshtastic's tlora_t3s3 map: x2.11)
#define TD_BAT_ADC 1
#define TD_BAT_MUL 2110
#endif

// --- what a profile leaves out, it doesn't have ---
#ifndef TD_STATUS_TFT
#define TD_STATUS_TFT 0            // fw 2.45: a built-in small color panel for the status pages (1 ST7735, 2 ST7789, 4 ST7796)
#endif
#ifdef TD_PMU_RAILS
#ifdef TD_PMU_WIRE1
#define TD_PMU_WIRE1_SEL Wire1
#else
#define TD_PMU_WIRE1_SEL Wire
#endif
#endif
#ifndef TD_MESH_UI
#define TD_MESH_UI 0
#endif
#ifndef TD_HAS_GPS
#define TD_HAS_GPS 0
#endif
#ifndef TD_GPS_EN_ON
#define TD_GPS_EN_ON LOW           // fw 2.58: the V4's GPS socket power is active low (the T-Beam 1W's is high)
#endif
#ifndef TD_BOOT_NAME
#define TD_BOOT_NAME "PRG"         // fw 2.78 (blind review): the wake button's name on screen
#endif
#ifndef TD_STFT_PWR
#define TD_STFT_PWR -1             // fw 2.58: a pin that switches the small colour panel's power (the T190's)
#define TD_STFT_PWR_ON HIGH
#endif
#ifndef TD_VEXT_ON
#define TD_VEXT_ON LOW             // Heltec boards: Vext is on when LOW (the Tracker's is HIGH)
#endif
#ifndef TD_OLED_SH1106
#define TD_OLED_SH1106 0
#endif
#ifndef TD_HAS_DISPLAY
#define TD_HAS_DISPLAY 1
#endif
#ifndef TD_HAS_LORA_RX
#define TD_HAS_LORA_RX 0
#endif
// fw 2.91: the texts heard are kept for a screen (the Mesh tab, or the OLED boards' read-only Messages page)
#if TD_MESH_UI || TD_HAS_LORA_RX
#define TD_MESH_STORE 1
#else
#define TD_MESH_STORE 0
#endif
#ifndef TD_HAS_MESH
#define TD_HAS_MESH 0
#endif
#ifndef TD_HAS_OLED
#define TD_HAS_OLED 0
#endif
#ifndef TD_VEXT_PIN
#define TD_VEXT_PIN -1
#endif
#ifndef TD_TOUCH_XPT_BITBANG
#define TD_TOUCH_XPT_BITBANG 0
#endif
#ifndef TD_TOUCH_XPT_SPI
#define TD_TOUCH_XPT_SPI 0         // XPT2046 on the screen's SPI bus, through LovyanGFX (raw 0-4095)
#endif
#if !defined(TD_TOUCH_LGFX) && (defined(TD_TOUCH_CST816) || defined(TD_TOUCH_GT911) || defined(TD_TOUCH_FT6336) || TD_TOUCH_XPT_SPI)
#define TD_TOUCH_LGFX 1
#endif
#ifndef TD_TOUCH_LGFX
#define TD_TOUCH_LGFX 0
#endif
#ifndef TD_TOUCH_CST3XX
#define TD_TOUCH_CST3XX 0          // fw 2.57: the Waveshare board's own touch driver (cst3xx)
#endif
#ifndef TD_TOUCH_CHSC6X
#define TD_TOUCH_CHSC6X 0          // fw 2.62: the Heltec V4 touch kit's own touch driver (chsc6x)
#endif
#if (TD_TOUCH_LGFX && !TD_TOUCH_XPT_SPI) || TD_TOUCH_CST3XX || TD_TOUCH_CHSC6X
#define TD_TOUCH_PIXELS 1          // capacitive controllers report panel pixels
#else
#define TD_TOUCH_PIXELS 0
#endif
#ifndef TD_SD_MMC
#define TD_SD_MMC 0
#endif
#ifndef TD_HAS_CC1101
#define TD_HAS_CC1101 0            // fw 2.36: optional add-on receivers (v4/addons.*)
#endif
#ifndef TD_HAS_PN532
#define TD_HAS_PN532 0
#endif
#ifndef TD_SD_SHARED
#define TD_SD_SHARED 0
#endif
#ifndef TD_BL_ONOFF
#define TD_BL_ONOFF 0
#endif
#ifndef TD_PSRAM
#define TD_PSRAM 0
#endif
// fw 2.5: a panel that isn't 240x320 gets a 320x240 off-screen canvas (16-bit in PSRAM; 8-bit without), pushed scaled
#if TD_HAS_DISPLAY && !(TD_PANEL_W == 240 && TD_PANEL_H == 320)
#define TD_CANVAS 1
#else
#define TD_CANVAS 0
#endif
#ifndef TD_T_CLK
#define TD_T_CLK -1
#define TD_T_MOSI -1
#define TD_T_MISO -1
#endif
#ifndef TD_T_CS
#define TD_T_CS -1
#endif
#ifndef TD_LED_R
#define TD_LED_R -1
#define TD_LED_G -1
#define TD_LED_B -1
#endif
#ifndef TD_LED_ON
#define TD_LED_ON LOW
#define TD_LED_OFF HIGH
#endif
#ifndef TD_LDR_PIN
#define TD_LDR_PIN -1
#endif
#ifndef TD_BL_PIN
#define TD_BL_PIN -1
#endif
#ifndef TD_SD_CS
#define TD_SD_CS -1
#endif
#ifndef TD_SD_VSPI
#define TD_SD_VSPI 0
#endif
#ifndef TD_ROTATION
#define TD_ROTATION 1
#endif

// the logical screen every board's UI is drawn at (scaled to the panel where it differs). fw 2.65 (owner: "change the
// view of this to portrait"): the Heltec touch kits stand upright, 240 x 320, drawn straight to the panel
#ifndef TD_UI_PORTRAIT
#define TD_UI_PORTRAIT 0
#endif
#if TD_UI_PORTRAIT
#define TD_UI_W 240
#define TD_UI_H 320
#else
#define TD_UI_W 320
#define TD_UI_H 240
#endif

// 0.0.1b (builds chat: the T-Embed CC1101 failed with "'TD_POWER_ON' was not declared"): the power pin's defaults are
// set here, after every board, so the power-off code (main.cpp) sees them too (they were defined later, in setup)
#ifndef TD_POWER_ON
#define TD_POWER_ON HIGH
#endif
#ifndef TD_POWER_SETTLE_MS
#define TD_POWER_SETTLE_MS 50
#endif
