#include "../src/core/gwproto.h"
#include <cstdio>
#include <cstring>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
    char s[64]; uint8_t b[64];
    CHECK(Gw::b64enc((const uint8_t*)"foobar", 6, s, sizeof s) == 8 && strcmp(s, "Zm9vYmFy") == 0);
    CHECK(Gw::b64enc((const uint8_t*)"fo", 2, s, sizeof s) && strcmp(s, "Zm8=") == 0);
    CHECK(Gw::b64dec("Zm8=", 4, b, sizeof b) == 2 && memcmp(b, "fo", 2) == 0);
    CHECK(Gw::b64dec("Zm9vYmFy", 8, b, sizeof b) == 6 && memcmp(b, "foobar", 6) == 0);
    CHECK(Gw::b64dec("Zm*v", 4, b, sizeof b) == 0);
    // MQTT CONNECT for the Meshtastic public broker, then a PUBLISH that reads back
    uint8_t p[512]; size_t n = Gw::mqttConnect(p, sizeof p, "td-1", "meshdev", "large4cats", 60);
    CHECK(n > 20 && p[0] == 0x10 && p[2] == 0 && p[3] == 4 && memcmp(p + 4, "MQTT", 4) == 0 && p[8] == 4 && p[9] == 0xC2);
    uint8_t t; CHECK(Gw::mqttPacket(p, n, t) == n && t == 1);
    n = Gw::mqttPublish(p, sizeof p, "msh/US/2/e/Camp/!11223344", (const uint8_t*)"hello", 5);
    const char* tp; size_t tn; const uint8_t* pay; size_t pn;
    CHECK(Gw::mqttReadPublish(p, n, tp, tn, pay, pn) && tn == 25 && memcmp(tp, "msh/US/2/e/Camp/!11223344", 25) == 0 && pn == 5 && memcmp(pay, "hello", 5) == 0);
    CHECK(Gw::mqttPacket(p, n - 1, t) == 0);   // incomplete
    n = Gw::mqttSubscribe(p, sizeof p, 7, "msh/US/2/e/Camp/#"); CHECK(n && p[0] == 0x82 && p[2] == 0 && p[3] == 7);
    // a long payload: two-byte remaining length
    uint8_t big[300]; memset(big, 'x', sizeof big); n = Gw::mqttPublish(p, sizeof p, "a", big, 300);
    CHECK(n == 1 + 2 + 2 + 1 + 300 && Gw::mqttReadPublish(p, n, tp, tn, pay, pn) && pn == 300);
    // a heard frame -> envelope -> back to a frame (via MQTT set, our own frames refused)
    uint8_t f[40] = {0xFF, 0xFF, 0xFF, 0xFF, 0x44, 0x33, 0x22, 0x11, 0x78, 0x56, 0x34, 0x12, 0x63, 0x2A, 0, 0};
    for (int i = 16; i < 40; i++) f[i] = (uint8_t)i;
    uint8_t env[300]; n = Gw::envelopeFromFrame(f, sizeof f, "Camp", 0xAABBCCDD, env, sizeof env); CHECK(n > 40);
    uint8_t g[300]; size_t gn; uint32_t from, id;
    CHECK(Gw::frameFromEnvelope(env, n, 0xAABBCCDD, 3, g, sizeof g, gn, from, id) && gn == 40 && from == 0x11223344 && id == 0x12345678);
    CHECK(memcmp(g, f, 12) == 0 && g[13] == 0x2A && (g[12] & 0x10) && memcmp(g + 16, f + 16, 24) == 0);
    CHECK(!Gw::frameFromEnvelope(env, n, 0x11223344, 3, g, sizeof g, gn, from, id));   // our own, back from the broker
    for (size_t k = 0; k < n; k++) Gw::frameFromEnvelope(env, k, 0, 3, g, sizeof g, gn, from, id);   // every truncation: no crash
    // ntfy
    char nid[24], msg[128];
    CHECK(Gw::ntfyLine("{\"id\":\"sPs71M8A\",\"time\":1,\"event\":\"message\",\"topic\":\"x\",\"message\":\"AQID\\/Zm8=\"}", nid, sizeof nid, msg, sizeof msg)
        && strcmp(nid, "sPs71M8A") == 0 && strcmp(msg, "AQID/Zm8=") == 0);
    CHECK(!Gw::ntfyLine("{\"id\":\"a\",\"event\":\"keepalive\"}", nid, sizeof nid, msg, sizeof msg));
    CHECK(!Gw::ntfyLine("{\"id\":\"a\",\"event\":\"message\",\"message\":\"unterminated", nid, sizeof nid, msg, sizeof msg));
    if (fails) return 1;
    printf("gwproto: all pass\n"); return 0;
}
