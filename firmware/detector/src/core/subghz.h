// fw 2.36 (owner picked, T-Embed CC1101 first; "everything that can be cross dev board compatible, build it that
// way"): what a CC1101 sub-GHz receiver hears, on any board that wires one (TD_HAS_CC1101 in boards.h). Listen only.
//  - an activity sweep: signal level on the bands people use (315, 433.92, FRS/GMRS 462-467, 70 cm, 902-928 MHz)
//  - fixed-code remotes (EV1527 / PT2262: cheap PIR and door sensors, gate remotes, doorbells): their 24-bit code,
//    so your own 433 MHz sensors around camp can be learned as camp tripwires
//  - rolling-code key fob presses (many pulses that aren't a fixed code)
//  - a strong carrier held on 315 or 433 MHz: the jam half of a jam-and-capture attack on key fobs
// Pure (no radio): tested on the host (test_host/test_subghz.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace SubGhz {

struct Band { const char* name; uint32_t khz; };
/** The activity sweep, in order. */
extern const Band SWEEP[];
extern const int SWEEP_N;

/** A fixed (non-rolling) code: EV1527 / PT2262 style, 24 bits, with its pulse unit. */
struct Code { uint32_t code = 0; uint8_t bits = 0; uint16_t unitUs = 0; };
/**
 * Pulse lengths in microseconds, alternating high, low, high... (the receiver's output). Finds a sync (a short high
 * then a low over 20 units) followed by 24 bits, each a pair: 0 = 1 unit high + 3 low, 1 = 3 high + 1 low (a 1:2 to
 * 1:5 ratio is accepted). True with the code.
 */
bool decodeFixed(const uint16_t* us, int n, Code& out);
/** A burst that looks like a key fob press: 40+ pulses of 150-1500 us, not a fixed code. */
bool fobBurst(const uint16_t* us, int n);

/** A strong carrier held on one band: at or above [JAM_DBM] for [JAM_SAMPLES] samples in a row (about 1 s). */
constexpr int JAM_DBM = -45;
constexpr int JAM_SAMPLES = 8;
struct CarrierWatch { int streak = 0; bool feed(int16_t dbm) { streak = dbm >= JAM_DBM ? streak + 1 : 0; return streak == JAM_SAMPLES; } };

/** A band counts as busy in a sweep when its level tops this. */
constexpr int BUSY_DBM = -75;
/** 0.0.44b: a press caught by its level alone (any modulation) must top this. */
constexpr int FOB_LEVEL_DBM = -70;
/** 0.0.44b: edges are kept only while the level tops this (the idle floor reads -100 to -113). */
constexpr int EDGE_GATE_DBM = -92;

/** The CC1101's RSSI register byte as dBm (datasheet: offset 74). */
inline int16_t rssiDbm(uint8_t raw) { return (int16_t)((raw >= 128 ? (int)raw - 256 : (int)raw) / 2 - 74); }
/** FREQ2..0 for a frequency (26 MHz crystal). */
uint32_t freqWord(uint32_t khz);

} // namespace SubGhz
