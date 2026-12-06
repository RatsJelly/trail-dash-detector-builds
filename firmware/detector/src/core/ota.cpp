// fw 2.20: see ota.h.
#include "ota.h"
#include "owner.h"   // hexBytes
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void OtaSession::fail(const char* why, char* reply, size_t n) {
    if (active) sink.abort();
    active = false;
    snprintf(reply, n, "TDD1,ota,error,%s", why);
}

bool OtaSession::command(const char* c, uint32_t now, char* reply, size_t n) {
    if (n) reply[0] = 0;
    if (strncmp(c, "OTA ", 4) != 0) return false;
    const char* a = c + 4;
    if (strncmp(a, "BEGIN ", 6) == 0) {
        if (active) sink.abort();
        active = false; done = false;
        char* end = nullptr;
        const unsigned long sz = strtoul(a + 6, &end, 10);
        if (!end || *end != ' ' || sz == 0 || sz > MAX_SIZE) { fail("size", reply, n); return true; }
        const char* hx = end + 1;
        if (strlen(hx) < 64 || (hx[64] != ' ' && hx[64] != 0)) { fail("hash", reply, n); return true; }
        char h64[65]; memcpy(h64, hx, 64); h64[64] = 0;
        if (!hexBytes(h64, want, 32)) { fail("hash", reply, n); return true; }
        // fw 2.20 (owner): signed by the build PC, or nothing is written
        uint8_t sig[64];
        if (hx[64] != ' ' || !hexBytes(hx + 65, sig, 64)) { fail("unsigned", reply, n); return true; }
        if (!verify) { fail("this firmware takes no Bluetooth updates (install by cable)", reply, n); return true; }
        if (cur) {   // fw 2.26: a signed version, never older than this one
            const char* v = hx + 65 + 128;
            if (*v != ' ') { fail("no version (update the Trail Dash app)", reply, n); return true; }
            v++;
            const size_t vl = strlen(v); bool okv = vl > 0 && vl < 16;
            // 0.0.10b: a beta/alpha version ends in one stage letter ("0.0.10b"); before this every beta was refused
            for (size_t i = 0; okv && i < vl; i++) okv = (v[i] >= '0' && v[i] <= '9') || v[i] == '.' || (i == vl - 1 && i > 0 && (v[i] == 'a' || v[i] == 'b'));
            if (!okv) { fail("version", reply, n); return true; }
            uint8_t d[32]; signedDigest(want, v, d);
            if (!verify(d, sig)) { fail("bad signature", reply, n); return true; }
            if (versionCmp(v, cur) < 0) { fail("older", reply, n); return true; }
        } else if (!verify(want, sig)) { fail("bad signature", reply, n); return true; }
        if (!sink.begin((uint32_t)sz)) { fail("no room (needs the OTA flash layout: install once by cable)", reply, n); return true; }
        size = (uint32_t)sz; got = 0; lastAt = now; lastReport = 0; sha.reset(); active = true;
        snprintf(reply, n, "TDD1,ota,ready,%d", 240);
        return true;
    }
    if (strcmp(a, "END") == 0) {
        if (!active) { fail("not started", reply, n); return true; }
        if (got != size) { fail("short", reply, n); return true; }
        uint8_t h[32]; sha.finish(h);
        uint8_t diff = 0; for (int i = 0; i < 32; i++) diff |= (uint8_t)(h[i] ^ want[i]);
        if (diff) { fail("hash mismatch", reply, n); return true; }
        if (!sink.commit()) { active = false; snprintf(reply, n, "TDD1,ota,error,commit"); return true; }
        active = false; done = true;
        snprintf(reply, n, "TDD1,ota,done");
        return true;
    }
    if (strcmp(a, "ABORT") == 0) { if (active) sink.abort(); active = false; snprintf(reply, n, "TDD1,ota,error,aborted"); return true; }
    snprintf(reply, n, "TDD1,ota,error,unknown");
    return true;
}

void OtaSession::chunk(const uint8_t* d, size_t len, uint32_t now, char* reply, size_t n) {
    if (n) reply[0] = 0;
    if (!active) return;
    if (len < 5) { fail("chunk", reply, n); return; }
    const uint32_t off = (uint32_t)d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24;
    d += 4; len -= 4;
    if (off != got) { fail("order", reply, n); return; }   // a lost or repeated chunk: start again
    if (got + len > size) { fail("too long", reply, n); return; }
    if (!sink.write(d, len)) { fail("write", reply, n); return; }
    sha.update(d, len); got += (uint32_t)len; lastAt = now;
    if (got - lastReport >= 32768 || got == size) { lastReport = got; snprintf(reply, n, "TDD1,ota,%lu", (unsigned long)got); }
}

bool OtaSession::idleTimeout(uint32_t now, char* reply, size_t n) {
    // fw 2.25: signed: lastAt can be a little after the loop's [now] (set later in the same pass, or by the Bluetooth task)
    if (!active || (int32_t)(now - lastAt) < (int32_t)IDLE_MS) return false;
    fail("timeout", reply, n);
    return true;
}

void OtaSession::signedDigest(const uint8_t hash[32], const char* version, uint8_t out[32]) {
    Sha256 h; h.reset(); h.update(hash, 32); h.update((const uint8_t*)"TDDv", 4);
    h.update((const uint8_t*)version, strlen(version)); h.finish(out);
}

// 0.0.1b / owner (Dec 3 2026: "a new version history ... mark all prior versions as alpha ... beta versions starting at
// v0.0.1b"): the stage counts first, then the numbers. Alpha: every version before the change ("3.04", two parts, no
// letter) and anything ending in 'a'; beta: ending in 'b'; a release: three or more parts with no letter (later).
// So 0.0.1b is newer than 3.04, and 1.0.0 newer than any beta.
// 0.0.44b (owner Dec 6 8:13 AM: a product letter and a two-digit number, "D0.01", "D0.02" ... "D0.99", then "D1.00"):
// a version that starts with a letter is the newest stage, after every 0.0.x beta
static int stageOf(const char* v) {
    while (*v == ' ') v++;
    if ((*v >= 'A' && *v <= 'Z') || (*v >= 'a' && *v <= 'z')) return 3;
    int dots = 0; char last = 0;
    for (const char* p = v; *p; p++) { if (*p == '.') dots++; if (*p != ' ') last = *p; }
    if (last == 'a' || last == 'A') return 0;
    if (last == 'b' || last == 'B') return 1;
    return dots >= 2 ? 2 : 0;
}
int OtaSession::versionCmp(const char* a, const char* b) {
    const int sa = stageOf(a), sb = stageOf(b);
    if (sa != sb) return sa < sb ? -1 : 1;
    while (*a || *b) {
        long x = 0, y = 0;
        while (*a >= '0' && *a <= '9') x = x * 10 + (*a++ - '0');
        while (*b >= '0' && *b <= '9') y = y * 10 + (*b++ - '0');
        if (x != y) return x < y ? -1 : 1;
        if (*a == '.') a++; else if (*a) a++;
        if (*b == '.') b++; else if (*b) b++;
    }
    return 0;
}
