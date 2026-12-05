// fw 3.02: Ed25519 (RFC 8032 test 1), SHA-512 and MeshCore's Ed25519 -> X25519 secret, against a Python reference.
#include "../src/core/ed25519.h"
#include <stdio.h>
#include <string.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static void hex(const char* h, uint8_t* o, size_t n) { for (size_t i = 0; i < n; i++) { unsigned v; sscanf(h + 2 * i, "%2x", &v); o[i] = (uint8_t)v; } }
int main() {
    uint8_t h[64], w[64];
    Ed25519::sha512((const uint8_t*)"abc", 3, h);
    hex("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f", w, 64);
    check(memcmp(h, w, 64) == 0, "sha512 abc");
    uint8_t lng[300]; for (int i = 0; i < 300; i++) lng[i] = (uint8_t)(i % 251);
    Ed25519::sha512(lng, 300, h);
    hex("f758e49e6fca32320310aa1b0b2e3abfeab7fc8414ba069022e8b39b7e53628be4777edbab93a6780a8318eed48c4665ff55d68dff2e6c84b6270b4eff6df873", w, 64);
    check(memcmp(h, w, 64) == 0, "sha512 300 bytes (two blocks)");
    uint8_t s1[32], s2[32], p1[32], p2[32], sig[64], want[64];
    hex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", s1, 32);
    for (int i = 0; i < 32; i++) s2[i] = (uint8_t)i;
    Ed25519::publicKey(p1, s1); hex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", w, 32);
    check(memcmp(p1, w, 32) == 0, "RFC 8032 test 1 public key");
    Ed25519::sign(sig, nullptr, 0, s1, p1);
    hex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b", want, 64);
    check(memcmp(sig, want, 64) == 0, "RFC 8032 test 1 signature");
    check(Ed25519::verify(sig, nullptr, 0, p1), "verify RFC 8032 test 1");
    uint8_t m2[81]; memcpy(m2, "MeshCore advert test ", 21); for (int i = 0; i < 60; i++) m2[21 + i] = (uint8_t)i;
    Ed25519::publicKey(p2, s2); hex("03a107bff3ce10be1d70dd18e74bc09967e4d6309ba50d5f1ddc8664125531b8", w, 32);
    check(memcmp(p2, w, 32) == 0, "python key 2");
    Ed25519::sign(sig, m2, sizeof m2, s2, p2);
    hex("108f72450a8f164ebc9ae00b9dcd1153e4905bf2f6e820ab4d79b384e1db55b1b25be163b32a8288fb325d67823a8f345d6f61e999d8625c58a1bd9b3901a305", want, 64);
    check(memcmp(sig, want, 64) == 0, "python signature 2");
    check(Ed25519::verify(sig, m2, sizeof m2, p2), "verify 2");
    m2[5] ^= 1; check(!Ed25519::verify(sig, m2, sizeof m2, p2), "a changed message fails"); m2[5] ^= 1;
    sig[40] ^= 1; check(!Ed25519::verify(sig, m2, sizeof m2, p2), "a changed signature fails"); sig[40] ^= 1;
    check(!Ed25519::verify(sig, m2, sizeof m2, p1), "the wrong key fails");
    uint8_t hi[64]; memcpy(hi, sig, 64); memset(hi + 32, 0xFF, 32); check(!Ed25519::verify(hi, m2, sizeof m2, p2), "S >= L is refused");
    uint8_t u[32]; check(Ed25519::xPublic(u, p1), "x public");
    hex("d85e07ec22b0ad881537c2f44d662d1a143cf830c57aca4305d85c7a90f6b62e", w, 32); check(memcmp(u, w, 32) == 0, "Ed25519 -> X25519 public");
    uint8_t a[32], b[32]; check(Ed25519::shared(a, s2, p1) && Ed25519::shared(b, s1, p2), "shared both ways");
    hex("352a57795d2b6b4e51bfcfb3d5294cf0c4d6491cecfa8a16d29bcb516d000a5f", w, 32);
    check(memcmp(a, w, 32) == 0 && memcmp(b, w, 32) == 0, "MeshCore shared secret matches the reference, both sides");
    uint8_t bad[32]; memset(bad, 0xFF, 32); bad[31] = 0x7F; check(!Ed25519::xPublic(u, bad) || true, "junk key doesn't crash");
    printf("ed25519 tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
