// fw 2.94 (owner: "could detectors pass information along to each other via LoRa?"; picked camp watch / perimeter,
// trackers and attacks, remote commands; "keep its location encrypted so only the detector could see"; "one detector
// remain in the lora only sends when you tap but the other be broadcasting"; "a signal ... that a detector that is not
// broadcasting then begins to broadcast"). Detectors of one fleet (the phone's FLEET key, core/owner.h) talk over LoRa
// inside ordinary Meshtastic packets on a private port (256, PRIVATE_APP) on their own channel, so other Meshtastic
// radios relay them without being able to read them.
//
// Keys come from the fleet key (SHA-256 with labels), never the fleet key itself: a channel key (the Meshtastic layer),
// an encryption key (AES-128-CTR) and a MAC key (HMAC-SHA-256, 8-byte tag). Every message carries its sender and a
// counter that only goes up: a recorded message replayed later is refused. Positions are inside the encryption.
//
// Message: ver(1)=1 | type(1) | from(4) | ctr(4) | body (encrypted) | tag(8)
// Pure: no hardware (host tested, test_host/test_fleetlora.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace FleetLora {
constexpr uint32_t PORT = 256;            // Meshtastic PRIVATE_APP: other radios relay it, apps don't show it as chat
constexpr uint32_t PHONE_ID = 0x7FFFFFF0;   // fw 2.97: the owner's phone signs as this (through the gateway); fw 2.98:
                                            // each phone picks its own id in 0x7FF00000-0x7FFFFFFF (Gemini 651); fw 3.03 / app v2.6.18: 0x80000000-0xFFFFFFFF
constexpr size_t HEAD = 10, TAG = 8, MAX_BODY = 180;   // fw 2.95: room for a TEXT from the internet
enum Type : uint8_t { EVENT = 1, CMD = 2, STATUS = 3, TEXT = 4,   // fw 2.95: TEXT, the owner's text from the internet: channel(1) + text
    SYNC = 5, SOS = 6, PASS = 7,
    CAMP = 8,
    WACK = 9,
    SYNC2 = 10 };   // 0.0.3b+ (Gemini idea 4): the known list in numbered chunks: id(1) + index(1) + total(1) + entries   // 0.0.2b: a receipt on the direct Wi-Fi hop (core/wifilink.h): sender(4) + counter(4)   // fw 3.04: a camp text past Bluetooth range: name length(1) + name + text                                     // fw 2.96: known-device sync, SOS relay, tripwire passes
enum Cmd : uint8_t { SENTRY_ON = 1, SENTRY_OFF = 2, CAMP_ON = 3, CAMP_OFF = 4, STATUS_ASK = 5,
    SET = 6, SYNC_ASK = 7 };                                           // fw 2.96: a setting pushed from the owner's phone; send your known list
/** fw 2.96: settings the owner may push to a far detector (SET); anything else is refused. */
enum Key : uint8_t { K_CAMP_RSSI = 1, K_POS = 2, K_RELAY = 3, K_TRIP = 4 };
bool setOk(uint8_t key, int16_t val);

struct Keys { uint8_t chan[16], enc[16], mac[16]; };
void derive(const uint8_t fleet[16], Keys& k);
void hmac(const uint8_t key[16], const uint8_t* d, size_t n, uint8_t out[32]);

/** [out] gets the sealed message; its length, 0 if [n] is too long or [cap] too small. */
size_t seal(const Keys& k, uint8_t type, uint32_t from, uint32_t ctr, const uint8_t* body, size_t n, uint8_t* out, size_t cap);

/** The last counter seen from each sender (16 senders, oldest replaced). */
// fw 3.02 (blind review M1): 40 senders, the least recently heard makes room (phone ids last), so a busy fleet can't
// push a sender out and let its old frames play again
// Counter limit (blind review L2): a sender's counter only goes up and is never accepted again once it reaches
// 0xFFFFFFFF. Detectors count messages (a fresh one starts at a random point up to 0x8000_0000 + 2^30, so billions of
// messages remain); phones count unix seconds, which reach 0xFFFFFFFF in the year 2106. A new fleet key resets all.
struct Replay {
    static constexpr int N = 40;
    uint32_t node[N] = {0}, ctr[N] = {0}; uint16_t seen[N] = {0}; uint16_t clock = 0; uint8_t used = 0, next = 0;
    bool fresh(uint32_t from, uint32_t c) const;
    void note(uint32_t from, uint32_t c);
};
/** Checks the tag (constant time), the sender's counter, then decrypts into [body]. False: not ours, forged or replayed. */
/** fw 3.02 (blind review L1): with [expectFrom] set, a frame sealed by anyone else is refused before its counter is noted. */
bool open(const Keys& k, const uint8_t* in, size_t n, uint8_t& type, uint32_t& from, uint32_t& ctr, uint8_t* body, size_t& bodyN, Replay& rp,
          uint32_t expectFrom = 0);

// Bodies --------------------------------------------------------------------------------------------------------
/** An event: detection kind, signal, and (only when the sender shares its place with the fleet) where it heard it. */
struct Event { uint8_t kind = 0; int8_t rssi = 0; bool hasPos = false; int32_t lat5 = 0, lon5 = 0; char detail[33] = "";
    bool hasDev = false; uint32_t dev = 0; };   // fw 2.96: the device's fleet hash (devHash), for tripwire and follow-me
/** fw 2.96: a device's 4-byte name inside the fleet: keyed by the fleet's MAC key, so the address never goes on the air. */
uint32_t devHash(const Keys& k, const uint8_t mac[6]);
size_t putEvent(const Event& e, uint8_t* b, size_t cap);
bool getEvent(const uint8_t* b, size_t n, Event& e);
/** A command for [target] (0: every detector of the fleet). */
struct Command { uint8_t cmd = 0; uint32_t target = 0; uint8_t key = 0; int16_t val = 0; };   // key/val: SET only
size_t putCmd(const Command& c, uint8_t* b, size_t cap);
bool getCmd(const uint8_t* b, size_t n, Command& c);
/** A detector's answer to STATUS_ASK (or after a command): battery, sentry and camp watch, and its place if shared. */
struct Status { int8_t batt = -1; bool sentry = false, camp = false, hasPos = false; int32_t lat5 = 0, lon5 = 0; uint16_t upMin = 0;
    bool hasTemp = false; int8_t tempC = 0; bool relay = false, trip = false; int8_t campRssi = 0;   // fw 2.96: health roll-call
    bool hasAck = false; uint32_t ackFrom = 0, ackCtr = 0; };   // 0.0.3b (Gemini idea 4): the command this one last applied (sender, counter)
size_t putStatus(const Status& s, uint8_t* b, size_t cap);
/**
 * 0.0.3b (Gemini ideas 3 + 4): a command for one detector goes straight to it first (no hops); if its status answer
 * doesn't name that command within WAIT ms, it goes again with 3 hops, at most twice more. Older detectors never
 * answer with a receipt, so they just get the two wider tries.
 */
struct CmdRetry {
    static constexpr int N = 4, TRIES = 2;
    static constexpr uint32_t WAIT = 10000;
    struct Slot { uint8_t body[16]; uint8_t bn = 0; uint32_t target = 0, ctr = 0, due = 0; uint8_t tries = 0; bool used = false; };
    Slot s[N];
    bool add(const uint8_t* body, size_t bn, uint32_t target, uint32_t ctr, uint32_t now);
    /** A status from [from] naming (ackFrom, ackCtr): the matching command is done. */
    bool acked(uint32_t from, uint32_t ackFrom, uint32_t ackCtr, uint32_t me);
    /** A slot to send again now (tries counted, next wait set), or -1; one past its tries is dropped. */
    int due(uint32_t now);
};
bool getStatus(const uint8_t* b, size_t n, Status& s);
/** fw 2.96 tripwire: devices that passed this detector (up to 12 a message): hash, signal, kind, seconds ago. */
struct Pass { uint32_t dev = 0; int8_t rssi = 0; uint8_t kind = 0; uint8_t ago = 0; };
constexpr int PASS_MAX = 12;
size_t putPass(const Pass* p, int n, uint8_t* b, size_t cap);
int getPass(const uint8_t* b, size_t n, Pass* p, int cap);
/** fw 2.96 known-device sync: addresses and kinds (up to 24 a message), fleet only (encrypted). */
struct KnownDev { uint8_t mac[6] = {0}; uint8_t kind = 0; };
constexpr int SYNC_MAX = 24;
size_t putSync(const KnownDev* d, int n, uint8_t* b, size_t cap);
int getSync(const uint8_t* b, size_t n, KnownDev* d, int cap);
/** 0.0.4b (Gemini idea 4): numbered chunks, so a receiver can ask again for just the ones it missed (SYNC_ASK with
 *  key = the sync's id and val = a bitmap of the chunks wanted). */
constexpr int SYNC_CHUNKS = 8;
size_t putSync2(uint8_t id, uint8_t idx, uint8_t total, const KnownDev* d, int n, uint8_t* b, size_t cap);
int getSync2(const uint8_t* b, size_t n, uint8_t& id, uint8_t& idx, uint8_t& total, KnownDev* d, int cap);
/** Which chunks of a sender's sync came in; after QUIET ms with some missing, they're asked for (at most twice). */
struct SyncRx {
    static constexpr int N = 6; static constexpr uint32_t QUIET = 20000; static constexpr int ASKS = 2;
    struct Slot { uint32_t from = 0, lastAt = 0; uint8_t id = 0, total = 0, got = 0, asks = 0; bool used = false; };
    Slot s[N];
    void note(uint32_t from, uint8_t id, uint8_t idx, uint8_t total, uint32_t now);
    /** A sender whose sync is missing chunks and has gone quiet: its slot (asks counted, wait restarted), or -1. */
    int missing(uint32_t now);
    uint8_t want(int i) const { return (uint8_t)(((1u << s[i].total) - 1) & ~s[i].got); }
};
/** fw 2.96 SOS relay: always the exact place, and the owner's words. */
struct Sos { int32_t lat5 = 0, lon5 = 0; char text[121] = ""; };
size_t putSos(const Sos& s, uint8_t* b, size_t cap);
bool getSos(const uint8_t* b, size_t n, Sos& s);
}  // namespace FleetLora
