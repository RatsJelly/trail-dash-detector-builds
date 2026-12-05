// fw 2.81: Meshtastic regions, presets, the channel-name frequency slot, airtime and the duty-cycle budget.
#include "../src/core/meshradio.h"
#include <stdio.h>
#include <string.h>

static int fails = 0, passes = 0;
#define CHECK(c) do { if (c) passes++; else { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    using namespace MeshRadio;
    const Region* us = region("US"); const Preset* lf = preset("LONG_FAST");
    CHECK(us && lf);
    // Meshtastic's well-known LongFast frequencies
    CHECK(freqHz(*us, *lf, "") == 906875000u);                 // US LongFast, slot 19 (djb2 % 104)
    CHECK(freqHz(*us, *lf, "LongFast") == 906875000u);
    const Region* eu = region("EU_868");
    CHECK(eu && freqHz(*eu, *lf, "") == 869525000u);            // EU 868 LongFast: the one 250 kHz slot
    CHECK(slot(*eu, *lf, "") == 0);
    // a 125 kHz preset in the US: (928-902)/0.125 = 208 slots
    const Preset* ls = preset("LONG_SLOW");
    CHECK(ls && slot(*us, *ls, "") >= 0 && slot(*us, *ls, "") < 208);
    CHECK(freqHz(*us, *ls, "") >= 902062500u && freqHz(*us, *ls, "") <= 927937500u);
    // a different primary channel name moves the frequency (as on Meshtastic radios)
    CHECK(freqHz(*us, *lf, "Camp") != freqHz(*us, *lf, ""));
    CHECK(djb2("") == 5381u);
    // unknown codes
    CHECK(region("XX") == nullptr && preset("TURBO") == nullptr && region(nullptr) == nullptr);
    // bands and image calibration
    CHECK(usBand(*us) && !usBand(*eu) && usBand(*region("ANZ")));
    uint8_t a, b; imageCal(*us, a, b); CHECK(a == 0xE1 && b == 0xE9);
    imageCal(*eu, a, b); CHECK(a <= 0xD9 && b >= 0xDA);
    // low data rate optimisation and airtime
    CHECK(!ldro(*lf) && ldro(*ls) && ldro(*preset("LONG_MODERATE")));
    const uint32_t t50 = airtimeMs(*lf, 50);
    CHECK(t50 > 550 && t50 < 750);                              // about 640 ms for 50 bytes on LongFast
    CHECK(airtimeMs(*lf, 200) > t50);
    CHECK(airtimeMs(*preset("SHORT_FAST"), 50) < 120);
    // power: the board's output stays under the region's limit
    CHECK(chipDbm(*us, 20, 10) == 20);
    CHECK(chipDbm(*region("JP"), 20, 10) == 3);
    CHECK(chipDbm(*region("UA_868"), 22, 0) == 14);
    CHECK(chipDbm(*region("JP"), 20, 30) == -9);
    // the hour's airtime against the duty cycle
    Airtime at;
    CHECK(at.allows(1000, 5000, 100));
    CHECK(at.allows(1000, 300000, 10));                         // 10% of an hour is 360 s
    at.add(1000, 300000);
    uint32_t w = 0;
    CHECK(!at.allows(2000, 70000, 10, &w) && w >= 59 && w <= 60);
    CHECK(at.allows(2000, 60000, 10));
    CHECK(at.allows(1000 + 3600000u + 1, 300000, 10));          // an hour later it has dropped out
    CHECK(!at.allows(5000, 40000, 1));                          // 1%: 36 s an hour
    printf("meshradio tests: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
