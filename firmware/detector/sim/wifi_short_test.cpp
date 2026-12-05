// fw 2.0: a short beacon must not make the Wi-Fi callback read past the frame (run under AddressSanitizer)
#include "harness_main_only.inc"
int main() {
    for (int len = 28; len <= 60; len++) {
        const size_t sz = sizeof(wifi_promiscuous_pkt_t) + (size_t)len;
        uint8_t* buf = (uint8_t*)malloc(sz);           // exactly the frame: ASan catches any read past it
        memset(buf, 0, sz);
        wifi_promiscuous_pkt_t* p = (wifi_promiscuous_pkt_t*)buf;
        p->rx_ctrl.sig_len = len; p->rx_ctrl.rssi = -50; p->rx_ctrl.channel = 6;
        uint8_t* f = p->payload;
        f[0] = 0x80;                                    // beacon
        for (int i = 36; i + 1 < len; i += 2) { f[i] = 221; f[i + 1] = 30; }   // vendor elements claiming 30 bytes
        onFrame(buf, WIFI_PKT_MGMT);
        free(buf);
    }
    printf("short beacons: ok\n");
    {   // fw 2.8 review: a phone probing for a GM hotspot is not a car; the car's own beacon is
        hits = xQueueCreate(32, sizeof(Hit));
        auto send = [](uint8_t sub, uint8_t m5) {
            const char* name = "myChevrolet 4821"; const int sl = (int)strlen(name);
            const int ies = sub == 0x40 ? 24 : 36, len = ies + 2 + sl + 4;
            static uint8_t buf[sizeof(wifi_promiscuous_pkt_t) + 128]; memset(buf, 0, sizeof buf);
            wifi_promiscuous_pkt_t* p = (wifi_promiscuous_pkt_t*)buf;
            p->rx_ctrl.sig_len = len; p->rx_ctrl.rssi = -50; p->rx_ctrl.channel = 6;
            uint8_t* f = p->payload; f[0] = sub;
            const uint8_t mac[6] = {0x00, 0x24, 0x01, 9, 9, m5}; memcpy(f + 10, mac, 6);
            f[ies] = 0; f[ies + 1] = (uint8_t)sl; memcpy(f + ies + 2, name, sl);
            onFrame(buf, WIFI_PKT_MGMT);
            for (int i = 0; i < SEEN_N; i++) if (seen[i].used && memcmp(seen[i].mac, mac, 6) == 0) return true;
            return false;
        };
        if (send(0x40, 1)) { printf("FAIL probe for a GM hotspot counted as a vehicle\n"); return 1; }
        if (!send(0x80, 2)) { printf("FAIL GM hotspot beacon not seen\n"); return 1; }
        printf("gm probe: ok\n");
    }
    return 0;
}
