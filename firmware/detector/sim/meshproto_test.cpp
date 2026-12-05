// fw 2.7: Meshtastic stream framing and the hand-written protobuf encoder/decoder (src/v4/meshproto.*).
#include <stdio.h>
#include <string.h>
#include <string>
#include "v4/meshproto.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
using B = std::string;
static B hex(const char* h) { B o; unsigned v; while (*h) { while (*h == ' ') h++; if (!*h) break; sscanf(h, "%2x", &v); o += (char)v; h += 2; } return o; }
// test-local protobuf writer
static B var(uint64_t v) { B o; do { uint8_t b = v & 0x7F; v >>= 7; o += (char)(b | (v ? 0x80 : 0)); } while (v); return o; }
static B fv(int f, uint64_t v) { return var((uint64_t)f << 3) + var(v); }
static B ff(int f, uint32_t v) { B o = var(((uint64_t)f << 3) | 5); for (int i = 0; i < 4; i++) o += (char)(v >> (8 * i)); return o; }
static B fb(int f, const B& d) { return var(((uint64_t)f << 3) | 2) + var(d.size()) + d; }
static bool eq(const uint8_t* a, size_t n, const B& b) { return n == b.size() && memcmp(a, b.data(), n) == 0; }

static void want_config_bytes() {
    uint8_t pb[16], fr[32]; size_t n = mp::toRadioWantConfig(42, pb, sizeof pb);
    size_t m = mp::frame(pb, n, fr, sizeof fr); CHECK(eq(fr, m, hex("94 C3 00 02 18 2A")));
}
static void heartbeat_bytes() { uint8_t pb[16]; size_t n = mp::toRadioHeartbeat(0, pb, sizeof pb); CHECK(eq(pb, n, hex("3A 00"))); }
static void text_bytes() {
    uint8_t pb[64]; size_t n = mp::toRadioText(1, mp::BROADCAST, 0, false, "hi", pb, sizeof pb);
    CHECK(eq(pb, n, hex("0A 14 15 FF FF FF FF 18 00 22 06 08 01 12 02 68 69 35 01 00 00 00")));
    n = mp::toRadioText(1, 5, 0, true, "hi", pb, sizeof pb);
    B s((char*)pb, n); CHECK(s.find(hex("50 01")) != B::npos);
}
// test-local reader for the position check
struct R { const uint8_t* p; const uint8_t* e; bool ok = true;
  uint64_t v() { uint64_t r = 0; int s = 0; while (p < e) { uint8_t b = *p++; r |= (uint64_t)(b & 0x7F) << s; if (!(b & 0x80)) return r; s += 7; } ok = false; return 0; }
  uint32_t f32() { uint32_t r = 0; for (int i = 0; i < 4 && p < e; i++) r |= (uint32_t)*p++ << (8 * i); return r; } };
static bool field(const uint8_t* p, size_t n, int want, const uint8_t** sub, size_t* subn) {
    R r{p, p + n}; while (r.p < r.e) { uint64_t k = r.v(); int f = k >> 3, w = k & 7;
        if (w == 2) { size_t l = r.v(); if (f == want) { *sub = r.p; *subn = l; return true; } r.p += l; }
        else if (w == 0) r.v(); else if (w == 5) r.p += 4; else if (w == 1) r.p += 8; else return false; }
    return false;
}
static void position_bytes() {
    uint8_t pb[96]; size_t n = mp::toRadioPosition(2, 0x11223344, 341234000, -1165678000, 900, 1795800000, pb, sizeof pb);
    const uint8_t *pk, *dt, *pl; size_t pkn, dtn, pln;
    CHECK(field(pb, n, 1, &pk, &pkn)); CHECK(field(pk, pkn, 4, &dt, &dtn));
    CHECK(dtn >= 2 && dt[0] == 0x08 && dt[1] == 0x03);
    CHECK(field(dt, dtn, 2, &pl, &pln));
    R r{pl, pl + pln}; int32_t lat = 0, lon = 0; int32_t alt = 0; uint32_t tm = 0;
    while (r.p < r.e) { uint64_t k = r.v(); int f = k >> 3;
        if (f == 1) lat = (int32_t)r.f32(); else if (f == 2) lon = (int32_t)r.f32(); else if (f == 3) alt = (int32_t)r.v(); else if (f == 4) tm = r.f32(); else break; }
    CHECK(lat == 341234000); CHECK(lon == -1165678000); CHECK(alt == 900); CHECK(tm == 1795800000u);
    // fw 2.11: a position the detector pushes is marked LOC_EXTERNAL (field 5 = 3), so its echo is never taken for the board's GPS
    B p((const char*)pl, pln); CHECK(p.find(hex("28 03")) != B::npos);
    mp::PosInfo back{}; CHECK(mp::parsePosition(pl, pln, back)); CHECK(back.source == mp::LOC_EXTERNAL && back.latI == 341234000);
}
static void parse_position_vector() {   // fw 2.11: the test vector from Meshtastic's own encoding (detector-status.md)
    B v = hex("0D 50 D1 56 14 15 50 2A 85 BA 18 F4 FF FF FF FF FF FF FF FF 01 25 C0 BB 09 6B 28 02 B8 01 20");
    mp::PosInfo p{}; CHECK(mp::parsePosition((const uint8_t*)v.data(), v.size(), p));
    CHECK(p.hasLat && p.hasLon && p.latI == 341234000 && p.lonI == -1165678000);
    CHECK(p.alt == -12); CHECK(p.time == 1795800000u); CHECK(p.source == mp::LOC_INTERNAL);
    B bad = hex("0D 50 D1"); mp::PosInfo q{}; CHECK(!mp::parsePosition((const uint8_t*)bad.data(), bad.size(), q));
    B none = hex("28 02"); mp::PosInfo r{}; CHECK(mp::parsePosition((const uint8_t*)none.data(), none.size(), r)); CHECK(!r.hasLat && !r.hasLon);
}
static void parse_text_packet() {
    B b = hex("12 19 0D 44 33 22 11 15 FF FF FF FF 18 01 22 06 08 01 12 02 79 6F 35 07 00 00 00");
    mp::FromRadio f{}; CHECK(mp::parseFromRadio((const uint8_t*)b.data(), b.size(), f));
    CHECK(f.type == mp::FromRadio::PACKET); CHECK(f.pkt.from == 0x11223344); CHECK(f.pkt.to == mp::BROADCAST);
    CHECK(f.pkt.channel == 1); CHECK(f.pkt.port == 1); CHECK(f.pkt.len == 2 && memcmp(f.pkt.payload, "yo", 2) == 0); CHECK(f.pkt.id == 7);
}
static void parse_my_info_node_channel() {
    mp::FromRadio f{};
    B a = fb(3, fv(1, 0x0A0B0C0D)); CHECK(mp::parseFromRadio((const uint8_t*)a.data(), a.size(), f)); CHECK(f.type == mp::FromRadio::MY_INFO && f.myNode == 0x0A0B0C0D);
    B u = fb(1, B("!00000005")) + fb(2, B("Fox truck")) + fb(3, B("FOX"));
    B n = fb(4, fv(1, 5) + fb(2, u)); f = {}; CHECK(mp::parseFromRadio((const uint8_t*)n.data(), n.size(), f));
    CHECK(f.type == mp::FromRadio::NODE && f.node.num == 5 && !strcmp(f.node.shortName, "FOX") && !strcmp(f.node.longName, "Fox truck"));
    B c = fb(10, fv(1, 1) + fb(2, fb(2, B("\x01", 1)) + fb(3, B("group"))) + fv(3, 2)); f = {};
    CHECK(mp::parseFromRadio((const uint8_t*)c.data(), c.size(), f));
    CHECK(f.type == mp::FromRadio::CHANNEL && f.chan.index == 1 && f.chan.role == 2 && !strcmp(f.chan.name, "group"));
    B d = fv(1, 9) + fv(7, 42); f = {}; CHECK(mp::parseFromRadio((const uint8_t*)d.data(), d.size(), f)); CHECK(f.type == mp::FromRadio::CONFIG_DONE && f.configId == 42);
    B q = fb(11, fv(1, 0) + fv(2, 7) + fv(3, 16) + fv(4, 99)); f = {};
    CHECK(mp::parseFromRadio((const uint8_t*)q.data(), q.size(), f)); CHECK(f.type == mp::FromRadio::QUEUE && f.queue.res == 0 && f.queue.free == 7 && f.queue.packetId == 99);
}
static void parse_routing_ack() {
    B data = fv(1, 5) + fb(2, hex("18 00")) + ff(6, 9);
    B pk = ff(1, 5) + ff(2, 0x0A0B0C0D) + fb(4, data) + ff(6, 77);
    B b = fb(2, pk); mp::FromRadio f{}; CHECK(mp::parseFromRadio((const uint8_t*)b.data(), b.size(), f));
    CHECK(f.type == mp::FromRadio::PACKET && f.pkt.hasRouting && f.pkt.routingError == 0 && f.pkt.requestId == 9);
    data = fv(1, 5) + fb(2, hex("18 05")) + ff(6, 10); pk = ff(1, 5) + fb(4, data); b = fb(2, pk); f = {};
    CHECK(mp::parseFromRadio((const uint8_t*)b.data(), b.size(), f)); CHECK(f.pkt.hasRouting && f.pkt.routingError == 5 && f.pkt.requestId == 10);
}
static void deframe_resync_garbage() {
    mp::Deframer d{}; B in = hex("01 94 41 94 C3 00 02 18 2A"); int got = 0;
    for (size_t i = 0; i < in.size(); i++) { size_t n = d.feed((uint8_t)in[i]); if (n) { got++; CHECK(i == in.size() - 1 && n == 2 && d.buf[0] == 0x18 && d.buf[1] == 0x2A); } }
    CHECK(got == 1);
    B big = hex("94 C3 03 00") + B(40, 'x') + hex("94 C3 00 02 18 07"); got = 0;
    for (size_t i = 0; i < big.size(); i++) { size_t n = d.feed((uint8_t)big[i]); if (n) { got++; CHECK(n == 2 && d.buf[1] == 0x07); } }
    CHECK(got == 1);
}
static void parse_malformed() {
    const char* bad[] = { "12", "12 05 0D 44", "12 FF FF FF FF FF FF FF FF FF FF 01", "0E 01", "12 03 22 09 08" };
    for (const char* h : bad) { B b = hex(h); mp::FromRadio f{}; CHECK(!mp::parseFromRadio((const uint8_t*)b.data(), b.size(), f)); }
}
int main() {
    want_config_bytes(); heartbeat_bytes(); text_bytes(); position_bytes(); parse_position_vector(); parse_text_packet();
    parse_my_info_node_channel(); parse_routing_ack(); deframe_resync_garbage(); parse_malformed();
    printf("meshproto_test: %s\n", fails ? "FAIL" : "ok"); return fails ? 1 : 0;
}
