// 0.0.4b (owner picked "LoRa CAD for sentries", Gemini idea 5): the SX1262's own duty-cycled receive (SetRxDutyCycle,
// opcode 0x94) for a sentry on its battery. It listens in short windows and sleeps between them, timed so a sender's
// normal preamble (Meshtastic: 16 symbols) is always caught; senders don't change anything. Same timing rule as
// RadioLib's startReceiveDutyCycleAuto (wake for at least minSymbols + 1 symbols, sleep for the rest of the preamble).
// Pure: host tested (test_host/test_rxduty.cpp).
#pragma once
#include <stdint.h>

namespace RxDuty {
/** Symbol time in microseconds for spreading factor [sf] and bandwidth [bwHz]. */
inline uint32_t symbolUs(uint8_t sf, uint32_t bwHz) { return bwHz ? (uint32_t)(((uint64_t)1000000 << sf) / bwHz) : 0; }
/** Bandwidth in Hz from the SX126x code (0x03 62.5, 0x04 125, 0x05 250, 0x06 500 kHz); 0 if unknown. */
inline uint32_t bwHzOf(uint8_t code) { return code == 0x03 ? 62500 : code == 0x04 ? 125000 : code == 0x05 ? 250000 : code == 0x06 ? 500000 : 0; }
/** The wake and sleep windows (microseconds) for a sender's [preamble] symbols; false if it isn't worth it. */
inline bool windows(uint8_t sf, uint32_t bwHz, uint16_t preamble, uint8_t minSymbols, uint32_t& wakeUs, uint32_t& sleepUs) {
    const uint32_t sym = symbolUs(sf, bwHz);
    if (!sym || preamble < minSymbols + 2) return false;
    const int64_t sl = (int64_t)sym * (preamble + 1 - minSymbols) - 1000;   // 1 ms to wake the radio
    if (sl <= 0) return false;
    const uint32_t a = (uint32_t)(((int64_t)sym * (preamble + 1) - (sl - 1000)) / 2), b = sym * (minSymbols + 1u);
    wakeUs = a > b ? a : b; sleepUs = (uint32_t)sl; return true;
}
/** Microseconds to the chip's 15.625 us steps (24-bit). */
inline uint32_t steps(uint32_t us) { const uint64_t s = (uint64_t)us * 64 / 1000; return s > 0xFFFFFF ? 0xFFFFFF : (uint32_t)s; }
}  // namespace RxDuty
