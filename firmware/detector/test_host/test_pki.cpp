// fw 2.43: host tests for core/pki (X25519 RFC 7748, AES-256-CCM against OpenSSL, Meshtastic DM frames).
#include "../src/core/pki.h"
#include "../src/core/lora.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <string.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static void hex(const char* h, uint8_t* o) { for (size_t i = 0; i < strlen(h) / 2; i++) { char b[3] = {h[2 * i], h[2 * i + 1], 0}; o[i] = (uint8_t)strtoul(b, nullptr, 16); } }

static bool sslCcm(const uint8_t key[32], const uint8_t nonce[13], const uint8_t* pt, int n, uint8_t* ct, uint8_t tag[8]) {
    EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new(); int len = 0; bool ok =
        EVP_EncryptInit_ex(c, EVP_aes_256_ccm(), nullptr, nullptr, nullptr) == 1 &&
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_CCM_SET_IVLEN, 13, nullptr) == 1 &&
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_CCM_SET_TAG, 8, nullptr) == 1 &&
        EVP_EncryptInit_ex(c, nullptr, nullptr, key, nonce) == 1 &&
        EVP_EncryptUpdate(c, nullptr, &len, nullptr, n) == 1 &&
        EVP_EncryptUpdate(c, ct, &len, pt, n) == 1 &&
        EVP_EncryptFinal_ex(c, ct + len, &len) == 1 &&
        EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_CCM_GET_TAG, 8, tag) == 1;
    EVP_CIPHER_CTX_free(c); return ok;
}

int main() {
    // RFC 7748 section 5.2, first vector
    uint8_t k[32], u[32], want[32], out[32];
    hex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", k);
    hex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", u);
    hex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552", want);
    Pki::x25519(out, k, u);
    check(memcmp(out, want, 32) == 0, "x25519 RFC 7748 5.2");
    // RFC 7748 section 6.1: Alice and Bob
    uint8_t a[32], b[32], apub[32], bpub[32], s1[32], s2[32], wantA[32], wantS[32];
    hex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a);
    hex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", b);
    hex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", wantA);
    hex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", wantS);
    Pki::publicKey(apub, a); Pki::publicKey(bpub, b);
    check(memcmp(apub, wantA, 32) == 0, "x25519 public key 6.1");
    Pki::x25519(s1, a, bpub); Pki::x25519(s2, b, apub);
    check(memcmp(s1, wantS, 32) == 0 && memcmp(s2, wantS, 32) == 0, "x25519 shared secret 6.1");

    // AES-256-CCM (13-byte nonce, 8-byte tag) matches OpenSSL for several lengths
    uint8_t key[32]; for (int i = 0; i < 32; i++) key[i] = (uint8_t)(i * 7 + 1);
    uint8_t nonce[13]; for (int i = 0; i < 13; i++) nonce[i] = (uint8_t)(0xA0 + i);
    const int lens[] = {1, 15, 16, 17, 40, 200};
    bool all = true, back = true;
    for (int n : lens) {
        uint8_t pt[256], buf[256], ct[256], tag[8], tag2[8];
        for (int i = 0; i < n; i++) pt[i] = (uint8_t)(i * 13 + n);
        memcpy(buf, pt, n);
        Pki::ccmEncrypt(key, nonce, buf, n, tag, 8);
        if (!sslCcm(key, nonce, pt, n, ct, tag2) || memcmp(buf, ct, n) != 0 || memcmp(tag, tag2, 8) != 0) all = false;
        if (!Pki::ccmDecrypt(key, nonce, buf, n, tag, 8) || memcmp(buf, pt, n) != 0) back = false;
    }
    check(all, "ccm matches OpenSSL");
    check(back, "ccm decrypts");
    { uint8_t buf[20] = {1, 2, 3}, tag[8]; Pki::ccmEncrypt(key, nonce, buf, 20, tag, 8); tag[0] ^= 1;
      check(!Pki::ccmDecrypt(key, nonce, buf, 20, tag, 8), "ccm refuses a bad tag"); }

    // a Meshtastic DM from Alice's node to Bob's node, opened by Bob only
    uint8_t fr[256]; char text[256];
    size_t n = Pki::buildDm(fr, sizeof fr, 0x11111111, 0x22222222, 0x01020304, 0xCAFEBABE, "meet at the trailhead", a, bpub);
    check(n == 16 + 4 + 21 + 12 && fr[13] == 0 && Pki::isDmTo(fr, n, 0x22222222) && !Pki::isDmTo(fr, n, 0x33333333), "dm frame: header, size, hash 0");
    check(Pki::openDm(fr, n, b, apub, text, sizeof text) && strcmp(text, "meet at the trailhead") == 0, "dm opens with Bob's key");
    uint8_t c[32]; for (int i = 0; i < 32; i++) c[i] = (uint8_t)(i + 3); Pki::clampPrivate(c); uint8_t cpub[32]; Pki::publicKey(cpub, c);
    check(!Pki::openDm(fr, n, c, apub, text, sizeof text), "dm unreadable by a third node");
    fr[20] ^= 0x40; check(!Pki::openDm(fr, n, b, apub, text, sizeof text), "dm tampered refused");
    // what Meshtastic computes: the CCM key is SHA-256 of the X25519 secret; nonce id | extra | from
    uint8_t dk[32]; check(Pki::dmKey(dk, a, bpub), "dm key");
    uint8_t zero[32] = {0}; check(!Pki::dmKey(dk, a, zero), "dm key refuses a zero point");
    char longt[300]; memset(longt, 'y', 299); longt[299] = 0;
    n = Pki::buildDm(fr, sizeof fr, 1, 2, 3, 4, longt, a, bpub);
    check(n > 0 && n <= 255 && Pki::openDm(fr, n, b, apub, text, sizeof text) && strlen(text) >= 150, "long dm cut to fit");
    {   // fw 2.81: DMs ask for a receipt; a PKI receipt opens to a Routing "delivered" for our packet
        n = Pki::buildDm(fr, sizeof fr, 0x11111111, 0x22222222, 0x0A0B0C0D, 9, "hi", a, bpub);
        check(n > 0 && (fr[12] & 0x08), "fw 2.81: a DM asks for a receipt");
        uint8_t d[256]; Lora::TxOpt o; o.requestId = 0x0A0B0C0D; size_t dl = Lora::encodeData(d, sizeof d, 5, nullptr, 0, o);
        n = Pki::buildDmData(fr, sizeof fr, 0x22222222, 0x11111111, 77, 5, d, dl, b, apub, false);
        uint8_t data[256]; size_t m = 0; Lora::MeshHeard h;
        check(n > 0 && Pki::openDmData(fr, n, a, bpub, data, &m) && Lora::parseData(data, m, h) && h.routing && h.routeError == 0
              && h.requestId == 0x0A0B0C0D, "fw 2.81: PKI receipt opens as delivered");
        check(!Pki::openDmData(fr, n, c, bpub, data, &m), "fw 2.81: not for a third node");
    }
    {   // fw 2.84 (Gemini 632): a reaction to a DM goes back as a PKI DM with its reply id and emoji, readable only by them
        Lora::TxOpt o; o.wantAck = true; o.replyId = 0x01020304; o.emoji = 1;
        uint8_t d[240]; const char* t = "\xF0\x9F\x91\x8D"; size_t dl = Lora::encodeData(d, sizeof d, 1, (const uint8_t*)t, strlen(t), o);
        n = Pki::buildDmData(fr, sizeof fr, 0x11111111, 0x22222222, 78, 6, d, dl, a, bpub, true);
        uint8_t data[256]; size_t m = 0; Lora::MeshHeard h;
        check(n > 0 && (fr[12] & 0x08) && Pki::openDmData(fr, n, b, apub, data, &m) && Lora::parseData(data, m, h) && h.port == 1
              && h.replyId == 0x01020304 && h.emoji == 1, "fw 2.84: DM reaction keeps reply id and emoji");
        check(!Pki::openDmData(fr, n, c, apub, data, &m), "fw 2.84: DM reaction not readable by a third node");
    }
    printf("pki tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
