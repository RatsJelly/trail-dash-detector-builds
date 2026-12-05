// fw 2.7: the Meshtastic link state machine (src/v4/meshlink.*) against a fake radio.
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "v4/meshproto.h"
#include "v4/meshlink.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
using B = std::string;
static B var(uint64_t v) { B o; do { uint8_t b = v & 0x7F; v >>= 7; o += (char)(b | (v ? 0x80 : 0)); } while (v); return o; }
static B fv(int f, uint64_t v) { return var((uint64_t)f << 3) + var(v); }
static B ff(int f, uint32_t v) { B o = var(((uint64_t)f << 3) | 5); for (int i = 0; i < 4; i++) o += (char)(v >> (8 * i)); return o; }
static B fb(int f, const B& d) { return var(((uint64_t)f << 3) | 2) + var(d.size()) + d; }
static B framed(const B& pb) { B o; o += (char)0x94; o += (char)0xC3; o += (char)(pb.size() >> 8); o += (char)pb.size(); return o + pb; }

static B written;   // everything the link wrote to the "UART"
static size_t wr(const uint8_t* p, size_t n) { written.append((const char*)p, n); return n; }
static void feed(MeshLink& l, const B& bytes, uint32_t now) { for (unsigned char c : bytes) l.feed(c, now); }
// the last want_config nonce in what was written
static uint32_t lastNonce() {
    uint32_t nonce = 0; for (size_t i = 0; i + 4 < written.size(); i++)
        if ((uint8_t)written[i] == 0x94 && (uint8_t)written[i + 1] == 0xC3 && (uint8_t)written[i + 4] == 0x18) {
            uint64_t r = 0; int s = 0; size_t j = i + 5; while (j < written.size()) { uint8_t b = written[j++]; r |= (uint64_t)(b & 0x7F) << s; if (!(b & 0x80)) break; s += 7; } nonce = (uint32_t)r; }
    return nonce;
}
static int count(const B& needle) { int n = 0; size_t p = 0; while ((p = written.find(needle, p)) != B::npos) { n++; p++; } return n; }
static B textPkt(uint32_t from, uint32_t to, int ch, const B& text, uint32_t id, uint32_t rx = 0) {
    B pk = ff(1, from) + ff(2, to) + fv(3, ch) + fb(4, fv(1, 1) + fb(2, text)) + ff(6, id); if (rx) pk += ff(7, rx);
    return framed(fb(2, pk));
}
static std::vector<MeshEvent> drain(MeshLink& l) { std::vector<MeshEvent> v; MeshEvent e; while (l.popEvent(e)) v.push_back(e); return v; }
static void up(MeshLink& l, uint32_t t) {
    l.tick(t, 0); uint32_t n = lastNonce();
    feed(l, framed(fb(3, fv(1, 0x0A0B0C0D))), t);
    B u5 = fb(1, B("!00000005")) + fb(2, B("Fox truck")) + fb(3, B("FOX"));
    B u6 = fb(1, B("!00000006")) + fb(2, B("Owl")) + fb(3, B("OWL"));
    feed(l, framed(fb(4, fv(1, 5) + fb(2, u5))), t); feed(l, framed(fb(4, fv(1, 6) + fb(2, u6))), t);
    feed(l, framed(fb(10, fv(1, 0) + fb(2, fb(3, B("home"))) + fv(3, 1))), t);
    feed(l, framed(fb(10, fv(1, 1) + fb(2, fb(3, B("group"))) + fv(3, 2))), t);
    feed(l, framed(fv(7, n)), t);
}

static void link_handshake() {
    written.clear(); MeshLink l(wr); l.tick(0, 0);
    CHECK(written.size() >= 32 + 6); CHECK(written.substr(0, 32) == B(32, (char)0xC3));
    CHECK((uint8_t)written[32] == 0x94 && (uint8_t)written[36] == 0x18);
    written.clear(); MeshLink m(wr); up(m, 100);
    CHECK(m.linked()); CHECK(m.myNode() == 0x0A0B0C0D); CHECK(m.nodeCount() == 2); CHECK(m.channelCount() == 2);
    CHECK(!strcmp(m.channelName(1), "group"));
    auto ev = drain(m); CHECK(ev.size() >= 2 && ev[0].kind == MeshEvent::LINK && ev[1].kind == MeshEvent::CHANNELS);
}
static void link_timeout() {
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    size_t before = written.size();
    l.tick(60001, 0);
    CHECK(!l.linked()); auto ev = drain(l); CHECK(!ev.empty() && ev[0].kind == MeshEvent::LINK);
    CHECK(written.size() > before && lastNonce() != 0);
}
static void heartbeat_every_30s() {
    written.clear(); MeshLink l(wr); up(l, 0); feed(l, framed(fb(11, fv(2, 1))), 0);   // keep it alive
    const B hb = B("\x3A", 1); size_t mark = written.size();
    for (uint32_t t = 1000; t < 60000; t += 1000) { if (t % 20000 == 0) feed(l, framed(fb(11, fv(2, 1))), t); l.tick(t, 0); }
    B tail = written.substr(mark); int hbs = 0;
    for (size_t i = 0; i + 4 < tail.size(); i++) if ((uint8_t)tail[i] == 0x94 && (uint8_t)tail[i + 1] == 0xC3 && (uint8_t)tail[i + 4] == 0x3A) hbs++;
    CHECK(hbs == 1);
}
static void link_offline_send_fails() {
    written.clear(); MeshLink l(wr);
    CHECK(!l.sendText(9, 0, mp::BROADCAST, "hi", 0));
    auto ev = drain(l); CHECK(ev.size() == 1 && ev[0].kind == MeshEvent::SENT && ev[0].appId == 9 && ev[0].state == SendState::FAIL);
}
static void send_status_flow() {
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    CHECK(l.sendText(1, 0, mp::BROADCAST, "hello", 10));
    auto ev = drain(l); CHECK(ev.size() == 1 && ev[0].state == SendState::QUEUED);
    // find the packet id that was written: last 0x35 fixed32 in the last frame
    size_t p = written.rfind(B("\x35", 1)); uint32_t id = 0; for (int i = 0; i < 4; i++) id |= (uint32_t)(uint8_t)written[p + 1 + i] << (8 * i);
    feed(l, framed(fb(11, fv(1, 0) + fv(2, 9) + fv(4, id))), 20);
    ev = drain(l); CHECK(ev.size() == 1 && ev[0].appId == 1 && ev[0].state == SendState::OK);
    written.clear();
    CHECK(l.sendText(2, 0, 5, "dm", 30)); drain(l);
    CHECK(written.find(B("\x50\x01", 2)) != B::npos);
    p = written.rfind(B("\x35", 1)); id = 0; for (int i = 0; i < 4; i++) id |= (uint32_t)(uint8_t)written[p + 1 + i] << (8 * i);
    B ack = framed(fb(2, ff(1, 5) + ff(2, 0x0A0B0C0D) + fb(4, fv(1, 5) + fb(2, B("\x18\x00", 2)) + ff(6, id)) + ff(6, 1234)));
    feed(l, ack, 40); ev = drain(l); CHECK(ev.size() == 1 && ev[0].appId == 2 && ev[0].state == SendState::ACKED);
    char big[202]; memset(big, 'a', 201); big[201] = 0;
    CHECK(!l.sendText(3, 0, mp::BROADCAST, big, 50)); ev = drain(l); CHECK(ev.size() == 1 && ev[0].state == SendState::FAIL);
}
static void msg_line_sanitized() {
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    feed(l, textPkt(5, mp::BROADCAST, 1, B("a,b\nc\x01", 6), 11, 1795800000), 10);
    auto ev = drain(l); CHECK(ev.size() == 1 && ev[0].kind == MeshEvent::MSG);
    CHECK(l.msgCount() == 1); const MeshMsg& m = l.msg(0);
    CHECK(!strcmp(m.text, "a,b c ")); CHECK(m.from == 5 && !strcmp(m.fromShort, "FOX")); CHECK(m.channel == 1 && !m.dm); CHECK(m.unixTime == 1795800000u);
    l.tick(15, 777); drain(l);
    feed(l, textPkt(6, 0x0A0B0C0D, 0, B("psst"), 12), 20); drain(l);
    CHECK(l.msg(1).dm); CHECK(l.msg(1).unixTime == 777);   // rxTime 0 → unixNow from the last tick
}
static void unknown_sender_name() {
    written.clear(); MeshLink l(wr); char n[16]; l.nodeName(0xDEADBEEF, n, sizeof n); CHECK(!strcmp(n, "!deadbeef"));
}
static void ring_wraps_at_50() {
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    for (int i = 1; i <= 55; i++) { char t[8]; snprintf(t, sizeof t, "m%d", i); feed(l, textPkt(5, mp::BROADCAST, 0, B(t), 100 + i), i); }
    CHECK(l.msgCount() == 50); CHECK(l.msg(0).seq == 6); CHECK(l.msg(49).seq == 55); CHECK(!strcmp(l.msg(49).text, "m55"));
}
static void position_throttle() {
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    CHECK(l.setPosition(34.0, -116.0, 900, 1795800000, 1000));
    CHECK(!l.setPosition(34.00009, -116.0, 900, 1795800010, 11000));    // ~10 m, 10 s
    CHECK(l.setPosition(34.00054, -116.0, 900, 1795800020, 21000));     // ~60 m
    CHECK(l.setPosition(34.00054, -116.0, 900, 1795800051, 52001));     // 31 s later, same spot
}
static uint32_t lastId() { size_t p = written.rfind(B("\x35", 1)); uint32_t id = 0; for (int i = 0; i < 4; i++) id |= (uint32_t)(uint8_t)written[p + 1 + i] << (8 * i); return id; }
static void pend_broadcast_freed() {   // review #1
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    for (int i = 0; i < 9; i++) { CHECK(l.sendText(10 + i, 0, mp::BROADCAST, "b", 10)); feed(l, framed(fb(11, fv(1, 0) + fv(4, lastId()))), 10); }
    drain(l);
    CHECK(l.sendText(99, 0, 5, "dm", 20)); const uint32_t dmId = lastId(); drain(l);
    for (int i = 0; i < 9; i++) { CHECK(l.sendText(30 + i, 0, mp::BROADCAST, "c", 30)); feed(l, framed(fb(11, fv(1, 0) + fv(4, lastId()))), 30); }
    drain(l);
    B ack = framed(fb(2, ff(1, 5) + ff(2, 0x0A0B0C0D) + fb(4, fv(1, 5) + fb(2, B("\x18\x00", 2)) + ff(6, dmId)) + ff(6, 4321)));
    feed(l, ack, 40); auto ev = drain(l); CHECK(ev.size() == 1 && ev[0].appId == 99 && ev[0].state == SendState::ACKED);
    CHECK(l.sendText(98, 0, 5, "dm2", 50)); drain(l);
    l.tick(200000, 0); ev = drain(l); int fails = 0; for (auto& e : ev) if (e.kind == MeshEvent::SENT) { fails++; CHECK(e.appId == 98); }
    CHECK(fails == 1);
}
static void ring_full_two_msgs_one_pass() {   // review #2
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    for (int i = 1; i <= 50; i++) feed(l, textPkt(5, mp::BROADCAST, 0, B("x"), 500 + i), i);
    drain(l);
    feed(l, textPkt(5, mp::BROADCAST, 0, B("A"), 600), 60); feed(l, textPkt(5, mp::BROADCAST, 0, B("B"), 601), 61);
    auto ev = drain(l); CHECK(ev.size() == 2);
    const MeshMsg* a = l.msgBySeq(ev[0].seq); const MeshMsg* b = l.msgBySeq(ev[1].seq);
    CHECK(a && b && !strcmp(a->text, "A") && !strcmp(b->text, "B"));
    CHECK(l.msgBySeq(1) == nullptr);   // pushed out of the ring
}
static void short_name_sanitized() {   // review #6
    written.clear(); MeshLink l(wr); l.tick(0, 0); uint32_t n = lastNonce();
    B u = fb(1, B("!00000007")) + fb(2, B("x")) + fb(3, B("\nTD,", 4));
    feed(l, framed(fb(4, fv(1, 7) + fb(2, u))), 0); feed(l, framed(fv(7, n)), 0);
    char nm[16]; l.nodeName(7, nm, sizeof nm); CHECK(!strchr(nm, '\n')); CHECK(!strcmp(nm, " TD,"));
}
static void rebooted_relinks() {   // review #7
    written.clear(); MeshLink l(wr); up(l, 0); drain(l); const uint32_t n0 = lastNonce();
    feed(l, framed(fv(8, 1)), 5000);
    CHECK(!l.linked()); auto ev = drain(l); CHECK(!ev.empty() && ev[0].kind == MeshEvent::LINK); CHECK(lastNonce() != n0);
}
static void ids_seeded() {   // review #4
    written.clear(); MeshLink l(wr); l.seedIds(0x12345678); up(l, 0); drain(l);
    CHECK(l.sendText(1, 0, mp::BROADCAST, "x", 0)); CHECK(lastId() == (0x12345678u | 1u));
}
static void link_diagnosis() {   // fw 2.9: what's wrong with the 4 wires, for the OLED and MESHDIAG?
    written.clear();
    { MeshLink l(wr); l.tick(0, 0); l.tick(5000, 0);
      CHECK(l.diag(5000) == MeshLink::Diag::CONNECTING);            // give the node 10 s
      l.tick(11000, 0); CHECK(l.diag(11000) == MeshLink::Diag::NO_DATA);   // nothing at all: wires or serial off
      CHECK(l.rxBytes() == 0 && l.txFrames() >= 1); }
    { MeshLink l(wr); l.tick(0, 0);
      for (int i = 0; i < 200; i++) l.feed((uint8_t)("Hello mesh text\r\n"[i % 17]), 2000);   // TEXTMSG mode or wrong baud
      CHECK(l.diag(12000) == MeshLink::Diag::BAD_DATA); CHECK(l.rxBytes() == 200 && l.framesOk() == 0); }
    { MeshLink l(wr); l.tick(0, 0);
      feed(l, textPkt(5, mp::BROADCAST, 0, B("hi"), 77), 1000);   // frames, but the handshake never finished
      CHECK(l.framesOk() == 1); CHECK(l.diag(12000) == MeshLink::Diag::NO_CONFIG); }
    { MeshLink l(wr); up(l, 0); CHECK(l.diag(20000) == MeshLink::Diag::LINKED);
      l.tick(100000, 0); CHECK(!l.linked());                          // 60 s silent: down, counters start again
      CHECK(l.rxBytes() == 0); l.tick(111000, 0); CHECK(l.diag(111000) == MeshLink::Diag::NO_DATA); }
    CHECK(!strcmp(MeshLink::diagName(MeshLink::Diag::BAD_DATA), "bad-data"));
}

static B posPkt(uint32_t from, uint32_t to, int32_t latI, int32_t lonI, int src) {   // fw 2.11
    B pos = ff(1, (uint32_t)latI) + ff(2, (uint32_t)lonI) + fv(3, 900) + ff(4, 1795800000u) + fv(5, src);
    B pk = ff(1, from) + ff(2, to) + fv(3, 0) + fb(4, fv(1, 3) + fb(2, pos)) + ff(6, 77);
    return framed(fb(2, pk));
}
static void node_gps_fix() {   // fw 2.11: the board's own GPS broadcasts come back to the serial client
    written.clear(); MeshLink l(wr); up(l, 0); drain(l);
    CHECK(!l.nodeFix().valid);
    feed(l, posPkt(0x0A0B0C0D, 0xFFFFFFFF, 341234000, -1165678000, 3), 1000);   // our own push echoed (LOC_EXTERNAL): ignored
    CHECK(!l.nodeFix().valid);
    feed(l, posPkt(0x11111111, 0xFFFFFFFF, 341234000, -1165678000, 2), 1100);   // another node's GPS: not ours
    CHECK(!l.nodeFix().valid);
    feed(l, posPkt(0x0A0B0C0D, 0xFFFFFFFF, 341234000, -1165678000, 1), 1200);   // a fixed (manual) position: not a GPS fix
    CHECK(!l.nodeFix().valid);
    feed(l, posPkt(0x0A0B0C0D, 0xFFFFFFFF, 0, 0, 2), 1250);                     // no fix yet (0,0)
    CHECK(!l.nodeFix().valid);
    feed(l, posPkt(0x0A0B0C0D, 0xFFFFFFFF, 341234000, -1165678000, 2), 1300);   // the board's GPS (LOC_INTERNAL)
    CHECK(l.nodeFix().valid && l.nodeFix().atMs == 1300);
    CHECK(l.nodeFix().lat > 34.1233 && l.nodeFix().lat < 34.1235 && l.nodeFix().lon < -116.5677 && l.nodeFix().lon > -116.5679 && l.nodeFix().alt == 900);
    bool fixEv = false; for (auto& e : drain(l)) fixEv |= e.kind == MeshEvent::FIX; CHECK(fixEv);
}

int main() {
    link_diagnosis(); node_gps_fix();
    link_handshake(); link_timeout(); heartbeat_every_30s(); link_offline_send_fails(); send_status_flow();
    { written.clear(); }
    msg_line_sanitized(); unknown_sender_name(); pend_broadcast_freed(); ring_full_two_msgs_one_pass(); short_name_sanitized(); rebooted_relinks(); ids_seeded(); ring_wraps_at_50(); position_throttle();
    printf("meshlink_test: %s\n", fails ? "FAIL" : "ok"); return fails ? 1 : 0;
}
