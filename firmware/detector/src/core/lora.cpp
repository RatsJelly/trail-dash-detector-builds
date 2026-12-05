#include "lora.h"
#include <stdio.h>
#include <string.h>

namespace Lora {

namespace {
const uint8_t SBOX[256] = {
0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16};
inline uint8_t xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }

uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// a tiny protobuf reader: varints, fixed32 and length-delimited fields
struct Pb {
    const uint8_t* p; const uint8_t* end;
    bool varint(uint64_t& v) { v = 0; for (int s = 0; s < 64 && p < end; s += 7) { uint8_t b = *p++; v |= (uint64_t)(b & 0x7F) << s; if (!(b & 0x80)) return true; } return false; }
    // reads the next field; for wire type 2 [data]/[len] point into the buffer; false at the end or on bad input
    bool next(uint32_t& field, uint8_t& wt, uint64_t& v, const uint8_t*& data, size_t& len) {
        if (p >= end) return false;
        uint64_t key; if (!varint(key)) return false;
        field = (uint32_t)(key >> 3); wt = key & 7; data = nullptr; len = 0;
        switch (wt) {
            case 0: return varint(v);
            case 1: if (end - p < 8) return false; v = rd32(p) | ((uint64_t)rd32(p + 4) << 32); p += 8; return true;
            case 2: { uint64_t l; if (!varint(l) || l > (uint64_t)(end - p)) return false; data = p; len = (size_t)l; p += l; return true; }
            case 5: if (end - p < 4) return false; v = rd32(p); p += 4; return true;
            default: return false;
        }
    }
};
void copyName(char* out, size_t cap, const uint8_t* s, size_t n) {
    size_t j = 0;
    for (size_t i = 0; i < n && j + 1 < cap; i++) { char c = (char)s[i]; if (c == ',' || c == '|' || c == '\n' || c == '\r') c = ' '; out[j++] = c; }
    out[j] = 0;
}
} // namespace

const uint8_t MESH_DEFAULT_KEY[16] = {0xd4,0xf1,0xbb,0x3a,0x20,0x29,0x07,0x59,0xf0,0xbc,0xff,0xab,0xcf,0x4e,0x69,0x01};

void aes128Encrypt(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    uint8_t rk[176]; memcpy(rk, key, 16);
    uint8_t rcon = 1;
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
        if (i % 16 == 0) { uint8_t u = t[0]; t[0] = SBOX[t[1]] ^ rcon; t[1] = SBOX[t[2]]; t[2] = SBOX[t[3]]; t[3] = SBOX[u]; rcon = xt(rcon); }
        for (int k = 0; k < 4; k++) rk[i + k] = rk[i - 16 + k] ^ t[k];
    }
    uint8_t s[16]; for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 10; r++) {
        uint8_t t[16];
        for (int i = 0; i < 16; i++) t[i] = SBOX[s[i]];
        // shift rows (column-major state)
        for (int c = 0; c < 4; c++) for (int row = 0; row < 4; row++) s[c * 4 + row] = t[((c + row) % 4) * 4 + row];
        if (r != 10) for (int c = 0; c < 4; c++) {
            uint8_t* a = s + c * 4; uint8_t a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3], all = a0 ^ a1 ^ a2 ^ a3;
            a[0] ^= all ^ xt(a0 ^ a1); a[1] ^= all ^ xt(a1 ^ a2); a[2] ^= all ^ xt(a2 ^ a3); a[3] ^= all ^ xt(a3 ^ a0);
        }
        for (int i = 0; i < 16; i++) s[i] ^= rk[r * 16 + i];
    }
    memcpy(out, s, 16);
}

void aes256Encrypt(const uint8_t key[32], const uint8_t in[16], uint8_t out[16]) {
    uint8_t rk[240]; memcpy(rk, key, 32);
    uint8_t rcon = 1;
    for (int i = 32; i < 240; i += 4) {
        uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
        if (i % 32 == 0) { uint8_t u = t[0]; t[0] = SBOX[t[1]] ^ rcon; t[1] = SBOX[t[2]]; t[2] = SBOX[t[3]]; t[3] = SBOX[u]; rcon = xt(rcon); }
        else if (i % 32 == 16) for (int k = 0; k < 4; k++) t[k] = SBOX[t[k]];
        for (int k = 0; k < 4; k++) rk[i + k] = rk[i - 32 + k] ^ t[k];
    }
    uint8_t s[16]; for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 14; r++) {
        uint8_t t[16];
        for (int i = 0; i < 16; i++) t[i] = SBOX[s[i]];
        for (int c = 0; c < 4; c++) for (int row = 0; row < 4; row++) s[c * 4 + row] = t[((c + row) % 4) * 4 + row];
        if (r != 14) for (int c = 0; c < 4; c++) {
            uint8_t* a = s + c * 4; uint8_t a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3], all = a0 ^ a1 ^ a2 ^ a3;
            a[0] ^= all ^ xt(a0 ^ a1); a[1] ^= all ^ xt(a1 ^ a2); a[2] ^= all ^ xt(a2 ^ a3); a[3] ^= all ^ xt(a3 ^ a0);
        }
        for (int i = 0; i < 16; i++) s[i] ^= rk[r * 16 + i];
    }
    memcpy(out, s, 16);
}

void aesCtrN(const uint8_t* key, size_t keyLen, const uint8_t ctr[16], uint8_t* buf, size_t n) {
    uint8_t c[16], ks[16]; memcpy(c, ctr, 16);
    for (size_t off = 0; off < n; off += 16) {
        if (keyLen == 32) aes256Encrypt(key, c, ks); else aes128Encrypt(key, c, ks);
        for (size_t i = 0; i < 16 && off + i < n; i++) buf[off + i] ^= ks[i];
        for (int i = 15; i >= 0; i--) if (++c[i]) break;
    }
}

bool meshKey(const char* name, const uint8_t* psk, size_t pskLen, MeshKey& out) {
    out = MeshKey();
    if (!name || !name[0] || strlen(name) > 11) return false;
    if (pskLen == 1) { if (psk[0] == 0) return false; memcpy(out.key, MESH_DEFAULT_KEY, 16); out.key[15] = (uint8_t)(out.key[15] + psk[0] - 1); out.len = 16; }
    else if (pskLen == 16 || pskLen == 32) { memcpy(out.key, psk, pskLen); out.len = (uint8_t)pskLen; }
    else return false;
    uint8_t h = 0;
    for (const char* p = name; *p; p++) h ^= (uint8_t)*p;
    for (int i = 0; i < out.len; i++) h ^= out.key[i];
    out.hash = h;
    return true;
}

void aesCtr(const uint8_t key[16], const uint8_t ctr[16], uint8_t* buf, size_t n) {
    uint8_t c[16], ks[16]; memcpy(c, ctr, 16);
    for (size_t off = 0; off < n; off += 16) {
        aes128Encrypt(key, c, ks);
        for (size_t i = 0; i < 16 && off + i < n; i++) buf[off + i] ^= ks[i];
        for (int i = 15; i >= 0; i--) if (++c[i]) break;
    }
}

namespace {
void header(const uint8_t* f, MeshHeard& out) {
    out.to = rd32(f); out.from = rd32(f + 4); out.id = rd32(f + 8);
    out.hopLimit = f[12] & 7; out.wantAck = (f[12] >> 3) & 1; out.hopStart = (f[12] >> 5) & 7;   // fw 2.81
}
float f32(uint64_t v) { const uint32_t u = (uint32_t)v; float x; memcpy(&x, &u, 4); return x; }
void packedFixed32(const uint8_t* d, size_t len, uint32_t* out, uint8_t& n, uint8_t cap) {
    for (size_t i = 0; i + 4 <= len && n < cap; i += 4) out[n++] = rd32(d + i);
}
} // namespace

bool parseData(const uint8_t* buf, size_t m, MeshHeard& out) {
    // Data: 1 portnum, 2 payload, 3 want_response, 4 dest, 5 source, 6 request_id, 7 reply_id, 8 emoji, 9 bitfield
    Pb pb{buf, buf + m}; uint32_t fld; uint8_t wt; uint64_t v; const uint8_t* d; size_t len;
    uint32_t port = 0; const uint8_t* pay = nullptr; size_t payLen = 0; int fields = 0;
    while (pb.next(fld, wt, v, d, len)) {
        fields++;
        if (fld == 1 && wt == 0) port = (uint32_t)v;
        else if (fld == 2 && wt == 2) { pay = d; payLen = len; }
        else if (fld == 3 && wt == 0) out.wantResponse = v != 0;
        else if (fld == 6 && wt == 5) out.requestId = (uint32_t)v;
        else if (fld == 7 && wt == 5) out.replyId = (uint32_t)v;
        else if (fld == 8 && wt == 5) out.emoji = (uint32_t)v;
        else if (fld == 9 && wt == 0) out.okMqtt = (v & 1) != 0;   // fw 3.01: bitfield, BITFIELD_OK_TO_MQTT_MASK
        else if (fld == 0 || fld > 20) return false;   // not a Data message
    }
    if (pb.p != pb.end || fields == 0 || port == 0 || port > 512) return false;
    out.decoded = true; out.port = (uint8_t)(port > 255 ? 255 : port);
    out.port16 = (uint16_t)port;
    if (port == 256 && pay && payLen <= sizeof out.priv) { memcpy(out.priv, pay, payLen); out.privLen = (uint8_t)payLen; }   // fw 2.94
    if (port == 5) { out.routing = true; out.routeError = 0; }   // an empty Routing is "no error": delivered
    if (!pay) return true;
    Pb q{pay, pay + payLen};
    if (port == 3) {   // POSITION_APP: latitude_i (1, sfixed32), longitude_i (2, sfixed32), 1e-7 degrees
        int32_t la = 0, lo = 0; bool hl = false, ho = false;
        while (q.next(fld, wt, v, d, len)) {
            if (fld == 1 && wt == 5) { la = (int32_t)(uint32_t)v; hl = true; }
            else if (fld == 2 && wt == 5) { lo = (int32_t)(uint32_t)v; ho = true; }
            else if (fld == 3 && wt == 0) { out.altM = (int32_t)(uint32_t)v; out.hasAlt = true; }   // fw 2.42
        }
        if (hl && ho && (la != 0 || lo != 0) && la >= -900000000 && la <= 900000000 && lo >= -1800000000 && lo <= 1800000000) {
            out.hasPos = true; out.lat = la * 1e-7; out.lon = lo * 1e-7;
        }
    } else if (port == 4) {   // NODEINFO_APP: User { id 1, long_name 2, short_name 3, public_key 8 }
        while (q.next(fld, wt, v, d, len)) {
            if (fld == 2 && wt == 2) copyName(out.longName, sizeof out.longName, d, len);
            else if (fld == 3 && wt == 2) copyName(out.shortName, sizeof out.shortName, d, len);
            else if (fld == 8 && wt == 2 && len == 32) { memcpy(out.pubKey, d, 32); out.hasKey = true; }
        }
    } else if (port == 1) {   // fw 2.35: TEXT_MESSAGE_APP: the payload is the UTF-8 text
        size_t j = 0;
        for (size_t i = 0; i < payLen && j + 1 < sizeof out.text; i++) { const uint8_t c = pay[i]; if (c >= 0x20 || c >= 0x80) out.text[j++] = (char)c; else if (c == '\n') out.text[j++] = ' '; }
        out.text[j] = 0;
    } else if (port == 5) {   // fw 2.81: ROUTING_APP: route_request 1, route_reply 2, error_reason 3
        while (q.next(fld, wt, v, d, len)) if (fld == 3 && wt == 0) out.routeError = (int8_t)(v > 100 ? 100 : v);
    } else if (port == 65) {   // fw 2.88: STORE_FORWARD_APP: rr 1, history 3 { window 2 } (meshtastic/storeforward.proto)
        while (q.next(fld, wt, v, d, len)) {
            if (fld == 1 && wt == 0) out.sfRR = (uint8_t)(v > 255 ? 255 : v);
            else if (fld == 3 && wt == 2) { Pb r{d, d + len}; uint32_t f2; uint8_t w2; uint64_t v2; const uint8_t* d2; size_t l2;
                while (r.next(f2, w2, v2, d2, l2)) if (f2 == 2 && w2 == 0) out.sfWindow = (uint32_t)v2; }
        }
    } else if (port == 67) {   // fw 2.81: TELEMETRY_APP: device_metrics 2, environment_metrics 3
        while (q.next(fld, wt, v, d, len)) {
            if (wt != 2) continue;
            Pb r{d, d + len}; uint32_t f2; uint8_t w2; uint64_t v2; const uint8_t* d2; size_t l2;
            if (fld == 2) { out.hasDev = true;
                while (r.next(f2, w2, v2, d2, l2)) {
                    if (f2 == 1 && w2 == 0) out.battery = (int16_t)(v2 > 101 ? 101 : v2);   // 101 = on external power
                    else if (f2 == 2 && w2 == 5) { const float x = f32(v2); if (x > 0 && x < 30) out.voltage = x; }
                } }
            else if (fld == 3) { out.hasEnv = true;
                while (r.next(f2, w2, v2, d2, l2)) {
                    if (w2 != 5) continue;
                    const float x = f32(v2);
                    if (f2 == 1 && x > -60 && x < 100) { out.tempC = x; out.hasTemp = true; }
                    else if (f2 == 2 && x >= 0 && x <= 100) { out.humidity = x; out.hasHum = true; }
                    else if (f2 == 3 && x > 300 && x < 1200) { out.pressure = x; out.hasPress = true; }
                } }
        }
    } else if (port == 8) {   // fw 2.81: WAYPOINT_APP: id 1, latitude_i 2, longitude_i 3, expire 4, name 6, description 7, icon 8
        int32_t la = 0, lo = 0; bool hl = false, ho = false;
        while (q.next(fld, wt, v, d, len)) {
            if (fld == 1 && wt == 0) out.wptId = (uint32_t)v;
            else if (fld == 2 && wt == 5) { la = (int32_t)(uint32_t)v; hl = true; }
            else if (fld == 3 && wt == 5) { lo = (int32_t)(uint32_t)v; ho = true; }
            else if (fld == 4 && wt == 0) out.wptExpire = (uint32_t)v;
            else if (fld == 6 && wt == 2) copyName(out.wptName, sizeof out.wptName, d, len);
            else if (fld == 7 && wt == 2) copyName(out.wptDesc, sizeof out.wptDesc, d, len);
            else if (fld == 8 && wt == 5) out.wptIcon = (uint32_t)v;
        }
        if (hl && ho && (la != 0 || lo != 0) && la >= -900000000 && la <= 900000000 && lo >= -1800000000 && lo <= 1800000000) {
            out.hasWpt = true; out.wptLat = la * 1e-7; out.wptLon = lo * 1e-7;
        }
    } else if (port == 70) {   // fw 2.81: TRACEROUTE_APP: RouteDiscovery route 1, route_back 3 (repeated fixed32)
        while (q.next(fld, wt, v, d, len)) {
            if (fld == 1 && wt == 2) packedFixed32(d, len, out.route, out.routeN, 8);
            else if (fld == 1 && wt == 5 && out.routeN < 8) out.route[out.routeN++] = (uint32_t)v;
            else if (fld == 3 && wt == 2) packedFixed32(d, len, out.back, out.backN, 8);
            else if (fld == 3 && wt == 5 && out.backN < 8) out.back[out.backN++] = (uint32_t)v;
        }
    }
    return true;
}

bool meshParseKeys(const uint8_t* f, size_t n, MeshHeard& out, const MeshKey* keys, int nKeys) {
    out = MeshHeard();
    if (n < 16 || n > 255) return false;
    header(f, out);
    if (out.from == 0 || out.from == 0xFFFFFFFF) return false;
    if (n == 16 || f[13] == 0) return true;   // no payload, or PKI (Pki opens those)
    const size_t m = n - 16;
    uint8_t ctr[16] = {0};
    memcpy(ctr, f + 8, 4);          // packet id as a little-endian uint64 (upper half zero)
    memcpy(ctr + 8, f + 4, 4);      // then the sending node
    for (int i = 0; i < nKeys; i++) {
        const MeshKey& k = keys[i];
        if (!k.len || k.hash != f[13]) continue;
        uint8_t buf[256]; memcpy(buf, f + 16, m);
        aesCtrN(k.key, k.len, ctr, buf, m);
        MeshHeard t = out;
        if (parseData(buf, m, t)) { t.channel = (uint8_t)i; out = t; return true; }
    }
    return true;   // heard, but on a channel we have no key for
}

bool meshDefaultKey(const char* presetName, MeshKey& out) { const uint8_t one = 1; return meshKey(presetName, &one, 1, out); }

bool meshParse(const uint8_t* f, size_t n, MeshHeard& out, const MeshKey* priv) {
    // fw 2.17 (v2.16 review): the default LongFast channel (hash 0x08) with the published key; fw 2.42: or the private one
    MeshKey keys[2]; meshDefaultKey("LongFast", keys[0]);
    if (priv && priv->len) keys[1] = *priv;
    return meshParseKeys(f, n, out, keys, priv && priv->len ? 2 : 1);
}

namespace {
void wr32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
size_t pbVarint(uint8_t* o, uint64_t v) { size_t n = 0; do { uint8_t b = v & 0x7F; v >>= 7; o[n++] = (uint8_t)(b | (v ? 0x80 : 0)); } while (v); return n; }
size_t pbBytes(uint8_t* o, size_t cap, uint32_t field, const uint8_t* d, size_t len) {
    if (cap < len + 6) return 0;
    size_t n = pbVarint(o, (uint64_t)field << 3 | 2); n += pbVarint(o + n, len); if (len) memcpy(o + n, d, len); return n + len;
}
} // namespace

size_t encodeData(uint8_t* d, size_t cap, uint32_t port, const uint8_t* pay, size_t payLen, const TxOpt& o) {
    if (cap < payLen + 32) return 0;
    size_t n = 0;
    d[n++] = 0x08; n += pbVarint(d + n, port);                          // portnum (1)
    const size_t b = pbBytes(d + n, cap - n, 2, pay, payLen);           // payload (2), even when empty
    if (!b) return 0;
    n += b;
    if (o.wantResponse) { d[n++] = 0x18; d[n++] = 0x01; }              // want_response (3)
    if (o.requestId) { d[n++] = 0x35; wr32(d + n, o.requestId); n += 4; }   // request_id (6, fixed32)
    if (o.replyId) { d[n++] = 0x3D; wr32(d + n, o.replyId); n += 4; }       // reply_id (7, fixed32)
    if (o.emoji) { d[n++] = 0x45; wr32(d + n, o.emoji); n += 4; }           // emoji (8, fixed32)
    return n;
}
size_t meshFrame(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t port, const uint8_t* pay, size_t payLen,
                 const MeshKey* k, const TxOpt& o) {
    if (payLen > 239 || cap < 16 + payLen) return 0;
    uint8_t d[256]; const size_t n = encodeData(d, sizeof d, port, pay, payLen, o);
    if (!n || 16 + n > 255 || 16 + n > cap) return 0;
    const uint8_t hops = o.hops > 7 ? 7 : o.hops;
    wr32(out, to); wr32(out + 4, from); wr32(out + 8, id);
    out[12] = (uint8_t)(hops | (o.wantAck ? 0x08 : 0) | (hops << 5));   // hop limit, want_ack, hop start
    out[13] = k ? k->hash : 0x08;        // LongFast's channel hash, or the channel's
    out[14] = 0; out[15] = 0;            // next hop, relay node: none
    memcpy(out + 16, d, n);
    uint8_t ctr[16] = {0}; memcpy(ctr, out + 8, 4); memcpy(ctr + 8, out + 4, 4);
    if (k) aesCtrN(k->key, k->len, ctr, out + 16, n); else aesCtr(MESH_DEFAULT_KEY, ctr, out + 16, n);
    return 16 + n;
}
namespace {
size_t frame(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t port, const uint8_t* pay, size_t payLen, const MeshKey* k) {
    return meshFrame(out, cap, from, to, id, port, pay, payLen, k, TxOpt());
}
size_t textLen(const char* text) {
    size_t n = strlen(text); if (n > MESH_MAX_TEXT) n = MESH_MAX_TEXT;
    while (n > 0 && ((uint8_t)text[n] & 0xC0) == 0x80) n--;   // never cut a UTF-8 character
    return n;
}
} // namespace
size_t meshBuildTextOpt(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, const char* text, const MeshKey* k, const TxOpt& o) {
    const size_t n = textLen(text); if (n == 0) return 0;
    return meshFrame(out, cap, from, to, id, 1, (const uint8_t*)text, n, k, o);
}
size_t meshBuildAck(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t requestId, const MeshKey* k) {
    TxOpt o; o.requestId = requestId;
    return meshFrame(out, cap, from, to, id, 5, nullptr, 0, k, o);   // Routing {} = error_reason NONE
}
size_t meshBuildWaypoint(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t wptId, double lat, double lon,
                         uint32_t expire, const char* name, const char* desc, const MeshKey* k) {
    if (lat < -90 || lat > 90 || lon < -180 || lon > 180 || (lat == 0 && lon == 0) || !wptId) return 0;
    uint8_t p[180]; size_t n = 0;
    const int32_t la = (int32_t)(lat >= 0 ? lat * 1e7 + 0.5 : lat * 1e7 - 0.5), lo = (int32_t)(lon >= 0 ? lon * 1e7 + 0.5 : lon * 1e7 - 0.5);
    p[n++] = 0x08; n += pbVarint(p + n, wptId);                   // id (1)
    p[n++] = 0x15; wr32(p + n, (uint32_t)la); n += 4;             // latitude_i (2, sfixed32)
    p[n++] = 0x1D; wr32(p + n, (uint32_t)lo); n += 4;             // longitude_i (3, sfixed32)
    if (expire) { p[n++] = 0x20; n += pbVarint(p + n, expire); }  // expire (4)
    const size_t nl = name ? (strlen(name) > 30 ? 30 : strlen(name)) : 0, dl = desc ? (strlen(desc) > 100 ? 100 : strlen(desc)) : 0;
    if (nl) n += pbBytes(p + n, sizeof p - n, 6, (const uint8_t*)name, nl);   // name (6)
    if (dl) n += pbBytes(p + n, sizeof p - n, 7, (const uint8_t*)desc, dl);   // description (7)
    return frame(out, cap, from, to, id, 8, p, n, k);
}
size_t meshBuildTraceroute(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, const MeshKey* k) {
    if (to == 0 || to == 0xFFFFFFFF) return 0;
    TxOpt o; o.wantResponse = true;
    return meshFrame(out, cap, from, to, id, 70, nullptr, 0, k, o);   // an empty RouteDiscovery
}
size_t meshBuildText(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, const char* text, const MeshKey* k) {
    const size_t n = textLen(text); if (n == 0) return 0;
    return frame(out, cap, from, to, id, 1, (const uint8_t*)text, n, k);
}
size_t meshBuildPosition(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, double lat, double lon, int32_t altM,
                         uint32_t unixTime, const MeshKey* k) {
    if (lat < -90 || lat > 90 || lon < -180 || lon > 180 || (lat == 0 && lon == 0)) return 0;
    uint8_t p[32]; size_t n = 0;
    const int32_t la = (int32_t)(lat >= 0 ? lat * 1e7 + 0.5 : lat * 1e7 - 0.5), lo = (int32_t)(lon >= 0 ? lon * 1e7 + 0.5 : lon * 1e7 - 0.5);
    p[n++] = 0x0D; wr32(p + n, (uint32_t)la); n += 4;        // latitude_i (1, sfixed32)
    p[n++] = 0x15; wr32(p + n, (uint32_t)lo); n += 4;        // longitude_i (2, sfixed32)
    if (altM) { p[n++] = 0x18; n += pbVarint(p + n, (uint64_t)(int64_t)altM); }   // altitude (3, int32)
    if (unixTime) { p[n++] = 0x25; wr32(p + n, unixTime); n += 4; }                  // time (4, fixed32)
    return frame(out, cap, from, to, id, 3, p, n, k);
}
size_t meshBuildNodeInfo(uint8_t* out, size_t cap, uint32_t from, uint32_t id, const char* longName, const char* shortName, const MeshKey* k,
                         const uint8_t* pubKey, uint32_t to, uint32_t requestId) {
    uint8_t u[140]; size_t n = 0; char nid[12]; snprintf(nid, sizeof nid, "!%08lx", (unsigned long)from);
    n += pbBytes(u + n, sizeof u - n, 1, (const uint8_t*)nid, strlen(nid));
    const size_t ln = strlen(longName) > 39 ? 39 : strlen(longName), sn = strlen(shortName) > 4 ? 4 : strlen(shortName);
    n += pbBytes(u + n, sizeof u - n, 2, (const uint8_t*)longName, ln);
    n += pbBytes(u + n, sizeof u - n, 3, (const uint8_t*)shortName, sn);
    if (pubKey) n += pbBytes(u + n, sizeof u - n, 8, pubKey, 32);   // fw 2.43: User.public_key
    TxOpt o; o.requestId = requestId;
    return meshFrame(out, cap, from, to, id, 4, u, n, k, o);
}

bool lorawanUplink(const uint8_t* f, size_t n, uint32_t& devAddr, uint16_t& fcnt) {
    // MHDR (MType in the top 3 bits, Major 00) DevAddr(4) FCtrl(1) FCnt(2) FOpts(0-15) [FPort FRMPayload] MIC(4)
    if (n < 12) return false;
    const uint8_t mtype = f[0] >> 5;
    if ((mtype != 2 && mtype != 4) || (f[0] & 0x03) != 0) return false;
    const uint8_t foptsLen = f[5] & 0x0F;
    if (n < (size_t)(12 + foptsLen)) return false;
    devAddr = rd32(f + 1); fcnt = (uint16_t)(f[6] | (f[7] << 8));
    return devAddr != 0 && devAddr != 0xFFFFFFFF;
}

void meshMac(uint32_t node, uint8_t mac[6]) {
    mac[0] = 0x02; mac[1] = 0x4D; mac[2] = node >> 24; mac[3] = node >> 16; mac[4] = node >> 8; mac[5] = node;
}
void lorawanMac(uint32_t devAddr, uint8_t mac[6]) {
    mac[0] = 0x02; mac[1] = 0x4C; mac[2] = devAddr >> 24; mac[3] = devAddr >> 16; mac[4] = devAddr >> 8; mac[5] = devAddr;
}

void meshDetail(char* out, size_t cap, const MeshHeard& h, const char* knownShort) {
    char name[17];   // 16 characters at most, so the line to the app stays short
    // fw 2.17 (v2.16 review): the long name also when the short name is missing
    if (h.longName[0] || h.shortName[0]) snprintf(name, sizeof name, "%.16s", h.longName[0] ? h.longName : h.shortName);
    else if (knownShort && knownShort[0]) snprintf(name, sizeof name, "%.16s", knownShort);
    else snprintf(name, sizeof name, "!%08x%s", (unsigned)h.from, h.decoded ? "" : " priv");
    if (h.hasPos) snprintf(out, cap, "%s|%.4f|%.4f", name, h.lat, h.lon);
    else snprintf(out, cap, "%s||", name);
}

bool meshcoreAdvert(const uint8_t* f, size_t n, McAdvert& out) {
    out = McAdvert();
    if (n < 2) return false;
    const uint8_t h = f[0];
    const uint8_t route = h & 0x03, type = (h >> 2) & 0x0F;
    if (type != 0x04) return false;
    size_t i = 1;
    if (route == 0 || route == 3) i += 4;                 // transport codes
    if (i >= n) return false;
    const uint8_t pl = f[i++];
    const size_t hashSize = (size_t)(pl >> 6) + 1, count = pl & 0x3F;
    i += hashSize * count;                                // the path so far
    // public key 32, timestamp 4, signature 64, then app data (at least the flags byte)
    if (i + 32 + 4 + 64 + 1 > n) return false;
    const uint8_t* key = f + i;
    out.id = (uint32_t)key[0] << 24 | (uint32_t)key[1] << 16 | (uint32_t)key[2] << 8 | key[3];
    size_t a = i + 100;
    const uint8_t flags = f[a++];
    out.type = flags & 0x0F;
    if (out.type < 1 || out.type > 4) return false;
    if (flags & 0x10) {
        if (a + 8 > n) return false;
        const int32_t la = (int32_t)rd32(f + a), lo = (int32_t)rd32(f + a + 4); a += 8;
        if ((la != 0 || lo != 0) && la >= -90000000 && la <= 90000000 && lo >= -180000000 && lo <= 180000000) {
            out.hasPos = true; out.lat = la * 1e-6; out.lon = lo * 1e-6;
        }
    }
    if (flags & 0x20) a += 2;                             // feature fields
    if (flags & 0x40) a += 2;
    if ((flags & 0x80) && a < n) copyName(out.name, sizeof out.name, f + a, n - a);
    return out.id != 0;
}
void meshcoreMac(uint32_t id, uint8_t mac[6]) {
    mac[0] = 0x02; mac[1] = 0x43; mac[2] = id >> 24; mac[3] = id >> 16; mac[4] = id >> 8; mac[5] = id;
}
void meshcoreDetail(char* out, size_t cap, const McAdvert& a) {
    char name[17];
    if (a.name[0]) snprintf(name, sizeof name, "%.16s", a.name); else snprintf(name, sizeof name, "MC %08x", (unsigned)a.id);
    if (a.hasPos) snprintf(out, cap, "%s|%.4f|%.4f", name, a.lat, a.lon); else snprintf(out, cap, "%s||", name);
}
int16_t median(const int16_t* v, int n) {
    if (n <= 0) return -127;
    int16_t s[64]; if (n > 64) n = 64;
    for (int i = 0; i < n; i++) s[i] = v[i];
    for (int i = 1; i < n; i++) { int16_t x = s[i]; int j = i - 1; while (j >= 0 && s[j] > x) { s[j + 1] = s[j]; j--; } s[j + 1] = x; }
    return s[n / 2];
}

int sweepLine(char* out, size_t cap, int firstMhz, const int16_t* peak, int n) {
    if (!out || cap == 0 || n <= 0) return 0;
    int at = snprintf(out, cap, "TDD1,sweep900,%d", firstMhz);
    for (int i = 0; i < n && at > 0 && (size_t)at < cap; i++) {
        int v = peak[i]; if (v < -127) v = -127; if (v > 0) v = 0;
        at += snprintf(out + at, cap - at, ",%d", v);
    }
    if (at <= 0 || (size_t)at >= cap) { out[0] = 0; return 0; }
    return at;
}


size_t meshBuildRouteReply(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t requestId, const uint32_t* route, uint8_t n,
                           const MeshKey* k) {
    uint8_t p[40]; size_t m = 0; if (n > 8) n = 8;
    if (n) { p[m++] = 0x0A; p[m++] = (uint8_t)(4 * n); for (uint8_t i = 0; i < n; i++) { wr32(p + m, route[i]); m += 4; } }   // route (1), packed fixed32
    TxOpt o; o.requestId = requestId;
    return meshFrame(out, cap, from, to, id, 70, p, m, k, o);
}
size_t meshBuildTelemetry(uint8_t* out, size_t cap, uint32_t from, uint32_t id, int battery, float volts, const MeshKey* k) {
    uint8_t dm[16]; size_t d = 0;
    if (battery >= 0) { dm[d++] = 0x08; d += pbVarint(dm + d, (uint64_t)(battery > 101 ? 101 : battery)); }   // battery_level (1)
    if (volts > 0) { dm[d++] = 0x15; uint32_t u; memcpy(&u, &volts, 4); wr32(dm + d, u); d += 4; }          // voltage (2, float)
    if (!d) return 0;
    uint8_t p[24]; size_t m = 0; p[m++] = 0x12; p[m++] = (uint8_t)d; memcpy(p + m, dm, d); m += d;          // device_metrics (2)
    return meshFrame(out, cap, from, 0xFFFFFFFF, id, 67, p, m, k, TxOpt());
}
} // namespace Lora
