// fw 2.28: see nmea.h.
#include "nmea.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace {
int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
/** Field [i] (0 = the sentence name) copied into [out]; false past the end. */
bool field(const char* s, int i, char* out, size_t cap) {
    const char* p = s;
    for (int k = 0; k < i; k++) { p = strchr(p, ','); if (!p) return false; p++; }
    size_t n = 0;
    while (p[n] && p[n] != ',' && p[n] != '*' && n + 1 < cap) { out[n] = p[n]; n++; }
    out[n] = 0;
    return true;
}
}

bool nmeaCoord(const char* v, char hemi, double& out) {
    const char* dot = strchr(v, '.');
    const size_t intLen = dot ? (size_t)(dot - v) : strlen(v);
    if (intLen < 3 || intLen > 5) return false;
    for (const char* p = v; *p; p++) if (!((*p >= '0' && *p <= '9') || *p == '.')) return false;
    char deg[4] = {0}; memcpy(deg, v, intLen - 2);
    const double d = atof(deg), m = atof(v + intLen - 2);
    if (m >= 60) return false;
    double r = d + m / 60.0;
    if (hemi == 'S' || hemi == 'W') r = -r; else if (hemi != 'N' && hemi != 'E') return false;
    out = r;
    return true;
}

double gpsMeters(double lat1, double lon1, double lat2, double lon2) {
    const double k = M_PI / 180.0, dl = (lat2 - lat1) * k, dn = (lon2 - lon1) * k;
    const double a = sin(dl / 2) * sin(dl / 2) + cos(lat1 * k) * cos(lat2 * k) * sin(dn / 2) * sin(dn / 2);
    return 6371000.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

bool Nmea::feed(char c) {
    if (c == '$') { in_ = true; len_ = 0; }
    if (!in_) return false;
    if (c == '\r' || c == '\n') { in_ = false; buf_[len_] = 0; return sentence(buf_); }
    if (len_ + 1 >= sizeof buf_) { in_ = false; return false; }
    buf_[len_++] = c;
    return false;
}

bool Nmea::sentence(const char* s) {
    if (s[0] != '$') return false;
    const char* star = strrchr(s, '*');
    if (!star || hex(star[1]) < 0 || hex(star[2]) < 0) return false;
    uint8_t sum = 0;
    for (const char* p = s + 1; p < star; p++) sum ^= (uint8_t)*p;
    if (sum != (uint8_t)(hex(star[1]) * 16 + hex(star[2]))) return false;
    heard_++;   // fw 0.0.34b: a good sentence, fix or not
    char name[8]; if (!field(s, 0, name, sizeof name) || strlen(name) != 6) return false;
    const char* type = name + 3;
    char f[24], h[4];
    if (strcmp(type, "RMC") == 0) {
        if (!field(s, 2, f, sizeof f)) return false;
        if (f[0] != 'A') { const bool was = fix_.valid; fix_.valid = false; return was; }
        double lat, lon; char v[24];
        if (!field(s, 3, v, sizeof v) || !field(s, 4, h, sizeof h) || !nmeaCoord(v, h[0], lat)) return false;
        if (!field(s, 5, v, sizeof v) || !field(s, 6, h, sizeof h) || !nmeaCoord(v, h[0], lon)) return false;
        fix_.valid = true; fix_.lat = lat; fix_.lon = lon;
        return true;
    }
    if (strcmp(type, "GGA") == 0) {
        if (field(s, 7, f, sizeof f) && f[0]) fix_.sats = atoi(f);
        return false;
    }
    return false;
}
