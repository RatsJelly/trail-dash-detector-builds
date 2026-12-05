// fw 2.72 (owner: "since we have nearby Wi-Fi, can we also put nearby Bluetooth devices, like a mouse that's looking to
// be connected ... just general information"): every Bluetooth LE device the scan hears, with what its advert says about
// itself, kept in memory only (never logged or saved) for the app's Nearby Bluetooth list (BLES?, owner's phone only).
// Pure: no hardware (host tested).
#pragma once
#include <stdint.h>
#include <string.h>
#include <stddef.h>

namespace Det {
struct BleNear {
    static constexpr int N = 32;                 // the 32 strongest kept; a weaker newcomer replaces the oldest or weakest
    static constexpr uint32_t KEEP_MS = 120000;  // listed while heard in the last 2 minutes
    struct Dev {
        uint8_t mac[6]; char name[21]; int8_t rssi; uint32_t at;
        bool connectable;   // takes connections (pairing or reconnecting)
        uint8_t flags;      // the advert's Flags byte (bit 0 limited, bit 1 general discoverable: "pairing mode")
        uint16_t appearance;   // what it says it is (0: not said)
        uint16_t company;      // the maker in its manufacturer data (0xFFFF: none)
        bool hid;              // offers the keyboard / mouse service (0x1812)
    };
    Dev devs[N]; int n = 0;

    /** What an advert says about the device (name, flags, appearance, maker, HID service). */
    struct Info { char name[21]; uint8_t flags; uint16_t appearance; uint16_t company; bool hid; };
    static Info parse(const uint8_t* p, size_t len) {
        Info in{}; in.company = 0xFFFF;
        size_t i = 0;
        while (i + 1 < len) {
            const uint8_t l = p[i]; if (l == 0 || i + 1 + l > len) break;
            const uint8_t t = p[i + 1]; const uint8_t* d = p + i + 2; const size_t dn = l - 1;
            if (t == 0x01 && dn >= 1) in.flags = d[0];
            else if ((t == 0x08 || t == 0x09) && (t == 0x09 || !in.name[0])) {   // complete name wins over short
                size_t k = 0; for (; k < dn && k < 20; k++) in.name[k] = (d[k] >= 32 && d[k] < 127 && d[k] != ',') ? (char)d[k] : '?';
                in.name[k] = 0;
            }
            else if (t == 0x19 && dn >= 2) in.appearance = (uint16_t)(d[0] | (d[1] << 8));
            else if (t == 0xFF && dn >= 2) in.company = (uint16_t)(d[0] | (d[1] << 8));
            else if ((t == 0x02 || t == 0x03) && dn >= 2) { for (size_t k = 0; k + 1 < dn; k += 2) if ((d[k] | (d[k + 1] << 8)) == 0x1812) in.hid = true; }
            i += 1 + l;
        }
        return in;
    }

    /** One advert from [mac]; a name, appearance or maker heard before is kept when this advert leaves it out. */
    void add(const uint8_t mac[6], const Info& in, int rssi, bool connectable, uint32_t now) {
        int slot = -1;
        for (int i = 0; i < n; i++) if (memcmp(devs[i].mac, mac, 6) == 0) { slot = i; break; }
        if (slot < 0) {
            if (n < N) slot = n++;
            else {
                int old = 0, weak = 0;
                for (int i = 1; i < N; i++) {
                    if ((int32_t)(devs[old].at - devs[i].at) > 0) old = i;
                    if (devs[i].rssi < devs[weak].rssi) weak = i;
                }
                if (now - devs[old].at >= KEEP_MS) slot = old;
                else if (rssi > devs[weak].rssi) slot = weak;
                else return;
            }
            Dev& e = devs[slot]; memset(&e, 0, sizeof e); memcpy(e.mac, mac, 6); e.rssi = (int8_t)rssi; e.company = 0xFFFF;
        } else {
            devs[slot].rssi = (int8_t)((devs[slot].rssi * 3 + rssi) / 4);
        }
        Dev& e = devs[slot];
        if (in.name[0]) { memcpy(e.name, in.name, sizeof e.name); e.name[20] = 0; }
        if (in.appearance) e.appearance = in.appearance;
        if (in.company != 0xFFFF) e.company = in.company;
        if (in.hid) e.hid = true;
        e.flags = in.flags; e.connectable = connectable; e.at = now;
    }
    /** The devices heard in the last 2 minutes, strongest first; returns how many. */
    int list(Dev* out, int cap, uint32_t now) const {
        int m = 0;
        for (int i = 0; i < n && m < cap; i++) if (now - devs[i].at < KEEP_MS) out[m++] = devs[i];
        for (int i = 1; i < m; i++) { Dev t = out[i]; int j = i; while (j > 0 && out[j - 1].rssi < t.rssi) { out[j] = out[j - 1]; j--; } out[j] = t; }
        return m;
    }
};
}  // namespace Det
