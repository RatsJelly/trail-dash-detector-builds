// fw 2.66 (owner chose for the Heltec touch kit: Wi-Fi status on the screen, a Nearby networks page and the same list
// in the app): the 2.4 GHz networks heard in beacons and probe answers, kept in memory only (never logged or saved).
// Pure: no hardware (host tested). The Wi-Fi task adds; the screen and the app's NETS? read a sorted copy.
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>

namespace Det {
struct WifiNets {
    static constexpr int N = 32;               // the 32 strongest kept; a weaker newcomer replaces the oldest or weakest
    static constexpr uint32_t KEEP_MS = 120000;  // shown while heard in the last 2 minutes
    // fw 2.93 (owner: Wardrive map, Wi-Fi by security): what the network asks for, read from its beacon
    enum Sec : uint8_t { OPEN = 0, WEP = 1, WPA = 2, WPA2 = 3, WPA3 = 4, WPA23 = 5 };
    struct Net { uint8_t mac[6]; char ssid[33]; uint8_t ch; int8_t rssi; bool locked; uint32_t at; uint8_t sec; };

    /** fw 2.93: a beacon's security from its tagged elements ([ies], [len] bytes, FCS excluded) and its privacy bit.
     *  RSN (48) AKMs 00-0F-AC: 8 SAE, 24 SAE-ext, 18 OWE, 11/12 Suite B = WPA3; 1, 2, 5, 6 = WPA2; both = WPA2/WPA3.
     *  WPA1 = vendor element 00-50-F2 type 1. Privacy bit with neither = WEP. Every read is bounds-checked. */
    static uint8_t secOf(const uint8_t* ies, int len, bool privacy) {
        bool rsn = false, wpa1 = false, w2 = false, w3 = false;
        for (int i = 0; i + 2 <= len; ) {
            const int id = ies[i], el = ies[i + 1];
            if (i + 2 + el > len) break;
            const uint8_t* e = ies + i + 2;
            if (id == 48 && el >= 8) {
                rsn = true;
                int o = 2 + 4;                                   // version, group cipher
                if (o + 2 > el) { w2 = true; i += 2 + el; continue; }
                const int pc = e[o] | (e[o + 1] << 8); o += 2 + 4 * pc;   // pairwise ciphers
                if (pc > 16 || o + 2 > el) { w2 = true; i += 2 + el; continue; }
                const int ac = e[o] | (e[o + 1] << 8); o += 2;
                for (int k = 0; k < ac && k < 16 && o + 4 <= el; k++, o += 4) {
                    if (e[o] != 0x00 || e[o + 1] != 0x0F || e[o + 2] != 0xAC) { w2 = true; continue; }
                    const uint8_t t = e[o + 3];
                    if (t == 8 || t == 24 || t == 18 || t == 11 || t == 12 || t == 25) w3 = true; else w2 = true;
                }
                if (!w2 && !w3) w2 = true;
            } else if (id == 221 && el >= 4 && e[0] == 0x00 && e[1] == 0x50 && e[2] == 0xF2 && e[3] == 1) wpa1 = true;
            i += 2 + el;
        }
        if (rsn) return w3 ? (w2 ? WPA23 : WPA3) : WPA2;
        if (wpa1) return WPA;
        return privacy ? WEP : OPEN;
    }
    Net nets[N]; int n = 0;

    /** One beacon or probe answer: [ssid] up to 32 bytes (empty: a hidden network), [locked] its privacy bit. */
    void add(const uint8_t mac[6], const char* ssid, uint8_t ch, int rssi, bool locked, uint32_t now, uint8_t sec = 0xFF) {
        int slot = -1;
        for (int i = 0; i < n; i++) if (memcmp(nets[i].mac, mac, 6) == 0) { slot = i; break; }
        if (slot < 0) {
            if (n < N) slot = n++;
            else {   // full: the one gone longest, else the weakest when this one is stronger
                int old = 0, weak = 0;
                for (int i = 1; i < N; i++) {
                    if ((int32_t)(nets[old].at - nets[i].at) > 0) old = i;
                    if (nets[i].rssi < nets[weak].rssi) weak = i;
                }
                if (now - nets[old].at >= KEEP_MS) slot = old;
                else if (rssi > nets[weak].rssi) slot = weak;
                else return;
            }
            memcpy(nets[slot].mac, mac, 6); nets[slot].rssi = (int8_t)rssi;
        } else {
            nets[slot].rssi = (int8_t)((nets[slot].rssi * 3 + rssi) / 4);   // steadier than one frame
        }
        Net& e = nets[slot];
        int k = 0; if (ssid) for (; k < 32 && ssid[k]; k++) e.ssid[k] = (ssid[k] >= 32 && ssid[k] < 127) ? ssid[k] : '?';
        e.ssid[k] = 0;
        e.ch = ch; e.locked = locked; e.at = now;
        e.sec = sec != 0xFF ? sec : (uint8_t)(locked ? WPA2 : OPEN);   // fw 2.93: callers without the elements guess from the bit
    }
    /** The networks heard in the last 2 minutes, strongest first, into [out]; returns how many. */
    int list(Net* out, int cap, uint32_t now) const {
        int m = 0;
        for (int i = 0; i < n && m < cap; i++) if (now - nets[i].at < KEEP_MS) out[m++] = nets[i];
        for (int i = 1; i < m; i++) { Net t = out[i]; int j = i; while (j > 0 && out[j - 1].rssi < t.rssi) { out[j] = out[j - 1]; j--; } out[j] = t; }
        return m;
    }
    /** 0.0.30b (owner picked "Tell building Wi-Fi apart"): whether [mac] is one of the access points heard in the last 2
     *  minutes: 2 the same address, 1 the same radio (the first five bytes match: one access point broadcasting several
     *  networks), 0 not heard. [ssid] (33 bytes, may be null) gets that network's name. */
    int knownAp(const uint8_t mac[6], uint32_t now, char* ssid) const {
        int best = 0;
        for (int i = 0; i < n; i++) {
            if (now - nets[i].at >= KEEP_MS) continue;
            const int k = memcmp(nets[i].mac, mac, 6) == 0 ? 2 : (memcmp(nets[i].mac, mac, 5) == 0 ? 1 : 0);
            if (k > best) { best = k; if (ssid) snprintf(ssid, 33, "%s", nets[i].ssid); if (k == 2) break; }
        }
        return best;
    }
    int count(uint32_t now) const { int m = 0; for (int i = 0; i < n; i++) if (now - nets[i].at < KEEP_MS) m++; return m; }
};
}  // namespace Det
