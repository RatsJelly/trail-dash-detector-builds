// fw 2.16 (owner): what the Heltec V4's LoRa radio hears while the detector listens (it never transmits):
//  - Meshtastic packets on the public LongFast channel: the sending node, and its name and position when it shares
//    them on the default (published) key; a node on a private channel shows as "private" with no details.
//  - LoRaWAN uplinks: the device address, which travels in the clear, so a LoRa tracker that follows you can be
//    flagged like an AirTag (the app decides "following"). Payloads stay encrypted and unread.
// Pure decoding, no radio: tested on the host (test_host/test_lora.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Lora {

/** AES-128 (FIPS-197), encrypt direction only: CTR mode needs nothing else. */
void aes128Encrypt(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);
/** AES-128-CTR in place; [ctr] is the 16-byte counter block, counted up big-endian (as mbedtls does). */
void aesCtr(const uint8_t key[16], const uint8_t ctr[16], uint8_t* buf, size_t n);

/** Meshtastic's published default channel key (PSK index 1). */
extern const uint8_t MESH_DEFAULT_KEY[16];

/** fw 2.42: AES-256 (encrypt direction) and CTR with a 16- or 32-byte key, as Meshtastic channels use. */
void aes256Encrypt(const uint8_t key[32], const uint8_t in[16], uint8_t out[16]);
void aesCtrN(const uint8_t* key, size_t keyLen, const uint8_t ctr[16], uint8_t* buf, size_t n);

/**
 * fw 2.42 (owner chose: a private channel with a key, Meshtastic-compatible): a channel's key as Meshtastic expands it
 * (1 byte = the default key with its last byte moved on by index-1; 16 = AES-128; 32 = AES-256) and its one-byte hash
 * (every byte of the name XOR every byte of the expanded key), which a frame's header carries.
 */
struct MeshKey { uint8_t key[32] = {0}; uint8_t len = 0; uint8_t hash = 0; };
bool meshKey(const char* name, const uint8_t* psk, size_t pskLen, MeshKey& out);

struct MeshHeard {
    uint32_t from = 0, id = 0, to = 0;   // fw 2.35: to (0xFFFFFFFF = everyone)
    bool decoded = false;          // the payload opened with the default key and read as a Data message
    uint8_t port = 0;              // 3 position, 4 node info, 1 text...
    bool hasPos = false; double lat = 0, lon = 0;
    char shortName[8] = "";        // from node info
    char longName[40] = "";
    char text[200] = "";           // fw 2.35: a text message (port 1), commas kept, control characters dropped
    uint8_t pubKey[32] = {0}; bool hasKey = false;   // fw 2.35: node info's public key (User field 8), for the app's key-change check
    uint8_t channel = 0;           // fw 2.42: 0 the public LongFast channel, 1 the owner's private channel
    int32_t altM = 0; bool hasAlt = false;
    // fw 2.81 (owner: built-in Meshtastic): the header's hops and ack request, and the rest of the Data message
    uint8_t hopLimit = 0, hopStart = 0; bool wantAck = false;
    bool wantResponse = false; uint32_t requestId = 0, replyId = 0, emoji = 0;
    bool routing = false; int8_t routeError = -1;            // port 5: 0 = delivered (ACK), else Meshtastic's error code
    bool hasDev = false; int16_t battery = -1; float voltage = 0;                          // port 67 device metrics
    // fw 3.01 (owner: "honour the OK to MQTT flag"): Data field 9 bit 0, set by the sender's own radio when its owner
    // allows its messages on the internet (Meshtastic's ok_to_mqtt). Absent: not allowed here (stricter than Meshtastic).
    bool okMqtt = false;
    bool hasEnv = false, hasTemp = false, hasHum = false, hasPress = false; float tempC = 0, humidity = 0, pressure = 0;
    bool hasWpt = false; uint32_t wptId = 0, wptExpire = 0, wptIcon = 0; double wptLat = 0, wptLon = 0;   // port 8
    char wptName[31] = ""; char wptDesc[101] = "";
    uint8_t routeN = 0, backN = 0; uint32_t route[8] = {0}, back[8] = {0};                  // port 70 traceroute
    uint8_t sfRR = 0; uint32_t sfWindow = 0;   // fw 2.88: port 65 store and forward: request kind and history window (minutes)
    uint16_t port16 = 0;                          // fw 2.94: the full port (port above caps at 255)
    uint8_t priv[96]; uint8_t privLen = 0;        // fw 2.94: a PRIVATE_APP (256) payload: the fleet's own messages
    /** Hops travelled (hop start - hop limit); -1 when the sender didn't say (older firmware). */
    int hops() const { return hopStart && hopStart >= hopLimit ? hopStart - hopLimit : -1; }
};
/** A raw Meshtastic radio frame (16-byte header, then the encrypted Data). False if too short. fw 2.42: [priv] also
 *  opens frames on that private channel. */
bool meshParse(const uint8_t* f, size_t n, MeshHeard& out, const MeshKey* priv = nullptr);
/** fw 2.81 (owner picked "up to 8 channels"): opens a frame on whichever of [keys] matches its channel hash (a hash
 *  clash just tries the next); out.channel = that key's index. [keys][0] is the primary channel. PKI frames (hash 0)
 *  are left to Pki. */
bool meshParseKeys(const uint8_t* f, size_t n, MeshHeard& out, const MeshKey* keys, int nKeys);
/** fw 2.81: a decrypted Data message into [out] (text, position, name tag, routing, telemetry, waypoint, traceroute,
 *  reply and reaction fields). False when it isn't a well-formed Data message. Used for channel and PKI frames. */
bool parseData(const uint8_t* buf, size_t m, MeshHeard& out);
/** fw 2.81: a preset's default (public) channel: its display name with Meshtastic's published key. */
bool meshDefaultKey(const char* presetName, MeshKey& out);
/** fw 2.81: the extra Data and header fields a send can carry. */
struct TxOpt { bool wantAck = false, wantResponse = false; uint32_t requestId = 0, replyId = 0, emoji = 0; uint8_t hops = 3; };
/** A Data message (unencrypted) into [d]; its length, 0 if it doesn't fit. */
size_t encodeData(uint8_t* d, size_t cap, uint32_t port, const uint8_t* pay, size_t payLen, const TxOpt& o);
/** A whole channel frame with [o]'s fields: header + encrypted Data. [k] null: LongFast's default channel. */
size_t meshFrame(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t port, const uint8_t* pay, size_t payLen,
                 const MeshKey* k, const TxOpt& o);
/** fw 2.81: a text with a reply (reply_id) or a reaction (emoji = 1, the text an emoji), and the ack request. */
size_t meshBuildTextOpt(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, const char* text, const MeshKey* k, const TxOpt& o);
/** fw 2.81 (owner picked receipts, opt-in): a delivery receipt (Routing, no error) for packet [requestId] to [to]. */
size_t meshBuildAck(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t requestId, const MeshKey* k);
/** fw 2.81 (owner picked waypoints): a Waypoint (port 8); sent only when the user taps it. */
size_t meshBuildWaypoint(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t wptId, double lat, double lon,
                         uint32_t expire, const char* name, const char* desc, const MeshKey* k);
/** fw 2.81 (owner picked traceroute on tap): a route request (port 70, want_response) to [to]. */
size_t meshBuildTraceroute(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, const MeshKey* k);

/**
 * fw 2.35 (owner: "I do want this - only send when a message has been typed and Send pressed from the app"): the radio
 * frames the detector sends, in Meshtastic's format on the default LongFast channel (hash 0x08, the published key),
 * hop limit 3. A text (port 1) to [to] (0xFFFFFFFF = everyone), and the detector's name tag (node info, port 4) that
 * goes with every send and with "Say hello". Return the frame length, 0 if it doesn't fit.
 */
size_t meshBuildText(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, const char* text, const MeshKey* k = nullptr);
size_t meshBuildNodeInfo(uint8_t* out, size_t cap, uint32_t from, uint32_t id, const char* longName, const char* shortName, const MeshKey* k = nullptr,
                         const uint8_t* pubKey = nullptr, uint32_t to = 0xFFFFFFFF, uint32_t requestId = 0);   // fw 2.43: with the detector's public key; fw 2.82: [to]/[requestId] to answer a request
/** fw 2.82 (owner: "Full Meshtastic node", announce and answer): the answer to a traceroute that reached us. */
size_t meshBuildRouteReply(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t requestId, const uint32_t* route, uint8_t n,
                           const MeshKey* k);
/** fw 2.82 (owner: "Full Meshtastic node", battery and readings): DeviceMetrics (battery %, volts) to everyone. */
size_t meshBuildTelemetry(uint8_t* out, size_t cap, uint32_t from, uint32_t id, int battery, float volts, const MeshKey* k);
/** fw 2.42 (owner: "share a GPS pin in a text"): a Position (port 3) to [to]; sent only with a text the user sends. */
size_t meshBuildPosition(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, double lat, double lon, int32_t altM,
                         uint32_t unixTime, const MeshKey* k = nullptr);
constexpr size_t MESH_MAX_TEXT = 200;

/** A LoRaWAN uplink (unconfirmed or confirmed data up): its DevAddr and frame counter. False otherwise. */
bool lorawanUplink(const uint8_t* f, size_t n, uint32_t& devAddr, uint16_t& fcnt);

/** The pseudo address the app keys a LoRa device by: 02:4D:<node id> (Meshtastic) or 02:4C:<DevAddr> (LoRaWAN). */
void meshMac(uint32_t node, uint8_t mac[6]);
void lorawanMac(uint32_t devAddr, uint8_t mac[6]);

/** Detail for the line to the app: "<name>|<lat>|<lon>" (no commas; name at most 16 characters, 4 decimals (11 m);
 *  empty lat/lon when unknown). A node on a private channel: "!<id> priv". */
void meshDetail(char* out, size_t cap, const MeshHeard& h, const char* knownShort);

/** MeshCore (the other off-grid mesh): its node adverts are signed but not encrypted. [id] is the first 4 bytes of the
 *  node's public key. Default US settings 910.525 MHz, 62.5 kHz, SF7. */
struct McAdvert { uint32_t id = 0; uint8_t type = 0; bool hasPos = false; double lat = 0, lon = 0; char name[17] = ""; };
/** A raw MeshCore frame that's an advert (header, optional transport codes, path, then the advert). False otherwise. */
bool meshcoreAdvert(const uint8_t* f, size_t n, McAdvert& out);
/** 02:43:<id> */
void meshcoreMac(uint32_t id, uint8_t mac[6]);
void meshcoreDetail(char* out, size_t cap, const McAdvert& a);

/** 900 MHz jamming: the band's middle (median) signal level across a sweep. Possible jamming once it's above
 *  [JAM_DBM] on [JAM_SWEEPS] sweeps in a row (an idle band reads far lower). fw 2.67 (owner: "a lot of notifications
 *  about loud 900 megahertz ... increase the threshold a little"): -85 dBm on 5 sweeps (was -90 on 3), and it only
 *  counts as over once the band is quiet again (under -90 dBm on 3 sweeps), so a band hovering near the line isn't
 *  reported again and again. */
constexpr int JAM_DBM = -85;
constexpr int JAM_SWEEPS = 5;
constexpr int JAM_CLEAR_DBM = -90;
constexpr int JAM_CLEAR_SWEEPS = 3;
int16_t median(const int16_t* v, int n);
/** fw 2.71 (owner: "a frequency busyness, essentially"): one sweep's strongest level per 1 MHz slot for the app's band
 *  graph: "TDD1,sweep900,<first MHz>,<dBm>,<dBm>,..." (each clamped to -127..0). Returns the length, 0 if it won't fit. */
int sweepLine(char* out, size_t cap, int firstMhz, const int16_t* peak, int n);
/** 0.0.10b (owner's log: "Possible 900 MHz jamming" every 2 min for hours at one camp, band steady near -68 dBm): the
 *  detector first learns the spot's own level for [JAM_LEARN] sweeps (only a band louder than [JAM_LOUD_DBM] counts as
 *  jammed meanwhile); after that the band must also be [JAM_OVER_FLOOR] dB above the quietest level heard lately. The
 *  quietest level creeps up 1 dB every [JAM_FLOOR_RISE] sweeps, so a move to a noisier spot is learned too. */
constexpr int JAM_LEARN = 30;
// 0.0.44b (owner 7:43 AM: "Learn each detector's normal"; On me's 900 MHz band reads -52 to -57 dBm as its own normal,
// so -60 flagged it while it was still learning, right after a reinstall): while learning, only a band 30 dB+ over a
// typical floor (-45) counts; after that, [JAM_OVER_FLOOR] over this detector's own learned level, as before
constexpr int JAM_LOUD_DBM = -45;
/** 0.0.13b (owner 8:53 PM: "Do you think the 900 megahertz band is really this busy?"; log: two Heltec V4s side by side
 *  read the whole band flat at -61 to -73 dBm, wandering ~10 dB over half an hour, while the T-Embed's CC1101 beside
 *  them read 915/925 MHz at -110: that's the V4's own receive floor, not traffic). Its low dip was kept as the floor
 *  and the normal level then looked 9 dB "over" it: 15 dB over now (a real jammer lifts the band 30 dB+), and the floor
 *  follows a higher normal 4x faster. */
constexpr int JAM_OVER_FLOOR = 15;
constexpr int JAM_FLOOR_RISE = 15;
struct JamWatch {
    int streak = 0, calm = 0; bool on = false;
    int n = 0; int16_t floor = 0; int rise = 0;
    /** True when [med] is loud for this spot. */
    bool loud(int16_t med) const {
        if (med <= JAM_DBM) return false;
        if (n < JAM_LEARN) return med > JAM_LOUD_DBM;
        return med > floor + JAM_OVER_FLOOR;
    }
    /** One sweep's median; true when jamming starts (once until [cleared]). */
    bool feed(int16_t med) {
        const bool over = loud(med);
        if (n == 0 || med < floor) { floor = med; rise = 0; } else if (++rise >= JAM_FLOOR_RISE) { floor++; rise = 0; }
        if (n < 1000000) n++;
        if (over) { streak++; calm = 0; } else { streak = 0; calm = med < JAM_CLEAR_DBM || (n > JAM_LEARN && med <= floor + 2) ? calm + 1 : 0; }
        if (!on && streak >= JAM_SWEEPS) { on = true; return true; }
        return false;
    }
    /** True once, when a reported jam is over. */
    bool cleared() { if (on && calm >= JAM_CLEAR_SWEEPS) { on = false; calm = 0; return true; } return false; }
};

/** An FPV drone's 900 MHz control link (ExpressLRS): LoRa at 500 kHz hopping over the band many times a second, so
 *  channel activity shows on many channels in one 1 s sweep; a mesh or LoRaWAN device sits on one or a few. Flagged when
 *  [FPV_CHANNELS]+ different channels show activity on [FPV_SWEEPS] sweeps in a row. Best effort. */
constexpr int FPV_CHANNELS = 4;
constexpr int FPV_DBM = -80;   // a channel counts when its strongest reading tops this (a drone link close by)
constexpr int FPV_SWEEPS = 2;
struct FpvWatch { int streak = 0; bool feed(int channelsWithActivity) { streak = channelsWithActivity >= FPV_CHANNELS ? streak + 1 : 0; return streak == FPV_SWEEPS; } };

} // namespace Lora
