// fw 2.78 (blind review, owner picked "Safer low-battery off"): when to turn the detector off for a flat battery.
// Pure: one battery reading a minute in, a yes/no out; no hardware.
//
// fw 2.77 turned off after three readings in a row under 3.3 V. A board on USB with no cell fitted can read anything
// from the charger's battery pin, sometimes in that range, and would turn itself off again and again. Now it only acts
// when the readings look like a real cell running down:
//  - a real battery was seen since start (a reading between 3.5 and 4.35 V), and
//  - three readings in a row under 3.3 V that sit within 150 mV of each other (a draining cell is steady; a charger
//    with no cell swings), and
//  - nothing busy (an emergency, or a firmware update being written).
#pragma once
#include <stdint.h>

struct LowBatt {
    static constexpr uint32_t OFF_MV = 3300, CELL_MIN = 3500, CELL_MAX = 4350, NONE_MV = 2500, SPREAD = 150;
    bool sawCell = false;
    uint8_t low = 0;
    uint32_t lo = 0, hi = 0;
    /** One reading ([mv], 0 = none); [busy]: an emergency or an update is running. True: turn off now. */
    bool feed(uint32_t mv, bool busy) {
        if (mv >= CELL_MIN && mv <= CELL_MAX) sawCell = true;
        if (mv <= NONE_MV || mv >= OFF_MV) { low = 0; return false; }
        if (low == 0) { lo = hi = mv; } else { if (mv < lo) lo = mv; if (mv > hi) hi = mv; }
        if (hi - lo > SPREAD) { low = 1; lo = hi = mv; return false; }   // jumping about: start counting again from this one
        if (low < 255) low++;
        return low >= 3 && sawCell && !busy;
    }
};

/** fw 2.78 (blind review, "Small fixes"): a single-cell LiPo's charge from its millivolts, the app's
 *  DetectorHealth.percent() table (3300 mV 0 %, 10 % steps up to 4200 mV 100 %); -1 under 2.5 V (no cell). Every screen
 *  uses this, so the colour header, the OLED and the app agree (the colour header was a straight line before). */
inline int battPctOf(uint32_t mV) {
    if (mV < 2500) return -1;
    static const uint16_t MV[] = { 3300, 3500, 3600, 3700, 3750, 3800, 3850, 3900, 4000, 4100, 4200 };
    if (mV <= MV[0]) return 0;
    if (mV >= MV[10]) return 100;
    for (int i = 1; i < 11; i++) if (mV <= MV[i]) return (i - 1) * 10 + (int)((mV - MV[i - 1]) * 10 / (MV[i] - MV[i - 1]));
    return 100;
}
