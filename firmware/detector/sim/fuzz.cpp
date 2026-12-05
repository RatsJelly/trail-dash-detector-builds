#include "harness_main_only.inc"
#include <random>
int main() {
    hits = xQueueCreate(32, sizeof(Hit)); raws = xQueueCreate(6, sizeof(Raw)); cmds = xQueueCreate(6, sizeof(Cmd));
    ui::init(); dash::colors();
    std::mt19937 rng(1234);
    auto rb = [&](int n){ std::vector<uint8_t> v(n); for (auto& b : v) b = rng() & 0xFF; return v; };
    const uint8_t mac[6] = {1,2,3,4,5,6};
    for (int it = 0; it < 200000; it++) {       // Bluetooth adverts: classifier, popups, Remote ID, hub, nearby
        const int n = rng() % 32; auto v = rb(n);
        if (n > 2 && (rng() & 3) == 0) { v[0] = (uint8_t)(n - 1); v[1] = (rng() & 1) ? 0xFF : 0x16; }
        uint8_t* d = n ? (uint8_t*)malloc(n) : nullptr; if (n) memcpy(d, v.data(), n);
        Det::Result r = Det::classifyBle(d, n, mac); (void)r;
        Det::popupType(d, n); const uint8_t* m; size_t mn; Det::ridBle(d, n, &m, &mn); Det::hubSensor(d, n);
        char det[24]; Det::nearbyDetail(det, sizeof det, d, n, true);
        free(d);
    }
    for (int it = 0; it < 100000; it++) {       // Wi-Fi frames of every type and length
        const int len = rng() % 120; const size_t sz = sizeof(wifi_promiscuous_pkt_t) + len;
        uint8_t* buf = (uint8_t*)malloc(sz); auto v = rb(len);
        wifi_promiscuous_pkt_t* p = (wifi_promiscuous_pkt_t*)buf; p->rx_ctrl.sig_len = len; p->rx_ctrl.rssi = -40; p->rx_ctrl.channel = 1;
        if (len) memcpy(p->payload, v.data(), len);
        if (len && (rng() & 1)) { const uint8_t subs[] = {0x80, 0x50, 0x40, 0xD0, 0xC0, 0xB0}; p->payload[0] = subs[rng() % 6]; }
        onFrame(buf, (rng() & 3) == 0 ? WIFI_PKT_DATA : WIFI_PKT_MGMT);
        free(buf);
    }
    const char* heads[] = {"SOS ", "SOS FAIL", "SOS SENT", "TIME ", "DASH ", "DASH2 ", "DASH3 ", "DASH4 ", "DIM ", "CAMP 1", "CAMP 0", "HUB ", "LOG", "GLIST 1/2 ", "GLIST 2/2 "};
    for (int it = 0; it < 50000; it++) {        // phone commands: every head with random tails
        std::string c = heads[rng() % 15];
        const int n = rng() % 300; const char al[] = "0123456789,|.- abcXYZ";
        for (int i = 0; i < n; i++) c += al[rng() % (sizeof al - 1)];
        char* b = (char*)malloc(c.size() + 1); memcpy(b, c.c_str(), c.size() + 1);
        command(b); free(b);
        if (it % 97 == 0) { over = Over::PICK; pickSlot = it % 4; pickPage = it % 3; simOut = fopen("/dev/null", "w"); draw(); onTap(160, 34 + (it % 7) * 28); fclose(simOut); over = Over::NONE; }
        if (it % 500 == 0) { page = (it & 1000) ? Page::DASH : Page::DETECT; dashFull = true; simOut = fopen("/dev/null", "w"); draw(); fclose(simOut); }
    }
#if TD_HAS_MESH
    {   // fw 2.7: mesh commands, and random bytes from the Meshtastic UART
        meshSetup();
        const char* mh[] = {"MSG ", "MSG 1 0 ", "MSG 2 !", "MESHPOS ", "MESHCFG ", "MESHLOG?"};
        for (int it = 0; it < 20000; it++) {
            std::string c = mh[rng() % 6]; const int n = rng() % 260; const char al[] = "0123456789,!.- abcdefXYZ\n";
            for (int i = 0; i < n; i++) c += al[rng() % (sizeof al - 1)];
            char* b = (char*)malloc(c.size() + 1); memcpy(b, c.c_str(), c.size() + 1); command(b); free(b);
        }
        for (int it = 0; it < 300000; it++) {
            uint8_t b = rng() & 0xFF; if ((rng() & 63) == 0) b = 0x94; if ((rng() & 63) == 1) b = 0xC3;
            meshLink.feed(b, (uint32_t)it);
            if (it % 1000 == 0) meshLoop((uint32_t)it * 10);
        }
    }
#endif
    Hit h; while (xQueueReceive(hits, &h, 0)) {}
    printf("fuzz: ok\n");
    return 0;
}
