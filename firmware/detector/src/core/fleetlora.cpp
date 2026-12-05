#include "fleetlora.h"
#include "sha256.h"
#include "lora.h"
#include <string.h>

namespace FleetLora {

static void label(const uint8_t fleet[16], const char* l, uint8_t out[16]) {
    Sha256 s; s.update((const uint8_t*)l, strlen(l)); s.update(fleet, 16);
    uint8_t h[32]; s.finish(h); memcpy(out, h, 16);
}
void derive(const uint8_t fleet[16], Keys& k) {
    label(fleet, "TDFL1-chan", k.chan); label(fleet, "TDFL1-enc", k.enc); label(fleet, "TDFL1-mac", k.mac);
}
void hmac(const uint8_t key[16], const uint8_t* d, size_t n, uint8_t out[32]) {
    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++) { const uint8_t b = i < 16 ? key[i] : 0; ipad[i] = b ^ 0x36; opad[i] = b ^ 0x5c; }
    uint8_t inner[32];
    Sha256 a; a.update(ipad, 64); a.update(d, n); a.finish(inner);
    Sha256 b; b.update(opad, 64); b.update(inner, 32); b.finish(out);
}
static void put32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void nonce(uint32_t from, uint32_t ctr, uint8_t n[16]) { memset(n, 0, 16); put32(n, from); put32(n + 4, ctr); n[8] = 0x7F; }

size_t seal(const Keys& k, uint8_t type, uint32_t from, uint32_t ctr, const uint8_t* body, size_t n, uint8_t* out, size_t cap) {
    if (n > MAX_BODY || HEAD + n + TAG > cap) return 0;
    out[0] = 1; out[1] = type; put32(out + 2, from); put32(out + 6, ctr);
    memcpy(out + HEAD, body, n);
    uint8_t nc[16]; nonce(from, ctr, nc); Lora::aesCtr(k.enc, nc, out + HEAD, n);
    uint8_t t[32]; hmac(k.mac, out, HEAD + n, t); memcpy(out + HEAD + n, t, TAG);
    return HEAD + n + TAG;
}

bool Replay::fresh(uint32_t from, uint32_t c) const {
    for (int i = 0; i < used; i++) if (node[i] == from) return c > ctr[i];
    return true;
}
void Replay::note(uint32_t from, uint32_t c) {
    clock++;
    for (int i = 0; i < used; i++) if (node[i] == from) { if (c > ctr[i]) ctr[i] = c; seen[i] = clock; return; }
    int s = used;
    if (used < N) used++;
    else {   // the least recently heard, phone ids only when nothing else is left
        s = -1;
        for (int pass = 0; pass < 2 && s < 0; pass++)
            for (int i = 0; i < N; i++) { if (pass == 0 && node[i] >= 0x7FF00000u) continue;
                if (s < 0 || (uint16_t)(clock - seen[i]) > (uint16_t)(clock - seen[s])) s = i; }
    }
    node[s] = from; ctr[s] = c; seen[s] = clock; next = (uint8_t)((s + 1) % N);
}

bool open(const Keys& k, const uint8_t* in, size_t n, uint8_t& type, uint32_t& from, uint32_t& ctr, uint8_t* body, size_t& bodyN, Replay& rp,
          uint32_t expectFrom) {
    if (n < HEAD + TAG || n > HEAD + MAX_BODY + TAG || in[0] != 1) return false;
    const size_t bn = n - HEAD - TAG;
    uint8_t t[32]; hmac(k.mac, in, HEAD + bn, t);
    uint8_t diff = 0; for (size_t i = 0; i < TAG; i++) diff |= t[i] ^ in[HEAD + bn + i];
    if (diff) return false;
    type = in[1]; from = get32(in + 2); ctr = get32(in + 6);
    if (expectFrom && from != expectFrom) return false;
    if (!rp.fresh(from, ctr)) return false;
    rp.note(from, ctr);
    memcpy(body, in + HEAD, bn); uint8_t nc[16]; nonce(from, ctr, nc); Lora::aesCtr(k.enc, nc, body, bn);
    bodyN = bn; return true;
}

static bool latOk(int32_t la, int32_t lo) { return la >= -9000000 && la <= 9000000 && lo >= -18000000 && lo <= 18000000; }
uint32_t devHash(const Keys& k, const uint8_t mac[6]) {
    uint8_t d[11] = { 'T', 'D', 'd', 'e', 'v' }; memcpy(d + 5, mac, 6);
    uint8_t h[32]; hmac(k.mac, d, sizeof d, h); return get32(h);
}
size_t putEvent(const Event& e, uint8_t* b, size_t cap) {
    const size_t dl = strnlen(e.detail, 32);
    const size_t n = 3 + (e.hasPos ? 8 : 0) + (e.hasDev ? 4 : 0) + dl; if (n > cap || n > MAX_BODY) return 0;
    size_t i = 0; b[i++] = e.kind; b[i++] = (uint8_t)e.rssi; b[i++] = (e.hasPos ? 1 : 0) | (e.hasDev ? 2 : 0);
    if (e.hasPos) { put32(b + i, (uint32_t)e.lat5); put32(b + i + 4, (uint32_t)e.lon5); i += 8; }
    if (e.hasDev) { put32(b + i, e.dev); i += 4; }
    memcpy(b + i, e.detail, dl); return i + dl;
}
bool getEvent(const uint8_t* b, size_t n, Event& e) {
    if (n < 3) return false;
    e.kind = b[0]; e.rssi = (int8_t)b[1]; e.hasPos = (b[2] & 1) != 0; e.hasDev = (b[2] & 2) != 0; size_t i = 3;
    if (e.hasPos) { if (n < i + 8) return false; e.lat5 = (int32_t)get32(b + i); e.lon5 = (int32_t)get32(b + i + 4); i += 8;
        if (!latOk(e.lat5, e.lon5)) return false; }
    if (e.hasDev) { if (n < i + 4) return false; e.dev = get32(b + i); i += 4; }
    size_t j = 0; for (; i < n && j < 32; i++) { const char c = (char)b[i]; e.detail[j++] = (c >= 32 && c < 127 && c != ',') ? c : '?'; }
    e.detail[j] = 0; return true;
}
bool setOk(uint8_t key, int16_t val) {
    switch (key) {
        case K_CAMP_RSSI: return val > -100 && val < -30;
        case K_POS: return val >= 0 && val <= 2;
        case K_RELAY: case K_TRIP: return val == 0 || val == 1;
        default: return false;
    }
}
size_t putCmd(const Command& c, uint8_t* b, size_t cap) {
    const bool kv = c.cmd == SET || (c.cmd == SYNC_ASK && c.val != 0);   // 0.0.4b: a SYNC_ASK may name the chunks wanted
    const size_t n = kv ? 8 : 5; if (cap < n) return 0;
    b[0] = c.cmd; put32(b + 1, c.target);
    if (kv) { b[5] = c.key; b[6] = (uint8_t)(c.val & 0xFF); b[7] = (uint8_t)((uint16_t)c.val >> 8); }
    return n;
}
bool getCmd(const uint8_t* b, size_t n, Command& c) {
    if (n < 5 || b[0] < SENTRY_ON || b[0] > SYNC_ASK) return false;
    if (b[0] == SET) { if (n != 8) return false; c.key = b[5]; c.val = (int16_t)(b[6] | b[7] << 8); if (!setOk(c.key, c.val)) return false; }
    else if (b[0] == SYNC_ASK && n == 8) { c.key = b[5]; c.val = (int16_t)(b[6] | b[7] << 8); if (c.val <= 0 || c.val >= (1 << SYNC_CHUNKS)) return false; }   // 0.0.4b
    else if (n != 5) return false;
    c.cmd = b[0]; c.target = get32(b + 1); return true;
}
size_t putStatus(const Status& s, uint8_t* b, size_t cap) {
    const size_t n = 4 + (s.hasPos ? 8 : 0) + 3; if (cap < n) return 0;
    b[0] = (uint8_t)s.batt; b[1] = (s.sentry ? 1 : 0) | (s.camp ? 2 : 0) | (s.hasPos ? 4 : 0) | (s.hasTemp ? 8 : 0) | (s.relay ? 16 : 0) | (s.trip ? 32 : 0);
    b[2] = s.upMin & 0xFF; b[3] = s.upMin >> 8; size_t i = 4;
    if (s.hasPos) { put32(b + 4, (uint32_t)s.lat5); put32(b + 8, (uint32_t)s.lon5); i = 12; }
    b[i++] = (uint8_t)s.tempC; b[i++] = (uint8_t)s.campRssi; b[i++] = s.hasAck ? 2 : 1;   // fw 2.96 tail (version 1; 0.0.3b: 2 = a receipt follows)
    if (s.hasAck) { if (cap < i + 8) return 0; put32(b + i, s.ackFrom); put32(b + i + 4, s.ackCtr); i += 8; }
    return i;
}
bool getStatus(const uint8_t* b, size_t n, Status& s) {
    if (n < 4) return false;
    s.batt = (int8_t)b[0]; s.sentry = b[1] & 1; s.camp = b[1] & 2; s.hasPos = b[1] & 4; s.upMin = (uint16_t)(b[2] | b[3] << 8);
    size_t i = 4;
    if (s.hasPos) { if (n < 12) return false; s.lat5 = (int32_t)get32(b + 4); s.lon5 = (int32_t)get32(b + 8); i = 12;
        if (!latOk(s.lat5, s.lon5)) return false; }
    if (n >= i + 3) { s.hasTemp = b[1] & 8; s.relay = b[1] & 16; s.trip = b[1] & 32; s.tempC = (int8_t)b[i]; s.campRssi = (int8_t)b[i + 1];
        s.hasAck = b[i + 2] >= 2 && n >= i + 3 + 8;   // 0.0.3b
        if (s.hasAck) { s.ackFrom = get32(b + i + 3); s.ackCtr = get32(b + i + 7); } }   // fw 2.94/2.95 senders: no tail
    else s.hasTemp = false;
    return true;
}
bool CmdRetry::add(const uint8_t* body, size_t bn, uint32_t target, uint32_t ctr, uint32_t now) {
    if (bn == 0 || bn > sizeof s[0].body || target == 0) return false;
    int k = -1; for (int i = 0; i < N; i++) if (!s[i].used) { k = i; break; }
    if (k < 0) { k = 0; for (int i = 1; i < N; i++) if ((int32_t)(s[i].due - s[k].due) < 0) k = i; }   // full: the oldest makes room
    Slot& x = s[k]; memcpy(x.body, body, bn); x.bn = (uint8_t)bn; x.target = target; x.ctr = ctr; x.due = now + WAIT; x.tries = 0; x.used = true;
    return true;
}
bool CmdRetry::acked(uint32_t from, uint32_t ackFrom, uint32_t ackCtr, uint32_t me) {
    if (ackFrom != me) return false;
    bool any = false;
    for (int i = 0; i < N; i++) if (s[i].used && s[i].target == from && ackCtr >= s[i].ctr) { s[i].used = false; any = true; }
    return any;
}
int CmdRetry::due(uint32_t now) {
    for (int i = 0; i < N; i++) {
        Slot& x = s[i];
        if (!x.used || (int32_t)(now - x.due) < 0) continue;
        if (x.tries >= TRIES) { x.used = false; continue; }
        x.tries++; x.due = now + WAIT; return i;
    }
    return -1;
}
size_t putPass(const Pass* p, int n, uint8_t* b, size_t cap) {
    if (n < 1 || n > PASS_MAX || cap < 1 + 7 * (size_t)n) return 0;
    b[0] = (uint8_t)n; size_t i = 1;
    for (int k = 0; k < n; k++) { put32(b + i, p[k].dev); b[i + 4] = (uint8_t)p[k].rssi; b[i + 5] = p[k].kind; b[i + 6] = p[k].ago; i += 7; }
    return i;
}
int getPass(const uint8_t* b, size_t n, Pass* p, int cap) {
    if (n < 1) return -1;
    const int c = b[0];
    if (c < 1 || c > PASS_MAX || c > cap || n != 1 + 7 * (size_t)c) return -1;
    for (int k = 0; k < c; k++) { const uint8_t* q = b + 1 + 7 * k; p[k].dev = get32(q); p[k].rssi = (int8_t)q[4]; p[k].kind = q[5]; p[k].ago = q[6]; }
    return c;
}
size_t putSync(const KnownDev* d, int n, uint8_t* b, size_t cap) {
    if (n < 1 || n > SYNC_MAX || cap < 1 + 7 * (size_t)n) return 0;
    b[0] = (uint8_t)n; size_t i = 1;
    for (int k = 0; k < n; k++) { memcpy(b + i, d[k].mac, 6); b[i + 6] = d[k].kind; i += 7; }
    return i;
}
int getSync(const uint8_t* b, size_t n, KnownDev* d, int cap) {
    if (n < 1) return -1;
    const int c = b[0];
    if (c < 1 || c > SYNC_MAX || c > cap || n != 1 + 7 * (size_t)c) return -1;
    for (int k = 0; k < c; k++) { memcpy(d[k].mac, b + 1 + 7 * k, 6); d[k].kind = b[1 + 7 * k + 6]; }
    return c;
}
size_t putSync2(uint8_t id, uint8_t idx, uint8_t total, const KnownDev* d, int n, uint8_t* b, size_t cap) {
    if (total < 1 || total > SYNC_CHUNKS || idx >= total || cap < 3) return 0;
    b[0] = id; b[1] = idx; b[2] = total;
    const size_t k = putSync(d, n, b + 3, cap - 3); return k ? 3 + k : 0;
}
int getSync2(const uint8_t* b, size_t n, uint8_t& id, uint8_t& idx, uint8_t& total, KnownDev* d, int cap) {
    if (n < 4) return -1;
    id = b[0]; idx = b[1]; total = b[2];
    if (total < 1 || total > SYNC_CHUNKS || idx >= total) return -1;
    return getSync(b + 3, n - 3, d, cap);
}
void SyncRx::note(uint32_t from, uint8_t id, uint8_t idx, uint8_t total, uint32_t now) {
    if (total < 1 || total > SYNC_CHUNKS || idx >= total) return;
    int k = -1; for (int i = 0; i < N; i++) if (s[i].used && s[i].from == from) { k = i; break; }
    if (k < 0) { for (int i = 0; i < N; i++) if (!s[i].used) { k = i; break; } }
    if (k < 0) { k = 0; for (int i = 1; i < N; i++) if ((int32_t)(s[i].lastAt - s[k].lastAt) < 0) k = i; }   // the quietest makes room
    Slot& x = s[k];
    if (!x.used || x.from != from || x.id != id) { x = Slot(); x.used = true; x.from = from; x.id = id; x.total = total; }
    x.got |= (uint8_t)(1u << idx); x.lastAt = now;
    if (x.got == (uint8_t)((1u << x.total) - 1)) x.used = false;   // all here
}
int SyncRx::missing(uint32_t now) {
    for (int i = 0; i < N; i++) {
        Slot& x = s[i];
        if (!x.used || now - x.lastAt < QUIET) continue;
        if (x.asks >= ASKS) { x.used = false; continue; }
        x.asks++; x.lastAt = now; return i;
    }
    return -1;
}
size_t putSos(const Sos& s, uint8_t* b, size_t cap) {
    const size_t tl = strnlen(s.text, 120); const size_t n = 8 + tl; if (cap < n || n > MAX_BODY || !latOk(s.lat5, s.lon5)) return 0;
    put32(b, (uint32_t)s.lat5); put32(b + 4, (uint32_t)s.lon5); memcpy(b + 8, s.text, tl); return n;
}
bool getSos(const uint8_t* b, size_t n, Sos& s) {
    if (n < 8) return false;
    s.lat5 = (int32_t)get32(b); s.lon5 = (int32_t)get32(b + 4); if (!latOk(s.lat5, s.lon5)) return false;
    size_t j = 0; for (size_t i = 8; i < n && j < 120; i++) { const char c = (char)b[i]; s.text[j++] = (c >= 32 && c < 127 && c != ',') ? c : ' '; }
    s.text[j] = 0; return true;
}
}  // namespace FleetLora
