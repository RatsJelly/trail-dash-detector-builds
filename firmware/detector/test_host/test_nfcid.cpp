// fw 2.66: the PN532 card names
#include "../src/core/nfcid.h"
#include <cstdio>
#include <cstring>
static int fails = 0;
static void eq(const char* got, const char* want, const char* what) {
    if (strcmp(got, want) != 0) { printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got, want); fails++; }
    if (strlen(got) > 20 || strchr(got, ',')) { printf("FAIL %s: \"%s\" too long or has a comma\n", what, got); fails++; }
}
int main() {
    const uint8_t u4[4] = { 0xDE, 0xAD, 0xBE, 0xEF }, r4[4] = { 0x08, 0x12, 0x34, 0x56 }, u7[7] = { 0x04, 1, 2, 3, 4, 5, 6 };
    eq(Nfc::cardType(0x0004, 0x08, u4, 4), "MIFARE Classic 1K", "classic 1k");
    eq(Nfc::cardType(0x0002, 0x18, u4, 4), "MIFARE Classic 4K", "classic 4k");
    eq(Nfc::cardType(0x0044, 0x00, u7, 7), "NTAG / Ultralight", "ntag");
    eq(Nfc::cardType(0x0004, 0x00, u4, 4), "NFC tag", "other sak 0");
    eq(Nfc::cardType(0x0344, 0x20, u7, 7), "MIFARE DESFire", "desfire");
    eq(Nfc::cardType(0x0004, 0x20, u4, 4), "Bank or ID card", "bank card");
    eq(Nfc::cardType(0x0004, 0x20, r4, 4), "Phone or watch pay", "phone pay (random id)");
    eq(Nfc::cardType(0x0004, 0x28, u4, 4), "Smart card", "jcop");
    eq(Nfc::cardType(0x0004, 0x08, r4, 4), "MIFARE Classic 1K", "classic with 08 id is not pay");
    eq(Nfc::cardType(0x0004, 0x42, nullptr, 0), "NFC card", "unknown, no uid");
    if (fails) return 1;
    printf("nfcid: all pass\n"); return 0;
}
