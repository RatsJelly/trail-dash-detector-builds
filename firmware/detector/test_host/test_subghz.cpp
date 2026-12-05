// fw 2.36: sub-GHz decoding (core/subghz).
#include "../src/core/subghz.h"
#include <stdio.h>
#include <vector>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
// an EV1527 frame: sync (1 high, 31 low) then 24 bits
static std::vector<uint16_t> frame(uint32_t code, uint16_t u) {
    std::vector<uint16_t> v = {u, (uint16_t)(31 * u)};
    for (int b = 23; b >= 0; b--) { if (code >> b & 1) { v.push_back(3 * u); v.push_back(u); } else { v.push_back(u); v.push_back(3 * u); } }
    return v;
}
int main() {
    SubGhz::Code c;
    auto f = frame(0xA5C3E1, 350);
    check(SubGhz::decodeFixed(f.data(), (int)f.size(), c) && c.code == 0xA5C3E1 && c.bits == 24 && c.unitUs == 350, "EV1527 code read");
    std::vector<uint16_t> g = {500, 700, 400}; g.insert(g.end(), f.begin(), f.end());   // noise first
    check(SubGhz::decodeFixed(g.data(), (int)g.size(), c) && c.code == 0xA5C3E1, "after noise");
    // jittered pulses (+/-20 %)
    for (size_t i = 2; i < f.size(); i++) f[i] = (uint16_t)(f[i] * (i % 3 == 0 ? 0.8 : i % 3 == 1 ? 1.2 : 1.0));
    check(SubGhz::decodeFixed(f.data(), (int)f.size(), c) && c.code == 0xA5C3E1, "jitter tolerated");
    auto h = frame(0x123456, 350); h.resize(30);
    check(!SubGhz::decodeFixed(h.data(), (int)h.size(), c), "a cut frame isn't a code");
    std::vector<uint16_t> fob; for (int i = 0; i < 80; i++) fob.push_back(i % 2 ? 400 : 800);
    check(SubGhz::fobBurst(fob.data(), (int)fob.size()), "a fob-like burst");
    auto ff = frame(0xA5C3E1, 350); ff.insert(ff.end(), ff.begin(), ff.end());
    check(!SubGhz::fobBurst(ff.data(), (int)ff.size()), "a fixed code isn't a fob");
    std::vector<uint16_t> few = {400, 400, 400}; check(!SubGhz::fobBurst(few.data(), 3), "too short for a fob");
    SubGhz::CarrierWatch w; bool hit = false;
    for (int i = 0; i < 7; i++) hit |= w.feed(-30);
    check(!hit && w.feed(-30), "carrier: a held strong signal trips on the 8th sample");
    w.feed(-90); check(w.streak == 0, "carrier: resets when it drops");
    check(SubGhz::rssiDbm(0x80) == -138 && SubGhz::rssiDbm(0x10) == -66, "rssi formula");
    check(SubGhz::freqWord(433920) == 0x10B071, "433.92 MHz FREQ word");
    printf("subghz tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
