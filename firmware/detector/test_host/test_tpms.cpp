// fw 2.38: factory tire sensor decoding (core/tpms).
#include "../src/core/tpms.h"
#include <stdio.h>
#include <math.h>
#include <vector>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
// half-bit levels to edge-to-edge times (us), with a little jitter
static std::vector<uint16_t> edges(const std::vector<int>& half, int unit) {
    std::vector<uint16_t> v; int run = 1;
    for (size_t i = 1; i <= half.size(); i++) {
        if (i < half.size() && half[i] == half[i - 1]) { run++; continue; }
        v.push_back((uint16_t)(run * unit + (int)(i % 3) - 1)); run = 1;
    }
    return v;
}
// a packet as differential Manchester (a transition at every bit start, another mid-bit for a 0), after a preamble
static std::vector<int> diffManchester(const uint8_t b[9], int preambleBits) {
    std::vector<int> h; int lvl = 0;
    auto bit = [&](int one) { lvl ^= 1; h.push_back(lvl); if (!one) lvl ^= 1; h.push_back(lvl); };
    for (int i = 0; i < preambleBits; i++) bit(1);
    for (int i = 0; i < 72; i++) bit((b[i >> 3] >> (7 - (i & 7))) & 1);
    for (int i = 0; i < 4; i++) bit(1);
    return h;
}
int main() {
    uint8_t b[9];
    // 0xA1B2C3D4: 32 psi = (32 + 7) / 0.25 = 156; 20 C = 60
    Tpms::toyotaBuild(0xA1B2C3D4, 156, 60, b);
    Tpms::Reading r;
    check(Tpms::toyotaCheck(b, r) && r.id == 0xA1B2C3D4 && fabsf(r.psi - 32.0f) < 0.01f && r.tempC == 20, "packet check");
    uint8_t bad[9];
    for (int i = 0; i < 9; i++) bad[i] = b[i];
    bad[7] ^= 1;
    check(!Tpms::toyotaCheck(bad, r), "inverted pressure must match");
    for (int i = 0; i < 9; i++) bad[i] = b[i];
    bad[8] ^= 0x10;
    check(!Tpms::toyotaCheck(bad, r), "CRC must match");
    // over the air, differential Manchester, 10 kbit/s (50 us half bits)
    auto e = edges(diffManchester(b, 12), 50);
    Tpms::Reading a;
    check(Tpms::decodeToyota(e.data(), (int)e.size(), a) && a.id == 0xA1B2C3D4 && fabsf(a.psi - 32.0f) < 0.01f, "decode from the air");
    // with noise before it
    std::vector<uint16_t> noisy = {400, 900, 17, 2000, 3};
    noisy.insert(noisy.end(), e.begin(), e.end());
    check(Tpms::decodeToyota(noisy.data(), (int)noisy.size(), a) && a.id == 0xA1B2C3D4, "decode after noise");
    // inverted levels decode too
    auto h = diffManchester(b, 12); for (auto& x : h) x ^= 1;
    auto e2 = edges(h, 50);
    check(Tpms::decodeToyota(e2.data(), (int)e2.size(), a) && a.id == 0xA1B2C3D4, "decode inverted");
    // random noise isn't a reading
    std::vector<uint16_t> rnd; unsigned s = 12345; for (int i = 0; i < 250; i++) { s = s * 1103515245u + 12345u; rnd.push_back((uint16_t)(40 + (s >> 16) % 70)); }
    check(!Tpms::decodeToyota(rnd.data(), (int)rnd.size(), a), "noise isn't a reading");
    printf("tpms tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
