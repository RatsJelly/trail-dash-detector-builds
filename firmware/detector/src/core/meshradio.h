// fw 2.81 (owner: "lets build it", built-in Meshtastic): the radio settings Meshtastic radios agree on, so the detector
// listens and sends where they do. Regions and their limits are Meshtastic's own (src/mesh/RadioInterface.cpp RDEF),
// limited to the 863-928 MHz the boards' radios and antennas cover. The frequency comes from the primary channel's
// name exactly as Meshtastic works it out (djb2 hash, modulo the region's slots). Pure, no radio: tested on the host.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace MeshRadio {

struct Region { const char* code; float loMHz, hiMHz; uint8_t dutyPct; int8_t maxDbm; };
struct Preset { const char* code; const char* name; uint8_t sf; uint16_t bwKHz; uint8_t cr; };   // cr: 5..8 for 4/5..4/8

extern const Region REGIONS[]; extern const int REGION_N;
extern const Preset PRESETS[]; extern const int PRESET_N;

/** By code ("US", "LONG_FAST"); nullptr when unknown. */
const Region* region(const char* code);
const Preset* preset(const char* code);

/** Meshtastic's channel-name hash (djb2). */
uint32_t djb2(const char* s);
/** The default primary channel's name for a preset ("LongFast"). */
inline const char* defaultName(const Preset& p) { return p.name; }
/** Centre frequency in Hz for [primaryName] (empty: the preset's name); 0 when the preset's bandwidth doesn't fit. */
uint32_t freqHz(const Region& r, const Preset& p, const char* primaryName);
/** The slot number used (0-based), for display; -1 when it doesn't fit. */
int slot(const Region& r, const Preset& p, const char* primaryName);
/** True for the regions inside 902-928 MHz, where the detector's 900 MHz sweeps, LoRaWAN and MeshCore listening apply. */
bool usBand(const Region& r);
/** SX126x image calibration bytes for the region's band (Semtech: 4 MHz steps). */
void imageCal(const Region& r, uint8_t& f1, uint8_t& f2);
/** Time on air in ms for a frame of [len] bytes (preamble 16, explicit header, CRC on). */
uint32_t airtimeMs(const Preset& p, int len);
/** LoRa low data rate optimisation: on when a symbol lasts 16 ms or more. */
bool ldro(const Preset& p);
/** The radio chip's output in dBm so board output (chip + [paGainDb]) stays within the region's limit; at most [chipMax]. */
int chipDbm(const Region& r, int chipMax, int paGainDb);

/** The share of the last hour spent sending, against the region's duty cycle (100% regions never refuse). */
struct Airtime {
    static constexpr int N = 48;
    uint32_t at[N] = {0}, ms[N] = {0}; int next = 0;
    uint32_t used(uint32_t now) const;
    /** True when [addMs] more fits in the hour; [waitMin] (if not null) gets the minutes until it would. */
    bool allows(uint32_t now, uint32_t addMs, uint8_t dutyPct, uint32_t* waitMin = nullptr) const;
    void add(uint32_t now, uint32_t addMs) { at[next] = now | 1; ms[next] = addMs; next = (next + 1) % N; }
};

} // namespace MeshRadio
