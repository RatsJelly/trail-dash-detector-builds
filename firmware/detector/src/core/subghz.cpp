// fw 2.36: see subghz.h.
#include "subghz.h"

namespace SubGhz {

const Band SWEEP[] = {
    {"315", 315000}, {"319.5", 319500}, {"345", 345000}, {"390", 390000}, {"433", 433920}, {"FRS 462", 462600}, {"FRS 467", 467600},
    {"70cm 440", 440000}, {"70cm 446", 446000}, {"915", 915000}, {"925", 925000},
};
const int SWEEP_N = sizeof SWEEP / sizeof SWEEP[0];

uint32_t freqWord(uint32_t khz) { return (uint32_t)(((uint64_t)khz * 1000ULL << 16) / 26000000ULL); }

namespace {
// a pair (high, low) as a bit given the unit: 0 = short-long, 1 = long-short; -1 if neither
int bitOf(uint16_t hi, uint16_t lo, uint16_t unit) {
    const uint32_t s = unit / 2, sMax = unit * 2, lMin = unit * 2, lMax = unit * 6;
    const bool hiShort = hi >= s && hi <= sMax, hiLong = hi >= lMin && hi <= lMax;
    const bool loShort = lo >= s && lo <= sMax, loLong = lo >= lMin && lo <= lMax;
    if (hiShort && loLong) return 0;
    if (hiLong && loShort) return 1;
    return -1;
}
} // namespace

bool decodeFixed(const uint16_t* us, int n, Code& out) {
    out = Code();
    // a sync is a high then a low over 20x it (the capture may start on either level, so every index is tried)
    for (int i = 0; i + 2 + 48 <= n; i++) {
        const uint16_t hi = us[i], lo = us[i + 1];
        if (hi < 80 || hi > 2000 || lo < (uint32_t)hi * 20) continue;
        const uint16_t unit = hi;
        uint32_t code = 0; bool ok = true;
        for (int b = 0; b < 24; b++) {
            const int v = bitOf(us[i + 2 + 2 * b], us[i + 3 + 2 * b], unit);
            if (v < 0) { ok = false; break; }
            code = code << 1 | (uint32_t)v;
        }
        if (ok && code != 0 && code != 0xFFFFFF) { out.code = code; out.bits = 24; out.unitUs = unit; return true; }
    }
    return false;
}

bool fobBurst(const uint16_t* us, int n) {
    if (n < 40) return false;
    int good = 0;
    for (int i = 0; i < n; i++) if (us[i] >= 150 && us[i] <= 1500) good++;
    if (good * 10 < n * 8) return false;   // 80 % of the pulses in a fob's range
    Code c; return !decodeFixed(us, n, c);
}

} // namespace SubGhz
