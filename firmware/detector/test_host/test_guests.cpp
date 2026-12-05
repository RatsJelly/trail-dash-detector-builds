// fw 2.40: guest phones (owner-approved, ECDH-agreed key, one GAUTH try per connection) and the camp text log.
#include "../src/core/guests.h"
#include "../src/core/owner.h"
#include "../src/core/lora.h"
#include "../src/core/sha256.h"
#include <openssl/ec.h>
#include <openssl/ecdh.h>
#include <openssl/obj_mac.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static void hex(const uint8_t* b, char* o) { for (int i = 0; i < 16; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }
struct Phone {   // the guest app's half of GJOINX
    EC_KEY* k = nullptr;
    void cmd(char* out, size_t n, const char* name) {
        k = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1); EC_KEY_generate_key(k);
        uint8_t pub[65]; EC_POINT_point2oct(EC_KEY_get0_group(k), EC_KEY_get0_public_key(k), POINT_CONVERSION_UNCOMPRESSED, pub, 65, nullptr);
        int at = snprintf(out, n, "GJOINX "); for (int i = 0; i < 65; i++) at += snprintf(out + at, n - at, "%02x", pub[i]);
        if (name) snprintf(out + at, n - at, "|%s", name);
    }
    bool key(const char* reply, const uint8_t nonce[16], uint8_t key[16]) {
        if (strncmp(reply, "TDD1,auth,gjoinx,", 17) != 0) return false;
        uint8_t det[65]; if (!hexBytes(reply + 17, det, 65)) return false;
        const EC_GROUP* g = EC_KEY_get0_group(k); EC_POINT* p = EC_POINT_new(g);
        uint8_t z[32]; const bool ok = EC_POINT_oct2point(g, p, det, 65, nullptr) == 1 && ECDH_compute_key(z, 32, p, k, nullptr) == 32;
        EC_POINT_free(p); EC_KEY_free(k); k = nullptr; if (!ok) return false;
        Sha256 h; h.reset(); h.update((const uint8_t*)"TDD guest v1", 12); h.update(z, 32); h.update(nonce, 16);
        uint8_t d[32]; h.finish(d); memcpy(key, d, 16); return true;
    }
};
int main() {
    Guests gs; Guests::Session s; uint8_t nonce[16]; for (int i = 0; i < 16; i++) nonce[i] = (uint8_t)(0x10 + i);
    char line[200], cmd[220], hx[33]; uint8_t key[16];
    s.reset(nonce);
    check(gs.command(s, "CAMP 1", 7, 0) == Guests::Do::NOT_MINE, "other commands pass through");
    { Phone ph; ph.cmd(cmd, sizeof cmd, "Sam, the,tent|x");
      check(gs.command(s, cmd, 0xABCD, 1000, line, sizeof line) == Guests::Do::WAIT && s.pending && !s.authed, "a join waits for the owner");
      check(strcmp(s.pendName, "Sam thetentx") == 0, "name: no commas or bars");
      check(ph.key(line, nonce, key), "the guest derives the same key");
      check(memcmp(key, s.pendKey, 16) == 0, "both sides agree");
      check(!gs.approve(s, 0x1234), "a wrong id doesn't approve");
      check(!gs.expired(s, 30000) && gs.expired(s, 61000), "an unanswered join runs out after 60 s");
      check(gs.approve(s, 0xABCD) && s.authed && strcmp(gs.nameOf(s), "Sam thetentx") == 0, "the owner allows it"); }
    // next connection: GAUTH
    nonce[0] = 0x77; s.reset(nonce);
    uint8_t mac[16]; Lora::aes128Encrypt(key, nonce, mac); hex(mac, hx); snprintf(cmd, sizeof cmd, "GAUTH %s", hx);
    check(gs.command(s, cmd, 0, 0) == Guests::Do::OK && s.authed, "the guest proves it next time");
    nonce[0] = 0x78; s.reset(nonce);   // a replayed answer fails with a new nonce, and there's one try
    check(gs.command(s, cmd, 0, 0) == Guests::Do::DENIED && !s.authed, "a replay is refused");
    Lora::aes128Encrypt(key, nonce, mac); hex(mac, hx); snprintf(cmd, sizeof cmd, "GAUTH %s", hx);
    check(gs.command(s, cmd, 0, 0) == Guests::Do::DENIED, "one try per connection");
    { Guests::Session t; t.reset(nonce); Phone ph; ph.cmd(cmd, sizeof cmd, nullptr); gs.command(t, cmd, 5, 0, line, sizeof line);
      check(strcmp(t.pendName, "Guest") == 0, "no name: Guest"); EC_KEY_free(ph.k);
      check(gs.command(t, "GJOINX 04zz", 6, 0) == Guests::Do::DENIED, "one join per connection"); }
    { Guests::Session t; t.reset(nonce); check(gs.command(t, "GJOINX 0400", 6, 0) == Guests::Do::DENIED, "a short key is refused"); }
    // full: the least recently seen is replaced
    Guests g2; for (uint32_t i = 1; i <= 5; i++) { Guests::Session t; t.reset(nonce); Phone ph; ph.cmd(cmd, sizeof cmd, "G");
        g2.command(t, cmd, i, 0, line, sizeof line); g2.approve(t, i); EC_KEY_free(ph.k); }
    int used = 0; bool has1 = false; for (int i = 0; i < Guests::MAX; i++) if (g2.at(i).used) { used++; if (g2.at(i).id == 1) has1 = true; }
    check(used == Guests::MAX && !has1, "at most 4; the oldest goes");
    check(g2.remove(5) && !g2.remove(5), "GUESTDEL removes one");
    g2.clear(); used = 0; for (int i = 0; i < Guests::MAX; i++) used += g2.at(i).used; check(used == 0, "clear forgets all");
    // camp texts
    CampLog cl; std::vector<std::string> got;
    check(cl.add("Rocky", "hi\nthere") == 1, "first text is 1");
    cl.since(0, [&](const char* l) { got.push_back(l); });
    check(got.size() == 1 && got[0] == "TDD1,campmsg,1,Rocky,hithere", "line format, no line breaks");
    for (int i = 0; i < 25; i++) cl.add("Sam", "x");
    got.clear(); cl.since(0, [&](const char* l) { got.push_back(l); });
    check(got.size() == CampLog::N && got.front().find("campmsg,7,") != std::string::npos, "only the last 20, oldest first");
    got.clear(); cl.since(24, [&](const char* l) { got.push_back(l); });
    check(got.size() == 2, "since: only newer ones");
    std::string longT(300, 'a'); cl.add("A", longT.c_str()); got.clear(); cl.since(26, [&](const char* l) { got.push_back(l); });
    check(got.size() == 1 && got[0].size() == strlen("TDD1,campmsg,27,A,") + CampLog::TEXT - 1, "long text cut to fit");
    {   // fw 2.96: permissions per guest, set at Allow and changed later; none by default
        Guests gp; Guests::Session ss; uint8_t n16[16] = {0}; ss.reset(n16); ss.pending = true; ss.pendId = 0x77; snprintf(ss.pendName, sizeof ss.pendName, "Kim");
        check(gp.approve(ss, 0x77, Guests::P_TEXTS | Guests::P_SOS) && gp.permsOf(ss) == (Guests::P_TEXTS | Guests::P_SOS), "Allow sets the permissions");
        check(gp.setPerms(0x77, 0xFF) && gp.permsOf(ss) == Guests::P_ALL, "only known permission bits are kept");
        check(!gp.setPerms(0x99, 1), "no such guest");
        Guests::Session no; no.reset(n16); check(gp.permsOf(no) == 0, "an unproven connection has none");
        Guests::Session s3; s3.reset(n16); s3.pending = true; s3.pendId = 0x78; check(gp.approve(s3, 0x78) && gp.permsOf(s3) == 0, "none unless given");
    }
    printf("guest tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
