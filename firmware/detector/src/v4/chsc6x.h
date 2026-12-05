// fw 2.62 (owner: "v4 touchkit displays a screen now but touch is not working"): the Heltec V4 touch kit's CHSC6x
// touch controller (I2C 0x2E on SDA 47 / SCL 48, reset 44, no interrupt line used). Its report is the FocalTech-style
// frame (register 0x00 on: the finger count in byte 2's low bits, 12-bit X and Y in bytes 3-6), not the 5-byte one the
// generic CHSC6X readers (LovyanGFX's included) use, which read a constant 0 as the count and so never saw a touch.
// Written from the public register descriptions (FocalTech's FT6x36 datasheet and open MIT drivers' notes); no code
// copied. Coordinates are the panel's own pixels; the firmware's three-target calibration maps them to the screen.
#pragma once
#include <stdint.h>
namespace chs {
void begin(int sda, int scl, int rst);   // reset pulse, then the bus at 400 kHz
bool read(int& x, int& y);               // one finger down: its panel coordinates
bool parse(const uint8_t* f, int n, int& x, int& y);   // pure decoder (host tests): a frame read from 0x00
}
