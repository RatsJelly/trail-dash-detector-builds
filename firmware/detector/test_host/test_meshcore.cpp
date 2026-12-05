// fw 3.02: MeshCore codec against FIPS-197, published MeshCore sample packets (meshcore-decoder README: a Public channel
// text and a signed advert from a real repeater) and round trips between two of our own nodes.
#include "../src/core/meshcore.h"
#include "../src/core/ed25519.h"
#include "../src/core/sha256.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static size_t hex(const char* h, uint8_t* o) { size_t n = strlen(h) / 2; for (size_t i = 0; i < n; i++) { unsigned v; sscanf(h + 2 * i, "%2x", &v); o[i] = (uint8_t)v; } return n; }
using namespace MeshCore;
int main() {
    // AES-128 inverse (FIPS-197 C.1)
    uint8_t k[16], pt[16], ct[16], out[16];
    hex("000102030405060708090a0b0c0d0e0f", k); hex("00112233445566778899aabbccddeeff", pt); hex("69c4e0d86a7b0430d8cdb78070b4c55a", ct);
    aes128Decrypt(k, ct, out); check(memcmp(out, pt, 16) == 0, "AES-128 decrypt FIPS-197");
    // HMAC-SHA256 RFC 4231 case 2
    uint8_t mac[32], want[64];
    hmacSha256((const uint8_t*)"Jefe", 4, (const uint8_t*)"what do ya want for nothing?", 28, mac);
    hex("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", want); check(memcmp(mac, want, 32) == 0, "HMAC-SHA256 RFC 4231 #2");

    // channels
    Channel pub; channelPublic(pub); check(pub.hash == 0x11, "Public channel hash 0x11");
    Channel tag; channelHashtag(tag, "#hackerspacenijmegen"); hex("f7eaefaa8f8098f31e7ff589c54f88a6", want);
    check(memcmp(tag.secret, want, 16) == 0, "hashtag channel key");

    // published Public channel packet
    uint8_t f[256]; size_t n = hex("150011C3C1354D619BAE9590E4D177DB7EEAF982F5BDCF78005D75157D9535FA90178F785D", f);
    Packet p; check(parse(f, n, p), "parse sample GRP_TXT");
    check(p.route == R_FLOOD && p.type == T_GRP_TXT && p.count == 0, "sample header");
    uint32_t ts = 0; char text[200];
    check(openGroup(p, pub, ts, text, sizeof text), "decrypt sample with Public key");
    printf("  sample text: ts %u \"%s\"\n", (unsigned)ts, text);
    check(!openGroup(p, tag, ts, text, sizeof text), "wrong channel rejects");
    f[n - 1] ^= 1; parse(f, n, p); check(!openGroup(p, pub, ts, text, sizeof text), "tampered sample rejects");

    // published repeater advert (WW7STR/PugetMesh Cougar): signature must verify
    n = hex("11007E7662676F7F0850A8A355BAAFBFC1EB7B4174C340442D7D7161C9474A2C94006CE7CF682E58408DD8FCC51906ECA98EBF94A037886BDADE7ECD"
            "09FD92B839491DF3809C9454F5286D1D3370AC31A34593D569E9A042A3B41FD331DFFB7E18599CE1E60992A076D50238C5B8F85757375354522F5075"
            "6765744D65736820436F75676172", f);
    Advert a; check(parse(f, n, p) && p.type == T_ADVERT, "parse sample advert");
    check(openAdvert(p, a), "sample advert signature verifies");
    check(a.ts == 1758455660u && a.kind == K_REPEATER && a.hasLoc && strcmp(a.name, "WW7STR/PugetMesh Cougar") == 0, "sample advert fields");
    printf("  advert: %s kind %u %.4f,%.4f\n", a.name, a.kind, a.lat6 / 1e6, a.lon6 / 1e6);
    f[n - 1] ^= 1; parse(f, n, p); check(!openAdvert(p, a), "tampered advert rejects");

    // our own: group text round trip
    n = groupText(f, sizeof f, tag, 1700000000u, "Dash A435", "Camp at the fork");
    check(n > 0 && parse(f, n, p) && openGroup(p, tag, ts, text, sizeof text) && ts == 1700000000u && strcmp(text, "Dash A435: Camp at the fork") == 0, "group text round trip");

    // adverts without and with location
    uint8_t s1[32], s2[32], p1[32], p2[32];
    for (int i = 0; i < 32; i++) { s1[i] = (uint8_t)(i * 3 + 1); s2[i] = (uint8_t)(200 - i); }
    Ed25519::publicKey(p1, s1); Ed25519::publicKey(p2, s2);
    n = advert(f, sizeof f, s1, p1, 1234u, K_CHAT, "Dash A435", false, 0, 0);
    check(n > 0 && parse(f, n, p) && openAdvert(p, a) && !a.hasLoc && strcmp(a.name, "Dash A435") == 0 && memcmp(a.pub, p1, 32) == 0, "advert no location");
    n = advert(f, sizeof f, s1, p1, 1235u, K_CHAT, "Dash A435", true, 45123456, -122654321);
    check(n > 0 && parse(f, n, p) && openAdvert(p, a) && a.hasLoc && a.lat6 == 45123456 && a.lon6 == -122654321, "advert with location");

    // direct text both ways with ACK
    uint8_t sec12[32], sec21[32];
    check(Ed25519::shared(sec12, s1, p2) && Ed25519::shared(sec21, s2, p1) && memcmp(sec12, sec21, 32) == 0, "shared secret agrees");
    uint32_t ackWant = 0, ackGot = 0; uint8_t att = 9; uint8_t plain[200]; size_t pl = 0;
    n = directText(f, sizeof f, sec12, p2[0], p1, 777u, 1, "meet at camp", nullptr, 0, &ackWant);
    check(n > 0 && parse(f, n, p) && p.type == T_TXT, "direct text built");
    check(openDirect(p, p2[0], sec21, ts, att, text, sizeof text, plain, &pl) && ts == 777u && att == 1 && strcmp(text, "meet at camp") == 0, "direct text opens");
    check(ackOf(plain, 5 + strlen("meet at camp"), p1) == ackWant, "ACK matches");
    check(!openDirect(p, (uint8_t)(p2[0] + 1), sec21, ts, att, text, sizeof text), "direct text for someone else");
    uint8_t g[64]; size_t an = ack(g, sizeof g, ackWant); Packet pa;
    check(an > 0 && parse(g, an, pa) && openAck(pa, ackGot) && ackGot == ackWant, "ACK round trip");

    // forward: flood adds our hash, direct pops it
    n = groupText(f, sizeof f, pub, 1u, "a", "b"); uint8_t o[256];
    size_t m = forward(f, n, 0xAB, o, sizeof o); Packet q;
    check(m == n + 1 && parse(o, m, q) && q.count == 1 && q.path[0] == 0xAB, "flood forward adds hash");
    uint8_t path[2] = {0xAB, 0xCD};
    n = directText(f, sizeof f, sec12, p2[0], p1, 5u, 0, "x", path, 2, nullptr);
    m = forward(f, n, 0xAB, o, sizeof o);
    check(m > 0 && parse(o, m, q) && q.count == 1 && q.path[0] == 0xCD, "direct forward pops our hop");
    check(forward(f, n, 0x12, o, sizeof o) == 0, "direct not for us is not repeated");
    uint8_t h1[8], h2[8]; parse(f, n, p); parse(o, m, q); packetHash(p, h1); packetHash(q, h2);
    check(memcmp(h1, h2, 8) == 0, "dedup hash same after relay");

    // fuzz: never crash, never read past the frame (ASan)
    srand(7); int okc = 0;
    for (int it = 0; it < 200000; it++) {
        size_t len = (size_t)(rand() % 120); uint8_t* buf = (uint8_t*)malloc(len ? len : 1);
        for (size_t i = 0; i < len; i++) buf[i] = (uint8_t)rand();
        if (it & 1 && len > 2) buf[0] = (uint8_t)((rand() % 4) | (T_GRP_TXT << 2));
        Packet z; if (parse(buf, len, z)) { okc++; openGroup(z, pub, ts, text, sizeof text); openAdvert(z, a); openDirect(z, z.payloadLen ? z.payload[0] : 0, sec12, ts, att, text, sizeof text); uint32_t c; openAck(z, c); forward(buf, len, 1, o, sizeof o); }
        free(buf);
    }
    printf("  fuzz parsed %d\n", okc);
        {   // 0.0.4b: raw data on a private channel (Detector Fleet over MeshCore)
        Channel ch; uint8_t key[16]; for (int i = 0; i < 16; i++) key[i] = (uint8_t)(i * 3 + 1); channelFromKey(ch, key, 16);
        uint8_t data[150]; for (int i = 0; i < 150; i++) data[i] = (uint8_t)(i * 7);
        uint8_t fr[256]; const size_t fn = groupData(fr, sizeof fr, ch, data, sizeof data);
        Packet pk; uint8_t back[200]; size_t bn = 0;
        check(fn > 0 && fn <= 255 && parse(fr, fn, pk) && pk.type == T_GRP_DATA && pk.flood(), "group data");
        check(openGroupData(pk, ch, back, sizeof back, bn) && bn == sizeof data && memcmp(back, data, bn) == 0, "group data");
        Channel other; channelPublic(other); check(!openGroupData(pk, other, back, sizeof back, bn), "group data");
        check(groupData(fr, sizeof fr, ch, data, GROUP_DATA_MAX + 1) == 0, "group data");
        uint8_t fwd[256]; check(forward(fr, fn, 0x5A, fwd, sizeof fwd) > 0, "group data");   // a repeater passes it on unread
    }
printf("meshcore: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
