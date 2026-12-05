#include "../src/core/fleetlora.h"
#include "../src/core/sha256.h"
#include <cstdio>
#include <cstring>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
    // HMAC-SHA-256 with a 16-byte key, against an independent answer (Python's hmac: key = 16 x 0x0b, "Hi There")
    uint8_t k16[16]; memset(k16, 0x0b, 16); uint8_t t[32];
    FleetLora::hmac(k16, (const uint8_t*)"Hi There", 8, t);
    const uint8_t want[4] = {0x49, 0x2c, 0xe0, 0x20};   // first bytes of HMAC-SHA256(0b x16, "Hi There"), from Python hmac
    CHECK(memcmp(t, want, 4) == 0);
    uint8_t fleet[16]; for (int i = 0; i < 16; i++) fleet[i] = (uint8_t)(i * 7 + 1);
    FleetLora::Keys k; FleetLora::derive(fleet, k);
    CHECK(memcmp(k.enc, k.mac, 16) != 0 && memcmp(k.enc, fleet, 16) != 0 && memcmp(k.chan, k.enc, 16) != 0);
    // seal / open, with a position kept inside the encryption
    FleetLora::Event e; e.kind = 29; e.rssi = -61; e.hasPos = true; e.lat5 = 3405220; e.lon5 = -11824370; strcpy(e.detail, "Camp watch");
    uint8_t body[64], msg[128]; size_t bn = FleetLora::putEvent(e, body, sizeof body);
    size_t n = FleetLora::seal(k, FleetLora::EVENT, 0xA1B2C3D4, 7, body, bn, msg, sizeof msg);
    CHECK(n == FleetLora::HEAD + bn + FleetLora::TAG);
    bool plain = false; for (size_t i = 0; i + 4 <= n; i++) if (memcmp(msg + i, &e.lat5, 4) == 0) plain = true;
    CHECK(!plain);   // the position isn't readable on the air
    FleetLora::Replay rp; uint8_t type; uint32_t from, ctr; uint8_t out[64]; size_t on = 0;
    CHECK(FleetLora::open(k, msg, n, type, from, ctr, out, on, rp));
    FleetLora::Event g; CHECK(FleetLora::getEvent(out, on, g));
    CHECK(type == FleetLora::EVENT && from == 0xA1B2C3D4 && ctr == 7 && g.kind == 29 && g.rssi == -61 && g.hasPos && g.lat5 == 3405220 && g.lon5 == -11824370 && strcmp(g.detail, "Camp watch") == 0);
    CHECK(!FleetLora::open(k, msg, n, type, from, ctr, out, on, rp));   // replayed: refused
    msg[12] ^= 1; FleetLora::Replay rp2; CHECK(!FleetLora::open(k, msg, n, type, from, ctr, out, on, rp2)); msg[12] ^= 1;   // tampered
    uint8_t other[16]; memset(other, 9, 16); FleetLora::Keys k2; FleetLora::derive(other, k2); FleetLora::Replay rp3;
    CHECK(!FleetLora::open(k2, msg, n, type, from, ctr, out, on, rp3));   // another fleet can't read or forge it
    // a newer counter passes; an older one doesn't
    size_t n2 = FleetLora::seal(k, FleetLora::EVENT, 0xA1B2C3D4, 9, body, bn, msg, sizeof msg); CHECK(FleetLora::open(k, msg, n2, type, from, ctr, out, on, rp));
    size_t n3 = FleetLora::seal(k, FleetLora::EVENT, 0xA1B2C3D4, 8, body, bn, msg, sizeof msg); CHECK(!FleetLora::open(k, msg, n3, type, from, ctr, out, on, rp));
    {   // 0.0.3b (Gemini 3 + 4): the receipt in the status tail, read by older-format readers without it
        FleetLora::Status a; a.batt = 50; a.hasAck = true; a.ackFrom = 0x11111111; a.ackCtr = 4242; uint8_t ab[32]; size_t an = FleetLora::putStatus(a, ab, sizeof ab);
        FleetLora::Status a2; CHECK(an == 15 && FleetLora::getStatus(ab, an, a2) && a2.hasAck && a2.ackFrom == 0x11111111 && a2.ackCtr == 4242 && a2.batt == 50);
        FleetLora::Status b; b.batt = 9; uint8_t bb[32]; size_t bn2 = FleetLora::putStatus(b, bb, sizeof bb);
        FleetLora::Status b2; CHECK(bn2 == 7 && FleetLora::getStatus(bb, bn2, b2) && !b2.hasAck);
        CHECK(FleetLora::getStatus(ab, 7, b2) && !b2.hasAck);   // a receipt cut short isn't read
        FleetLora::CmdRetry r; uint8_t cb2[4] = {6, 1, 2, 3};
        CHECK(!r.add(cb2, 4, 0, 1, 0));   // "all" isn't retried
        CHECK(r.add(cb2, 4, 0xAABBCCDD, 100, 1000));
        CHECK(r.due(1000) == -1 && r.due(11000) == 0 && r.s[0].tries == 1 && r.due(11000) == -1);
        r.s[0].ctr = 105;   // sent again with a new counter
        CHECK(!r.acked(0xAABBCCDD, 0x22222222, 105, 0x11111111));   // a receipt for someone else
        CHECK(!r.acked(0xAABBCCDD, 0x11111111, 104, 0x11111111));   // the older counter
        CHECK(r.acked(0xAABBCCDD, 0x11111111, 105, 0x11111111) && r.due(99999) == -1);
        CHECK(r.add(cb2, 4, 0xAABBCCDD, 200, 0)); CHECK(r.due(10000) == 0 && r.due(20000) == 0 && r.due(30000) == -1 && !r.s[0].used);   // two more tries, then given up
    }
    {   // 0.0.4b: numbered sync chunks, and asking again for the missing ones
        FleetLora::KnownDev kd[2]; for (int i = 0; i < 6; i++) { kd[0].mac[i] = (uint8_t)i; kd[1].mac[i] = (uint8_t)(i + 10); } kd[0].kind = 3; kd[1].kind = 4;
        uint8_t sb2[64]; const size_t sn2 = FleetLora::putSync2(7, 1, 2, kd, 2, sb2, sizeof sb2);
        uint8_t id, idx, tot; FleetLora::KnownDev got[24];
        CHECK(sn2 == 3 + 1 + 14 && FleetLora::getSync2(sb2, sn2, id, idx, tot, got, 24) == 2 && id == 7 && idx == 1 && tot == 2 && got[1].kind == 4 && got[1].mac[5] == 15);
        CHECK(FleetLora::putSync2(7, 2, 2, kd, 2, sb2, sizeof sb2) == 0 && FleetLora::putSync2(7, 0, 9, kd, 2, sb2, sizeof sb2) == 0);
        FleetLora::SyncRx rx; rx.note(0xABC, 7, 1, 2, 1000);
        CHECK(rx.missing(1000 + FleetLora::SyncRx::QUIET - 1) == -1);
        const int m = rx.missing(1000 + FleetLora::SyncRx::QUIET); CHECK(m >= 0 && rx.want(m) == 1 && rx.s[m].from == 0xABC);
        rx.note(0xABC, 7, 0, 2, 30000); CHECK(rx.missing(99999) == -1);   // complete: nothing more to ask
        rx.note(0xDEF, 1, 0, 3, 0); CHECK(rx.missing(20000) >= 0 && rx.missing(40000) >= 0 && rx.missing(60000) == -1);   // asked twice, then let go
        rx.note(0x111, 1, 0, 2, 0); rx.note(0x111, 2, 0, 1, 100); CHECK(rx.missing(99999) == -1);   // a new sync replaces the old one (and is complete)
        FleetLora::Command ask; ask.cmd = FleetLora::SYNC_ASK; ask.target = 0xABC; ask.key = 7; ask.val = 1; uint8_t ab2[8];
        const size_t an2 = FleetLora::putCmd(ask, ab2, sizeof ab2); FleetLora::Command ask2;
        CHECK(an2 == 8 && FleetLora::getCmd(ab2, an2, ask2) && ask2.cmd == FleetLora::SYNC_ASK && ask2.key == 7 && ask2.val == 1);
        FleetLora::Command plain, p2; plain.cmd = FleetLora::SYNC_ASK; plain.target = 1; CHECK(FleetLora::putCmd(plain, ab2, sizeof ab2) == 5 && FleetLora::getCmd(ab2, 5, p2) && p2.val == 0);
        ab2[6] = 0; ab2[7] = 1; ab2[0] = FleetLora::SYNC_ASK; CHECK(!FleetLora::getCmd(ab2, 8, ask2));   // a bitmap beyond 8 chunks: refused
    }
    // commands and status
    FleetLora::Command c; c.cmd = FleetLora::SENTRY_ON; c.target = 0x11223344; uint8_t cb[8]; size_t cn = FleetLora::putCmd(c, cb, sizeof cb);
    FleetLora::Command c2; CHECK(FleetLora::getCmd(cb, cn, c2) && c2.cmd == FleetLora::SENTRY_ON && c2.target == 0x11223344);
    cb[0] = 99; CHECK(!FleetLora::getCmd(cb, cn, c2));
    FleetLora::Status s; s.batt = 87; s.sentry = true; s.camp = false; s.upMin = 300; uint8_t sb[16]; size_t sn = FleetLora::putStatus(s, sb, sizeof sb);
    FleetLora::Status s2; CHECK(FleetLora::getStatus(sb, sn, s2) && s2.batt == 87 && s2.sentry && !s2.camp && !s2.hasPos && s2.upMin == 300);
    // fw 2.96: health tail, SET, passes, sync, SOS, device hash, event with a device
    s.hasTemp = true; s.tempC = -5; s.relay = true; s.trip = false; s.campRssi = -72; s.hasPos = true; s.lat5 = 3912345; s.lon5 = -12054321;
    sn = FleetLora::putStatus(s, sb, sizeof sb); CHECK(sn == 15);
    CHECK(FleetLora::getStatus(sb, sn, s2) && s2.hasTemp && s2.tempC == -5 && s2.relay && !s2.trip && s2.campRssi == -72 && s2.lat5 == 3912345);
    { uint8_t old[4] = { 50, 1, 10, 0 }; FleetLora::Status o; CHECK(FleetLora::getStatus(old, 4, o) && !o.hasTemp && o.batt == 50); }   // a fw 2.94 sender
    FleetLora::Command st; st.cmd = FleetLora::SET; st.target = 0; st.key = FleetLora::K_CAMP_RSSI; st.val = -65; cn = FleetLora::putCmd(st, cb, sizeof cb);
    CHECK(cn == 8 && FleetLora::getCmd(cb, cn, c2) && c2.key == FleetLora::K_CAMP_RSSI && c2.val == -65);
    st.val = -20; cn = FleetLora::putCmd(st, cb, sizeof cb); CHECK(!FleetLora::getCmd(cb, cn, c2));   // out of range: refused
    st.key = 99; st.val = 1; cn = FleetLora::putCmd(st, cb, sizeof cb); CHECK(!FleetLora::getCmd(cb, cn, c2));   // unknown setting
    c.cmd = FleetLora::SYNC_ASK; cn = FleetLora::putCmd(c, cb, sizeof cb); CHECK(cn == 5 && FleetLora::getCmd(cb, cn, c2) && c2.cmd == FleetLora::SYNC_ASK);
    FleetLora::Pass ps[3]; for (int i = 0; i < 3; i++) { ps[i].dev = 0x10203040u + i; ps[i].rssi = (int8_t)(-60 - i); ps[i].kind = (uint8_t)(i + 1); ps[i].ago = (uint8_t)(i * 10); }
    uint8_t pb[100]; size_t pn = FleetLora::putPass(ps, 3, pb, sizeof pb); CHECK(pn == 22);
    FleetLora::Pass pr[FleetLora::PASS_MAX]; CHECK(FleetLora::getPass(pb, pn, pr, FleetLora::PASS_MAX) == 3 && pr[2].dev == 0x10203042u && pr[2].rssi == -62 && pr[2].ago == 20);
    CHECK(FleetLora::getPass(pb, pn - 1, pr, FleetLora::PASS_MAX) == -1);
    FleetLora::KnownDev kd[2]; for (int i = 0; i < 6; i++) { kd[0].mac[i] = (uint8_t)i; kd[1].mac[i] = (uint8_t)(0xF0 + i); } kd[0].kind = 3; kd[1].kind = 7;
    uint8_t yb[200]; size_t yn = FleetLora::putSync(kd, 2, yb, sizeof yb); FleetLora::KnownDev kr[FleetLora::SYNC_MAX];
    CHECK(yn == 15 && FleetLora::getSync(yb, yn, kr, FleetLora::SYNC_MAX) == 2 && kr[1].mac[5] == 0xF5 && kr[1].kind == 7);
    FleetLora::KnownDev many[FleetLora::SYNC_MAX]; CHECK(FleetLora::putSync(many, FleetLora::SYNC_MAX, yb, sizeof yb) == 169);   // fits MAX_BODY
    FleetLora::Sos so; so.lat5 = 3912345; so.lon5 = -12054321; snprintf(so.text, sizeof so.text, "Stuck, ok, need tow");
    uint8_t ob[200]; size_t on2 = FleetLora::putSos(so, ob, sizeof ob); FleetLora::Sos so2;
    CHECK(on2 && FleetLora::getSos(ob, on2, so2) && so2.lat5 == 3912345 && strcmp(so2.text, "Stuck  ok  need tow") == 0);   // commas never reach a line
    uint8_t mac[6] = { 1, 2, 3, 4, 5, 6 }; const uint32_t dh = FleetLora::devHash(k, mac); CHECK(dh == FleetLora::devHash(k, mac) && dh != FleetLora::devHash(k2, mac));
    printf("fleetlora devHash 01:02:..:06 = %08x\n", dh);
    FleetLora::Event ed; ed.kind = 4; ed.rssi = -70; ed.hasDev = true; ed.dev = dh; snprintf(ed.detail, sizeof ed.detail, "AirTag"); uint8_t eb[64]; size_t en = FleetLora::putEvent(ed, eb, sizeof eb);
    FleetLora::Event eg; CHECK(FleetLora::getEvent(eb, en, eg) && eg.hasDev && eg.dev == dh && !eg.hasPos && strcmp(eg.detail, "AirTag") == 0);
    // junk never crashes (ASan/UBSan)
    for (int len = 0; len < 100; len++) { uint8_t j[100]; for (int i = 0; i < 100; i++) j[i] = (uint8_t)(i * 31 + len); FleetLora::Replay r; size_t x = 0;
        FleetLora::open(k, j, len, type, from, ctr, out, x, r); FleetLora::getEvent(j, len, g); FleetLora::getStatus(j, len, s2); FleetLora::getCmd(j, len, c2);
        FleetLora::getPass(j, len, pr, FleetLora::PASS_MAX); FleetLora::getSync(j, len, kr, FleetLora::SYNC_MAX); FleetLora::getSos(j, len, so2); }
    // fw 3.02 (blind review M1): 40 senders, the least recently heard replaced, a phone id kept while others can go
    { FleetLora::Replay r; for (uint32_t i = 1; i <= 20; i++) r.note(i, 5); CHECK(!r.fresh(20, 5) && r.fresh(20, 6) && !r.fresh(1, 5)); }
    { FleetLora::Replay r; r.note(0x7FF00001u, 1700000000u); r.note(1, 100);
      for (uint32_t i = 2; i <= 60; i++) { r.note(i, 5); r.note(1, 100 + i); }   // sender 1 keeps being heard
      CHECK(!r.fresh(0x7FF00001u, 1700000000u) && !r.fresh(1, 150) && r.fresh(2, 1)); }
    // fw 3.02 (L1): a frame sealed by someone other than the outer sender is refused before its counter is noted
    { FleetLora::Replay r; uint8_t fr[64]; const uint8_t bd[5] = {1, 0, 0, 0, 0}; const size_t fn2 = FleetLora::seal(k, FleetLora::CMD, 7, 900, bd, 5, fr, sizeof fr);
      size_t x = 0; CHECK(fn2 && !FleetLora::open(k, fr, fn2, type, from, ctr, out, x, r, 8) && FleetLora::open(k, fr, fn2, type, from, ctr, out, x, r, 7)); }
    if (fails) return 1;
    printf("fleetlora: all pass\n"); return 0;
}
