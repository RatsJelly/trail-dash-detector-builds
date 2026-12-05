// fw 2.40: see guests.h.
#include "guests.h"
#include "owner.h"    // hexBytes
#include "lora.h"     // aes128Encrypt
#include "ecdh.h"
#include "sha256.h"
#include <stdio.h>
#include <string.h>

void guestName(const char* in, char out[Guests::NAME]) {
    int k = 0;
    for (const char* p = in ? in : ""; *p && k < Guests::NAME - 1; p++) {
        const char c = *p;
        if (c < 32 || c > 126 || c == ',' || c == '|') continue;
        if (c == ' ' && (k == 0 || out[k - 1] == ' ')) continue;
        out[k++] = c;
    }
    while (k > 0 && out[k - 1] == ' ') k--;
    out[k] = 0;
    if (!k) snprintf(out, Guests::NAME, "Guest");
}

Guests::Do Guests::command(Session& s, const char* c, uint32_t id32, uint32_t now, char* reply, size_t n) {
    if (reply && n) reply[0] = 0;
    if (strncmp(c, "GAUTH ", 6) == 0) {
        if (s.authed) return Do::OK;
        if (s.tried || s.pending) return Do::DENIED;   // one try per connection
        s.tried = true;
        uint8_t got[16]; if (!hexBytes(c + 6, got, 16)) return Do::DENIED;
        int found = -1;
        for (int i = 0; i < MAX; i++) {   // every slot checked, in constant time per slot
            if (!g_[i].used) continue;
            uint8_t want[16]; Lora::aes128Encrypt(g_[i].key, s.nonce, want);
            uint8_t d = 0; for (int j = 0; j < 16; j++) d |= (uint8_t)(got[j] ^ want[j]);
            if (d == 0) found = i;
        }
        if (found < 0) return Do::DENIED;
        s.authed = true; s.slot = found; order_[found] = ++stamp_;
        return Do::OK;
    }
    if (strncmp(c, "GJOINX ", 7) == 0) {
        if (s.authed || s.pending || s.tried) return Do::DENIED;
        s.tried = true;
        uint8_t peer[65], mine[65], shared[32];
        // the key (130 hex), then nothing or '|' and the name
        if (strlen(c + 7) < 130 || (c[7 + 130] != 0 && c[7 + 130] != '|')) return Do::DENIED;
        char k[131]; memcpy(k, c + 7, 130); k[130] = 0;
        if (!hexBytes(k, peer, 65)) return Do::DENIED;
        if (peer[0] != 0x04 || !ecdhP256(peer, mine, shared)) return Do::DENIED;
        static const char TAG[] = "TDD guest v1";
        Sha256 h; h.reset(); h.update((const uint8_t*)TAG, sizeof TAG - 1); h.update(shared, 32); h.update(s.nonce, 16);
        uint8_t d[32]; h.finish(d); memset(shared, 0, sizeof shared);
        memcpy(s.pendKey, d, 16); memset(d, 0, sizeof d);
        const char* bar = strchr(c + 7, '|');
        guestName(bar ? bar + 1 : "", s.pendName);
        s.pendId = id32 ? id32 : 1; s.pendAt = now; s.pending = true;
        if (reply && n) {
            int at = snprintf(reply, n, "TDD1,auth,gjoinx,");
            for (int i = 0; i < 65 && at > 0 && (size_t)at + 2 < n; i++) at += snprintf(reply + at, n - at, "%02x", mine[i]);
        }
        return Do::WAIT;
    }
    return Do::NOT_MINE;
}

bool Guests::setPerms(uint32_t id, uint8_t perms) {
    for (int i = 0; i < MAX; i++) if (g_[i].used && g_[i].id == id) { g_[i].perms = perms & P_ALL; return true; }
    return false;
}
bool Guests::approve(Session& s, uint32_t id, uint8_t perms) {
    if (!s.pending || s.pendId != id) return false;
    int slot = -1;
    for (int i = 0; i < MAX; i++) if (!g_[i].used) { slot = i; break; }
    if (slot < 0) { slot = 0; for (int i = 1; i < MAX; i++) if (order_[i] < order_[slot]) slot = i; }   // the least recently seen
    G& g = g_[slot]; g.used = true; memcpy(g.key, s.pendKey, 16); memcpy(g.name, s.pendName, NAME); g.id = s.pendId; g.perms = perms & P_ALL;
    order_[slot] = ++stamp_;
    memset(s.pendKey, 0, sizeof s.pendKey); s.pending = false; s.authed = true; s.slot = slot;
    return true;
}
bool Guests::remove(uint32_t id) {
    bool any = false;
    for (int i = 0; i < MAX; i++) if (g_[i].used && g_[i].id == id) { g_[i] = G(); order_[i] = 0; any = true; }
    return any;
}
void Guests::clear() { for (int i = 0; i < MAX; i++) { g_[i] = G(); order_[i] = 0; } }

uint32_t CampLog::add(const char* from, const char* text) {
    M& m = m_[next_]; next_ = (next_ + 1) % N;
    m.seq = ++seq_;
    guestName(from, m.from);
    int k = 0;
    for (const char* p = text ? text : ""; *p && k < TEXT - 1; p++) { const char c = *p; if (c == '\n' || c == '\r') continue; m.text[k++] = c; }
    m.text[k] = 0;
    return m.seq;
}
void CampLog::line(const M& m, char* out, size_t n) { snprintf(out, n, "TDD1,campmsg,%lu,%s,%s", (unsigned long)m.seq, m.from, m.text); }
