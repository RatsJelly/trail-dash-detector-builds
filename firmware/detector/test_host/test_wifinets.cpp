// fw 2.66: the nearby networks list
#include "../src/core/wifinets.h"
#include <cstdio>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
    static Det::WifiNets w; Det::WifiNets::Net out[Det::WifiNets::N];
    uint8_t a[6] = {1, 2, 3, 4, 5, 6}, b[6] = {1, 2, 3, 4, 5, 7};
    w.add(a, "Home", 6, -70, true, 1000);
    w.add(b, "", 11, -50, false, 1000);
    w.add(a, "Home", 6, -60, true, 2000);                    // the same network: one entry, smoothed
    CHECK(w.count(3000) == 2);
    int m = w.list(out, 32, 3000);
    CHECK(m == 2 && out[0].ch == 11 && out[0].ssid[0] == 0 && !out[0].locked);   // strongest first, hidden
    CHECK(strcmp(out[1].ssid, "Home") == 0 && out[1].locked && out[1].rssi == -67);
    w.add(b, "bad\x01name", 11, -50, false, 4000); w.list(out, 32, 4000);
    CHECK(strcmp(out[0].ssid, "bad?name") == 0);              // no control characters on the screen or the link
    CHECK(w.count(1000 + Det::WifiNets::KEEP_MS + 5000) == 0);   // gone after 2 minutes
    // full: a strong newcomer replaces the weakest; a weak one is dropped
    static Det::WifiNets f;
    for (int i = 0; i < Det::WifiNets::N; i++) { uint8_t m6[6] = {9, 9, 9, 9, 0, (uint8_t)i}; f.add(m6, "x", 1, -60 - (i == 5 ? 30 : 0), false, 100); }
    uint8_t s[6] = {7, 7, 7, 7, 7, 7}, wk[6] = {8, 8, 8, 8, 8, 8};
    f.add(wk, "weak", 1, -95, false, 200); CHECK(f.count(300) == Det::WifiNets::N);
    bool have = false; for (int i = 0; i < f.n; i++) have |= memcmp(f.nets[i].mac, wk, 6) == 0; CHECK(!have);
    f.add(s, "strong", 1, -40, false, 200);
    have = false; bool gone = true; for (int i = 0; i < f.n; i++) { have |= memcmp(f.nets[i].mac, s, 6) == 0; if (f.nets[i].mac[5] == 5 && f.nets[i].mac[0] == 9) gone = false; }
    CHECK(have && gone);
    long long ssidLen = 0; uint8_t c[6] = {3, 3, 3, 3, 3, 3}; char longName[40]; memset(longName, 'A', 39); longName[39] = 0;
    w.add(c, longName, 1, -30, false, 5000); w.list(out, 32, 5000); ssidLen = (long long)strlen(out[0].ssid); CHECK(ssidLen == 32);
    // fw 2.93: security from the beacon's elements
    using W = Det::WifiNets;
    const uint8_t open_[] = {0, 3, 'a', 'b', 'c'};
    CHECK(W::secOf(open_, sizeof open_, false) == W::OPEN);
    CHECK(W::secOf(open_, sizeof open_, true) == W::WEP);           // privacy bit and no RSN/WPA element
    const uint8_t wpa1[] = {221, 8, 0x00, 0x50, 0xF2, 1, 1, 0, 0, 0};
    CHECK(W::secOf(wpa1, sizeof wpa1, true) == W::WPA);
    //                      id  len ver   group           pc   pairwise        ac   akm
    const uint8_t psk[] = {48, 20, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 2, 0, 0};
    CHECK(W::secOf(psk, sizeof psk, true) == W::WPA2);
    const uint8_t sae[] = {48, 20, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 8, 0, 0};
    CHECK(W::secOf(sae, sizeof sae, true) == W::WPA3);
    const uint8_t mixed[] = {48, 24, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 4, 2, 0, 0, 0x0F, 0xAC, 2, 0, 0x0F, 0xAC, 8, 0, 0};
    CHECK(W::secOf(mixed, sizeof mixed, true) == W::WPA23);
    const uint8_t cut[] = {48, 40, 1, 0};                            // element longer than the frame: stops safely
    CHECK(W::secOf(cut, sizeof cut, true) == W::WEP);
    const uint8_t shortRsn[] = {48, 8, 1, 0, 0, 0x0F, 0xAC, 4, 9, 9};   // no AKM list: still RSN, WPA2
    CHECK(W::secOf(shortRsn, sizeof shortRsn, true) == W::WPA2);
    const uint8_t hugeCount[] = {48, 8, 1, 0, 0, 0x0F, 0xAC, 4, 0xFF, 0xFF};   // a silly count can't walk off the end
    CHECK(W::secOf(hugeCount, sizeof hugeCount, true) == W::WPA2);
    for (int n = 0; n < 64; n++) { uint8_t junk[64]; for (int i = 0; i < 64; i++) junk[i] = (uint8_t)(i * 37 + n * 11); W::secOf(junk, n, true); }
    uint8_t d[6] = {4, 4, 4, 4, 4, 4}; w.add(d, "Lab", 1, -20, true, 6000, W::WPA3); w.list(out, 32, 6000); CHECK(out[0].sec == W::WPA3);
    uint8_t e2[6] = {5, 5, 5, 5, 5, 5}; w.add(e2, "Old", 1, -10, true, 6000); w.list(out, 32, 6000); CHECK(out[0].sec == W::WPA2);   // no elements: from the bit
    // 0.0.30b: knownAp: the same address, the same radio (first five bytes), or not heard (or heard too long ago)
    { char nm[33] = "";
      uint8_t a1[6] = {0xAC, 0x3A, 0x67, 0x5D, 0xDE, 0x01}; w.add(a1, "EMCPublic", 11, -60, false, 7000);
      CHECK(w.knownAp(a1, 7000, nm) == 2 && strcmp(nm, "EMCPublic") == 0);
      uint8_t a2[6] = {0xAC, 0x3A, 0x67, 0x5D, 0xDE, 0x09}; CHECK(w.knownAp(a2, 7000, nm) == 1);
      uint8_t a3[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55}; CHECK(w.knownAp(a3, 7000, nullptr) == 0);
      CHECK(w.knownAp(a1, 7000 + W::KEEP_MS, nullptr) == 0); }
    if (fails) return 1;
    printf("wifinets: all pass\n"); return 0;
}
