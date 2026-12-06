// fw 2.20: SHA-256 and the Bluetooth update session (src/core/sha256.*, src/core/ota.*).
#include "../src/core/ota.h"
#include "../src/core/otasig.h"
#include "../src/core/owner.h"
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/obj_mac.h>
#include <openssl/bn.h>
#include <stdio.h>
#include <string.h>
#include <vector>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static void hex(const uint8_t* b, int n, char* o) { for (int i = 0; i < n; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }
struct Mem : OtaSink {
    std::vector<uint8_t> data; bool begun = false, committed = false, aborted = false; uint32_t room = 1u << 22;
    bool begin(uint32_t s) override { if (s > room) return false; begun = true; data.clear(); return true; }
    bool write(const uint8_t* d, size_t n) override { data.insert(data.end(), d, d + n); return true; }
    bool commit() override { committed = true; return true; }
    void abort() override { aborted = true; }
};
// a test key pair (made fresh each run) standing in for the build PC's key
static EC_KEY* key; static uint8_t pub[65];
static bool verifyTest(const uint8_t h[32], const uint8_t sig[64]) { return otaSigVerify(pub, h, sig); }
static void signHex(const uint8_t h[32], char* out, EC_KEY* k) {
    ECDSA_SIG* s = ECDSA_do_sign(h, 32, k); const BIGNUM *r, *ss; ECDSA_SIG_get0(s, &r, &ss);
    uint8_t b[64]; BN_bn2binpad(r, b, 32); BN_bn2binpad(ss, b + 32, 32); ECDSA_SIG_free(s); hex(b, 64, out); }
int main() {
    key = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1); EC_KEY_generate_key(key);
    EC_POINT_point2oct(EC_KEY_get0_group(key), EC_KEY_get0_public_key(key), POINT_CONVERSION_UNCOMPRESSED, pub, 65, nullptr);
    EC_KEY* other = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1); EC_KEY_generate_key(other);
    char h[65]; uint8_t out[32];
    { Sha256 s; s.update((const uint8_t*)"abc", 3); s.finish(out); hex(out, 32, h);
      check(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha256 abc"); }
    { Sha256 s; s.finish(out); hex(out, 32, h);
      check(!strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "sha256 empty"); }
    { const char* m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"; Sha256 s; s.update((const uint8_t*)m, strlen(m)); s.finish(out); hex(out, 32, h);
      check(!strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"), "sha256 two blocks"); }
    { Sha256 s; uint8_t a[1000]; memset(a, 'a', sizeof a); for (int i = 0; i < 1000; i++) s.update(a, 1000); s.finish(out); hex(out, 32, h);
      check(!strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"), "sha256 million a"); }
    // an image of 100 000 bytes in 240-byte chunks
    std::vector<uint8_t> img(100000); for (size_t i = 0; i < img.size(); i++) img[i] = (uint8_t)(i * 7 + 3);
    uint8_t ih[32]; { Sha256 s; s.update(img.data(), img.size()); s.finish(ih); hex(ih, 32, h); }
    char sg[129]; signHex(ih, sg, key);
    char cmd[260], rep[100];
    Mem m; OtaSession o(m, verifyTest);
    check(!o.command("CAMP 1", 0, rep, sizeof rep), "other commands aren't OTA");
    snprintf(cmd, sizeof cmd, "OTA BEGIN %u %s %s", (unsigned)img.size(), h, sg);
    check(o.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,ready,240") && o.running(), "begin");
    uint8_t ch[244]; int reports = 0;
    for (size_t off = 0; off < img.size(); off += 240) {
        const size_t k = img.size() - off < 240 ? img.size() - off : 240;
        ch[0] = off & 255; ch[1] = (off >> 8) & 255; ch[2] = (off >> 16) & 255; ch[3] = (off >> 24) & 255; memcpy(ch + 4, img.data() + off, k);
        o.chunk(ch, k + 4, 1000, rep, sizeof rep); if (rep[0]) reports++;
    }
    check(reports == 4 && !strcmp(rep, "TDD1,ota,100000"), "progress every 32 KB and at the end");
    check(o.command("OTA END", 2000, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,done") && m.committed && o.finished(), "checked and committed");
    check(m.data == img, "the image arrived whole");
    // a wrong hash is refused, nothing committed
    Mem m2; OtaSession o2(m2, verifyTest); char bad[65]; strcpy(bad, h); bad[0] = bad[0] == '0' ? '1' : '0';
    { uint8_t bh[32]; hexBytes(bad, bh, 32); char bs[129]; signHex(bh, bs, key); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", bad, bs); }
    o2.command(cmd, 0, rep, sizeof rep);
    uint8_t ten[14] = {0,0,0,0, 1,2,3,4,5,6,7,8,9,10}; o2.chunk(ten, 14, 10, rep, sizeof rep);
    check(o2.command("OTA END", 20, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,hash mismatch") && !m2.committed && m2.aborted, "a wrong hash isn't installed");
    // out of order
    Mem m3; OtaSession o3(m3, verifyTest); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", h, sg); o3.command(cmd, 0, rep, sizeof rep);
    uint8_t skip[9] = {4,0,0,0, 1,2,3,4,5}; o3.chunk(skip, 9, 5, rep, sizeof rep);
    check(!strcmp(rep, "TDD1,ota,error,order") && !o3.running() && m3.aborted, "a lost chunk stops it");
    // short, too long, bad sizes, no room, timeout
    Mem m4; OtaSession o4(m4, verifyTest); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", h, sg); o4.command(cmd, 0, rep, sizeof rep);
    check(o4.command("OTA END", 1, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,short"), "short");
    o4.command(cmd, 0, rep, sizeof rep); uint8_t big[20] = {0}; o4.chunk(big, 20, 1, rep, sizeof rep);
    check(!strcmp(rep, "TDD1,ota,error,too long"), "too long");
    check(o4.command("OTA BEGIN 0 00", 0, rep, sizeof rep) && !strncmp(rep, "TDD1,ota,error,size", 19), "zero size");
    check(o4.command("OTA BEGIN 10 zz", 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,hash"), "bad hash text");
    Mem m5; m5.room = 5; OtaSession o5(m5, verifyTest); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", h, sg);
    check(o5.command(cmd, 0, rep, sizeof rep) && !strncmp(rep, "TDD1,ota,error,no room", 22), "no OTA slot");
    Mem m6; OtaSession o6(m6, verifyTest); o6.command(cmd, 0, rep, sizeof rep);
    check(!o6.idleTimeout(29999, rep, sizeof rep) && o6.idleTimeout(30000, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,timeout") && m6.aborted, "30 s without data");
    check(o6.command("OTA ABORT", 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,aborted"), "abort");
    // fw 2.25: data stamped a moment after the loop read the clock is not 49 days old
    Mem m7; OtaSession o7(m7, verifyTest); o7.command(cmd, 1000, rep, sizeof rep);
    check(!o7.idleTimeout(999, rep, sizeof rep) && !m7.aborted, "data newer than the loop's clock");
    // fw 2.20 (owner): signatures
    { Mem a; OtaSession x(a, verifyTest); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s", h);
      check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,unsigned") && !a.begun, "no signature: refused before writing"); }
    { Mem a; OtaSession x(a, verifyTest); char os[129]; signHex(ih, os, other); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", h, os);
      check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,bad signature") && !a.begun, "another key's signature: refused"); }
    { Mem a; OtaSession x(a, verifyTest); char t[129]; strcpy(t, sg); t[10] = t[10] == '0' ? '1' : '0'; snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", h, t);
      check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,bad signature"), "a changed signature: refused"); }
    { Mem a; OtaSession x(a, nullptr); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", h, sg);
      check(x.command(cmd, 0, rep, sizeof rep) && !strncmp(rep, "TDD1,ota,error,this firmware takes no", 37) && !a.begun, "no key built in: every update refused"); }
    // fw 2.26 (owner: "block older firmware"): the version is signed in, and never older than the running one
    { auto vsig = [&](const char* ver, char* out) { uint8_t d[32]; OtaSession::signedDigest(ih, ver, d); signHex(d, out, key); };
      char vs[129];
      vsig("2.26", vs); { Mem a; OtaSession x(a, verifyTest, "2.26"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 2.26", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,ready,240"), "the same version again"); }
      vsig("2.30", vs); { Mem a; OtaSession x(a, verifyTest, "2.26"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 2.30", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,ready,240"), "a newer version"); }
      vsig("2.25", vs); { Mem a; OtaSession x(a, verifyTest, "2.26"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 2.25", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,older") && !a.begun, "an older version: refused"); }
      vsig("2.25", vs); { Mem a; OtaSession x(a, verifyTest, "2.26"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 2.99", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,bad signature") && !a.begun, "a changed version: refused"); }
      { Mem a; OtaSession x(a, verifyTest, "2.26"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s", h, sg);
        check(x.command(cmd, 0, rep, sizeof rep) && !strncmp(rep, "TDD1,ota,error,no version", 25) && !a.begun, "an unversioned (older-style) image: refused"); }
      // 0.0.10b (found 2026-12-03: every beta was refused with "version"): beta and alpha versions install over Bluetooth
      vsig("0.0.10b", vs); { Mem a; OtaSession x(a, verifyTest, "0.0.5b"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 0.0.10b", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,ready,240"), "a newer beta over Bluetooth"); }
      vsig("0.0.10b", vs); { Mem a; OtaSession x(a, verifyTest, "2.99"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 0.0.10b", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,ready,240"), "alpha to beta over Bluetooth (fixed firmware)"); }
      vsig("0.0.4b", vs); { Mem a; OtaSession x(a, verifyTest, "0.0.5b"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 0.0.4b", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,older") && !a.begun, "an older beta: refused"); }
      vsig("0.0.1x", vs); { Mem a; OtaSession x(a, verifyTest, "0.0.5b"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s 0.0.1x", h, vs);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,version") && !a.begun, "an unknown stage letter: refused"); }
      { Mem a; OtaSession x(a, verifyTest, "0.0.5b"); snprintf(cmd, sizeof cmd, "OTA BEGIN 10 %s %s b", h, sg);
        check(x.command(cmd, 0, rep, sizeof rep) && !strcmp(rep, "TDD1,ota,error,version") && !a.begun, "a letter alone: refused"); }
      check(OtaSession::versionCmp("D0.01", "0.0.44b") > 0 && OtaSession::versionCmp("0.0.44b", "D0.01") < 0 && OtaSession::versionCmp("D0.10", "D0.09") > 0
            && OtaSession::versionCmp("D1.00", "D0.99") > 0 && OtaSession::versionCmp("D0.02", "D0.02") == 0, "D0.01-style versions (owner Dec 6)");
      check(OtaSession::versionCmp("2.9", "2.10") < 0 && OtaSession::versionCmp("2.26", "2.26") == 0 && OtaSession::versionCmp("3.0", "2.99") > 0, "version order");
      // 0.0.1b: alpha (old two-part and 'a') < beta ('b') < release (three parts, no letter)
      check(OtaSession::versionCmp("0.0.1b", "3.04") > 0 && OtaSession::versionCmp("3.04", "0.0.1b") < 0 && OtaSession::versionCmp("3.05a", "0.0.1b") < 0
         && OtaSession::versionCmp("0.0.2b", "0.0.1b") > 0 && OtaSession::versionCmp("0.1.0b", "0.0.99b") > 0 && OtaSession::versionCmp("0.0.1b", "0.0.1b") == 0
         && OtaSession::versionCmp("1.0.0", "0.9.99b") > 0 && OtaSession::versionCmp("0.0.1b", "1.0.0") < 0, "version stages"); }
    printf("ota tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
