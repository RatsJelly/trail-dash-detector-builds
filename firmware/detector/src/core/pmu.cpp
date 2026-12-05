// fw 2.28: see pmu.h. Register map from X-Powers' AXP2101 and AXP192 datasheets (as XPowersLib uses them).
#include "pmu.h"

int pmuPlan(uint8_t chipId, uint8_t rails, PmuWrite* out, int cap) {
    int n = 0;
    auto add = [&](uint8_t reg, uint8_t v, bool orIn) { if (n < cap) out[n++] = PmuWrite{reg, v, orIn}; };
    if (chipId == PMU_ID_AXP2101) {
        // ALDO1-4 voltage 0x92-0x95, BLDO1 0x96: 500 mV + 100 mV steps in bits 4:0 (3.3 V = 28); enables in 0x90
        const uint8_t v33 = (3300 - 500) / 100;
        uint8_t en = 0;
        for (int i = 0; i < 5; i++) if (rails & (1 << i)) { add((uint8_t)(0x92 + i), v33, false); en |= (uint8_t)(1 << i); }
        if (en) add(0x90, en, true);
        return n;
    }
    if (chipId == PMU_ID_AXP192) {
        // LDO2 (high nibble) and LDO3 (low nibble) voltages in 0x28: 1.8 V + 100 mV steps (3.3 V = 15); enables in 0x12
        uint8_t v = 0, en = 0;
        if (rails & PMU_ALDO2) { v |= 0xF0; en |= 0x04; }
        if (rails & PMU_ALDO3) { v |= 0x0F; en |= 0x08; }
        if (en) { add(0x28, v, true); add(0x12, en, true); }
        return n;
    }
    return 0;
}

int pmuOffPlan(uint8_t chipId, uint8_t rails, PmuWrite* out, int cap) {
    int n = 0;
    auto add = [&](uint8_t reg, uint8_t v) { if (n < cap) out[n++] = PmuWrite{reg, v, false}; };
    if (chipId == PMU_ID_AXP2101) {
        const uint8_t en = (uint8_t)(rails & 0x1F);      // ALDO1-4, BLDO1 enables are bits 0-4 of 0x90
        if (en) add(0x90, (uint8_t)~en);
        return n;
    }
    if (chipId == PMU_ID_AXP192) {
        uint8_t en = 0;
        if (rails & PMU_ALDO2) en |= 0x04;
        if (rails & PMU_ALDO3) en |= 0x08;
        if (en) add(0x12, (uint8_t)~en);                 // DCDC1 (bit 0, the ESP32) stays on
        return n;
    }
    return 0;
}
