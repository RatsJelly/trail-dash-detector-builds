// fw 2.18: see owner.h.
#include "owner.h"
#include "lora.h"
#include "ecdh.h"     // fw 2.26
#include "sha256.h"
#include <stdio.h>
#include <string.h>

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
bool hexBytes(const char* s, uint8_t* out, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const int a = hexv(s[2 * i]), b = a < 0 ? -1 : hexv(s[2 * i + 1]);
        if (a < 0 || b < 0) return false;
        out[i] = (uint8_t)(a << 4 | b);
    }
    const char e = s[2 * n];
    return e == 0 || e == ' ' || e == '\r' || e == '\n';
}

void OwnerLock::begin(const uint8_t* key16) {
    claimed_ = false; memset(key_, 0, sizeof key_);
    if (!key16) return;
    uint8_t any = 0; for (int i = 0; i < 16; i++) any |= key16[i];
    if (any) { memcpy(key_, key16, 16); claimed_ = true; }
}
void OwnerLock::onConnect(const uint8_t nonce16[16]) { memcpy(nonce_, nonce16, 16); authed_ = false; tried_ = false; relay_ = false; }
void OwnerLock::clear() { claimed_ = false; authed_ = false; relay_ = false; memset(key_, 0, sizeof key_); setFleet(nullptr); }
void OwnerLock::setFleet(const uint8_t* k16) {
    fleetSet_ = false; memset(fleet_, 0, sizeof fleet_);
    if (!k16) return;
    uint8_t any = 0; for (int i = 0; i < 16; i++) any |= k16[i];
    if (any) { memcpy(fleet_, k16, 16); fleetSet_ = true; }
}
bool OwnerLock::fleetProof(const uint8_t nonce16[16], char* out, size_t n) const {
    if (!fleetSet_ || n < 6 + 33) return false;
    uint8_t p[16]; Lora::aes128Encrypt(fleet_, nonce16, p);
    int at = snprintf(out, n, "FAUTH ");
    for (int i = 0; i < 16; i++) at += snprintf(out + at, n - at, "%02x", p[i]);
    return true;
}

bool OwnerLock::detProof(const uint8_t phone16[16], char* out, size_t n) const {
    if (!claimed_ || !authed_ || n < 14 + 33) return false;
    static const char TAG[] = "TDD det v1";
    Sha256 h; h.reset(); h.update((const uint8_t*)TAG, sizeof TAG - 1); h.update(nonce_, 16); h.update(phone16, 16);
    uint8_t d[32], p[16]; h.finish(d);
    Lora::aes128Encrypt(key_, d, p);
    int at = snprintf(out, n, "TDD1,auth,ok,");
    for (int i = 0; i < 16; i++) at += snprintf(out + at, n - at, "%02x", p[i]);
    memset(d, 0, sizeof d);
    return true;
}

void OwnerLock::hello(char* out, size_t n) const {
    char hx[33]; for (int i = 0; i < 16; i++) snprintf(hx + 2 * i, 3, "%02x", nonce_[i]);
    snprintf(out, n, "TDD1,auth,%s,%d", hx, claimed_ ? 1 : 0);
}

OwnerLock::Do OwnerLock::command(const char* c, char* reply, size_t n) {
    if (reply && n) reply[0] = 0;
    if (strncmp(c, "AUTH ", 5) == 0) {
        if (!claimed_) return gate_ ? Do::NOT_MINE : Do::OK;   // nothing to prove (0.0.32b: unless the code is needed first)
        if (authed_) return Do::OK;
        if (tried_) return Do::DENIED;   // one try per connection
        tried_ = true;
        uint8_t got[16], want[16];
        if (!hexBytes(c + 5, got, 16)) return Do::DENIED;
        Lora::aes128Encrypt(key_, nonce_, want);
        uint8_t diff = 0; for (int i = 0; i < 16; i++) diff |= (uint8_t)(got[i] ^ want[i]);   // constant time
        authed_ = diff == 0;
        return authed_ ? Do::OK : Do::DENIED;
    }
    if (strncmp(c, "CLAIMX ", 7) == 0) {   // fw 2.26: the key agreed by ECDH, never sent
        if (claimed_ && !authed_) return Do::DENIED;   // someone else's
        uint8_t peer[65], mine[65], shared[32];
        if (!hexBytes(c + 7, peer, 65) || peer[0] != 0x04 || !ecdhP256(peer, mine, shared)) return Do::DENIED;
        static const char TAG[] = "TDD claim v1";
        Sha256 h; h.reset(); h.update((const uint8_t*)TAG, sizeof TAG - 1); h.update(shared, 32); h.update(nonce_, 16);
        uint8_t d[32]; h.finish(d);
        memset(shared, 0, sizeof shared);
        memcpy(key_, d, 16); memset(d, 0, sizeof d); claimed_ = true; authed_ = true;
        if (reply && n) {
            int at = snprintf(reply, n, "TDD1,auth,claimx,");
            for (int i = 0; i < 65 && at > 0 && (size_t)at + 2 < n; i++) at += snprintf(reply + at, n - at, "%02x", mine[i]);
        }
        return Do::CLAIMED;
    }
    if (strncmp(c, "FAUTH ", 6) == 0) {   // fw 2.34: a sibling detector of the same fleet, for lines only
        if (!claimed_ || !fleetSet_ || tried_ || authed_) return Do::DENIED;
        tried_ = true;
        uint8_t got[16], want[16];
        if (!hexBytes(c + 6, got, 16)) return Do::DENIED;
        Lora::aes128Encrypt(fleet_, nonce_, want);
        uint8_t diff = 0; for (int i = 0; i < 16; i++) diff |= (uint8_t)(got[i] ^ want[i]);
        relay_ = diff == 0;
        return relay_ ? Do::RELAY : Do::DENIED;
    }
    if (strncmp(c, "FLEET ", 6) == 0) {   // fw 2.34: only from the proven owner
        if (!claimed_ || !authed_) return Do::DENIED;
        if (strcmp(c + 6, "0") == 0) { setFleet(nullptr); return Do::FLEET; }
        uint8_t k[16]; if (!hexBytes(c + 6, k, 16)) return Do::DENIED;
        setFleet(k); memset(k, 0, sizeof k); return Do::FLEET;
    }
    if (strncmp(c, "CLAIM ", 6) == 0) return Do::DENIED;   // fw 2.26: a key sent in the open is no longer taken
    if (strcmp(c, "UNCLAIM") == 0) {
        if (!claimed_) return Do::UNCLAIMED;
        if (!authed_) return Do::DENIED;
        clear(); return Do::UNCLAIMED;
    }
    return Do::NOT_MINE;
}
