// 0.0.29b (owner picked "Fix the T-Embed scan crash"; 10:08 AM T-Embed 0.0.27b restarted with cb=scan): every parser the
// Bluetooth scan callback runs, fed random and broken adverts under AddressSanitizer
#include "../src/core/classify.h"
#include "../src/core/blenear.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t rng = 12345;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void one(const uint8_t* p, size_t n) {
    // each run gets its own heap copy of exactly n bytes, so a read past the end is caught
    uint8_t* b = (uint8_t*)malloc(n ? n : 1); if (n) memcpy(b, p, n);
    const uint8_t mac[6] = { 0xC1, 2, 3, 4, 5, 6 };
    Det::Result r = Det::classifyBle(b, n, mac);
    char line[160]; Det::formatLine(line, sizeof line, true, r, mac, -60, 0);
    char d[40]; Det::nearbyDetail(d, sizeof d, b, n, true);
    const uint8_t* m = nullptr; size_t mn = 0; Det::ridBle(b, n, &m, &mn);
    Det::hubSensor(b, n); Det::popupType(b, n);
    Det::BleNear::Info in = Det::BleNear::parse(b, n); (void)in;
    free(b);
}
int main() {
    uint8_t p[300];
    for (int it = 0; it < 400000; it++) {
        const size_t n = rnd() % 64 + (it % 7 == 0 ? rnd() % 200 : 0);
        if (it % 3 == 0) for (size_t i = 0; i < n; i++) p[i] = (uint8_t)rnd();
        else {   // well-formed-looking AD structures with lengths that may run past the end
            size_t i = 0;
            while (i < n) {
                const uint8_t l = (uint8_t)(rnd() % 32); p[i++] = l; if (i >= n) break;
                const uint8_t types[] = { 0x01, 0x02, 0x03, 0x06, 0x07, 0x08, 0x09, 0x16, 0x19, 0xFF, 0x20, 0x21 };
                p[i++] = types[rnd() % sizeof types];
                for (uint8_t k = 1; k < l && i < n; k++) p[i++] = (uint8_t)(it % 5 == 0 ? (k == 1 ? 0x4C : k == 2 ? 0 : rnd()) : rnd());
            }
        }
        one(p, n);
    }
    printf("blefuzz: 400000 adverts, no fault\n");
    return 0;
}
