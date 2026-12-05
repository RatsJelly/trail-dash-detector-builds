// fw 2.18: one phone per detector (see src/core/owner.h).
#include "../src/core/owner.h"
#include "../src/core/lora.h"
#include "../src/core/sha256.h"
#include <openssl/ec.h>
#include <openssl/ecdh.h>
#include <openssl/obj_mac.h>
#include <stdio.h>
#include <string.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static void hex(const uint8_t* b, char* o) { for (int i = 0; i < 16; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }
// fw 2.26: the phone's half of CLAIMX, as the app does it (fresh P-256 key, ECDH, SHA-256 with the nonce)
struct Phone {
    EC_KEY* k = nullptr;
    void cmd(char* out, size_t n) {
        k = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1); EC_KEY_generate_key(k);
        uint8_t pub[65]; EC_POINT_point2oct(EC_KEY_get0_group(k), EC_KEY_get0_public_key(k), POINT_CONVERSION_UNCOMPRESSED, pub, 65, nullptr);
        int at = snprintf(out, n, "CLAIMX "); for (int i = 0; i < 65; i++) at += snprintf(out + at, n - at, "%02x", pub[i]);
    }
    bool key(const char* reply, const uint8_t nonce[16], uint8_t key[16]) {
        if (strncmp(reply, "TDD1,auth,claimx,", 17) != 0) return false;
        uint8_t det[65]; if (!hexBytes(reply + 17, det, 65)) return false;
        const EC_GROUP* g = EC_KEY_get0_group(k); EC_POINT* p = EC_POINT_new(g);
        uint8_t z[32]; const bool ok = EC_POINT_oct2point(g, p, det, 65, nullptr) == 1 && ECDH_compute_key(z, 32, p, k, nullptr) == 32;
        EC_POINT_free(p); EC_KEY_free(k); k = nullptr; if (!ok) return false;
        Sha256 h; h.reset(); h.update((const uint8_t*)"TDD claim v1", 12); h.update(z, 32); h.update(nonce, 16);
        uint8_t d[32]; h.finish(d); memcpy(key, d, 16); return true;
    }
};
int main() {
    uint8_t key[16] = {0}; const uint8_t other[16] = {9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9};
    uint8_t nonce[16]; for (int i = 0; i < 16; i++) nonce[i] = (uint8_t)(0xA0 + i);
    char line[200], cmd[200], hx[33];
    OwnerLock o; o.begin(nullptr); o.onConnect(nonce);
    o.hello(line, sizeof line);
    check(strcmp(line, "TDD1,auth,a0a1a2a3a4a5a6a7a8a9aaabacadaeaf,0") == 0, "hello: nonce, unclaimed");
    check(o.allows(), "unclaimed: serves whoever connects (older apps)");
    hex(other, hx); snprintf(cmd, sizeof cmd, "CLAIM %s", hx);
    check(o.command(cmd) == OwnerLock::Do::DENIED && !o.claimed(), "fw 2.26: a key sent in the open is refused");
    check(o.command("CLAIMX 04zz", line, sizeof line) == OwnerLock::Do::DENIED && !o.claimed(), "a bad public key is refused");
    { Phone ph; ph.cmd(cmd, sizeof cmd);
      check(o.command(cmd, line, sizeof line) == OwnerLock::Do::CLAIMED && o.claimed() && o.allows(), "the first phone claims it (ECDH)");
      check(ph.key(line, nonce, key) && memcmp(key, o.key(), 16) == 0, "both sides agree the key without sending it"); }
    check(o.command("CAMP 1 -60") == OwnerLock::Do::NOT_MINE, "other commands pass through");
    // the owner again, next connection
    o.onDisconnect(); nonce[0] = 0x11; o.onConnect(nonce);
    check(!o.allows(), "claimed: nothing until proven");
    uint8_t mac[16]; Lora::aes128Encrypt(key, nonce, mac); hex(mac, hx); snprintf(cmd, sizeof cmd, "AUTH %s", hx);
    check(o.command(cmd) == OwnerLock::Do::OK && o.allows(), "the owner proves it");
    // another phone
    o.onDisconnect(); nonce[0] = 0x22; o.onConnect(nonce);
    Lora::aes128Encrypt(other, nonce, mac); hex(mac, hx); snprintf(cmd, sizeof cmd, "AUTH %s", hx);
    check(o.command(cmd) == OwnerLock::Do::DENIED && !o.allows(), "another phone is denied");
    Lora::aes128Encrypt(key, nonce, mac); hex(mac, hx); snprintf(cmd, sizeof cmd, "AUTH %s", hx);
    check(o.command(cmd) == OwnerLock::Do::DENIED, "one try per connection");
    { Phone ph; ph.cmd(cmd, sizeof cmd); check(o.command(cmd, line, sizeof line) == OwnerLock::Do::DENIED && line[0] == 0, "it can't take it over"); EC_KEY_free(ph.k); }
    check(o.command("UNCLAIM") == OwnerLock::Do::DENIED, "or free it");
    // a replayed answer from an old connection doesn't work with a new nonce
    o.onDisconnect(); uint8_t n2[16]; memcpy(n2, nonce, 16); n2[0] = 0x33; o.onConnect(n2);
    check(o.command(cmd) == OwnerLock::Do::DENIED, "garbage denied");
    o.onDisconnect(); n2[0] = 0x44; o.onConnect(n2);
    Lora::aes128Encrypt(key, nonce, mac); hex(mac, hx); snprintf(cmd, sizeof cmd, "AUTH %s", hx);
    check(o.command(cmd) == OwnerLock::Do::DENIED, "a replayed answer is denied");
    // the owner forgets it
    o.onDisconnect(); o.onConnect(n2); Lora::aes128Encrypt(key, n2, mac); hex(mac, hx); snprintf(cmd, sizeof cmd, "AUTH %s", hx);
    check(o.command(cmd) == OwnerLock::Do::OK && o.command("UNCLAIM") == OwnerLock::Do::UNCLAIMED && !o.claimed(), "the owner frees it");
    // stored key, then the physical reset
    OwnerLock p; p.begin(key); check(p.claimed(), "the stored key");
    const uint8_t zero[16] = {0}; OwnerLock q; q.begin(zero); check(!q.claimed(), "an all-zero key is no key");
    p.clear(); check(!p.claimed() && p.allows(), "the button reset");
    check(!hexBytes("0011", mac, 16) && !hexBytes("zz112233445566778899aabbccddeeff", mac, 16), "bad hex");
    // fw 2.34: the fleet key and a relaying sibling
    {
        OwnerLock d; d.begin(key); uint8_t nn[16]; for (int i = 0; i < 16; i++) nn[i] = (uint8_t)(0x50 + i);
        const uint8_t fk[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16}; char fh[33]; hex(fk, fh);
        d.onConnect(nn); snprintf(cmd, sizeof cmd, "FLEET %s", fh);
        check(d.command(cmd) == OwnerLock::Do::DENIED && !d.hasFleet(), "fleet: only the proven owner sets it");
        Lora::aes128Encrypt(key, nn, mac); hex(mac, hx); snprintf(line, sizeof line, "AUTH %s", hx);
        check(d.command(line) == OwnerLock::Do::OK, "fleet: owner proven");
        check(d.command(cmd) == OwnerLock::Do::FLEET && d.hasFleet(), "fleet: the owner sets the fleet key");
        OwnerLock sib; sib.begin(other); sib.setFleet(fk);   // a sibling detector of the same phone
        d.onDisconnect(); nn[0] = 0x60; d.onConnect(nn);
        char fa[64]; check(sib.fleetProof(nn, fa, sizeof fa), "fleet: the sibling makes its proof");
        check(d.command(fa) == OwnerLock::Do::RELAY && d.relay() && d.linesOk() && !d.allows(), "fleet: the sibling gets lines only");
        check(d.command("UNCLAIM") == OwnerLock::Do::DENIED && d.claimed(), "fleet: a relay can't free it");
        check(d.command(cmd) == OwnerLock::Do::DENIED, "fleet: a relay can't change the fleet key");
        d.onDisconnect(); check(!d.relay(), "fleet: relay ends with the link");
        nn[0] = 0x61; d.onConnect(nn);
        OwnerLock bad; bad.begin(other); const uint8_t fk2[16] = {7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7}; bad.setFleet(fk2);
        bad.fleetProof(nn, fa, sizeof fa);
        check(d.command(fa) == OwnerLock::Do::DENIED && !d.linesOk(), "fleet: another fleet is denied");
        sib.fleetProof(nn, fa, sizeof fa);
        check(d.command(fa) == OwnerLock::Do::DENIED, "fleet: one try per connection");
        nn[0] = 0x62; d.onDisconnect(); d.onConnect(nn); sib.fleetProof(nn, fa, sizeof fa); nn[0] = 0x63; d.onDisconnect(); d.onConnect(nn);
        check(d.command(fa) == OwnerLock::Do::DENIED, "fleet: a replayed proof is denied");
        d.clear(); check(!d.hasFleet(), "fleet: the button reset clears it");
    }
    {   // 0.0.32b (blind review Dec 5): the detector proves itself back, and a gated unclaimed detector serves nothing
        const uint8_t k[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16}; uint8_t n2[16], pn[16], pr[16];
        for (int i = 0; i < 16; i++) { n2[i] = (uint8_t)(0x30 + i); pn[i] = (uint8_t)(0x70 + i); }
        OwnerLock d; d.begin(k); d.onConnect(n2);
        char out[80]; check(!d.detProof(pn, out, sizeof out), "detProof: nothing before the phone has proven itself");
        Lora::aes128Encrypt(k, n2, pr); char ph[33]; hex(pr, ph); char pnh[33]; hex(pn, pnh);
        char c2[120]; snprintf(c2, sizeof c2, "AUTH %s %s", ph, pnh);
        check(d.command(c2) == OwnerLock::Do::OK, "AUTH with a phone nonce still proves the phone");
        check(d.detProof(pn, out, sizeof out) && strncmp(out, "TDD1,auth,ok,", 13) == 0 && strlen(out) == 13 + 32, "detProof line");
        Sha256 h; h.reset(); h.update((const uint8_t*)"TDD det v1", 10); h.update(n2, 16); h.update(pn, 16);
        uint8_t dd[32], want[16]; h.finish(dd); Lora::aes128Encrypt(k, dd, want); char wh[33]; hex(want, wh);
        check(strcmp(out + 13, wh) == 0, "detProof = AES(key, SHA-256(tag || nonce || phone nonce))");
        check(strcmp(out + 13, ph) != 0, "detProof is not the phone's own proof reflected");
        OwnerLock g; g.begin(nullptr); g.onConnect(n2); g.setGate(true);
        check(!g.allows() && g.gated(), "gated unclaimed detector: no lines, no commands");
        check(g.command("AUTH 00000000000000000000000000000000") == OwnerLock::Do::NOT_MINE, "gated: AUTH on an unclaimed detector isn't an ok");
        g.setGate(false); check(g.allows(), "gate lifted (code-paired link): serves as before");
    }
    printf("owner tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
