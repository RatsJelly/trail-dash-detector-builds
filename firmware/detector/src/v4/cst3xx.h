// fw 2.57 (owner chose the Waveshare ESP32-S3-Touch-LCD-2.8 as a Basic board): its capacitive touch, both revisions.
// V1 boards have a Hynitron CST328 (I2C 0x1A, 16-bit registers, report block 0xD000); V2 boards (shipped from June 2026)
// a CST3530 (0x58, 32-bit command words, report 0xD0070000). The chip answering is found at start and looked for again
// until one does (some only answer once woken). Coordinates are the panel's own pixels (240x320, portrait); the
// firmware's three-target touch calibration maps them to the screen. Beta: written from the makers' and open drivers'
// descriptions, untested on hardware.
#pragma once
#include <stdint.h>
namespace cst {
enum class Chip : uint8_t { NONE, CST328, CST3530 };
void begin(int sda, int scl, int rst);   // reset pulse, then look for either chip
Chip chip();
bool read(int& x, int& y);               // one finger down: its panel coordinates
// pure decoders (host tests)
bool parse328(const uint8_t* block, int count, int& x, int& y);   // the 27-byte block at 0xD000 and the count (0xD005 & 0x0F)
bool parse3530(const uint8_t* buf, int& x, int& y);               // the 9-byte report from 0xD0070000
}
