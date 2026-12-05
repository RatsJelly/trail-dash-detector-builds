// Dash Detector: what a Bluetooth advert or a Wi-Fi frame is. Pure functions (no Arduino), host-tested.
//
// Written from public standards and published research only (sources in README.md): the IETF "Detecting Unwanted
// Location Trackers" draft (service data 0xFCB2 and its near-owner bit), Google's Find Hub / FMDN frames (service
// data 0xFEAA, frame type 0x40/0x41), Apple's offline-finding advert (company 0x004C, type 0x12, length 0x19, as
// documented by the OpenHaystack research), the Bluetooth SIG's assigned 16-bit UUIDs (Samsung 0xFD5A/0xFD69,
// Tile 0xFEEC/0xFEED, ASTM Remote ID 0xFFFA), the IEEE OUI registry (Axon 00:25:DF), ASTM F3411 Remote ID over
// Wi-Fi beacons (vendor element OUI FA:0B:BC, type 0x0D) and the Wi-Fi names community research ties to Flock
// Safety and similar cameras.
#pragma once
#include <string.h>
#include <stddef.h>
#include <stdint.h>

namespace Det {

enum class Kind : uint8_t {
    NONE = 0,
    AIRTAG,        // Apple Find My offline finding (AirTag and Find My accessories)
    GOOGLE_TAG,    // Google Find Hub (FMDN) tag
    SAMSUNG_TAG,   // Samsung SmartTag
    TILE,          // Tile
    TRACKER,       // any other tag using the cross-platform unwanted-tracker advert (0xFCB2)
    DRONE,         // ASTM F3411 Remote ID (Bluetooth or Wi-Fi)
    FLOCK,         // Flock Safety and similar camera Wi-Fi / Bluetooth names
    AXON,          // Axon (body cameras, in-car systems), by its registered address block
    CAMERA,        // a Wi-Fi camera by its maker's registered address block (Hikvision, Ring, Wyze...): camera_oui.h
    SKIMMER,       // a Bluetooth LE serial module of the kinds found in card skimmers (HC-08, JDY-, BT05...): close only
    WIFI_ATTACK,   // a Wi-Fi attack tool announcing itself (a Pwnagotchi's beacons come from DE:AD:BE:EF:DE:AD)
    NEARBY,        // camp watch: any other device close by, only while the phone has camp watch on
    // fw 1.0 (appended, so the numbers above and the Known list saved on the board keep their meaning)
    GLASSES,       // camera glasses: Meta / Ray-Ban (Luxottica) or Snap Spectacles, by their Bluetooth company ID
    POLICE,        // police video gear by registered address block (WatchGuard Video, Digital Ally); Axon stays AXON
    FLEET,         // a cellular fleet router (Cradlepoint, Sierra Wireless): police cars, ambulances, buses, work trucks
    BLE_SPAM,      // a pairing-popup flood (Flipper Zero "BLE spam" and its phone ports): many fresh addresses at once
    BEACON_FLOOD,  // a Wi-Fi beacon flood: many made-up networks from random addresses in one channel dwell
    ROGUE_AP,      // an evil twin (an open copy of a secured network) or a KARMA hotspot (answers to many names)
    QUIET,         // Bluetooth and Wi-Fi went quiet together: possible jamming (the phone adds GPS and cell)
    ARRIVAL,       // camp watch at night: lights hit the light sensor as new devices show up
    // fw 2.8 (appended)
    VEHICLE,       // a car by its own radio: Tesla phone-key names, GM default hotspots (the app decides "following")
    // fw 2.16 (appended): heard by the Heltec V4's LoRa radio (listen-only)
    MESH_NODE,     // a Meshtastic node: detail "<name>|<lat>|<lon>" (its own shared position; blank when unknown)
    LORA_TAG,      // a LoRaWAN device by its in-the-clear address (a LoRa tracker if it follows you; the app decides)
    MESHCORE,      // a MeshCore node by its advert: detail "<name>|<lat>|<lon>"
    JAM_900,       // the whole 900 MHz band loud for 3 sweeps in a row: possible jamming
    FPV_LINK,      // a 900 MHz hopping control link (ExpressLRS / Crossfire): an FPV drone close by (best effort)
    COUNT
};

const char* name(Kind k);

/** fw 2.8: one access point (BSSID) beaconing 3+ different network names within 30 s: a WiFi Pineapple's
 *  "SSID pool" or a KARMA tool (PineScan's MultiSSID rule). add() is true once, then quiet for 10 min per BSSID. */
struct MultiSsidMeter {
    bool add(const uint8_t bssid[6], const char* ssid, uint32_t nowMs);
    struct Slot { uint8_t mac[6]; bool used; uint32_t last, quietUntil; uint32_t h[4]; uint32_t at[4]; };
    Slot slots[16] = {};
};
/** Trackers are only interesting when they move with you (the app decides that from GPS). */
bool isTracker(Kind k);
/** fw 2.48 (owner chose "wake only for alerts"): finds that turn a dark screen back on: trackers, drones, skimmers,
 *  camera glasses and attacks or jamming. Cameras, police and fleet gear, vehicles and mesh nodes are listed quietly. */
bool wakesScreen(Kind k);

struct Result {
    Kind kind = Kind::NONE;
    /** Trackers: true when the advert says it's away from its owner (Apple: status; 0xFCB2: near-owner bit 0). */
    bool separated = false;
    /** A short detail: a matched name, or "" */
    char detail[40] = {0};   // fw 2.16: 40 (was 24), room for a mesh node's name and position
};

/** A Bluetooth advert: [adv] the raw advertising (and scan response) bytes, [mac] the address, most significant
 *  byte first (as printed). */
Result classifyBle(const uint8_t* adv, size_t len, const uint8_t mac[6]);

/** A Wi-Fi beacon or probe request: [ssid] (may be empty), [ies]/[iesLen] the frame's information elements,
 *  [mac] the transmitter, most significant byte first. */
Result classifyWifi(const char* ssid, const uint8_t* ies, size_t iesLen, const uint8_t mac[6]);

/** Camp watch: a nearby device's detail, "<P|R>/<company hex or ->/<name>" (P: public address, R: random), from its
 *  advert: the first manufacturer data's company ID and its name, if it sends them. */
void nearbyDetail(char* out, size_t cap, const uint8_t* adv, size_t len, bool randomAddr);

/** fw 2.15 (owner): camp watch over Wi-Fi: a phone's probe request (it's looking for a network it knows). Detail
 *  "<P|R>/w/<8 hex>": P/R the address kind, "w" marks Wi-Fi, then a hash of the network name it asked for (empty for a
 *  broadcast probe). The name itself never leaves the board: a stranger's home network names stay private. */
void probeDetail(char* out, size_t cap, const char* ssid, bool randomAddr);

/** The line sent to the phone: TDD1,<new|seen>,<KIND>,<aa:bb:cc:dd:ee:ff>,<rssi>,<channel>,<detail> (no newline). */
int formatLine(char* out, size_t cap, bool isNew, const Result& r, const uint8_t mac[6], int rssi, int channel);

/** Remote ID (ASTM F3411) in a whole Wi-Fi management frame (802.11 header included, FCS excluded): a beacon's
 *  vendor element (OUI FA:0B:BC, type 0x0D) or a NAN service discovery action frame (to 51:6F:9A:01:00:00, Wi-Fi
 *  Alliance OUI type 0x13, service ID 88:69:19:9D:92:09). [msg]/[n] point at the message (pack) after the counter.
 *  Layouts from the open-source opendroneid-core-c (Apache 2.0, read as documentation). */
bool ridWifi(const uint8_t* f, size_t len, const uint8_t** msg, size_t* n);

/** Remote ID in a Bluetooth advert: service data 0xFFFA, app code 0x0D, a counter, then one 25-byte message (or a
 *  pack on Bluetooth 5). [msg]/[n] point at the message. */
bool ridBle(const uint8_t* adv, size_t len, const uint8_t** msg, size_t* n);

/** Sensor hub: an advert the phone decodes (RuuviTag 0x0499, Govee 0xEC88 / 0x8801 / 0x0001 / "GV"/"H5" names,
 *  Mopeka 0x0059, BLE TPMS 0x0001 / 0x0100 / service 0x27A5 / "TPMS" names). */
bool hubSensor(const uint8_t* adv, size_t len);

/** fw 1.0: a pairing-popup advert (what BLE spam tools send): 1 Apple proximity pairing (0x07) or nearby action
 *  (0x0F), 2 Google Fast Pair (service data 0xFE2C), 3 Samsung (company 0x0075, 0x42 0x09 "Easy Setup"), 4 Microsoft
 *  Swift Pair (company 0x0006, beacon 0x03), 5 HID "settings flood" (service 0x1812); 0 none. Real earbuds send these
 *  too, so one alone means nothing: SpamMeter looks for a burst of fresh addresses. */
int popupType(const uint8_t* adv, size_t len);

/** fw 1.0: Wi-Fi setup names cheap hidden / spy cameras broadcast (V380, HDWiFiCam, LookCam...). */
bool spyCamSsid(const char* s, size_t n);

/** Wi-Fi channels to hop, in order: 1, 6 and 11 (where nearly every network and attack is) five times as often. */
static const uint8_t HOP_ORDER[] = { 1, 6, 11, 2, 3, 1, 6, 11, 4, 5, 1, 6, 11, 7, 8, 1, 6, 11, 9, 10, 1, 6, 11, 12, 13 };

/** The camera maker (index into CAMERA_MAKERS) whose registered prefix [mac] has, or -1. */
int cameraMaker(const uint8_t mac[6]);
const char* cameraMakerName(int i);

/** Deauthentication / disassociation flood check, per channel dwell: [add] from the Wi-Fi callback, [dwellEnd] at
 *  each channel hop; true (at most once per [cooldownMs]) when a dwell saw [threshold] or more of them. Attack tools
 *  send hundreds a second; a normal network sends a few when a device leaves. */
struct DeauthMeter {
    volatile uint16_t n = 0;
    uint16_t last = 0;
    uint32_t alertAt = 0;
    bool alerted = false;
    // 0.0.30b (owner picked "Record sender and target"): who sent this dwell's frames. Up to [S] different senders
    // (transmitter address) with their network (BSSID), how many each and their strongest signal; frames to everyone
    // (broadcast receiver) counted apart. At [dwellEnd] the busiest sender is kept in top* for the report.
    static const int S = 4;
    struct Snd { uint8_t tx[6]; uint8_t bssid[6]; uint8_t rx[6]; uint16_t n; int8_t rssi; };
    Snd s[S] = {}; uint8_t sn = 0; volatile uint16_t bcast = 0;
    uint8_t topTx[6] = {0}, topBssid[6] = {0}, topRx[6] = {0}; uint16_t topN = 0, lastBcast = 0; int8_t topRssi = 0; uint8_t senders = 0;
    void add() { if (n < 60000) n++; }
    /** One frame: [tx] its transmitter, [bssid] its network, [rx] its receiver (FF:FF:FF:FF:FF:FF: everyone), [rssi]. */
    void add(const uint8_t tx[6], const uint8_t bssid[6], const uint8_t rx[6], int rssi) {
        add();
        bool all = true; for (int i = 0; i < 6; i++) if (rx[i] != 0xFF) { all = false; break; }
        if (all && bcast < 60000) bcast++;
        for (int i = 0; i < sn; i++) if (memcmp(s[i].tx, tx, 6) == 0) {
            if (s[i].n < 60000) s[i].n++;
            if (rssi > s[i].rssi) s[i].rssi = (int8_t)rssi;
            if (!all) memcpy(s[i].rx, rx, 6);
            return;
        }
        if (sn < S) { Snd& e = s[sn++]; memcpy(e.tx, tx, 6); memcpy(e.bssid, bssid, 6); memcpy(e.rx, rx, 6); e.n = 1; e.rssi = (int8_t)rssi; }
    }
    bool dwellEnd(uint32_t now, uint16_t threshold, uint32_t cooldownMs) {
        int t = -1; for (int i = 0; i < sn; i++) if (t < 0 || s[i].n > s[t].n) t = i;
        if (t >= 0) { memcpy(topTx, s[t].tx, 6); memcpy(topBssid, s[t].bssid, 6); memcpy(topRx, s[t].rx, 6); topN = s[t].n; topRssi = s[t].rssi; }
        else { memset(topTx, 0, 6); memset(topBssid, 0, 6); memset(topRx, 0, 6); topN = 0; topRssi = 0; }
        senders = sn; lastBcast = bcast; sn = 0; bcast = 0;
        last = n; n = 0;
        if (last < threshold) return false;
        if (alerted && now - alertAt < cooldownMs) return false;
        alerted = true; alertAt = now; return true;
    }
};

/** fw 1.0: a burst of pairing popups from many fresh addresses (spam tools change address on every advert). [add]
 *  each popup advert heard at [rssi] or stronger; [check] true (at most once per [cooldownMs]) when [threshold] or
 *  more different addresses sent one within the last [windowMs]. */
struct SpamMeter {
    static const int N = 64;
    struct E { uint32_t h, at; };
    E e[N] = {};
    int next = 0;
    uint32_t alertAt = 0; bool alerted = false;
    uint16_t last = 0; int8_t lastRssi = 0;
    static uint32_t hash(const uint8_t m[6]) { uint32_t h = 2166136261u; for (int i = 0; i < 6; i++) { h ^= m[i]; h *= 16777619u; } return h ? h : 1; }
    void add(const uint8_t mac[6], int rssi, uint32_t now) {
        const uint32_t h = hash(mac);
        for (int i = 0; i < N; i++) if (e[i].h == h) { e[i].at = now; return; }
        e[next].h = h; e[next].at = now; next = (next + 1) % N;
        if (rssi > lastRssi || lastRssi == 0) lastRssi = (int8_t)rssi;
    }
    bool check(uint32_t now, uint16_t threshold, uint32_t windowMs, uint32_t cooldownMs) {
        uint16_t n = 0;
        for (int i = 0; i < N; i++) if (e[i].h && now - e[i].at <= windowMs) n++;
        last = n;
        if (n < threshold) { if (n == 0) lastRssi = 0; return false; }
        if (alerted && now - alertAt < cooldownMs) return false;
        alerted = true; alertAt = now; return true;
    }
};

/** fw 1.0: beacon flood check, per channel dwell: [add] each beacon's transmitter and signal; at [dwellEnd], true
 *  (at most once per [cooldownMs]) when [threshold] or more different random (locally administered) addresses beaconed
 *  in that dwell at nearly the same strength (within 10 dB: one transmitter). A busy street has many networks, but
 *  real access points use their maker's addresses and arrive at all strengths. */
struct FloodMeter {
    static const int N = 48;
    uint32_t h[N] = {}; int8_t r[N] = {}; int n = 0;
    uint16_t last = 0; uint32_t alertAt = 0; bool alerted = false;
    void add(const uint8_t mac[6], int rssi) {
        if (!(mac[0] & 0x02)) return;   // a maker's address: a real access point
        const uint32_t x = SpamMeter::hash(mac);
        for (int i = 0; i < n; i++) if (h[i] == x) return;
        if (n < N) { h[n] = x; r[n] = (int8_t)rssi; n++; }
    }
    bool dwellEnd(uint32_t now, uint16_t threshold, uint32_t cooldownMs) {
        // the largest group within 10 dB of each other
        int best = 0;
        for (int i = 0; i < n; i++) { int c = 0; for (int j = 0; j < n; j++) if (r[j] >= r[i] && r[j] - r[i] <= 10) c++; if (c > best) best = c; }
        last = (uint16_t)best; n = 0;
        if (best < threshold) return false;
        if (alerted && now - alertAt < cooldownMs) return false;
        alerted = true; alertAt = now; return true;
    }
};

/** fw 1.0: evil twins and KARMA hotspots. [beacon] each named network a beacon or probe response announces, with
 *  its address and whether it asks for a password (the privacy bit). Returns 1 when a network name that was secured
 *  shows up open from another address (an evil twin), 2 when one address has answered to [karmaNames] or more
 *  different names in [windowMs] (a KARMA / Pineapple hotspot), else 0. Each address is reported once. */
struct RogueMeter {
    static const int NS = 40, NB = 16, NK = 6;
    struct Net { uint32_t ssid, bssid; bool secured; };
    struct Bss { uint32_t bssid, at; uint32_t names[NK]; uint8_t nn; bool told; };
    Net net[NS] = {}; int netN = 0, netNext = 0;
    Bss bss[NB] = {}; int bssNext = 0;
    uint32_t told[16] = {}; int toldNext = 0;
    static uint32_t hs(const char* s, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 16777619u; } return h ? h : 1; }
    bool wasTold(uint32_t b) { for (uint32_t t : told) if (t == b) return true; return false; }
    void tell(uint32_t b) { told[toldNext] = b; toldNext = (toldNext + 1) % 16; }
    int beacon(const char* ssid, size_t sn, const uint8_t mac[6], bool secured, bool probeResp, uint32_t now, uint8_t karmaNames, uint32_t windowMs) {
        if (!sn || ssid[0] == 0) return 0;   // hidden network
        const uint32_t s = hs(ssid, sn), b = SpamMeter::hash(mac);
        int res = 0;
        int k = -1;
        for (int i = 0; i < netN; i++) if (net[i].ssid == s) { k = i; break; }
        if (k < 0) { net[netNext] = { s, b, secured }; netNext = (netNext + 1) % NS; if (netN < NS) netN++; }
        else if (net[k].secured && !secured && net[k].bssid != b && !wasTold(b)) { tell(b); res = 1; }
        else if (!net[k].secured && secured) { net[k].secured = true; net[k].bssid = b; }   // remember the secured one
        if (!probeResp || res) return res;
        int j = -1;
        for (int i = 0; i < NB; i++) if (bss[i].bssid == b) { j = i; break; }
        if (j < 0) { j = bssNext; bssNext = (bssNext + 1) % NB; bss[j] = {}; bss[j].bssid = b; bss[j].at = now; }
        Bss& x = bss[j];
        if (now - x.at > windowMs) { x.nn = 0; x.at = now; }
        bool have = false; for (int i = 0; i < x.nn; i++) if (x.names[i] == s) have = true;
        if (!have && x.nn < NK) x.names[x.nn++] = s;
        if (x.nn >= karmaNames && !x.told && !wasTold(b)) { x.told = true; tell(b); return 2; }
        return 0;
    }
};

/** fw 1.0: Bluetooth and Wi-Fi going quiet together (possible jamming). Count adverts and frames as they come
 *  ([ble]/[wifi]); [bucket] every 5 s compares the bucket with a slow average of earlier ones. Returns 1 when both
 *  fell below a fifth of their usual (after a warm-up, and only where they were busy enough to tell), 2 when they
 *  came back over half, else 0. A drive into the back country fades them slowly, which the average follows. */
struct QuietMeter {
    volatile uint32_t bleN = 0, wifiN = 0;
    float bleAvg = 0, wifiAvg = 0; int buckets = 0; bool quiet = false;
    uint32_t lastBle = 0, lastWifi = 0;
    void ble() { bleN++; }
    void wifi() { wifiN++; }
    int bucket() {
        lastBle = bleN; lastWifi = wifiN; bleN = 0; wifiN = 0;
        const bool warm = buckets >= 12 && bleAvg >= 20 && wifiAvg >= 20;
        int res = 0;
        if (!quiet && warm && lastBle < bleAvg * 0.2f && lastWifi < wifiAvg * 0.2f) { quiet = true; res = 1; }
        else if (quiet && (lastBle > bleAvg * 0.5f || lastWifi > wifiAvg * 0.5f)) { quiet = false; res = 2; }
        if (!quiet) {   // the average only learns from normal buckets
            const float a = buckets < 12 ? 0.3f : 0.08f;
            bleAvg = buckets ? bleAvg + (lastBle - bleAvg) * a : lastBle; wifiAvg = buckets ? wifiAvg + (lastWifi - wifiAvg) * a : lastWifi;
            buckets++;
        }
        return res;
    }
};

/** fw 1.0: someone arriving at camp: at night (the light sensor's average past [darkAt]; higher is darker) a sudden
 *  light (a reading under half the average, as headlights) within 30 s of a new device. [light] every reading,
 *  [device] each new device heard; true at most once per [cooldownMs]. */
struct ArrivalMeter {
    float avg = 0; uint32_t lightAt = 0, devAt = 0, alertAt = 0; bool alerted = false;
    uint16_t devs = 0; uint8_t drop = 0;
    bool light(int raw, int darkAt, uint32_t now, uint32_t cooldownMs) {
        if (avg == 0) { avg = (float)raw; return false; }
        if (avg > darkAt && raw < avg * 0.5f) { lightAt = now ? now : 1; drop = (uint8_t)(100 - raw * 100 / (avg > 1 ? avg : 1)); }
        else avg += (raw - avg) * 0.02f;   // the night level (not pulled down by the lights themselves)
        return fire(now, cooldownMs);
    }
    bool device(uint32_t now, uint32_t cooldownMs) {
        if (devAt && now - devAt <= 30000) devs++; else devs = 1;
        devAt = now ? now : 1;
        return fire(now, cooldownMs);
    }
    bool fire(uint32_t now, uint32_t cooldownMs) {
        if (!lightAt || !devAt) return false;
        const uint32_t gap = lightAt > devAt ? lightAt - devAt : devAt - lightAt;
        if (gap > 30000 || now - lightAt > 30000) return false;
        if (alerted && now - alertAt < cooldownMs) return false;
        alerted = true; alertAt = now; return true;
    }
};

/** TDD1,<tag>,<aa:bb:cc:dd:ee:ff>,<rssi>,<channel>,<hex of data> (no newline); 0 if it doesn't fit. */
int formatRaw(char* out, size_t cap, const char* tag, const uint8_t mac[6], int rssi, int channel, const uint8_t* d, size_t dn);

}  // namespace Det
