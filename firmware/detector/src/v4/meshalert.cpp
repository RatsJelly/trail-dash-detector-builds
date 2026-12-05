// fw 2.7: see meshalert.h.
#include "meshalert.h"
#include <stdio.h>
#include <string.h>

static constexpr uint32_t MIN = 60000;

void MeshAlert::setPosition(double la, double lo, uint32_t nowMs) { lat = la; lon = lo; posAt = nowMs; hasPos = true; }

void MeshAlert::pos(char* b, size_t cap, uint32_t nowMs) const {
    if (hasPos && nowMs - posAt <= 10 * MIN) snprintf(b, cap, " @ %.4f,%.4f", lat, lon);
    else if (cap) b[0] = 0;
}

bool MeshAlert::allow(const char* key, uint32_t nowMs) {
    uint32_t h = 2166136261u; for (const char* p = key; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    Key* slot = nullptr;
    for (auto& k : keys) if (k.used && k.hash == h) { slot = &k; break; }
    if (slot && nowMs - slot->at < 15 * MIN) return false;
    if (nPosts == 4 && nowMs - posts[postHead] < 10 * MIN) return false;   // posts[postHead] is the oldest of the last 4
    if (!slot) {
        slot = &keys[0];
        for (auto& k : keys) { if (!k.used) { slot = &k; break; } if (k.at < slot->at) slot = &k; }
    }
    slot->used = true; slot->hash = h; slot->at = nowMs;
    posts[postHead] = nowMs; postHead = (postHead + 1) % 4; if (nPosts < 4) nPosts++;
    return true;
}

bool MeshAlert::fromLine(const char* line, uint32_t nowMs, char* out, size_t cap, const char** kindOut) {
    if (!cfg.on || !line || strncmp(line, "TDD1,", 5) != 0 || !cap) return false;
    char buf[256]; snprintf(buf, sizeof buf, "%s", line + 5);
    const char* f[6] = {}; int n = 0; char* p = buf;
    f[n++] = p;
    while (*p && n < 6) { if (*p == ',') { *p = 0; f[n++] = p + 1; } p++; }   // f[5] keeps the rest (detail with commas)
    char where[48]; pos(where, sizeof where, nowMs);
    const char* type = f[0];
    if ((!strcmp(type, "new") || !strcmp(type, "seen")) && n >= 6) {
        const char* kind = f[1]; const char* mac = f[2]; const char* detail = f[5];
        const char* what = nullptr; const char* cls = nullptr;
        if (!strcmp(kind, "POLICE") || !strcmp(kind, "AXON")) { what = "police gear nearby"; cls = "police"; if (!cfg.police) return false; }
        else if (!strcmp(kind, "ROGUE_AP")) { what = "rogue hotspot"; cls = "attack"; if (!cfg.attack) return false; }
        else if (!strcmp(kind, "WIFI_ATTACK")) { what = "Wi-Fi attack"; cls = "attack"; if (!cfg.attack) return false; }
        else return false;
        if (!allow(mac, nowMs)) return false;
        snprintf(out, cap, "Trail Dash: %s (%s)%s", what, detail, where);
        if (kindOut) *kindOut = cls;
        return true;
    }
    if (!cfg.attack) return false;
    if (!strcmp(type, "deauth") && n >= 3) {
        if (!allow("deauth", nowMs)) return false;
        snprintf(out, cap, "Trail Dash: Wi-Fi deauth flood (ch %s)%s", f[2], where);
    } else if (!strcmp(type, "beaconflood") && n >= 3) {
        if (!allow("beaconflood", nowMs)) return false;
        snprintf(out, cap, "Trail Dash: beacon flood (ch %s)%s", f[2], where);
    } else if (!strcmp(type, "blespam") && n >= 2) {
        if (!allow("blespam", nowMs)) return false;
        snprintf(out, cap, "Trail Dash: Bluetooth spam (%s fake devices)%s", f[1], where);
    } else if (!strcmp(type, "quiet") && n >= 2 && !strcmp(f[1], "1")) {
        if (!allow("quiet", nowMs)) return false;
        snprintf(out, cap, "Trail Dash: radios went quiet, possible jamming%s", where);
    } else return false;
    if (kindOut) *kindOut = "attack";
    return true;
}

bool MeshAlert::fromTracker(const TrackSnap& t, uint32_t nowMs, char* out, size_t cap) {
    if (!cfg.on || !cfg.tracker || t.known || !cap) return false;
    if (t.at - t.first < 20 * MIN || nowMs - t.at > 2 * MIN) return false;
    if (!allow(t.key ? t.key : "", nowMs)) return false;
    char where[48]; pos(where, sizeof where, nowMs);
    snprintf(out, cap, "Trail Dash: %s following %lu min%s", t.name ? t.name : "tracker", (unsigned long)((t.at - t.first) / MIN), where);
    return true;
}
