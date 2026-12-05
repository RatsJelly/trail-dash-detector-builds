#include "gwproto.h"
#include <string.h>
#include <stdio.h>

namespace Gw {
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
size_t b64enc(const uint8_t* in, size_t n, char* out, size_t cap) {
    const size_t need = (n + 2) / 3 * 4; if (need + 1 > cap) return 0;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = B64[v >> 18 & 63]; out[o++] = B64[v >> 12 & 63];
        out[o++] = i + 1 < n ? B64[v >> 6 & 63] : '='; out[o++] = i + 2 < n ? B64[v & 63] : '=';
    }
    out[o] = 0; return o;
}
static int b64v(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A'; if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52; if (c == '+' || c == '-') return 62; if (c == '/' || c == '_') return 63; return -1;
}
size_t b64dec(const char* in, size_t n, uint8_t* out, size_t cap) {
    uint32_t acc = 0; int bits = 0; size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        if (in[i] == '=') break;
        const int v = b64v(in[i]); if (v < 0) return 0;
        acc = acc << 6 | (uint32_t)v; bits += 6;
        if (bits >= 8) { bits -= 8; if (o >= cap) return 0; out[o++] = (uint8_t)(acc >> bits); }
    }
    return o;
}

// ---------------------------------------------------------------- MQTT
static size_t remLen(uint8_t* p, size_t v) { size_t i = 0; do { uint8_t b = v % 128; v /= 128; if (v) b |= 128; p[i++] = b; } while (v && i < 4); return i; }
static bool str(uint8_t* out, size_t cap, size_t& o, const char* s, size_t n) {
    if (o + 2 + n > cap || n > 65535) return false; out[o++] = (uint8_t)(n >> 8); out[o++] = (uint8_t)n; memcpy(out + o, s, n); o += n; return true;
}
static size_t finish(uint8_t* out, size_t cap, uint8_t first, const uint8_t* body, size_t bn) {
    uint8_t rl[4]; const size_t rn = remLen(rl, bn);
    if (1 + rn + bn > cap) return 0;
    out[0] = first; memcpy(out + 1, rl, rn); memmove(out + 1 + rn, body, bn); return 1 + rn + bn;
}
size_t mqttConnect(uint8_t* out, size_t cap, const char* id, const char* user, const char* pass, uint16_t ka) {
    uint8_t b[400]; size_t o = 0;
    if (!str(b, sizeof b, o, "MQTT", 4)) return 0;
    const bool u = user && user[0], p = pass && pass[0];
    b[o++] = 4; b[o++] = (uint8_t)(0x02 | (u ? 0x80 : 0) | (u && p ? 0x40 : 0)); b[o++] = (uint8_t)(ka >> 8); b[o++] = (uint8_t)ka;
    if (!str(b, sizeof b, o, id, strlen(id))) return 0;
    if (u && !str(b, sizeof b, o, user, strlen(user))) return 0;
    if (u && p && !str(b, sizeof b, o, pass, strlen(pass))) return 0;
    return finish(out, cap, 0x10, b, o);
}
size_t mqttPublish(uint8_t* out, size_t cap, const char* topic, const uint8_t* pay, size_t n) {
    const size_t tn = strlen(topic), bn = 2 + tn + n;
    uint8_t rl[4]; const size_t rn = remLen(rl, bn);
    if (1 + rn + bn > cap || tn > 65535) return 0;
    size_t o = 0; out[o++] = 0x30; memcpy(out + o, rl, rn); o += rn;
    out[o++] = (uint8_t)(tn >> 8); out[o++] = (uint8_t)tn; memcpy(out + o, topic, tn); o += tn; memcpy(out + o, pay, n); return o + n;
}
size_t mqttSubscribe(uint8_t* out, size_t cap, uint16_t id, const char* topic) {
    uint8_t b[300]; size_t o = 0; b[o++] = (uint8_t)(id >> 8); b[o++] = (uint8_t)id;
    if (!str(b, sizeof b, o, topic, strlen(topic)) || o + 1 > sizeof b) return 0; b[o++] = 0;   // QoS 0
    return finish(out, cap, 0x82, b, o);
}
size_t mqttPing(uint8_t* out, size_t cap) { if (cap < 2) return 0; out[0] = 0xC0; out[1] = 0; return 2; }
size_t mqttPacket(const uint8_t* b, size_t n, uint8_t& type) {
    if (n < 2) return 0;
    size_t v = 0, mul = 1, i = 1;
    for (;; i++) { if (i >= n || i > 4) return 0; v += (b[i] & 127) * mul; if (!(b[i] & 128)) break; mul *= 128; }
    if (1 + i + v > n) return 0;
    type = b[0] >> 4; return 1 + i + v;
}
bool mqttReadPublish(const uint8_t* b, size_t n, const char*& topic, size_t& tn, const uint8_t*& pay, size_t& pn) {
    uint8_t t; const size_t total = mqttPacket(b, n, t); if (!total || t != 3) return false;
    size_t i = 1; while (b[i] & 128) i++; i++;
    if (i + 2 > total) return false;
    tn = (size_t)b[i] << 8 | b[i + 1]; i += 2; if (i + tn > total) return false;
    topic = (const char*)b + i; i += tn;
    if ((b[0] >> 1 & 3) > 0) { if (i + 2 > total) return false; i += 2; }   // packet id (QoS 1, 2)
    pay = b + i; pn = total - i; return true;
}

// ---------------------------------------------------------------- protobuf bits
static size_t varint(uint8_t* p, uint64_t v) { size_t i = 0; do { uint8_t b = v & 127; v >>= 7; if (v) b |= 128; p[i++] = b; } while (v); return i; }
static bool put(uint8_t* out, size_t cap, size_t& o, const void* d, size_t n) { if (o + n > cap) return false; memcpy(out + o, d, n); o += n; return true; }
static bool fixed32(uint8_t* out, size_t cap, size_t& o, uint8_t field, uint32_t v) {
    uint8_t b[5] = { (uint8_t)(field << 3 | 5), (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; return put(out, cap, o, b, 5);
}
static bool vfield(uint8_t* out, size_t cap, size_t& o, uint8_t field, uint64_t v) { uint8_t b[12]; b[0] = (uint8_t)(field << 3); const size_t n = varint(b + 1, v); return put(out, cap, o, b, 1 + n); }
static bool lfield(uint8_t* out, size_t cap, size_t& o, uint8_t field, const void* d, size_t n) {
    uint8_t b[6]; b[0] = (uint8_t)(field << 3 | 2); const size_t k = varint(b + 1, n); return put(out, cap, o, b, 1 + k) && put(out, cap, o, d, n);
}
static uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

size_t envelopeFromFrame(const uint8_t* f, size_t fn, const char* channelId, uint32_t gw, uint8_t* out, size_t cap) {
    if (fn <= 16 || fn > 256) return 0;
    uint8_t mp[300]; size_t m = 0;
    const uint8_t flags = f[12];
    if (!fixed32(mp, sizeof mp, m, 1, le32(f + 4)) || !fixed32(mp, sizeof mp, m, 2, le32(f)) || !vfield(mp, sizeof mp, m, 3, f[13])
        || !lfield(mp, sizeof mp, m, 5, f + 16, fn - 16) || !fixed32(mp, sizeof mp, m, 6, le32(f + 8))
        || !vfield(mp, sizeof mp, m, 9, flags & 7) || ((flags & 8) && !vfield(mp, sizeof mp, m, 10, 1)) || !vfield(mp, sizeof mp, m, 15, flags >> 5)) return 0;
    char gid[12]; snprintf(gid, sizeof gid, "!%08lx", (unsigned long)gw);
    size_t o = 0;
    if (!lfield(out, cap, o, 1, mp, m) || !lfield(out, cap, o, 2, channelId, strlen(channelId)) || !lfield(out, cap, o, 3, gid, strlen(gid))) return 0;
    return o;
}

struct Pb {
    const uint8_t* p; const uint8_t* end;
    bool next(uint32_t& field, uint8_t& wt, uint64_t& v, const uint8_t*& d, size_t& len) {
        if (p >= end) return false;
        uint64_t key = 0; int sh = 0; while (p < end && sh < 64) { const uint8_t b = *p++; key |= (uint64_t)(b & 127) << sh; if (!(b & 128)) break; sh += 7; }
        field = (uint32_t)(key >> 3); wt = key & 7;
        if (wt == 0) { v = 0; sh = 0; while (p < end && sh < 64) { const uint8_t b = *p++; v |= (uint64_t)(b & 127) << sh; if (!(b & 128)) return true; sh += 7; } return false; }
        if (wt == 5) { if (end - p < 4) return false; v = le32(p); p += 4; return true; }
        if (wt == 1) { if (end - p < 8) return false; p += 8; return true; }
        if (wt == 2) { uint64_t l = 0; sh = 0; while (p < end && sh < 64) { const uint8_t b = *p++; l |= (uint64_t)(b & 127) << sh; if (!(b & 128)) break; sh += 7; }
            if ((uint64_t)(end - p) < l) return false; d = p; len = (size_t)l; p += l; return true; }
        return false;
    }
};
bool frameFromEnvelope(const uint8_t* e, size_t en, uint32_t self, uint8_t hops, uint8_t* f, size_t cap, size_t& fn, uint32_t& from, uint32_t& id) {
    Pb a{e, e + en}; uint32_t fld; uint8_t wt; uint64_t v = 0; const uint8_t* d = nullptr; size_t len = 0;
    const uint8_t* mp = nullptr; size_t mn = 0;
    while (a.next(fld, wt, v, d, len)) if (fld == 1 && wt == 2) { mp = d; mn = len; }
    if (a.p != a.end || !mp) return false;
    Pb b{mp, mp + mn}; uint32_t to = 0xFFFFFFFF; uint8_t ch = 0; const uint8_t* enc = nullptr; size_t encN = 0; from = 0; id = 0;
    while (b.next(fld, wt, v, d, len)) {
        if (fld == 1 && wt == 5) from = (uint32_t)v; else if (fld == 2 && wt == 5) to = (uint32_t)v;
        else if (fld == 3 && wt == 0) ch = (uint8_t)v; else if (fld == 5 && wt == 2) { enc = d; encN = len; }
        else if (fld == 6 && wt == 5) id = (uint32_t)v;
    }
    if (b.p != b.end || !enc || !encN || !from || !id || from == self || 16 + encN > cap || encN > 240) return false;
    hops = hops > 7 ? 7 : hops;
    f[0] = (uint8_t)to; f[1] = (uint8_t)(to >> 8); f[2] = (uint8_t)(to >> 16); f[3] = (uint8_t)(to >> 24);
    f[4] = (uint8_t)from; f[5] = (uint8_t)(from >> 8); f[6] = (uint8_t)(from >> 16); f[7] = (uint8_t)(from >> 24);
    f[8] = (uint8_t)id; f[9] = (uint8_t)(id >> 8); f[10] = (uint8_t)(id >> 16); f[11] = (uint8_t)(id >> 24);
    f[12] = (uint8_t)(hops | 0x10 | hops << 5);   // hop limit, via MQTT, hop start
    f[13] = ch; f[14] = 0; f[15] = 0;
    memcpy(f + 16, enc, encN); fn = 16 + encN; return true;
}

// ---------------------------------------------------------------- ntfy
static bool field(const char* line, const char* key, char* out, size_t cap) {
    char k[24]; snprintf(k, sizeof k, "\"%s\":\"", key);
    const char* p = strstr(line, k); if (!p) return false; p += strlen(k);
    size_t o = 0;
    for (; *p && *p != '"'; p++) {
        char c = *p;
        if (c == '\\') { p++; if (!*p) return false; c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p; }
        if (o + 1 >= cap) return false; out[o++] = c;
    }
    if (*p != '"') return false;
    out[o] = 0; return true;
}
bool ntfyLine(const char* line, char* id, size_t idCap, char* msg, size_t msgCap) {
    if (!strstr(line, "\"event\":\"message\"")) return false;
    return field(line, "id", id, idCap) && field(line, "message", msg, msgCap);
}
}  // namespace Gw
