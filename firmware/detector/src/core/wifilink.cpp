// fw 3.05: see wifilink.h.
#include "wifilink.h"
#include <string.h>

namespace WifiLink {
static void put32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

size_t frame(uint8_t kind, const uint8_t* msg, size_t n, uint8_t* out, size_t cap) {
    if ((kind != DATA && kind != ACK) || n == 0 || n > MAX_MSG || HEAD + n > cap) return 0;
    out[0] = 'T'; out[1] = 'D'; out[2] = 'W'; out[3] = VER; out[4] = kind;
    memcpy(out + HEAD, msg, n);
    return HEAD + n;
}

bool parse(const uint8_t* f, size_t n, uint8_t& kind, const uint8_t*& msg, size_t& mn) {
    if (!f || n <= HEAD || n > HEAD + MAX_MSG) return false;
    if (f[0] != 'T' || f[1] != 'D' || f[2] != 'W' || f[3] != VER) return false;
    if (f[4] != DATA && f[4] != ACK) return false;
    kind = f[4]; msg = f + HEAD; mn = n - HEAD; return true;
}

bool idOf(const uint8_t* m, size_t n, uint8_t& type, uint32_t& from, uint32_t& ctr) {
    if (!m || n < 10 || m[0] != 1) return false;
    type = m[1]; from = get32(m + 2); ctr = get32(m + 6); return true;
}

size_t putAck(uint32_t from, uint32_t ctr, uint8_t* b, size_t cap) {
    if (cap < 8) return 0;
    put32(b, from); put32(b + 4, ctr); return 8;
}
bool getAck(const uint8_t* b, size_t n, uint32_t& from, uint32_t& ctr) {
    if (!b || n != 8) return false;
    from = get32(b); ctr = get32(b + 4); return true;
}
size_t putAck(uint32_t from, uint32_t ctr, uint8_t caps, uint8_t* b, size_t cap) {
    if (cap < 9) return 0;
    put32(b, from); put32(b + 4, ctr); b[8] = caps; return 9;
}
bool getAck(const uint8_t* b, size_t n, uint32_t& from, uint32_t& ctr, uint8_t& caps) {
    if (!b || (n != 8 && n != 9)) return false;
    from = get32(b); ctr = get32(b + 4); caps = n == 9 ? b[8] : (uint8_t)CAP_ALL; return true;
}
uint32_t ackDelay(uint32_t node, uint32_t ctr) {
    uint32_t h = node * 2654435761u ^ ctr * 2246822519u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return 15 + h % 61;
}

bool Out::add(const uint8_t* m, size_t n, uint8_t tag, uint32_t now) {
    uint8_t ty; uint32_t fr, c;
    if (n > MAX_MSG || !idOf(m, n, ty, fr, c)) return false;
    for (int i = 0; i < N; i++) if (!s[i].used) {
        Slot& x = s[i]; memcpy(x.m, m, n); x.n = (uint16_t)n; x.from = fr; x.ctr = c;
        x.start = now; x.next = now; x.tries = 0; x.tag = tag; x.used = true; return true;
    }
    return false;
}
int Out::due(uint32_t now) {
    for (int i = 0; i < N; i++) {
        Slot& x = s[i];
        if (!x.used || (int32_t)(now - x.next) < 0 || now - x.start >= LIMIT) continue;
        x.tries++; x.next = now + GAP; return i;
    }
    return -1;
}
bool Out::ack(uint32_t from, uint32_t ctr) {
    for (int i = 0; i < N; i++) if (s[i].used && s[i].from == from && s[i].ctr == ctr) { s[i].used = false; return true; }
    return false;
}
int Out::expired(uint32_t now) {
    for (int i = 0; i < N; i++) if (s[i].used && now - s[i].start >= LIMIT) return i;
    return -1;
}
bool Out::busy() const { for (int i = 0; i < N; i++) if (s[i].used) return true; return false; }

bool Seen::fresh(uint32_t hash, uint32_t now) {
    for (int i = 0; i < N; i++) if (at[i] && h[i] == hash && now - at[i] < KEEP) return false;
    h[next] = hash; at[next] = now | 1; next = (next + 1) % N; return true;
}

uint32_t contentHash(uint8_t type, uint32_t from, const uint8_t* body, size_t n) {
    uint32_t x = 2166136261u;
    auto mix = [&](uint8_t b) { x ^= b; x *= 16777619u; };
    mix(type); for (int i = 0; i < 4; i++) mix((uint8_t)(from >> (8 * i)));
    for (size_t i = 0; i < n; i++) mix(body[i]);
    return x;
}
}  // namespace WifiLink
