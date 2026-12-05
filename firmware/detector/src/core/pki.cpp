// fw 2.43: see pki.h. X25519 from TweetNaCl (public domain; Bernstein, van Gastel, Janssen, Lange, Schwabe, Smetsers).
#include "pki.h"
#include "lora.h"
#include "sha256.h"
#include <string.h>

namespace Pki {

namespace {
typedef int64_t gf[16];
const gf K121665 = {0xDB41, 1};

void car(int64_t* o) {
    for (int i = 0; i < 16; i++) {
        o[i] += (int64_t)1 << 16;
        const int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c * 65536;
    }
}
void sel(int64_t* p, int64_t* q, int b) {
    const int64_t c = ~((int64_t)b - 1);
    for (int i = 0; i < 16; i++) { const int64_t t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; }
}
void pack(uint8_t* o, const int64_t* n) {
    gf m, t;
    for (int i = 0; i < 16; i++) t[i] = n[i];
    car(t); car(t); car(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1); m[i - 1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        const int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) { o[2 * i] = (uint8_t)(t[i] & 0xff); o[2 * i + 1] = (uint8_t)(t[i] >> 8); }
}
void unpack(int64_t* o, const uint8_t* n) { for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8); o[15] &= 0x7fff; }
void add(int64_t* o, const int64_t* a, const int64_t* b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
void sub(int64_t* o, const int64_t* a, const int64_t* b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
void mul(int64_t* o, const int64_t* a, const int64_t* b) {
    int64_t t[31];
    for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car(o); car(o);
}
void sq(int64_t* o, const int64_t* a) { mul(o, a, a); }
void inv(int64_t* o, const int64_t* in) {
    gf c;
    for (int a = 0; a < 16; a++) c[a] = in[a];
    for (int a = 253; a >= 0; a--) { sq(c, c); if (a != 2 && a != 4) mul(c, c, in); }
    for (int a = 0; a < 16; a++) o[a] = c[a];
}
void wr32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
/** Meshtastic's initNonce: packet id as uint64 at 0, the sender at 8, then the extra nonce over bytes 4-7. */
void nonceOf(uint8_t n[16], uint32_t from, uint32_t id, uint32_t extra) {
    memset(n, 0, 16); wr32(n, id); wr32(n + 8, from); if (extra) wr32(n + 4, extra);
}
} // namespace

void x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]) {
    uint8_t z[32]; int64_t x[80]; gf a, b, c, d, e, f;
    for (int i = 0; i < 31; i++) z[i] = scalar[i];
    z[31] = (uint8_t)((scalar[31] & 127) | 64); z[0] &= 248;
    unpack(x, point);
    for (int i = 0; i < 16; i++) { b[i] = x[i]; d[i] = a[i] = c[i] = 0; }
    a[0] = d[0] = 1;
    for (int i = 254; i >= 0; --i) {
        const int r = (z[i >> 3] >> (i & 7)) & 1;
        sel(a, b, r); sel(c, d, r);
        add(e, a, c); sub(a, a, c); add(c, b, d); sub(b, b, d); sq(d, e); sq(f, a); mul(a, c, a); mul(c, b, e);
        add(e, a, c); sub(a, a, c); sq(b, a); sub(c, d, f); mul(a, c, K121665); add(a, a, d); mul(c, c, a); mul(a, d, f); mul(d, b, x); sq(b, e);
        sel(a, b, r); sel(c, d, r);
    }
    for (int i = 0; i < 16; i++) { x[i + 16] = a[i]; x[i + 32] = c[i]; x[i + 48] = b[i]; x[i + 64] = d[i]; }
    inv(x + 32, x + 32); mul(x + 16, x + 16, x + 32); pack(out, x + 16);
    memset(z, 0, sizeof z);
}
void publicKey(uint8_t pub[32], const uint8_t priv[32]) { uint8_t nine[32] = {9}; x25519(pub, priv, nine); }
void clampPrivate(uint8_t priv[32]) { priv[0] &= 248; priv[31] &= 127; priv[31] |= 64; }

void ccmEncrypt(const uint8_t key[32], const uint8_t nonce[13], uint8_t* buf, size_t n, uint8_t* tag, size_t m) {
    uint8_t x[16], blk[16], s[16];
    // CBC-MAC over B0 (flags, nonce, length) and the message, then CTR (A0 masks the tag)
    x[0] = (uint8_t)(8 * ((m - 2) / 2) + 1); memcpy(x + 1, nonce, 13); x[14] = (uint8_t)(n >> 8); x[15] = (uint8_t)n;
    Lora::aes256Encrypt(key, x, x);
    for (size_t off = 0; off < n; off += 16) {
        for (int i = 0; i < 16; i++) x[i] ^= (off + i < n) ? buf[off + i] : 0;
        Lora::aes256Encrypt(key, x, x);
    }
    blk[0] = 1; memcpy(blk + 1, nonce, 13);
    uint16_t ctr = 1;
    for (size_t off = 0; off < n; off += 16, ctr++) {
        blk[14] = (uint8_t)(ctr >> 8); blk[15] = (uint8_t)ctr; Lora::aes256Encrypt(key, blk, s);
        for (size_t i = 0; i < 16 && off + i < n; i++) buf[off + i] ^= s[i];
    }
    blk[14] = 0; blk[15] = 0; Lora::aes256Encrypt(key, blk, s);
    for (size_t i = 0; i < m; i++) tag[i] = x[i] ^ s[i];
}
bool ccmDecrypt(const uint8_t key[32], const uint8_t nonce[13], uint8_t* buf, size_t n, const uint8_t* tag, size_t m) {
    uint8_t blk[16], s[16], x[16];
    blk[0] = 1; memcpy(blk + 1, nonce, 13);
    uint16_t ctr = 1;
    for (size_t off = 0; off < n; off += 16, ctr++) {
        blk[14] = (uint8_t)(ctr >> 8); blk[15] = (uint8_t)ctr; Lora::aes256Encrypt(key, blk, s);
        for (size_t i = 0; i < 16 && off + i < n; i++) buf[off + i] ^= s[i];
    }
    x[0] = (uint8_t)(8 * ((m - 2) / 2) + 1); memcpy(x + 1, nonce, 13); x[14] = (uint8_t)(n >> 8); x[15] = (uint8_t)n;
    Lora::aes256Encrypt(key, x, x);
    for (size_t off = 0; off < n; off += 16) {
        for (int i = 0; i < 16; i++) x[i] ^= (off + i < n) ? buf[off + i] : 0;
        Lora::aes256Encrypt(key, x, x);
    }
    blk[14] = 0; blk[15] = 0; Lora::aes256Encrypt(key, blk, s);
    uint8_t diff = 0;
    for (size_t i = 0; i < m; i++) diff |= (uint8_t)((x[i] ^ s[i]) ^ tag[i]);   // constant time
    return diff == 0;
}

bool dmKey(uint8_t key[32], const uint8_t myPriv[32], const uint8_t peerPub[32]) {
    uint8_t sh[32]; x25519(sh, myPriv, peerPub);
    uint8_t any = 0; for (int i = 0; i < 32; i++) any |= sh[i];
    if (!any) return false;
    Sha256 h; h.update(sh, 32); h.finish(key); memset(sh, 0, sizeof sh);
    return true;
}

bool isDmTo(const uint8_t* f, size_t n, uint32_t me) { return n > 16 + 12 && f[13] == 0 && rd32(f) == me; }

size_t buildDmData(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t extraNonce, const uint8_t* data, size_t dataLen,
                   const uint8_t myPriv[32], const uint8_t peerPub[32], bool wantAck) {
    if (!dataLen || 16 + dataLen + 12 > cap || 16 + dataLen + 12 > 255) return 0;
    uint8_t key[32]; if (!dmKey(key, myPriv, peerPub)) return 0;
    wr32(out, to); wr32(out + 4, from); wr32(out + 8, id);
    out[12] = (uint8_t)(3 | (wantAck ? 0x08 : 0) | (3 << 5)); out[13] = 0; out[14] = 0; out[15] = 0;   // hop limit 3, PKI (channel hash 0)
    uint8_t* d = out + 16; memcpy(d, data, dataLen);
    uint8_t nonce[16]; nonceOf(nonce, from, id, extraNonce);
    ccmEncrypt(key, nonce, d, dataLen, d + dataLen, 8);
    wr32(d + dataLen + 8, extraNonce);
    memset(key, 0, sizeof key);
    return 16 + dataLen + 12;
}

size_t buildDm(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t extraNonce, const char* text,
               const uint8_t myPriv[32], const uint8_t peerPub[32]) {
    size_t tl = strlen(text); if (tl == 0) return 0; if (tl > Lora::MESH_MAX_TEXT) tl = Lora::MESH_MAX_TEXT;
    while (tl > 0 && ((uint8_t)text[tl] & 0xC0) == 0x80) tl--;
    uint8_t d[256]; Lora::TxOpt o;
    const size_t n = Lora::encodeData(d, sizeof d, 1, (const uint8_t*)text, tl, o);
    return buildDmData(out, cap, from, to, id, extraNonce, d, n, myPriv, peerPub, true);   // fw 2.81: asks for a receipt
}

bool openDmData(const uint8_t* f, size_t n, const uint8_t myPriv[32], const uint8_t peerPub[32], uint8_t* data, size_t* len) {
    if (n < 16 + 12 + 2 || n > 255 || f[13] != 0) return false;
    const uint32_t from = rd32(f + 4), id = rd32(f + 8);
    const size_t m = n - 16 - 12;
    memcpy(data, f + 16, m);
    const uint32_t extra = rd32(f + n - 4);
    uint8_t key[32]; if (!dmKey(key, myPriv, peerPub)) return false;
    uint8_t nonce[16]; nonceOf(nonce, from, id, extra);
    const bool ok = ccmDecrypt(key, nonce, data, m, f + 16 + m, 8);
    memset(key, 0, sizeof key);
    if (!ok) return false;
    *len = m; return true;
}

bool openDm(const uint8_t* f, size_t n, const uint8_t myPriv[32], const uint8_t peerPub[32], char* text, size_t cap, uint32_t* port) {
    if (n < 16 + 12 + 2 || n > 255 || f[13] != 0) return false;
    const uint32_t from = rd32(f + 4), id = rd32(f + 8);
    const size_t m = n - 16 - 12;
    uint8_t buf[256]; memcpy(buf, f + 16, m);
    const uint32_t extra = rd32(f + n - 4);
    uint8_t key[32]; if (!dmKey(key, myPriv, peerPub)) return false;
    uint8_t nonce[16]; nonceOf(nonce, from, id, extra);
    const bool ok = ccmDecrypt(key, nonce, buf, m, f + 16 + m, 8);
    memset(key, 0, sizeof key);
    if (!ok) return false;
    // Data: portnum (1), payload (2)
    size_t i = 0; uint32_t pn = 0; const uint8_t* pay = nullptr; size_t pl = 0;
    while (i < m) {
        const uint8_t t = buf[i++];
        if ((t & 7) == 0) { uint64_t v = 0; int sh = 0; while (i < m) { const uint8_t b = buf[i++]; v |= (uint64_t)(b & 0x7F) << sh; sh += 7; if (!(b & 0x80)) break; } if ((t >> 3) == 1) pn = (uint32_t)v; }
        else if ((t & 7) == 2) { uint64_t l = 0; int sh = 0; while (i < m) { const uint8_t b = buf[i++]; l |= (uint64_t)(b & 0x7F) << sh; sh += 7; if (!(b & 0x80)) break; }
            if (l > m - i) return false;
            if ((t >> 3) == 2) { pay = buf + i; pl = (size_t)l; }
            i += (size_t)l; }
        else if ((t & 7) == 5) i += 4; else if ((t & 7) == 1) i += 8; else return false;
    }
    if (port) *port = pn;
    if (pn != 1 || !pay) return pn != 0;
    size_t j = 0;
    for (size_t k = 0; k < pl && j + 1 < cap; k++) { const uint8_t c = pay[k]; if (c >= 0x20) text[j++] = (char)c; else if (c == '\n') text[j++] = ' '; }
    if (cap) text[j] = 0;
    return true;
}

} // namespace Pki
