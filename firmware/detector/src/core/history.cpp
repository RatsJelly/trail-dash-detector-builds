#include "history.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

namespace History {

// the second field of "TDD1,<type>,...", copied into t; false if the line isn't a TDD1 line
static bool typeOf(const char* line, char* t, size_t n) {
    if (!line || strncmp(line, "TDD1,", 5) != 0) return false;
    const char* p = line + 5; size_t i = 0;
    while (*p && *p != ',' && i + 1 < n) t[i++] = *p++;
    t[i] = 0;
    return i > 0;
}

// for new/seen/known lines: field 3 (the kind) and field 4 (the address)
static bool kindAndMac(const char* line, char* kind, size_t kn, const char** mac, size_t* macLen) {
    const char* p = strchr(line + 5, ','); if (!p) return false;   // after the type
    const char* k = p + 1; const char* q = strchr(k, ','); if (!q) return false;
    size_t l = (size_t)(q - k); if (l >= kn) l = kn - 1; memcpy(kind, k, l); kind[l] = 0;
    const char* m = q + 1; const char* e = strchr(m, ',');
    *mac = m; *macLen = e ? (size_t)(e - m) : strlen(m);
    return *macLen > 0;
}

bool keep(const char* line) {
    char t[16];
    if (!typeOf(line, t, sizeof t)) return false;
    if (!strcmp(t, "new") || !strcmp(t, "seen") || !strcmp(t, "known")) {
        char kind[24]; const char* mac; size_t ml;
        if (!kindAndMac(line, kind, sizeof kind, &mac, &ml)) return false;
        return strcmp(kind, "NEARBY") != 0;
    }
    if (!strcmp(t, "quiet")) return strncmp(line, "TDD1,quiet,1", 12) == 0;
    static const char* const EVENTS[] = {"arrival", "blespam", "beaconflood", "authflood", "deauth", "sos",
                                         "jam900", "fpv", "pair", "fwupdate"};   // fw 2.25: jamming, FPV, pairing, updates
    for (const char* e : EVENTS) if (!strcmp(t, e)) return true;
    return false;
}

bool Throttle::allow(const char* line, uint32_t nowMs) {
    char t[16];
    if (!typeOf(line, t, sizeof t)) return true;
    const bool isNew = !strcmp(t, "new");
    if (!isNew && strcmp(t, "seen") && strcmp(t, "known")) return true;   // no device: always
    char kind[24]; const char* mac; size_t ml;
    if (!kindAndMac(line, kind, sizeof kind, &mac, &ml)) return true;
    uint32_t h = 2166136261u;   // FNV-1a over the address text
    for (size_t i = 0; i < ml; i++) { h ^= (uint8_t)mac[i]; h *= 16777619u; }
    for (int i = 0; i < N; i++) {
        if (!used[i] || key[i] != h) continue;
        if (!isNew && nowMs - at[i] < REPEAT_MS) return false;   // (unsigned: right across a millis() wrap)
        at[i] = nowMs; return true;
    }
    key[next] = h; at[next] = nowMs; used[next] = true; next = (next + 1) % N;
    return true;
}

void fileName(char* out, size_t n, long unixNow, unsigned long boot) {
    if (unixNow <= 0) { snprintf(out, n, "/history/boot-%lu.csv", boot); return; }
    const time_t t = (time_t)unixNow; struct tm tm; gmtime_r(&t, &tm);
    snprintf(out, n, "/history/%04d-%02d-%02d.csv", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

long long pruneRank(const char* name) {
    if (!name) return -1;
    const char* s = strrchr(name, '/'); s = s ? s + 1 : name;
    const size_t l = strlen(s);
    if (l < 5 || strcmp(s + l - 4, ".csv") != 0) return -1;
    if (!strncmp(s, "boot-", 5)) { const long long b = atoll(s + 5); return b < 0 ? 0 : (b > 99999999LL ? 99999999LL : b); }
    int y, m, d;
    if (l == 14 && sscanf(s, "%4d-%2d-%2d.csv", &y, &m, &d) == 3) return 1000000000LL + y * 10000LL + m * 100 + d;
    return -1;
}

}  // namespace History
