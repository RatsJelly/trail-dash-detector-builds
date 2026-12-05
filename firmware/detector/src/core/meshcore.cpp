#include "meshcore.h"
#include "ed25519.h"
#include "lora.h"
#include "sha256.h"
#include <string.h>

namespace MeshCore {
namespace {
void put32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
uint32_t get32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
void sha256(const uint8_t* a, size_t an, const uint8_t* b, size_t bn, uint8_t out[32]) { Sha256 s; s.update(a, an); if (bn) s.update(b, bn); s.finish(out); }

// AES inverse cipher (encryption is core/lora's). The S-box is generated (GF(2^8) inverse + affine map), not typed in.
uint8_t sbox[256], isbox[256]; bool boxes = false;
uint8_t xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1B : 0)); }
uint8_t gmul(uint8_t a, uint8_t b) { uint8_t r = 0; while (b) { if (b & 1) r ^= a; a = xt(a); b >>= 1; } return r; }
void makeBoxes() {
    if (boxes) return;
    for (int i = 0; i < 256; i++) {
        uint8_t inv = 0; if (i) for (int j = 1; j < 256; j++) if (gmul((uint8_t)i, (uint8_t)j) == 1) { inv = (uint8_t)j; break; }
        uint8_t s = inv, x = inv; for (int k = 0; k < 4; k++) { x = (uint8_t)((x << 1) | (x >> 7)); s ^= x; }
        s ^= 0x63; sbox[i] = s; isbox[s] = (uint8_t)i;
    }
    boxes = true;
}
void expandKey(const uint8_t key[16], uint8_t rk[176]) {
    memcpy(rk, key, 16); uint8_t rcon = 1;
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
        if (i % 16 == 0) { const uint8_t u = t[0]; t[0] = (uint8_t)(sbox[t[1]] ^ rcon); t[1] = sbox[t[2]]; t[2] = sbox[t[3]]; t[3] = sbox[u]; rcon = xt(rcon); }
        for (int k = 0; k < 4; k++) rk[i + k] = rk[i - 16 + k] ^ t[k];
    }
}
}  // namespace

void aes128Decrypt(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    makeBoxes(); uint8_t rk[176], s[16]; expandKey(key, rk);
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[160 + i];
    for (int round = 9; round >= 0; round--) {
        uint8_t t[16];
        for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) t[r + 4 * ((c + r) % 4)] = s[r + 4 * c];   // inverse shift rows
        for (int i = 0; i < 16; i++) s[i] = (uint8_t)(isbox[t[i]] ^ rk[16 * round + i]);
        if (round == 0) break;
        for (int c = 0; c < 4; c++) {   // inverse mix columns
            const uint8_t a0 = s[4 * c], a1 = s[4 * c + 1], a2 = s[4 * c + 2], a3 = s[4 * c + 3];
            s[4 * c] = (uint8_t)(gmul(a0, 14) ^ gmul(a1, 11) ^ gmul(a2, 13) ^ gmul(a3, 9));
            s[4 * c + 1] = (uint8_t)(gmul(a0, 9) ^ gmul(a1, 14) ^ gmul(a2, 11) ^ gmul(a3, 13));
            s[4 * c + 2] = (uint8_t)(gmul(a0, 13) ^ gmul(a1, 9) ^ gmul(a2, 14) ^ gmul(a3, 11));
            s[4 * c + 3] = (uint8_t)(gmul(a0, 11) ^ gmul(a1, 13) ^ gmul(a2, 9) ^ gmul(a3, 14));
        }
    }
    memcpy(out, s, 16);
}

void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* d, size_t n, uint8_t out[32]) {
    uint8_t k[64] = {0}; if (keyLen > 64) sha256(key, keyLen, nullptr, 0, k); else memcpy(k, key, keyLen);
    uint8_t ip[64], op[64]; for (int i = 0; i < 64; i++) { ip[i] = k[i] ^ 0x36; op[i] = k[i] ^ 0x5c; }
    uint8_t inner[32]; Sha256 a; a.update(ip, 64); a.update(d, n); a.finish(inner);
    Sha256 b; b.update(op, 64); b.update(inner, 32); b.finish(out);
}

size_t encryptThenMac(const uint8_t secret[32], const uint8_t* plain, size_t n, uint8_t* out, size_t cap) {
    const size_t blocks = n == 0 ? 1 : (n + 15) / 16; const size_t cl = blocks * 16;
    if (2 + cl > cap) return 0;
    for (size_t b = 0; b < blocks; b++) {
        uint8_t blk[16] = {0}; const size_t take = n > b * 16 ? (n - b * 16 < 16 ? n - b * 16 : 16) : 0;
        memcpy(blk, plain + b * 16, take); Lora::aes128Encrypt(secret, blk, out + 2 + b * 16);
    }
    uint8_t mac[32]; hmacSha256(secret, 32, out + 2, cl, mac); out[0] = mac[0]; out[1] = mac[1];
    return 2 + cl;
}
bool macThenDecrypt(const uint8_t secret[32], const uint8_t* in, size_t n, uint8_t* plain, size_t& plainLen) {
    if (n < 18 || (n - 2) % 16) return false;
    uint8_t mac[32]; hmacSha256(secret, 32, in + 2, n - 2, mac);
    if ((mac[0] ^ in[0]) | (mac[1] ^ in[1])) return false;
    for (size_t b = 0; b + 16 <= n - 2; b += 16) aes128Decrypt(secret, in + 2 + b, plain + b);
    plainLen = n - 2; return true;
}

bool parse(const uint8_t* f, size_t n, Packet& p) {
    if (n < 3 || n > MTU) return false;
    size_t i = 0; const uint8_t h = f[i++];
    p.route = h & 3; p.type = (h >> 2) & 0x0F; p.ver = h >> 6;
    if (p.ver != 0) return false;   // only version 1 (encoded 0) is understood
    p.transport = p.route == R_TFLOOD || p.route == R_TDIRECT;
    if (p.transport) { if (n < 7) return false; p.tc[0] = (uint16_t)(f[1] | f[2] << 8); p.tc[1] = (uint16_t)(f[3] | f[4] << 8); i = 5; }
    const uint8_t pl = f[i++];
    p.hashSize = (uint8_t)((pl >> 6) + 1); p.count = pl & 0x3F;
    if (p.hashSize == 4) return false;
    p.pathLen = (uint8_t)(p.hashSize * p.count);
    if (p.pathLen > MAX_PATH || i + p.pathLen > n) return false;
    p.path = f + i; i += p.pathLen;
    if (i >= n) return false;
    p.payload = f + i; p.payloadLen = n - i;
    return p.payloadLen <= MAX_PAYLOAD + 64;
}

size_t build(uint8_t* out, size_t cap, uint8_t route, uint8_t type, const uint8_t* path, uint8_t pathCount, const uint8_t* pay, size_t payLen) {
    if (pathCount > 63 || route == R_TFLOOD || route == R_TDIRECT) return 0;
    const size_t n = 2 + pathCount + payLen; if (n > cap || n > MTU) return 0;
    out[0] = (uint8_t)((route & 3) | ((type & 0x0F) << 2)); out[1] = pathCount;
    if (pathCount) memcpy(out + 2, path, pathCount);
    memcpy(out + 2 + pathCount, pay, payLen); return n;
}

void packetHash(const Packet& p, uint8_t out[8]) {
    Sha256 s; const uint8_t t = p.type; s.update(&t, 1);
    if (p.type == T_TRACE) { const uint8_t pl = (uint8_t)(((p.hashSize - 1) << 6) | p.count); s.update(&pl, 1); }
    s.update(p.payload, p.payloadLen); uint8_t h[32]; s.finish(h); memcpy(out, h, 8);
}

size_t forward(const uint8_t* f, size_t n, uint8_t myHash, uint8_t* out, size_t cap) {
    Packet p; if (!parse(f, n, p) || p.type == T_TRACE) return 0;
    if (p.flood()) {
        if (p.hashSize != 1 || p.count >= 63 || n + 1 > cap || n + 1 > MTU) return 0;
        for (int i = 0; i < p.count; i++) if (p.path[i] == myHash) return 0;   // already went through here
        const size_t at = (size_t)(p.path - f) + p.pathLen;
        memcpy(out, f, at); out[at] = myHash; memcpy(out + at + 1, f + at, n - at);
        out[at - p.pathLen - 1] = (uint8_t)(p.count + 1);   // path_len (hash size 1)
        return n + 1;
    }
    // direct: the first hop is us: pass it on without it
    if (p.count == 0 || p.hashSize != 1 || p.path[0] != myHash || n > cap) return 0;
    const size_t at = (size_t)(p.path - f);
    memcpy(out, f, at); out[at - 1] = (uint8_t)(p.count - 1); memcpy(out + at, f + at + 1, n - at - 1);
    return n - 1;
}

void channelFromKey(Channel& c, const uint8_t* key, size_t len) {
    memset(c.secret, 0, 32); c.keyLen = (uint8_t)(len == 32 ? 32 : 16); memcpy(c.secret, key, c.keyLen);
    uint8_t h[32]; sha256(c.secret, c.keyLen, nullptr, 0, h); c.hash = h[0];
}
void channelHashtag(Channel& c, const char* name) { uint8_t h[32]; sha256((const uint8_t*)name, strlen(name), nullptr, 0, h); channelFromKey(c, h, 16); }
void channelPublic(Channel& c) {
    const uint8_t k[16] = {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};
    channelFromKey(c, k, 16);
}

size_t groupText(uint8_t* out, size_t cap, const Channel& c, uint32_t ts, const char* sender, const char* text) {
    uint8_t plain[176]; put32(plain, ts); plain[4] = 0;
    size_t n = 5; const size_t sl = strnlen(sender, 31), tl = strlen(text);
    if (n + sl + 2 + tl > 160) return 0;   // fits the frame after padding and the MAC
    memcpy(plain + n, sender, sl); n += sl; plain[n++] = ':'; plain[n++] = ' '; memcpy(plain + n, text, tl); n += tl;
    uint8_t pay[1 + 2 + 176]; pay[0] = c.hash;
    const size_t en = encryptThenMac(c.secret, plain, n, pay + 1, sizeof pay - 1); if (!en) return 0;
    return build(out, cap, R_FLOOD, T_GRP_TXT, nullptr, 0, pay, 1 + en);
}
size_t groupData(uint8_t* out, size_t cap, const Channel& c, const uint8_t* data, size_t n) {
    if (n == 0 || n > GROUP_DATA_MAX) return 0;
    uint8_t plain[1 + GROUP_DATA_MAX]; plain[0] = (uint8_t)n; memcpy(plain + 1, data, n);
    uint8_t pay[1 + 2 + 192]; pay[0] = c.hash;
    const size_t en = encryptThenMac(c.secret, plain, 1 + n, pay + 1, sizeof pay - 1); if (!en) return 0;
    return build(out, cap, R_FLOOD, T_GRP_DATA, nullptr, 0, pay, 1 + en);
}
bool openGroupData(const Packet& p, const Channel& c, uint8_t* data, size_t cap, size_t& n) {
    if (p.type != T_GRP_DATA || p.payloadLen < 19 || p.payload[0] != c.hash) return false;
    uint8_t plain[256]; size_t pn = 0;
    if (!macThenDecrypt(c.secret, p.payload + 1, p.payloadLen - 1, plain, pn) || pn < 1) return false;
    const size_t k = plain[0]; if (k == 0 || k + 1 > pn || k > cap) return false;
    memcpy(data, plain + 1, k); n = k; return true;
}
bool openGroup(const Packet& p, const Channel& c, uint32_t& ts, char* text, size_t cap) {
    if (p.type != T_GRP_TXT || p.payloadLen < 19 || p.payload[0] != c.hash) return false;
    uint8_t plain[256]; size_t pn = 0;
    if (!macThenDecrypt(c.secret, p.payload + 1, p.payloadLen - 1, plain, pn) || pn < 5) return false;
    if ((plain[4] >> 2) != 0) return false;   // plain text only
    ts = get32(plain); size_t j = 0;
    for (size_t i = 5; i < pn && plain[i] && j + 1 < cap; i++) text[j++] = (char)(plain[i] < 32 ? ' ' : plain[i]);
    text[j] = 0; return j > 0;
}

size_t advert(uint8_t* out, size_t cap, const uint8_t seed[32], const uint8_t pub[32], uint32_t ts, uint8_t kind, const char* name,
              bool loc, int32_t lat6, int32_t lon6) {
    uint8_t app[32]; size_t an = 0; const size_t nl = name ? strnlen(name, 32) : 0;
    app[an++] = (uint8_t)((kind & 0x0F) | (loc ? 0x10 : 0) | (nl ? 0x80 : 0));
    if (loc) { put32(app + an, (uint32_t)lat6); put32(app + an + 4, (uint32_t)lon6); an += 8; }
    const size_t room = 32 - an; const size_t take = nl < room ? nl : room; memcpy(app + an, name, take); an += take;
    uint8_t pay[100 + 32]; memcpy(pay, pub, 32); put32(pay + 32, ts);
    uint8_t msg[32 + 4 + 32]; memcpy(msg, pub, 32); put32(msg + 32, ts); memcpy(msg + 36, app, an);
    Ed25519::sign(pay + 36, msg, 36 + an, seed, pub);
    memcpy(pay + 100, app, an);
    return build(out, cap, R_FLOOD, T_ADVERT, nullptr, 0, pay, 100 + an);
}
bool openAdvert(const Packet& p, Advert& a) {
    if (p.type != T_ADVERT || p.payloadLen < 101 || p.payloadLen > 132) return false;
    const uint8_t* q = p.payload; const size_t an = p.payloadLen - 100;
    uint8_t msg[32 + 4 + 32]; memcpy(msg, q, 36); memcpy(msg + 36, q + 100, an);
    if (!Ed25519::verify(q + 36, msg, 36 + an, q)) return false;   // a forged or damaged advert
    memcpy(a.pub, q, 32); a.ts = get32(q + 32);
    const uint8_t* d = q + 100; const uint8_t fl = d[0]; size_t i = 1;
    a.kind = fl & 0x0F; a.hasLoc = (fl & 0x10) != 0;
    if (a.hasLoc) { if (an < i + 8) return false; a.lat6 = (int32_t)get32(d + i); a.lon6 = (int32_t)get32(d + i + 4); i += 8;
        if (a.lat6 < -90000000 || a.lat6 > 90000000 || a.lon6 < -180000000 || a.lon6 > 180000000) return false; }
    if (fl & 0x20) i += 2;
    if (fl & 0x40) i += 2;
    size_t j = 0;
    if ((fl & 0x80) && i < an) for (; i < an && j < 32; i++) { const char ch = (char)d[i]; if (!ch) break; a.name[j++] = (ch >= 32 && ch != ',') ? ch : ' '; }
    a.name[j] = 0;
    return true;
}

uint32_t ackOf(const uint8_t* plain, size_t n, const uint8_t senderPub[32]) { uint8_t h[32]; sha256(plain, n, senderPub, 32, h); return get32(h); }

size_t directText(uint8_t* out, size_t cap, const uint8_t secret[32], uint8_t destHash, const uint8_t myPub[32], uint32_t ts,
                  uint8_t attempt, const char* text, const uint8_t* path, uint8_t pathCount, uint32_t* ackOut) {
    uint8_t plain[176]; put32(plain, ts); plain[4] = (uint8_t)(attempt & 3);
    const size_t tl = strlen(text); if (5 + tl > 160) return 0;
    memcpy(plain + 5, text, tl);
    if (ackOut) *ackOut = ackOf(plain, 5 + tl, myPub);
    uint8_t pay[2 + 2 + 176]; pay[0] = destHash; pay[1] = myPub[0];
    const size_t en = encryptThenMac(secret, plain, 5 + tl, pay + 2, sizeof pay - 2); if (!en) return 0;
    return build(out, cap, pathCount ? R_DIRECT : R_FLOOD, T_TXT, path, pathCount, pay, 2 + en);
}
bool openDirect(const Packet& p, uint8_t myHash, const uint8_t secret[32], uint32_t& ts, uint8_t& attempt, char* text, size_t cap,
                uint8_t* plainOut, size_t* plainLen) {
    if (p.type != T_TXT || p.payloadLen < 20 || p.payload[0] != myHash) return false;
    uint8_t plain[256]; size_t pn = 0;
    if (!macThenDecrypt(secret, p.payload + 2, p.payloadLen - 2, plain, pn) || pn < 5) return false;
    if ((plain[4] >> 2) != 0) return false;   // plain text only (CLI and signed types aren't for a chat node)
    ts = get32(plain); attempt = plain[4] & 3;
    size_t tl = 0; while (5 + tl < pn && plain[5 + tl]) tl++;
    size_t j = 0; for (size_t i = 0; i < tl && j + 1 < cap; i++) text[j++] = (char)(plain[5 + i] < 32 ? ' ' : plain[5 + i]);
    text[j] = 0;
    if (plainOut && plainLen) { memcpy(plainOut, plain, 5 + tl); *plainLen = 5 + tl; }
    return true;
}
size_t ack(uint8_t* out, size_t cap, uint32_t crc) { uint8_t pay[4]; put32(pay, crc); return build(out, cap, R_FLOOD, T_ACK, nullptr, 0, pay, 4); }
bool openAck(const Packet& p, uint32_t& crc) { if (p.type != T_ACK || p.payloadLen < 4) return false; crc = get32(p.payload); return true; }
}  // namespace MeshCore
