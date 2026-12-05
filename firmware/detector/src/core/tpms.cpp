#include "tpms.h"

namespace Tpms {

uint8_t crc8(const uint8_t* b, int n, uint8_t init) {
    uint8_t c = init;
    for (int i = 0; i < n; i++) { c ^= b[i]; for (int k = 0; k < 8; k++) c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x07) : (uint8_t)(c << 1); }
    return c;
}

// bit layout: 0-31 ID, 32 status, 33-40 pressure, 41-48 temperature, 49-55 status, 56-63 ~pressure, 64-71 CRC
static uint32_t bits(const uint8_t b[9], int from, int len) {
    uint32_t v = 0;
    for (int i = 0; i < len; i++) { const int k = from + i; v = v << 1 | ((b[k >> 3] >> (7 - (k & 7))) & 1u); }
    return v;
}

bool toyotaCheck(const uint8_t b[9], Reading& out) {
    const uint8_t p = (uint8_t)bits(b, 33, 8);
    if ((uint8_t)~p != b[7]) return false;
    // the CRC's start value differs between write-ups (0x80 or 0); either, together with the inverted pressure, is
    // a strong check
    if (crc8(b, 8, 0x80) != b[8] && crc8(b, 8, 0x00) != b[8]) return false;
    const float psi = p * 0.25f - 7.0f;
    if (psi < 0 || psi > 100) return false;
    out.id = bits(b, 0, 32); out.psi = psi; out.tempC = (int)bits(b, 41, 8) - 40;
    out.status = (uint8_t)(bits(b, 32, 1) << 7 | bits(b, 49, 7));
    return true;
}

void toyotaBuild(uint32_t id, uint8_t rawP, uint8_t rawT, uint8_t b[9]) {
    for (int i = 0; i < 9; i++) b[i] = 0;
    auto put = [&](int from, int len, uint32_t v) {
        for (int i = 0; i < len; i++) { const int k = from + i; if ((v >> (len - 1 - i)) & 1u) b[k >> 3] |= (uint8_t)(0x80 >> (k & 7)); }
    };
    put(0, 32, id); put(33, 8, rawP); put(41, 8, rawT); put(56, 8, (uint8_t)~rawP);
    b[8] = crc8(b, 8, 0x80);
}

// a candidate bit stream: look for a passing packet at every offset
static bool scan(const uint8_t* bitv, int nb, Reading& out) {
    for (int s = 0; s + 72 <= nb; s++) {
        uint8_t b[9] = {0};
        for (int i = 0; i < 72; i++) if (bitv[s + i]) b[i >> 3] |= (uint8_t)(0x80 >> (i & 7));
        if (toyotaCheck(b, out)) return true;
    }
    return false;
}

bool decodeToyota(const uint16_t* us, int n, Reading& out) {
    if (n < 80) return false;
    // half-bit levels: each edge-to-edge time is 1 or 2 half bits (about 50 / 100 us); anything else ends a run
    static uint8_t half[600];
    int h = 0; uint8_t lvl = 0;
    for (int i = 0; i < n && h < 598; i++) {
        const uint16_t d = us[i];
        int k = d >= 30 && d <= 72 ? 1 : d >= 78 && d <= 130 ? 2 : 0;
        if (k == 0) { if (h >= 150) break; h = 0; lvl ^= 1; continue; }
        while (k--) half[h++] = lvl;
        lvl ^= 1;
    }
    if (h < 150) return false;
    static uint8_t bitv[300];
    for (int phase = 0; phase < 2; phase++) {
        const int nb = (h - phase) / 2;
        // Manchester: a pair's first half is the bit (and its inverse)
        for (int inv = 0; inv < 2; inv++) {
            int m = 0;
            for (int j = 0; j < nb; j++) bitv[m++] = (uint8_t)(half[phase + 2 * j] ^ inv);
            if (scan(bitv, m, out)) return true;
        }
        // differential Manchester: 1 when a bit starts at the level the last one ended on (and its inverse)
        for (int inv = 0; inv < 2; inv++) {
            int m = 0;
            for (int j = 1; j < nb; j++) bitv[m++] = (uint8_t)((half[phase + 2 * j] == half[phase + 2 * j - 1]) ^ inv);
            if (scan(bitv, m, out)) return true;
        }
    }
    return false;
}

} // namespace Tpms
