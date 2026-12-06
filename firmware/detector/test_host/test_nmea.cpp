// fw 2.28: the GPS boards' NMEA reader and the T-Beams' power plan.
#include "../src/core/nmea.h"
#include "../src/core/pmu.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static bool near(double a, double b) { return fabs(a - b) < 1e-6; }
static bool feedAll(Nmea& n, const char* s) { bool any = false; for (const char* p = s; *p; p++) any |= n.feed(*p); return any; }
int main() {
    Nmea n;
    // a real-shaped RMC with a correct checksum
    check(feedAll(n, "$GNRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*74\r\n"), "valid RMC changes the fix");
    check(n.fix().valid && near(n.fix().lat, 48.1173) && near(n.fix().lon, 11.516666666), "position");
    check(!feedAll(n, "$GNRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*00\r\n"), "bad checksum ignored");
    check(!n.sentence("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47") && n.fix().sats == 8, "GGA: satellites");
    check(n.sentence("$GPRMC,123520,V,,,,,,,230394,,*39") && !n.fix().valid, "lost fix reported once");
    check(!n.sentence("$GPRMC,123520,V,,,,,,,230394,,*39"), "still no fix: no change");
    // fw 0.0.34b (owner 4:40 PM: Detector 1381 "has a GPS module", the app said none): a module talking with no fix yet
    // (indoors: RMC 'V', empty GGA) still counts as heard
    { Nmea m; const uint32_t before = m.heard();
      feedAll(m, "$GNGGA,,,,,,0,00,25.5,,,,,,*64\r\n$GNRMC,,V,,,,,,,,,,N*4D\r\n");
      check(m.heard() == before + 2 && !m.fix().valid, "no fix yet: the module still counts as heard");
      feedAll(m, "$GNRMC,,V,,,,,,,,,,N*00\r\n");
      check(m.heard() == before + 2, "a bad checksum isn't counted as heard"); }
    double v;
    check(nmeaCoord("3345.1234", 'S', v) && near(v, -(33 + 45.1234 / 60)), "south is negative");
    check(nmeaCoord("11800.5", 'W', v) && near(v, -(118 + 0.5 / 60)), "west is negative");
    check(!nmeaCoord("", 'N', v) && !nmeaCoord("4867.0", 'N', v) && !nmeaCoord("48a7.0", 'N', v), "malformed");
    check(fabs(gpsMeters(34.0, -118.0, 34.001, -118.0) - 111.19) < 0.5, "100 m apart");
    char longOne[200]; memset(longOne, 'A', sizeof longOne); longOne[0] = '$'; longOne[199] = 0;
    check(!feedAll(n, longOne) && !feedAll(n, "\n"), "an over-long line is dropped");
    // power plans
    PmuWrite w[8];
    int k = pmuPlan(PMU_ID_AXP2101, PMU_ALDO2 | PMU_ALDO3, w, 8);
    check(k == 3 && w[0].reg == 0x93 && w[0].value == 28 && w[1].reg == 0x94 && w[2].reg == 0x90 && w[2].value == 0x06 && w[2].orIn, "T-Beam v1.2 rails");
    k = pmuPlan(PMU_ID_AXP2101, PMU_ALDO1 | PMU_ALDO2 | PMU_ALDO3 | PMU_ALDO4 | PMU_BLDO1, w, 8);
    check(k == 6 && w[4].reg == 0x96 && w[5].value == 0x1F, "Supreme rails");
    k = pmuPlan(PMU_ID_AXP192, PMU_ALDO2 | PMU_ALDO3, w, 8);
    check(k == 2 && w[0].reg == 0x28 && w[0].value == 0xFF && w[1].reg == 0x12 && w[1].value == 0x0C, "AXP192 LDO2 + LDO3");
    check(pmuPlan(0x55, PMU_ALDO2, w, 8) == 0, "unknown chip: nothing");
    // fw 2.78 (blind review): turning off clears only those rails' enables
    k = pmuOffPlan(PMU_ID_AXP2101, PMU_ALDO1 | PMU_ALDO2 | PMU_ALDO3 | PMU_ALDO4 | PMU_BLDO1, w, 8);
    check(k == 1 && w[0].reg == 0x90 && w[0].value == 0xE0 && !w[0].orIn, "Supreme off: ALDO1-4 + BLDO1 cleared, the rest kept");
    k = pmuOffPlan(PMU_ID_AXP192, PMU_ALDO2 | PMU_ALDO3, w, 8);
    check(k == 1 && w[0].reg == 0x12 && w[0].value == 0xF3 && (w[0].value & 0x01), "AXP192 off: LDO2 + LDO3 cleared, DCDC1 (the ESP32) kept");
    check(pmuOffPlan(0x55, PMU_ALDO2, w, 8) == 0 && pmuOffPlan(PMU_ID_AXP2101, 0, w, 8) == 0, "unknown chip or no rails: nothing");
    printf("nmea/pmu tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
