// fw 2.16: host tests for core/lora (AES-128, Meshtastic frames on the default key, LoRaWAN uplinks).
#include "../src/core/lora.h"
#include <stdio.h>
#include <string.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }

int main() {
    // FIPS-197 appendix C.1
    const uint8_t key[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    const uint8_t pt[16] = {0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};
    const uint8_t ct[16] = {0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a};
    uint8_t out[16]; Lora::aes128Encrypt(key, pt, out);
    check(memcmp(out, ct, 16) == 0, "aes128 FIPS-197");
    // NIST SP 800-38A F.5.1 CTR-AES128, first block
    const uint8_t k2[16] = {0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c};
    const uint8_t ctr[16] = {0xf0,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa,0xfb,0xfc,0xfd,0xfe,0xff};
    uint8_t b[32] = {0x6b,0xc1,0xbe,0xe2,0x2e,0x40,0x9f,0x96,0xe9,0x3d,0x7e,0x11,0x73,0x93,0x17,0x2a,
                     0xae,0x2d,0x8a,0x57,0x1e,0x03,0xac,0x9c,0x9e,0xb7,0x6f,0xac,0x45,0xaf,0x8e,0x51};
    const uint8_t want[32] = {0x87,0x4d,0x61,0x91,0xb6,0x20,0xe3,0x26,0x1b,0xef,0x68,0x64,0x99,0x0d,0xb6,0xce,
                              0x98,0x06,0xf6,0x6b,0x79,0x70,0xfd,0xff,0x86,0x17,0x18,0x7b,0xb9,0xff,0xfd,0xff};
    Lora::aesCtr(k2, ctr, b, 32);
    check(memcmp(b, want, 32) == 0, "aes ctr SP800-38A (two blocks, counter carry)");

    // A Meshtastic position packet built here: header + Data{portnum 3, payload Position{lat, lon}} on the default key
    uint8_t f[64] = {0};
    const uint32_t from = 0xA1B2C3D4, id = 0x01020304;
    memset(f, 0xFF, 4); memcpy(f + 4, &from, 4); memcpy(f + 8, &id, 4); f[12] = 0x63; f[13] = 0x08;
    int32_t la = 335123400, lo = -1171234500;
    uint8_t pos[10] = {0x0D}; memcpy(pos + 1, &la, 4); pos[5] = 0x15; memcpy(pos + 6, &lo, 4);
    uint8_t data[16] = {0x08, 0x03, 0x12, 10}; memcpy(data + 4, pos, 10);
    memcpy(f + 16, data, 14);
    uint8_t nonce[16] = {0}; memcpy(nonce, &id, 4); memcpy(nonce + 8, &from, 4);
    Lora::aesCtr(Lora::MESH_DEFAULT_KEY, nonce, f + 16, 14);
    Lora::MeshHeard h;
    check(Lora::meshParse(f, 30, h) && h.from == from && h.decoded && h.port == 3 && h.hasPos, "mesh position decodes");
    check(h.lat > 33.51233 && h.lat < 33.51235 && h.lon < -117.12344 && h.lon > -117.12346, "mesh position values");
    char d[80]; Lora::meshDetail(d, sizeof d, h, nullptr);
    check(strncmp(d, "!a1b2c3d4|33.5123|-117.123", 26) == 0 && strlen(d) <= 30, "mesh detail");

    // Node info: User{ id "!a1b2c3d4", long "Camp, Truck", short "CT" } (the comma becomes a space)
    uint8_t user[40]; size_t u = 0;
    user[u++] = 0x0A; user[u++] = 9; memcpy(user + u, "!a1b2c3d4", 9); u += 9;
    user[u++] = 0x12; user[u++] = 11; memcpy(user + u, "Camp, Truck", 11); u += 11;
    user[u++] = 0x1A; user[u++] = 2; memcpy(user + u, "CT", 2); u += 2;
    uint8_t g[80] = {0}; memcpy(g, f, 16);
    uint8_t d2[48] = {0x08, 0x04, 0x12, (uint8_t)u}; memcpy(d2 + 4, user, u);
    memcpy(g + 16, d2, 4 + u);
    Lora::aesCtr(Lora::MESH_DEFAULT_KEY, nonce, g + 16, 4 + u);
    check(Lora::meshParse(g, 16 + 4 + u, h) && h.port == 4 && strcmp(h.shortName, "CT") == 0 && strcmp(h.longName, "Camp  Truck") == 0, "mesh node info");
    Lora::meshDetail(d, sizeof d, h, nullptr);
    check(strcmp(d, "Camp  Truck||") == 0, "mesh named detail");

    // A private channel: bytes that don't read as Data
    uint8_t p[40]; memcpy(p, f, 16); for (int i = 16; i < 40; i++) p[i] = (uint8_t)(i * 37 + 11);
    check(Lora::meshParse(p, 40, h) && !h.decoded && h.from == from, "mesh private still names the node");
    { uint8_t q[30]; memcpy(q, f, 30); q[13] = 0x1F; check(Lora::meshParse(q, 30, h) && !h.decoded, "fw 2.17: another channel hash is private"); }
    { Lora::MeshHeard ln; ln.from = from; strcpy(ln.longName, "Ridge Base"); char e[40]; Lora::meshDetail(e, sizeof e, ln, nullptr);
      check(strncmp(e, "Ridge Base|", 11) == 0, "fw 2.17: long name without a short name"); }
    Lora::meshDetail(d, sizeof d, h, nullptr);
    check(strstr(d, " priv") != nullptr, "private detail");
    check(!Lora::meshParse(f, 10, h), "mesh too short");

    // LoRaWAN unconfirmed data up: MHDR 0x40, DevAddr 26 01 1A 2B (LE 2B 1A 01 26), FCtrl 0, FCnt 7, FPort 1, 2 bytes, MIC
    const uint8_t up[] = {0x40, 0x2B, 0x1A, 0x01, 0x26, 0x00, 0x07, 0x00, 0x01, 0xAA, 0xBB, 0x11, 0x22, 0x33, 0x44};
    uint32_t da = 0; uint16_t fc = 0;
    check(Lora::lorawanUplink(up, sizeof up, da, fc) && da == 0x26011A2B && fc == 7, "lorawan uplink");
    const uint8_t join[] = {0x00, 1,2,3,4,5,6,7,8, 1,2,3,4,5,6,7,8, 1,2, 1,2,3,4};
    check(!Lora::lorawanUplink(join, sizeof join, da, fc), "join request is not an uplink with an address");
    check(!Lora::lorawanUplink(up, 8, da, fc), "lorawan too short");
    uint8_t mac[6]; Lora::lorawanMac(0x26011A2B, mac);
    check(mac[0] == 0x02 && mac[1] == 0x4C && mac[2] == 0x26 && mac[5] == 0x2B, "lorawan mac");

    // MeshCore advert, the one decoded at jcoenen.com: header 0x12 (advert, direct), no path, key 5A0E8656...,
    // then (built here) flags 0x91 (chat, location, name), 50.732761 / 5.684285, "ON4KCHHTV4"
    uint8_t mc[160] = {0x12, 0x00, 0x5A, 0x0E, 0x86, 0x56}; size_t mn = 2 + 32 + 4 + 64;
    mc[mn++] = 0x91; int32_t mla = 50732761, mlo = 5684285; memcpy(mc + mn, &mla, 4); mn += 4; memcpy(mc + mn, &mlo, 4); mn += 4;
    memcpy(mc + mn, "ON4KCHHTV4", 10); mn += 10;
    Lora::McAdvert ad;
    check(Lora::meshcoreAdvert(mc, mn, ad) && ad.id == 0x5A0E8656 && ad.type == 1 && ad.hasPos && strcmp(ad.name, "ON4KCHHTV4") == 0, "meshcore advert");
    check(ad.lat > 50.73275 && ad.lat < 50.73277 && ad.lon > 5.68428 && ad.lon < 5.68429, "meshcore position");
    Lora::meshcoreDetail(d, sizeof d, ad);
    check(strcmp(d, "ON4KCHHTV4|50.7328|5.6843") == 0, "meshcore detail");
    // flood with transport codes and a 2-entry path of 2-byte hashes (path byte 0x42)
    uint8_t mc2[180] = {0x10, 1, 2, 3, 4, 0x42, 9, 9, 9, 9}; memcpy(mc2 + 10, mc + 2, mn - 2);
    check(Lora::meshcoreAdvert(mc2, mn + 8, ad) && ad.id == 0x5A0E8656 && strcmp(ad.name, "ON4KCHHTV4") == 0, "meshcore advert after transport codes and path");
    uint8_t txt[40] = {0x15, 0x00}; check(!Lora::meshcoreAdvert(txt, 40, ad), "meshcore group text is not an advert");
    check(!Lora::meshcoreAdvert(mc, 60, ad), "meshcore advert too short");
    // jamming: 3 loud sweeps in a row; a quiet one resets
    int16_t quiet[8] = {-118, -120, -115, -119, -121, -117, -60, -116}, loud[8] = {-80, -85, -78, -88, -82, -84, -90, -79};
    check(Lora::median(quiet, 8) < -110 && Lora::median(loud, 8) > Lora::JAM_DBM, "band median ignores one strong signal");
    Lora::JamWatch jw;
    {   // fw 2.67 (owner: too many alerts): 5 sweeps over -85 dBm, once until the band is quiet for 3 sweeps
        const int16_t L = Lora::median(loud, 8), Q = Lora::median(quiet, 8);
        for (int i = 0; i < Lora::JAM_LEARN; i++) jw.feed(Q);   // 0.0.10b: the spot's quiet level is learned first
        bool first = false; for (int i = 0; i < 4; i++) first |= jw.feed(L);
        check(!first && jw.feed(L), "jamming after 5 sweeps");
        check(!jw.feed(L), "jamming reported once per run");
        jw.feed(Q); check(jw.streak == 0 && !jw.cleared(), "one quiet sweep resets the count but doesn't end it");
        for (int i = 0; i < 5; i++) jw.feed(L);
        check(jw.on, "still one jam (not reported again)");
        jw.feed(Q); jw.feed(Q); jw.feed(Q); check(jw.cleared() && !jw.on, "over after 3 quiet sweeps");
        Lora::JamWatch near; bool any = false; for (int i = 0; i < 10; i++) any |= near.feed(-88);
        check(!any, "-88 dBm (over the old -90 line) is no longer jamming");
        // 0.0.10b: a camp whose band sits at -68 dBm all day is that spot's normal, not jamming
        Lora::JamWatch camp; bool c = false; for (int i = 0; i < 400; i++) c |= camp.feed(-68 + (i % 3));
        check(!c, "a steady -68 dBm band is learned, never reported");
        Lora::JamWatch boot; bool b = false; for (int i = 0; i < 10; i++) b |= boot.feed(-50);
        check(b, "a very loud band is jamming even while learning");
        Lora::JamWatch rise; for (int i = 0; i < 40; i++) rise.feed(-110); bool r = false; for (int i = 0; i < 6; i++) r |= rise.feed(-80);
        check(r, "quiet spot, then the band 30 dB louder: jamming");
        // 0.0.13b (owner's 8:49 PM log: Detector 1381 "Possible 900 MHz jamming · Whole band at -63 dBm" with its floor
        // having dipped to -71 earlier): the board's own wandering floor is not jamming
        Lora::JamWatch wander; for (int i = 0; i < 40; i++) wander.feed(-71); bool w = false; for (int i = 0; i < 300; i++) w |= wander.feed(-62 - (i % 2));
        check(!w, "a floor wandering 9 dB is not jamming");
    }
    Lora::FpvWatch fw;
    check(!fw.feed(1) && !fw.feed(8) && fw.feed(9), "fpv after 2 busy sweeps");
    check(!fw.feed(2) && fw.streak == 0, "fpv resets on a quiet sweep");

    // fw 2.35: what the detector sends reads back the same (as any Meshtastic radio would read it)
    {
        uint8_t fr[256]; Lora::MeshHeard h;
        size_t n = Lora::meshBuildText(fr, sizeof fr, 0x1234ABCD, 0xFFFFFFFF, 77, "Hi, camp at 5");
        check(n > 16 && Lora::meshParse(fr, n, h) && h.decoded && h.port == 1 && h.from == 0x1234ABCD && h.to == 0xFFFFFFFF && h.id == 77
              && strcmp(h.text, "Hi, camp at 5") == 0, "fw 2.35: a text round trip");
        check(fr[12] == 0x63 && fr[13] == 0x08, "fw 2.35: hop limit 3, LongFast hash");
        n = Lora::meshBuildText(fr, sizeof fr, 1, 0x0BADF00D, 78, "dm");
        check(Lora::meshParse(fr, n, h) && h.to == 0x0BADF00D && strcmp(h.text, "dm") == 0, "fw 2.35: a text to one node");
        n = Lora::meshBuildNodeInfo(fr, sizeof fr, 0x1234ABCD, 79, "Mike's Detector", "MIKE");
        check(n > 16 && Lora::meshParse(fr, n, h) && h.port == 4 && strcmp(h.longName, "Mike's Detector") == 0 && strcmp(h.shortName, "MIKE") == 0,
              "fw 2.35: the name tag round trip");
        char big[400]; memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = 0;
        n = Lora::meshBuildText(fr, sizeof fr, 1, 2, 3, big);
        check(n > 0 && n <= 255 && Lora::meshParse(fr, n, h) && strlen(h.text) == Lora::MESH_MAX_TEXT - 1, "fw 2.35: long text cut to fit");
        check(Lora::meshBuildText(fr, sizeof fr, 1, 2, 3, "") == 0, "fw 2.35: empty text is not sent");
    }
    // fw 2.42: AES-256 (FIPS-197 C.3), channel keys and hashes, a private channel, positions
    {
        uint8_t k32[32]; for (int i = 0; i < 32; i++) k32[i] = (uint8_t)i;
        const uint8_t c3[16] = {0x8e,0xa2,0xb7,0xca,0x51,0x67,0x45,0xbf,0xea,0xfc,0x49,0x90,0x4b,0x49,0x60,0x89};
        uint8_t o[16]; Lora::aes256Encrypt(k32, pt, o);
        check(memcmp(o, c3, 16) == 0, "fw 2.42: aes256 FIPS-197 C.3");
        // NIST SP 800-38A F.5.5 CTR-AES256, first block
        const uint8_t k5[32] = {0x60,0x3d,0xeb,0x10,0x15,0xca,0x71,0xbe,0x2b,0x73,0xae,0xf0,0x85,0x7d,0x77,0x81,
                                0x1f,0x35,0x2c,0x07,0x3b,0x61,0x08,0xd7,0x2d,0x98,0x10,0xa3,0x09,0x14,0xdf,0xf4};
        uint8_t bb[16] = {0x6b,0xc1,0xbe,0xe2,0x2e,0x40,0x9f,0x96,0xe9,0x3d,0x7e,0x11,0x73,0x93,0x17,0x2a};
        const uint8_t w5[16] = {0x60,0x1e,0xc3,0x13,0x77,0x57,0x89,0xa5,0xb7,0xa7,0xf5,0x04,0xbb,0xf3,0xd2,0x28};
        Lora::aesCtrN(k5, 32, ctr, bb, 16);
        check(memcmp(bb, w5, 16) == 0, "fw 2.42: aes256 ctr SP800-38A F.5.5");
        Lora::MeshKey mk; const uint8_t one = 1;
        check(Lora::meshKey("LongFast", &one, 1, mk) && mk.hash == 0x08 && memcmp(mk.key, Lora::MESH_DEFAULT_KEY, 16) == 0, "fw 2.42: LongFast hash 0x08");
        check(!Lora::meshKey("", &one, 1, mk) && !Lora::meshKey("Trail", k32, 7, mk) && !Lora::meshKey("Twelve chars", &one, 1, mk), "fw 2.42: bad channel refused");
        check(Lora::meshKey("Trail", k32, 32, mk) && mk.len == 32, "fw 2.42: AES-256 channel");
        uint8_t fr[256]; Lora::MeshHeard h;
        size_t n = Lora::meshBuildText(fr, sizeof fr, 0x1234ABCD, 0xFFFFFFFF, 90, "private hi", &mk);
        check(n > 16 && fr[13] == mk.hash, "fw 2.42: private channel hash in the header");
        check(Lora::meshParse(fr, n, h) && !h.decoded, "fw 2.42: unreadable without the key");
        check(Lora::meshParse(fr, n, h, &mk) && h.decoded && h.channel == 1 && strcmp(h.text, "private hi") == 0, "fw 2.42: read with the key");
        Lora::MeshKey m16; check(Lora::meshKey("Camp", k32, 16, m16), "fw 2.42: AES-128 channel");
        n = Lora::meshBuildPosition(fr, sizeof fr, 7, 0xFFFFFFFF, 91, 34.1234567, -116.7654321, 1200, 1795800000, &m16);
        check(n > 16 && Lora::meshParse(fr, n, h, &m16) && h.port == 3 && h.hasPos && h.channel == 1 && h.hasAlt && h.altM == 1200
              && h.lat > 34.12345 && h.lat < 34.12346 && h.lon < -116.76543 && h.lon > -116.76544, "fw 2.42: position on a private channel");
        n = Lora::meshBuildPosition(fr, sizeof fr, 7, 0xFFFFFFFF, 92, -33.5, 151.25, -12, 0);
        check(n > 16 && Lora::meshParse(fr, n, h) && h.channel == 0 && h.hasPos && h.altM == -12 && h.lat < -33.49, "fw 2.42: public position, negative altitude");
        check(Lora::meshBuildPosition(fr, sizeof fr, 7, 1, 2, 0, 0, 0, 0) == 0 && Lora::meshBuildPosition(fr, sizeof fr, 7, 1, 2, 91, 0, 0, 0) == 0, "fw 2.42: no 0,0 or bad positions");
        n = Lora::meshBuildNodeInfo(fr, sizeof fr, 5, 93, "Camp", "CMP", &mk);
        check(Lora::meshParse(fr, n, h, &mk) && h.channel == 1 && strcmp(h.shortName, "CMP") == 0, "fw 2.42: name tag on the private channel");
    }
    {   // fw 2.71: the band graph line
        int16_t pk[3] = {-112, -64, -200}; char ln[64];
        check(Lora::sweepLine(ln, sizeof ln, 902, pk, 3) > 0 && strcmp(ln, "TDD1,sweep900,902,-112,-64,-127") == 0, "fw 2.71: sweep line");
        check(Lora::sweepLine(ln, 20, 902, pk, 3) == 0 && ln[0] == 0, "fw 2.71: sweep line too long is dropped");
        int16_t full[26]; for (int i = 0; i < 26; i++) full[i] = -120; char big[200];
        check(Lora::sweepLine(big, sizeof big, 902, full, 26) > 0, "fw 2.71: 26 slots fit in 200");
    }
    {   // fw 2.81 (owner: built-in Meshtastic): presets, receipts, replies, reactions, waypoints, traceroute, telemetry
        Lora::MeshKey lf; check(Lora::meshDefaultKey("LongFast", lf) && lf.hash == 0x08, "fw 2.81: LongFast default channel hash 0x08");
        Lora::MeshKey mf; check(Lora::meshDefaultKey("MediumFast", mf) && mf.hash != 0x08, "fw 2.81: another preset, another hash");
        uint8_t fr[256]; Lora::MeshHeard h; Lora::TxOpt o; o.wantAck = true; o.replyId = 0xA1B2C3D4; o.emoji = 1;
        size_t n = Lora::meshBuildTextOpt(fr, sizeof fr, 0x11, 0x22, 500, "\xF0\x9F\x91\x8D", nullptr, o);
        check(n > 16 && Lora::meshParse(fr, n, h) && h.decoded && h.port == 1 && h.wantAck && h.replyId == 0xA1B2C3D4 && h.emoji == 1
              && h.hops() == 0 && h.hopStart == 3, "fw 2.81: a reaction with reply id and ack request");
        n = Lora::meshBuildAck(fr, sizeof fr, 0x22, 0x11, 501, 500, nullptr);
        check(n > 16 && Lora::meshParse(fr, n, h) && h.port == 5 && h.routing && h.routeError == 0 && h.requestId == 500 && h.to == 0x11 && !h.wantAck,
              "fw 2.81: a receipt opens as delivered for packet 500");
        n = Lora::meshBuildWaypoint(fr, sizeof fr, 0x11, 0xFFFFFFFF, 502, 77, 34.25, -116.5, 1800000000u, "Camp, north", "Water|here", nullptr);
        check(n > 16 && Lora::meshParse(fr, n, h) && h.port == 8 && h.hasWpt && h.wptId == 77 && h.wptLat > 34.249 && h.wptLon < -116.49
              && h.wptExpire == 1800000000u && strcmp(h.wptName, "Camp  north") == 0 && strcmp(h.wptDesc, "Water here") == 0,
              "fw 2.81: waypoint round trip, commas and bars made safe");
        check(Lora::meshBuildWaypoint(fr, sizeof fr, 1, 2, 3, 0, 1, 1, 0, "x", "", nullptr) == 0, "fw 2.81: waypoint needs an id");
        n = Lora::meshBuildTraceroute(fr, sizeof fr, 0x11, 0x33, 503, nullptr);
        check(n > 16 && Lora::meshParse(fr, n, h) && h.port == 70 && h.wantResponse && h.routeN == 0, "fw 2.81: traceroute request");
        check(Lora::meshBuildTraceroute(fr, sizeof fr, 1, 0xFFFFFFFF, 2, nullptr) == 0, "fw 2.81: no traceroute to everyone");
        // a traceroute answer: route packed (2 hops), route_back unpacked (1)
        uint8_t rd[] = {0x0A, 0x08, 0x44,0x33,0x22,0x11, 0x88,0x77,0x66,0x55, 0x1D, 0x01,0x00,0x00,0x00};
        Lora::TxOpt ro; ro.requestId = 503;
        n = Lora::meshFrame(fr, sizeof fr, 0x33, 0x11, 504, 70, rd, sizeof rd, nullptr, ro);
        check(n > 16 && Lora::meshParse(fr, n, h) && h.routeN == 2 && h.route[0] == 0x11223344 && h.route[1] == 0x55667788 && h.backN == 1
              && h.back[0] == 1 && h.requestId == 503, "fw 2.81: traceroute answer's path");
        // fw 2.82 (full node): answers and timed sends
        { const uint32_t hops[2] = {0x11223344, 0x55667788};
          n = Lora::meshBuildRouteReply(fr, sizeof fr, 0x33, 0x11, 505, 503, hops, 2, nullptr);
          check(n > 16 && Lora::meshParse(fr, n, h) && h.port == 70 && h.routeN == 2 && h.route[1] == 0x55667788 && h.requestId == 503 && h.to == 0x11 && !h.wantResponse,
                "fw 2.82: traceroute answer with the path heard");
          n = Lora::meshBuildTelemetry(fr, sizeof fr, 0x33, 506, 87, 4.05f, nullptr);
          check(n > 16 && Lora::meshParse(fr, n, h) && h.port == 67 && h.hasDev && h.battery == 87 && h.voltage > 4.04f && h.voltage < 4.06f && h.to == 0xFFFFFFFF,
                "fw 2.82: battery reading round trip");
          n = Lora::meshBuildNodeInfo(fr, sizeof fr, 0x33, 507, "Dash", "DD", nullptr, nullptr, 0x11, 77);
          check(n > 16 && Lora::meshParse(fr, n, h) && h.port == 4 && h.to == 0x11 && h.requestId == 77, "fw 2.82: name answer goes to the asker"); }
        // telemetry: battery 87%, 4.05 V; 21.5 C, 40%, 1013 hPa
        uint8_t tm[40]; size_t t = 0; float x;
        tm[t++] = 0x12; tm[t++] = 7; tm[t++] = 0x08; tm[t++] = 87; tm[t++] = 0x15; x = 4.05f; memcpy(tm + t, &x, 4); t += 4;
        tm[t++] = 0x1A; tm[t++] = 15; tm[t++] = 0x0D; x = 21.5f; memcpy(tm + t, &x, 4); t += 4; tm[t++] = 0x15; x = 40; memcpy(tm + t, &x, 4); t += 4;
        tm[t++] = 0x1D; x = 1013; memcpy(tm + t, &x, 4); t += 4;
        n = Lora::meshFrame(fr, sizeof fr, 0x44, 0xFFFFFFFF, 505, 67, tm, t, nullptr, Lora::TxOpt());
        check(n > 16 && Lora::meshParse(fr, n, h) && h.hasDev && h.battery == 87 && h.voltage > 4.04f && h.hasEnv && h.hasTemp && h.tempC == 21.5f
              && h.hasHum && h.humidity == 40 && h.hasPress && h.pressure == 1013, "fw 2.81: telemetry");
        // eight channels: the right index, and a hash clash tries the next key
        Lora::MeshKey keys[3]; keys[0] = lf;
        const uint8_t k1[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16}; Lora::meshKey("Team", k1, 16, keys[1]);
        const uint8_t k2[32] = {9}; Lora::meshKey("Ops", k2, 32, keys[2]);
        n = Lora::meshBuildText(fr, sizeof fr, 0x55, 0xFFFFFFFF, 506, "ops here", &keys[2]);
        check(n > 16 && Lora::meshParseKeys(fr, n, h, keys, 3) && h.decoded && h.channel == 2 && strcmp(h.text, "ops here") == 0, "fw 2.81: channel index 2");
        Lora::MeshKey clash[2] = {keys[2], keys[2]}; clash[0].key[0] ^= 0xFF;   // same hash, wrong key first
        check(Lora::meshParseKeys(fr, n, h, clash, 2) && h.decoded && h.channel == 1, "fw 2.81: a hash clash tries the next key");
        check(Lora::meshParseKeys(fr, n, h, keys, 2) && !h.decoded && h.from == 0x55, "fw 2.81: no key: heard, not read");
        // hops: hop start 3, limit 1 = 2 hops
        n = Lora::meshBuildText(fr, sizeof fr, 0x66, 0xFFFFFFFF, 507, "far", nullptr); fr[12] = (uint8_t)(1 | (3 << 5));
        check(Lora::meshParse(fr, n, h) && h.hops() == 2 && !h.wantAck, "fw 2.81: hops travelled");
        fr[12] = 2; check(Lora::meshParse(fr, n, h) && h.hops() == -1, "fw 2.81: no hop start: unknown");
        check(Lora::meshBuildTextOpt(fr, 20, 1, 2, 3, "too small", nullptr, o) == 0, "fw 2.81: a frame that doesn't fit is 0");
    }
    {   // fw 3.01: Meshtastic's ok_to_mqtt (Data field 9, bit 0); absent means no
        const uint8_t ok[] = { 0x08, 0x01, 0x12, 0x02, 'h', 'i', 0x48, 0x01 };
        const uint8_t no[] = { 0x08, 0x01, 0x12, 0x02, 'h', 'i', 0x48, 0x00 };
        const uint8_t none[] = { 0x08, 0x01, 0x12, 0x02, 'h', 'i' };
        Lora::MeshHeard a, b, c;
        check(Lora::parseData(ok, sizeof ok, a) && a.okMqtt, "fw 3.01: ok_to_mqtt set");
        check(Lora::parseData(no, sizeof no, b) && !b.okMqtt, "fw 3.01: ok_to_mqtt clear");
        check(Lora::parseData(none, sizeof none, c) && !c.okMqtt, "fw 3.01: no bitfield: not allowed");
    }
    printf("lora tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
