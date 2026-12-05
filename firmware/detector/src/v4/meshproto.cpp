// fw 2.7: see meshproto.h.
#include "meshproto.h"
#include <string.h>

namespace mp {
namespace {
struct W {   // writer into a fixed buffer; ok goes false on overflow
    uint8_t* p; size_t cap, n = 0; bool ok = true;
    void byte(uint8_t b) { if (n < cap) p[n++] = b; else ok = false; }
    void var(uint64_t v) { do { uint8_t b = v & 0x7F; v >>= 7; byte(b | (v ? 0x80 : 0)); } while (v); }
    void key(int f, int wt) { var(((uint64_t)f << 3) | (unsigned)wt); }
    void fvar(int f, uint64_t v) { key(f, 0); var(v); }
    void f32(int f, uint32_t v) { key(f, 5); for (int i = 0; i < 4; i++) byte((uint8_t)(v >> (8 * i))); }
    void bytes(int f, const uint8_t* d, size_t l) { key(f, 2); var(l); for (size_t i = 0; i < l; i++) byte(d[i]); }
};
struct Rd {   // reader; ok goes false on anything malformed
    const uint8_t* p; const uint8_t* e; bool ok = true;
    uint64_t var() {
        uint64_t r = 0;
        for (int s = 0; s < 64; s += 7) {
            if (p >= e) { ok = false; return 0; }
            const uint8_t b = *p++; r |= (uint64_t)(b & 0x7F) << s;
            if (!(b & 0x80)) return r;
        }
        ok = false; return 0;
    }
    uint32_t f32() { if (e - p < 4) { ok = false; p = e; return 0; } uint32_t r = 0; for (int i = 0; i < 4; i++) r |= (uint32_t)p[i] << (8 * i); p += 4; return r; }
    bool len(const uint8_t** d, size_t* l) { const uint64_t n = var(); if (!ok || n > (uint64_t)(e - p)) { ok = false; return false; } *d = p; *l = (size_t)n; p += n; return true; }
    bool skip(int wt) {
        if (wt == 0) { var(); return ok; }
        if (wt == 5) { if (e - p < 4) return ok = false; p += 4; return true; }
        if (wt == 1) { if (e - p < 8) return ok = false; p += 8; return true; }
        if (wt == 2) { const uint8_t* d; size_t l; return len(&d, &l); }
        return ok = false;
    }
};
void copyStr(char* dst, size_t cap, const uint8_t* s, size_t l) { if (l >= cap) l = cap - 1; memcpy(dst, s, l); dst[l] = 0; }

size_t nested(W& outer, int f, void (*fill)(W&, const void*), const void* ctx) {   // length-delimited sub-message
    uint8_t tmp[MAX_PB]; W in{tmp, sizeof tmp}; fill(in, ctx);
    if (!in.ok) { outer.ok = false; return 0; }
    outer.bytes(f, tmp, in.n); return in.n;
}

bool parseData(const uint8_t* p, size_t n, FromRadio& o) {
    Rd r{p, p + n};
    while (r.ok && r.p < r.e) {
        const uint64_t k = r.var(); if (!r.ok) break;
        const int f = (int)(k >> 3), wt = (int)(k & 7);
        if (f == 1 && wt == 0) o.pkt.port = (uint8_t)r.var();
        else if (f == 2 && wt == 2) { const uint8_t* d; size_t l; if (!r.len(&d, &l)) break; if (l > sizeof o.pkt.payload) l = sizeof o.pkt.payload; memcpy(o.pkt.payload, d, l); o.pkt.len = (uint16_t)l; }
        else if (f == 6 && wt == 5) o.pkt.requestId = r.f32();
        else if (!r.skip(wt)) break;
    }
    if (!r.ok) return false;
    if (o.pkt.port == PORT_ROUTING) {   // Routing { error_reason = 3 }: an ack (0) or an error for request_id
        Rd q{o.pkt.payload, o.pkt.payload + o.pkt.len};
        while (q.ok && q.p < q.e) {
            const uint64_t k = q.var(); if (!q.ok) break;
            if ((k >> 3) == 3 && (k & 7) == 0) { o.pkt.routingError = (uint8_t)q.var(); o.pkt.hasRouting = true; }
            else if (!q.skip((int)(k & 7))) break;
        }
        if (!q.ok) return false;
    }
    return true;
}
bool parsePacket(const uint8_t* p, size_t n, FromRadio& o) {
    Rd r{p, p + n};
    while (r.ok && r.p < r.e) {
        const uint64_t k = r.var(); if (!r.ok) break;
        const int f = (int)(k >> 3), wt = (int)(k & 7);
        if (f == 1 && wt == 5) o.pkt.from = r.f32();
        else if (f == 2 && wt == 5) o.pkt.to = r.f32();
        else if (f == 3 && wt == 0) o.pkt.channel = (uint8_t)r.var();
        else if (f == 4 && wt == 2) { const uint8_t* d; size_t l; if (!r.len(&d, &l) || !parseData(d, l, o)) return false; }
        else if (f == 6 && wt == 5) o.pkt.id = r.f32();
        else if (f == 7 && wt == 5) o.pkt.rxTime = r.f32();
        else if (!r.skip(wt)) break;
    }
    return r.ok;
}
bool parseUser(const uint8_t* p, size_t n, FromRadio& o) {
    Rd r{p, p + n};
    while (r.ok && r.p < r.e) {
        const uint64_t k = r.var(); if (!r.ok) break;
        const int f = (int)(k >> 3), wt = (int)(k & 7);
        if ((f == 2 || f == 3) && wt == 2) {
            const uint8_t* d; size_t l; if (!r.len(&d, &l)) break;
            if (f == 2) copyStr(o.node.longName, sizeof o.node.longName, d, l); else copyStr(o.node.shortName, sizeof o.node.shortName, d, l);
        } else if (!r.skip(wt)) break;
    }
    return r.ok;
}
}  // namespace

size_t frame(const uint8_t* pb, size_t n, uint8_t* out, size_t cap) {
    if (n > MAX_PB || cap < n + 4) return 0;
    out[0] = 0x94; out[1] = 0xC3; out[2] = (uint8_t)(n >> 8); out[3] = (uint8_t)n;
    memcpy(out + 4, pb, n); return n + 4;
}

size_t Deframer::feed(uint8_t b) {
    switch (st) {
        case 0: if (b == 0x94) st = 1; return 0;
        case 1: st = b == 0xC3 ? 2 : (b == 0x94 ? 1 : 0); return 0;
        case 2: want = (size_t)b << 8; st = 3; return 0;
        case 3:
            want |= b; have = 0;
            if (want == 0 || want > MAX_PB) { st = 0; return 0; }   // oversized or empty: drop, look for the next header
            st = 4; return 0;
        default:
            buf[have++] = b;
            if (have == want) { st = 0; return want; }
            return 0;
    }
}

size_t toRadioWantConfig(uint32_t nonce, uint8_t* out, size_t cap) { W w{out, cap}; w.fvar(3, nonce); return w.ok ? w.n : 0; }

size_t toRadioHeartbeat(uint32_t nonce, uint8_t* out, size_t cap) {
    uint8_t hb[8]; W h{hb, sizeof hb}; if (nonce) h.fvar(1, nonce);
    W w{out, cap}; w.bytes(7, hb, h.n); return w.ok ? w.n : 0;
}

namespace {
struct Pkt { uint32_t id, to; uint8_t channel; bool wantAck; uint8_t port; const uint8_t* pay; size_t payLen; bool hop0; };
void fillData(W& w, const void* c) { const Pkt& k = *(const Pkt*)c; w.fvar(1, k.port); w.bytes(2, k.pay, k.payLen); }
void fillPacket(W& w, const void* c) {
    const Pkt& k = *(const Pkt*)c;
    w.f32(2, k.to); w.fvar(3, k.channel); nested(w, 4, fillData, c); w.f32(6, k.id);
    if (k.hop0) w.fvar(9, 0);
    if (k.wantAck) w.fvar(10, 1);
}
size_t toRadioPacket(const Pkt& k, uint8_t* out, size_t cap) { W w{out, cap}; nested(w, 1, fillPacket, &k); return w.ok ? w.n : 0; }
}

size_t toRadioText(uint32_t id, uint32_t to, uint8_t channel, bool wantAck, const char* text, uint8_t* out, size_t cap) {
    Pkt k{id, to, channel, wantAck, PORT_TEXT, (const uint8_t*)text, strlen(text), false};
    return toRadioPacket(k, out, cap);
}

size_t toRadioPosition(uint32_t id, uint32_t to, int32_t latI, int32_t lonI, int32_t altM, uint32_t time,
                       uint8_t* out, size_t cap) {
    uint8_t pos[32]; W p{pos, sizeof pos};
    p.key(1, 5); for (int i = 0; i < 4; i++) p.byte((uint8_t)((uint32_t)latI >> (8 * i)));   // sfixed32
    p.key(2, 5); for (int i = 0; i < 4; i++) p.byte((uint8_t)((uint32_t)lonI >> (8 * i)));
    p.fvar(3, (uint64_t)(int64_t)altM);   // int32: negative values as 10-byte varints, as protobuf does
    p.f32(4, time);
    p.fvar(5, LOC_EXTERNAL);   // fw 2.11: not the board's own GPS (its echo must not be taken for a GPS fix)
    Pkt k{id, to, 0, false, PORT_POSITION, pos, p.n, true};
    return toRadioPacket(k, out, cap);
}

bool parsePosition(const uint8_t* p, size_t n, PosInfo& o) {   // fw 2.11
    memset(&o, 0, sizeof o);
    Rd r{p, p + n};
    while (r.ok && r.p < r.e) {
        const uint64_t k = r.var(); if (!r.ok) break;
        const int f = (int)(k >> 3), wt = (int)(k & 7);
        if (f == 1 && wt == 5) { o.latI = (int32_t)r.f32(); o.hasLat = r.ok; }
        else if (f == 2 && wt == 5) { o.lonI = (int32_t)r.f32(); o.hasLon = r.ok; }
        else if (f == 3 && wt == 0) o.alt = (int32_t)(int64_t)r.var();
        else if (f == 4 && wt == 5) o.time = r.f32();
        else if (f == 5 && wt == 0) o.source = (uint8_t)r.var();
        else if (!r.skip(wt)) break;
    }
    return r.ok;
}

bool parseFromRadio(const uint8_t* pb, size_t n, FromRadio& o) {
    memset(&o, 0, sizeof o);
    Rd r{pb, pb + n};
    while (r.ok && r.p < r.e) {
        const uint64_t k = r.var(); if (!r.ok) break;
        const int f = (int)(k >> 3), wt = (int)(k & 7);
        if (f == 1 && wt == 0) { r.var(); continue; }   // FromRadio.id
        if (wt == 2 && (f == 2 || f == 3 || f == 4 || f == 10 || f == 11)) {
            const uint8_t* d; size_t l; if (!r.len(&d, &l)) break;
            Rd s{d, d + l};
            if (f == 2) { o.type = FromRadio::PACKET; if (!parsePacket(d, l, o)) return false; continue; }
            while (s.ok && s.p < s.e) {
                const uint64_t sk = s.var(); if (!s.ok) break;
                const int sf = (int)(sk >> 3), sw = (int)(sk & 7);
                if (f == 3) { o.type = FromRadio::MY_INFO; if (sf == 1 && sw == 0) o.myNode = (uint32_t)s.var(); else if (!s.skip(sw)) break; }
                else if (f == 4) {
                    o.type = FromRadio::NODE;
                    if (sf == 1 && sw == 0) o.node.num = (uint32_t)s.var();
                    else if (sf == 2 && sw == 2) { const uint8_t* u; size_t ul; if (!s.len(&u, &ul) || !parseUser(u, ul, o)) return false; }
                    else if (!s.skip(sw)) break;
                } else if (f == 10) {
                    o.type = FromRadio::CHANNEL;
                    if (sf == 1 && sw == 0) o.chan.index = (int)s.var();
                    else if (sf == 3 && sw == 0) o.chan.role = (int)s.var();
                    else if (sf == 2 && sw == 2) {
                        const uint8_t* cs; size_t cl; if (!s.len(&cs, &cl)) break;
                        Rd c{cs, cs + cl};
                        while (c.ok && c.p < c.e) {
                            const uint64_t ck = c.var(); if (!c.ok) break;
                            if ((ck >> 3) == 3 && (ck & 7) == 2) { const uint8_t* nm; size_t nl; if (!c.len(&nm, &nl)) break; copyStr(o.chan.name, sizeof o.chan.name, nm, nl); }
                            else if (!c.skip((int)(ck & 7))) break;
                        }
                        if (!c.ok) return false;
                    } else if (!s.skip(sw)) break;
                } else {   // 11: QueueStatus
                    o.type = FromRadio::QUEUE;
                    if (sf == 1 && sw == 0) o.queue.res = (int)(int32_t)s.var();
                    else if (sf == 2 && sw == 0) o.queue.free = (uint32_t)s.var();
                    else if (sf == 4 && sw == 0) o.queue.packetId = (uint32_t)s.var();
                    else if (!s.skip(sw)) break;
                }
            }
            if (!s.ok) return false;
            if (o.type == FromRadio::NONE) o.type = f == 3 ? FromRadio::MY_INFO : f == 4 ? FromRadio::NODE : f == 10 ? FromRadio::CHANNEL : FromRadio::QUEUE;
            continue;
        }
        if (f == 7 && wt == 0) { o.type = FromRadio::CONFIG_DONE; o.configId = (uint32_t)r.var(); continue; }
        if (f == 8 && wt == 0) { o.type = FromRadio::REBOOTED; r.var(); continue; }
        if (!r.skip(wt)) break;
    }
    return r.ok;
}
}  // namespace mp
