#include "classify.h"
#include "camera_oui.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace Det {

const char* name(Kind k) {
    switch (k) {
        case Kind::AIRTAG: return "AIRTAG";
        case Kind::GOOGLE_TAG: return "GOOGLE_TAG";
        case Kind::SAMSUNG_TAG: return "SAMSUNG_TAG";
        case Kind::TILE: return "TILE";
        case Kind::TRACKER: return "TRACKER";
        case Kind::DRONE: return "DRONE";
        case Kind::FLOCK: return "FLOCK";
        case Kind::AXON: return "AXON";
        case Kind::CAMERA: return "CAMERA";
        case Kind::SKIMMER: return "SKIMMER";
        case Kind::WIFI_ATTACK: return "WIFI_ATTACK";
        case Kind::NEARBY: return "NEARBY";
        case Kind::GLASSES: return "GLASSES";
        case Kind::POLICE: return "POLICE";
        case Kind::FLEET: return "FLEET";
        case Kind::BLE_SPAM: return "BLE_SPAM";
        case Kind::BEACON_FLOOD: return "BEACON_FLOOD";
        case Kind::ROGUE_AP: return "ROGUE_AP";
        case Kind::QUIET: return "QUIET";
        case Kind::ARRIVAL: return "ARRIVAL";
        case Kind::VEHICLE: return "VEHICLE";
        case Kind::MESH_NODE: return "MESH_NODE";   // fw 2.16
        case Kind::LORA_TAG: return "LORA_TAG";
        case Kind::MESHCORE: return "MESHCORE";
        case Kind::JAM_900: return "JAM_900";
        case Kind::FPV_LINK: return "FPV_LINK";
        default: return "NONE";
    }
}

bool isTracker(Kind k) {
    return k == Kind::AIRTAG || k == Kind::GOOGLE_TAG || k == Kind::SAMSUNG_TAG || k == Kind::TILE || k == Kind::TRACKER || k == Kind::LORA_TAG;
}
bool wakesScreen(Kind k) {
    switch (k) {
        case Kind::DRONE: case Kind::SKIMMER: case Kind::WIFI_ATTACK: case Kind::GLASSES: case Kind::BLE_SPAM:
        case Kind::BEACON_FLOOD: case Kind::ROGUE_AP: case Kind::QUIET: case Kind::ARRIVAL: case Kind::JAM_900: return true;
        default: return isTracker(k);
    }
}

namespace {

bool startsWithNoCase(const char* s, size_t n, const char* prefix) {
    const size_t p = strlen(prefix);
    if (n < p) return false;
    for (size_t i = 0; i < p; i++) if (tolower((unsigned char)s[i]) != tolower((unsigned char)prefix[i])) return false;
    return true;
}
bool containsNoCase(const char* s, size_t n, const char* needle) {
    const size_t p = strlen(needle);
    for (size_t i = 0; i + p <= n; i++) if (startsWithNoCase(s + i, n - i, needle)) return true;
    return false;
}
void setDetail(Result& r, const char* s, size_t n) {
    size_t k = 0;
    for (; k < n && k + 1 < sizeof r.detail; k++) { const char c = s[k]; r.detail[k] = (c == ',' || c < 0x20 || c > 0x7E) ? ' ' : c; }
    r.detail[k] = 0;
}

/** Camera names in Wi-Fi SSIDs or Bluetooth names (community research on Flock Safety and similar cameras). */
bool cameraName(const char* s, size_t n) {
    return containsNoCase(s, n, "flock") || startsWithNoCase(s, n, "penguin") || startsWithNoCase(s, n, "pigvision");
}

/** Bluetooth serial modules found in card skimmers (HC-0x, RN-41/42 "RNBT", and the LE ones: JDY-, BT05, MLT-BT05,
 *  BT04-A). Also in hobby gear, so the detector reports them only close by and the app alerts only when stopped. */
bool skimmerName(const char* s, size_t n) {
    return startsWithNoCase(s, n, "hc-0") || startsWithNoCase(s, n, "rnbt") || startsWithNoCase(s, n, "jdy-") ||
        startsWithNoCase(s, n, "bt05") || startsWithNoCase(s, n, "mlt-bt05") || startsWithNoCase(s, n, "bt04-a") ||
        // fw 2.37 (owner): more LE serial modules' factory names: HM-10 ("HMSoft"), CC41-A, AT-09 / BT-05, HC-42, SH-HC-08
        startsWithNoCase(s, n, "hmsoft") || startsWithNoCase(s, n, "cc41") || startsWithNoCase(s, n, "bt-05") ||
        startsWithNoCase(s, n, "hc-42") || startsWithNoCase(s, n, "sh-hc-0") || startsWithNoCase(s, n, "hm-10");
}
/** fw 2.37 (owner): the factory Wi-Fi names of serial-to-Wi-Fi modules that newer skimmers use: HC-25 / HC-21,
 *  Hi-Link HLK-RM04 ("HI-LINK_xxxx"), USR-WIFI232, Ai-Thinker ESP8266 AT firmware ("AI-THINKER_xxxxxx") and the plain
 *  ESP8266 default "ESP_" + 6 hex. Close only (main.cpp), like the Bluetooth ones. */
bool skimmerSsid(const char* s, size_t n) {
    if (startsWithNoCase(s, n, "hc-25") || startsWithNoCase(s, n, "hc-21") || startsWithNoCase(s, n, "hi-link_") ||
        startsWithNoCase(s, n, "hlk-") || startsWithNoCase(s, n, "usr-wifi232") || startsWithNoCase(s, n, "ai-thinker_")) return true;
    if (n == 10 && startsWithNoCase(s, n, "esp_")) {
        for (size_t i = 4; i < 10; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'A' && s[i] <= 'F') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
        return true;
    }
    return false;
}

/** fw 2.8: a Tesla's phone-key name, "S" + 16 lowercase hex (the first 8 bytes of SHA-1 of the VIN) + C/D/P/R
 *  (trifinite, TEMPA). The same car always has the same name. */
bool teslaName(const char* s, size_t n) {
    if (n != 18 || s[0] != 'S') return false;
    for (size_t i = 1; i < 17; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
    return s[17] == 'C' || s[17] == 'D' || s[17] == 'P' || s[17] == 'R';
}
/** fw 2.8: GM's default in-car hotspot names (myChevrolet, myGMC, myCadillac, myBuick; GM bulletin 18-NA-283). */
bool gmHotspot(const char* s, size_t n) {
    return startsWithNoCase(s, n, "mychevrolet") || startsWithNoCase(s, n, "mygmc") || startsWithNoCase(s, n, "mycadillac") ||
        startsWithNoCase(s, n, "mybuick");
}

bool axonMac(const uint8_t mac[6]) { return mac[0] == 0x00 && mac[1] == 0x25 && mac[2] == 0xDF; }

uint32_t oui(const uint8_t m[6]) { return ((uint32_t)m[0] << 16) | ((uint32_t)m[1] << 8) | m[2]; }
/** fw 1.0, IEEE registry: police video makers (WatchGuard Video 00:1D:96, Digital Ally 00:23:BD). */
const char* policeMaker(const uint8_t m[6]) {
    switch (oui(m)) { case 0x001D96: return "WatchGuard"; case 0x0023BD: return "Digital Ally"; default: return nullptr; }
}
/** Fleet routers: Cradlepoint 00:30:44, 00:E0:1C; Sierra Wireless 00:A0:D5, 84:DB:2F, CC:93:4A, 50:13:9D. */
const char* fleetMaker(const uint8_t m[6]) {
    switch (oui(m)) {
        case 0x003044: case 0x00E01C: return "Cradlepoint";
        case 0x00A0D5: case 0x84DB2F: case 0xCC934A: case 0x50139D: return "Sierra Wireless";
        default: return nullptr;
    }
}
/** DJI's registered blocks (SZ DJI Technology): drones, controllers and goggles that use Wi-Fi. */
bool djiMac(const uint8_t m[6]) {
    switch (oui(m)) { case 0x60601F: case 0x34D262: case 0x481CB9: case 0xE47A2C: case 0x04A85A: case 0x0C9AE6: case 0x58B858: case 0x8C5823: return true;
                      default: return false; }
}

}  // namespace

Result classifyBle(const uint8_t* adv, size_t len, const uint8_t mac[6]) {
    Result r;
    size_t i = 0;
    while (i < len) {
        const uint8_t l = adv[i];
        if (l == 0 || i + 1 + l > len) break;
        const uint8_t type = adv[i + 1];
        const uint8_t* v = adv + i + 2;
        const size_t vn = l - 1;
        if (type == 0xFF && vn >= 4 && v[0] == 0x4C && v[1] == 0x00 && v[2] == 0x12 && v[3] == 0x19) {
            // Apple offline finding: 0x12 0x19 then a status byte; a full 25-byte key means separated from its owner
            r.kind = Kind::AIRTAG; r.separated = true;
        } else if (type == 0x16 && vn >= 3) {
            const uint16_t uuid = (uint16_t)(v[0] | (v[1] << 8));
            if (uuid == 0xFEAA && (v[2] == 0x40 || v[2] == 0x41)) { r.kind = Kind::GOOGLE_TAG; r.separated = v[2] == 0x41; }
            else if (uuid == 0xFCB2 && vn >= 4) {
                // Unwanted-tracker advert: network ID, then the near-owner bit (bit 0); 0 = separated
                if (r.kind == Kind::NONE) r.kind = Kind::TRACKER;
                r.separated = (v[3] & 0x01) == 0;
            }
            else if (uuid == 0xFD5A || uuid == 0xFD69) { if (r.kind == Kind::NONE) r.kind = Kind::SAMSUNG_TAG; }
            else if (uuid == 0xFEEC || uuid == 0xFEED) { if (r.kind == Kind::NONE) r.kind = Kind::TILE; }
            else if (uuid == 0xFFFA) { r.kind = Kind::DRONE; }
        } else if ((type == 0x02 || type == 0x03) && vn >= 2) {
            for (size_t k = 0; k + 1 < vn; k += 2) {
                const uint16_t uuid = (uint16_t)(v[k] | (v[k + 1] << 8));
                if ((uuid == 0xFEEC || uuid == 0xFEED) && r.kind == Kind::NONE) r.kind = Kind::TILE;
                if ((uuid == 0xFD5A || uuid == 0xFD69) && r.kind == Kind::NONE) r.kind = Kind::SAMSUNG_TAG;
                if (uuid == 0xFFFA) r.kind = Kind::DRONE;
                if (uuid >= 0x3081 && uuid <= 0x3083 && r.kind == Kind::NONE) { r.kind = Kind::WIFI_ATTACK; setDetail(r, "Flipper Zero", 12); }
                if (uuid == 0xFD5F && r.kind == Kind::NONE) { r.kind = Kind::GLASSES; setDetail(r, "Meta (glasses/Quest)", 20); }
            }
        } else if (type == 0xFF && vn >= 2 && r.kind == Kind::NONE) {
            // fw 1.0: camera glasses by company ID (Bluetooth SIG assigned numbers)
            const uint16_t c = (uint16_t)(v[0] | (v[1] << 8));
            if (c == 0x0D53) { r.kind = Kind::GLASSES; setDetail(r, "Ray-Ban Meta", 12); }
            else if (c == 0x01AB || c == 0x058E) { r.kind = Kind::GLASSES; setDetail(r, "Meta (glasses/Quest)", 20); }
            else if (c == 0x03C2) { r.kind = Kind::GLASSES; setDetail(r, "Snap Spectacles", 15); }
        } else if ((type == 0x08 || type == 0x09) && vn > 0) {
            if (cameraName((const char*)v, vn)) { r.kind = Kind::FLOCK; setDetail(r, (const char*)v, vn); }
            else if (startsWithNoCase((const char*)v, vn, "flipper ")) { r.kind = Kind::WIFI_ATTACK; setDetail(r, (const char*)v, vn); }
            else if (r.kind == Kind::NONE && skimmerName((const char*)v, vn)) { r.kind = Kind::SKIMMER; setDetail(r, (const char*)v, vn); }
            else if (r.kind == Kind::NONE && teslaName((const char*)v, vn)) { r.kind = Kind::VEHICLE; char t[23]; memcpy(t, "Tesla ", 6); memcpy(t + 6, (const char*)v + 1, 16); setDetail(r, t, 22); }   // the VIN hash: one ID for all the car's modules
        }
        i += 1 + l;
    }
    if (r.kind == Kind::NONE && axonMac(mac)) r.kind = Kind::AXON;
    if (r.kind == Kind::NONE) {   // fw 1.0
        if (const char* p = policeMaker(mac)) { r.kind = Kind::POLICE; setDetail(r, p, strlen(p)); }
        else if (const char* f = fleetMaker(mac)) { r.kind = Kind::FLEET; setDetail(r, f, strlen(f)); }
    }
    return r;
}

int popupType(const uint8_t* adv, size_t len) {
    size_t i = 0;
    while (i < len) {
        const uint8_t l = adv[i];
        if (l == 0 || i + 1 + l > len) break;
        const uint8_t type = adv[i + 1];
        const uint8_t* v = adv + i + 2;
        const size_t vn = l - 1;
        if (type == 0xFF && vn >= 3) {
            const uint16_t c = (uint16_t)(v[0] | (v[1] << 8));
            if (c == 0x004C && (v[2] == 0x07 || v[2] == 0x0F)) return 1;
            if (c == 0x0075 && vn >= 4 && v[2] == 0x42 && v[3] == 0x09) return 3;
            if (c == 0x0006 && v[2] == 0x03) return 4;
        }
        if (type == 0x16 && vn >= 2 && v[0] == 0x2C && v[1] == 0xFE) return 2;
        if ((type == 0x02 || type == 0x03) && vn >= 2) for (size_t k = 0; k + 1 < vn; k += 2) if (v[k] == 0x12 && v[k + 1] == 0x18) return 5;
        i += 1 + l;
    }
    return 0;
}

bool spyCamSsid(const char* s, size_t n) {
    static const char* const P[] = { "v380", "hdwificam", "lookcam", "hdlivecam", "wificam", "ipcam", "cloudcam", "minicam", "mini cam", "spycam", "hidvcam" };
    for (const char* p : P) if (startsWithNoCase(s, n, p)) return true;
    return false;
}

Result classifyWifi(const char* ssid, const uint8_t* ies, size_t iesLen, const uint8_t mac[6]) {
    Result r;
    const size_t sn = ssid ? strlen(ssid) : 0;
    if (sn && cameraName(ssid, sn)) { r.kind = Kind::FLOCK; setDetail(r, ssid, sn); return r; }
    // Remote ID in a beacon: vendor element (221) with OUI FA:0B:BC and type 0x0D
    size_t i = 0;
    while (ies && i + 2 <= iesLen) {
        const uint8_t id = ies[i], l = ies[i + 1];
        if (i + 2 + l > iesLen) break;
        if (id == 221 && l >= 4 && ies[i + 2] == 0xFA && ies[i + 3] == 0x0B && ies[i + 4] == 0xBC && ies[i + 5] == 0x0D) {
            r.kind = Kind::DRONE; if (sn) setDetail(r, ssid, sn); return r;
        }
        i += 2 + l;
    }
    // fw 1.0: DJI DroneID in a beacon (vendor element OUI 26:37:12, DJI's "Enhanced Wi-Fi" drones), or a DJI address
    i = 0;
    while (ies && i + 2 <= iesLen) {
        const uint8_t id = ies[i], l = ies[i + 1];
        if (i + 2 + l > iesLen) break;
        if (id == 221 && l >= 3 && ies[i + 2] == 0x26 && ies[i + 3] == 0x37 && ies[i + 4] == 0x12) { r.kind = Kind::DRONE; setDetail(r, "DJI DroneID", 11); return r; }
        i += 2 + l;
    }
    if (djiMac(mac)) { r.kind = Kind::DRONE; setDetail(r, sn ? ssid : "DJI Wi-Fi", sn ? sn : 9); return r; }
    if (axonMac(mac)) { r.kind = Kind::AXON; if (sn) setDetail(r, ssid, sn); return r; }
    if (const char* p = policeMaker(mac)) { r.kind = Kind::POLICE; setDetail(r, p, strlen(p)); return r; }
    if (const char* f = fleetMaker(mac)) { r.kind = Kind::FLEET; if (sn) setDetail(r, ssid, sn); else setDetail(r, f, strlen(f)); return r; }
    if (sn && spyCamSsid(ssid, sn)) { r.kind = Kind::CAMERA; setDetail(r, ssid, sn); return r; }
    if (sn && gmHotspot(ssid, sn)) { r.kind = Kind::VEHICLE; setDetail(r, ssid, sn); return r; }   // fw 2.8
    if (sn && skimmerSsid(ssid, sn)) { r.kind = Kind::SKIMMER; setDetail(r, ssid, sn); return r; }   // fw 2.37 (owner)
    if (!(mac[0] & 0x02) && oui(mac) == 0x001337) { r.kind = Kind::WIFI_ATTACK; setDetail(r, "WiFi Pineapple", 14); return r; }   // fw 2.8: Orient Power (Pineapple MK7)
    static const uint8_t PWN[6] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xDE, 0xAD };   // Pwnagotchi beacons (ESP32 Marauder's check)
    if (memcmp(mac, PWN, 6) == 0) { r.kind = Kind::WIFI_ATTACK; setDetail(r, "Pwnagotchi", 10); return r; }
    const int cm = cameraMaker(mac);
    if (cm >= 0) { r.kind = Kind::CAMERA; const char* m = cameraMakerName(cm); setDetail(r, m, strlen(m)); }
    return r;
}

bool MultiSsidMeter::add(const uint8_t bssid[6], const char* ssid, uint32_t now) {
    if (!ssid || !ssid[0] || (bssid[0] & 0x02)) return false;   // hidden names and random addresses don't count
    uint32_t h = 2166136261u; for (const char* p = ssid; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    Slot* s = nullptr; Slot* old = &slots[0];
    for (auto& x : slots) {
        if (x.used && memcmp(x.mac, bssid, 6) == 0) { s = &x; break; }
        if (!x.used) { if (old->used) old = &x; } else if (old->used && x.last < old->last) old = &x;
    }
    if (!s) { s = old; memset(s, 0, sizeof *s); memcpy(s->mac, bssid, 6); s->used = true; }
    s->last = now;
    int slot = -1, oldest = 0, distinct = 0;
    for (int i = 0; i < 4; i++) {
        if (s->h[i] && now - s->at[i] > 30000) s->h[i] = 0;   // older than 30 s: forget it
        if (s->h[i] == h) slot = i;
        if (!s->h[i] || s->at[i] < s->at[oldest]) oldest = i;
    }
    if (slot < 0) slot = oldest;
    s->h[slot] = h; s->at[slot] = now;
    for (int i = 0; i < 4; i++) if (s->h[i]) distinct++;
    if (distinct < 3 || (s->quietUntil && (int32_t)(now - s->quietUntil) < 0)) return false;
    s->quietUntil = (now + 600000) | 1;
    return true;
}

int cameraMaker(const uint8_t mac[6]) {
    if (mac[0] & 0x02) return -1;   // a locally administered (random) address isn't a maker's
    const uint32_t o = ((uint32_t)mac[0] << 16) | ((uint32_t)mac[1] << 8) | mac[2];
    int lo = 0, hi = CAMERA_OUI_N - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (CAMERA_OUIS[mid].oui == o) return CAMERA_OUIS[mid].maker;
        if (CAMERA_OUIS[mid].oui < o) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}
const char* cameraMakerName(int i) {
    return (i >= 0 && i < (int)(sizeof CAMERA_MAKERS / sizeof CAMERA_MAKERS[0])) ? CAMERA_MAKERS[i] : "";
}

void nearbyDetail(char* out, size_t cap, const uint8_t* adv, size_t len, bool randomAddr) {
    int company = -1;
    char nm[17] = {0};
    size_t i = 0;
    while (i < len) {
        const uint8_t l = adv[i];
        if (l == 0 || i + 1 + l > len) break;
        const uint8_t type = adv[i + 1];
        const uint8_t* v = adv + i + 2;
        const size_t vn = l - 1;
        if (type == 0xFF && vn >= 2 && company < 0) company = v[0] | (v[1] << 8);
        if ((type == 0x08 || type == 0x09) && vn > 0 && !nm[0]) {
            size_t k = 0;
            for (; k < vn && k + 1 < sizeof nm; k++) { const char c = (char)v[k]; nm[k] = (c == ',' || c == '/' || c < 0x20 || c > 0x7E) ? ' ' : c; }
            nm[k] = 0;
        }
        i += 1 + l;
    }
    if (company >= 0) snprintf(out, cap, "%c/%04x/%s", randomAddr ? 'R' : 'P', company, nm);
    else snprintf(out, cap, "%c/-/%s", randomAddr ? 'R' : 'P', nm);
}

void probeDetail(char* out, size_t cap, const char* ssid, bool randomAddr) {
    const char kind = randomAddr ? 'R' : 'P';
    if (!ssid || !ssid[0]) { snprintf(out, cap, "%c/w/", kind); return; }
    uint32_t h = 2166136261u;   // FNV-1a
    for (const char* c = ssid; *c; c++) { h ^= (uint8_t)*c; h *= 16777619u; }
    snprintf(out, cap, "%c/w/%08x", kind, (unsigned)h);
}

int formatLine(char* out, size_t cap, bool isNew, const Result& r, const uint8_t m[6], int rssi, int channel) {
    char detail[sizeof r.detail + 10];
    snprintf(detail, sizeof detail, "%s%s%s", r.separated ? "separated" : "", (r.separated && r.detail[0]) ? " " : "", r.detail);
    return snprintf(out, cap, "TDD1,%s,%s,%02x:%02x:%02x:%02x:%02x:%02x,%d,%d,%s", isNew ? "new" : "seen", name(r.kind),
                    m[0], m[1], m[2], m[3], m[4], m[5], rssi, channel, detail);
}

bool ridWifi(const uint8_t* f, size_t len, const uint8_t** msg, size_t* n) {
    if (!f || len < 30) return false;
    const uint8_t sub = f[0] & 0xFC;
    if (sub == 0x80) {   // beacon: header 24, timestamp 8, interval 2, capabilities 2, then elements
        size_t i = 36;
        while (i + 2 <= len) {
            const uint8_t id = f[i], l = f[i + 1];
            if (i + 2 + l > len) break;
            if (id == 221 && l >= 6 && f[i + 2] == 0xFA && f[i + 3] == 0x0B && f[i + 4] == 0xBC && f[i + 5] == 0x0D) {
                *msg = f + i + 7; *n = (size_t)l - 5; return true;   // past OUI, type and the counter
            }
            i += 2 + l;
        }
        return false;
    }
    if (sub == 0xD0) {   // action frame: NAN service discovery
        static const uint8_t da[6] = { 0x51, 0x6F, 0x9A, 0x01, 0x00, 0x00 };
        static const uint8_t sid[6] = { 0x88, 0x69, 0x19, 0x9D, 0x92, 0x09 };
        if (memcmp(f + 4, da, 6) != 0) return false;
        const uint8_t* a = f + 24;
        if (len < 24 + 6 + 13) return false;
        if (a[0] != 0x04 || a[1] != 0x09 || a[2] != 0x50 || a[3] != 0x6F || a[4] != 0x9A || a[5] != 0x13) return false;
        const uint8_t* d = a + 6;   // service descriptor attribute
        if (d[0] != 0x03 || memcmp(d + 3, sid, 6) != 0) return false;
        const size_t si = d[12];
        if (si < 2 || 24 + 6 + 13 + si > len) return false;
        *msg = d + 14; *n = si - 1; return true;   // past the counter
    }
    return false;
}

bool ridBle(const uint8_t* adv, size_t len, const uint8_t** msg, size_t* n) {
    size_t i = 0;
    while (i < len) {
        const uint8_t l = adv[i];
        if (l == 0 || i + 1 + l > len) break;
        const uint8_t* v = adv + i + 2;
        if (adv[i + 1] == 0x16 && l >= 1 + 2 + 2 + 25 && v[0] == 0xFA && v[1] == 0xFF && v[2] == 0x0D) {
            *msg = v + 4; *n = (size_t)l - 5; return true;
        }
        i += 1 + l;
    }
    return false;
}

bool hubSensor(const uint8_t* adv, size_t len) {
    size_t i = 0;
    while (i < len) {
        const uint8_t l = adv[i];
        if (l == 0 || i + 1 + l > len) break;
        const uint8_t type = adv[i + 1];
        const uint8_t* v = adv + i + 2;
        const size_t vn = l - 1;
        if (type == 0xFF && vn >= 2) {
            const uint16_t c = (uint16_t)(v[0] | (v[1] << 8));
            if (c == 0x0499 || c == 0xEC88 || c == 0x8801 || c == 0x0059 || c == 0x0001 || c == 0x0100) return true;
        }
        if ((type == 0x02 || type == 0x03) && vn >= 2) {   // SYTPMS-style tire sensors list service 0x27A5
            for (size_t k = 0; k + 1 < vn; k += 2) if (v[k] == 0xA5 && v[k + 1] == 0x27) return true;
        }
        if ((type == 0x08 || type == 0x09) && vn > 0) {
            const char* s = (const char*)v;
            if (startsWithNoCase(s, vn, "tpms") || startsWithNoCase(s, vn, "gvh5") || startsWithNoCase(s, vn, "gv5")
                || (vn >= 5 && (s[0] == 'H' || s[0] == 'B') && s[1] == '5' && isdigit((unsigned char)s[2]))) return true;
        }
        i += 1 + l;
    }
    return false;
}

int formatRaw(char* out, size_t cap, const char* tag, const uint8_t mac[6], int rssi, int channel, const uint8_t* d, size_t dn) {
    int k = snprintf(out, cap, "TDD1,%s,%02x:%02x:%02x:%02x:%02x:%02x,%d,%d,", tag, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], rssi, channel);
    if (k < 0 || (size_t)k + dn * 2 + 1 > cap) return 0;
    static const char hx[] = "0123456789abcdef";
    for (size_t j = 0; j < dn; j++) { out[k++] = hx[d[j] >> 4]; out[k++] = hx[d[j] & 15]; }
    out[k] = 0;
    return k;
}

}  // namespace Det
