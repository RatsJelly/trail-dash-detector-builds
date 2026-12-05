#include "meshradio.h"
#include <math.h>
#include <string.h>

namespace MeshRadio {

// Meshtastic RDEF rows (name, start, end, duty cycle %, power limit dBm) inside 863-928 MHz
const Region REGIONS[] = {
    {"US", 902.0f, 928.0f, 100, 30},
    {"EU_868", 869.4f, 869.65f, 10, 27},
    {"ANZ", 915.0f, 928.0f, 100, 30},
    {"RU", 868.7f, 869.2f, 100, 20},
    {"KR", 920.0f, 923.0f, 100, 23},
    {"TW", 920.0f, 925.0f, 100, 27},
    {"IN", 865.0f, 867.0f, 100, 30},
    {"NZ_865", 864.0f, 868.0f, 100, 36},
    {"TH", 920.0f, 925.0f, 10, 27},
    {"UA_868", 868.0f, 868.6f, 1, 14},
    {"MY_919", 919.0f, 924.0f, 100, 27},
    {"SG_923", 917.0f, 925.0f, 100, 20},
    {"PH_868", 868.0f, 869.4f, 100, 14},
    {"PH_915", 915.0f, 918.0f, 100, 24},
    {"KZ_863", 863.0f, 868.0f, 100, 30},
    {"NP_865", 865.0f, 868.0f, 100, 30},
    {"BR_902", 902.0f, 907.5f, 100, 30},
    {"JP", 920.5f, 923.5f, 100, 13},
};
const int REGION_N = sizeof REGIONS / sizeof REGIONS[0];

// Meshtastic modem presets (bandwidth kHz, spreading factor, coding rate 4/x) and their display names
const Preset PRESETS[] = {
    {"LONG_FAST", "LongFast", 11, 250, 5},
    {"LONG_MODERATE", "LongMod", 11, 125, 8},
    {"LONG_SLOW", "LongSlow", 12, 125, 8},
    {"MEDIUM_FAST", "MediumFast", 9, 250, 5},
    {"MEDIUM_SLOW", "MediumSlow", 10, 250, 5},
    {"SHORT_FAST", "ShortFast", 7, 250, 5},
    {"SHORT_SLOW", "ShortSlow", 8, 250, 5},
};
const int PRESET_N = sizeof PRESETS / sizeof PRESETS[0];

const Region* region(const char* code) { if (!code) return nullptr; for (int i = 0; i < REGION_N; i++) if (strcmp(REGIONS[i].code, code) == 0) return &REGIONS[i]; return nullptr; }
const Preset* preset(const char* code) { if (!code) return nullptr; for (int i = 0; i < PRESET_N; i++) if (strcmp(PRESETS[i].code, code) == 0) return &PRESETS[i]; return nullptr; }

uint32_t djb2(const char* s) { uint32_t h = 5381; for (; *s; s++) h = ((h << 5) + h) + (unsigned char)*s; return h; }

int slot(const Region& r, const Preset& p, const char* primaryName) {
    const float bw = p.bwKHz / 1000.0f;
    const uint32_t n = (uint32_t)floorf((r.hiMHz - r.loMHz) / bw + 1e-4f);
    if (n == 0) return -1;
    const char* nm = (primaryName && primaryName[0]) ? primaryName : p.name;
    return (int)(djb2(nm) % n);
}
uint32_t freqHz(const Region& r, const Preset& p, const char* primaryName) {
    const int s = slot(r, p, primaryName);
    if (s < 0) return 0;
    // in kHz to keep the float exact enough: start + bw/2 + slot * bw
    const long loKhz = lround((double)r.loMHz * 1000.0);   // 869.4f is 869.400024: whole kHz, as the table means
    return (uint32_t)(loKhz * 1000L + (long)p.bwKHz * 500L + (long)s * p.bwKHz * 1000L);
}
bool usBand(const Region& r) { return r.loMHz >= 902.0f && r.hiMHz <= 928.0f; }
void imageCal(const Region& r, uint8_t& f1, uint8_t& f2) {
    f1 = (uint8_t)floorf(r.loMHz / 4.0f);
    f2 = (uint8_t)(ceilf(r.hiMHz / 4.0f) + 1);
}
bool ldro(const Preset& p) { return ((uint32_t)1 << p.sf) * 1000u / p.bwKHz >= 16000u; }   // symbol time in us
uint32_t airtimeMs(const Preset& p, int len) {
    const double tsym = (double)(1u << p.sf) / p.bwKHz;   // ms
    const int de = ldro(p) ? 1 : 0;
    const double num = 8.0 * len - 4.0 * p.sf + 28 + 16;   // explicit header (H = 0), CRC on
    double sym = ceil(num / (4.0 * (p.sf - 2 * de))) * p.cr;
    if (sym < 0) sym = 0;
    return (uint32_t)ceil((16 + 4.25) * tsym + (8 + sym) * tsym);
}
int chipDbm(const Region& r, int chipMax, int paGainDb) {
    int d = r.maxDbm - paGainDb;
    if (d > chipMax) d = chipMax;
    if (d < -9) d = -9;
    return d;
}

uint32_t Airtime::used(uint32_t now) const {
    uint32_t s = 0;
    for (int i = 0; i < N; i++) if (at[i] && now - at[i] < 3600000u) s += ms[i];
    return s;
}
bool Airtime::allows(uint32_t now, uint32_t addMs, uint8_t dutyPct, uint32_t* waitMin) const {
    if (dutyPct >= 100) return true;
    const uint32_t budget = 36000u * dutyPct;   // ms per hour
    if (used(now) + addMs <= budget) return true;
    if (waitMin) {   // until the oldest send in the hour drops out
        uint32_t oldest = 0;
        for (int i = 0; i < N; i++) if (at[i] && now - at[i] < 3600000u && now - at[i] > oldest) oldest = now - at[i];
        *waitMin = (3600000u - oldest + 59999u) / 60000u;
    }
    return false;
}

} // namespace MeshRadio
