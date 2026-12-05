// fw 2.38 (owner: "your own tire pressures on the Dash"): factory tire pressure sensors heard by a CC1101 add-on.
// First kind: Toyota / Lexus (Pacific Industrial PMV-C210 family, 315 MHz in North America; 433 MHz elsewhere):
// FSK, about 10 kbit/s, differential Manchester. A packet is 72 bits: a 32-bit sensor ID, 1 status bit, 8 bits
// pressure, 8 bits temperature (C + 40), 7 status bits, the pressure again inverted, and a CRC-8 (polynomial 0x07)
// over the first 8 bytes. Pressure in psi = raw x 0.25 - 7 (as described by the open rtl_433 project's notes; not yet
// checked against a gauge). Our own code; listen only. Pure (no radio): tested on the host (test_host/test_tpms.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Tpms {

struct Reading { uint32_t id = 0; float psi = 0; int tempC = 0; uint8_t status = 0; };

/** A packet's 9 bytes: true when the inverted pressure and the CRC agree. */
bool toyotaCheck(const uint8_t b[9], Reading& out);
/** The CRC-8 (polynomial 0x07) of [n] bytes from [init]. */
uint8_t crc8(const uint8_t* b, int n, uint8_t init);
/**
 * Edge-to-edge times in microseconds from the receiver's demodulated output. Turns them into half-bit levels
 * (about 50 us each at 10 kbit/s), tries both Manchester readings and both phases, and looks for a packet that
 * passes [toyotaCheck] at every bit offset. True with the reading.
 */
bool decodeToyota(const uint16_t* us, int n, Reading& out);
/** Builds a packet's 9 bytes (for tests). */
void toyotaBuild(uint32_t id, uint8_t rawP, uint8_t rawT, uint8_t b[9]);

} // namespace Tpms
