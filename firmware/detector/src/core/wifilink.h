// fw 3.05 (owner: camp texts "#1 bluetooth #2 direct wifi #3 lora radio"; "can the embed pass off its detections to a
// near fleet detector for that detector to send over lora"; retries "automatically in the background"): the direct
// Wi-Fi hop between detectors of one fleet (ESP-NOW, no router, no pairing to a phone, ~100 m and more in the open).
//
// What goes over it is a sealed Detector Fleet message (core/fleetlora.h: same keys, counters and tags as on LoRa), so
// nothing new has to be trusted: a frame from outside the fleet can't be read or forged, and a receipt (WACK) is sealed
// too, so nobody can fake one to stop a text falling back to LoRa.
//
// Frame: 'T' 'D' 'W' | ver(1)=1 | kind(1) (DATA 1, ACK 2) | sealed message
//
// The sender keeps each message a short while ([Out]) and sends it again every GAP ms until a receipt comes back or
// LIMIT ms pass; then the caller falls back (LoRa where the board has it). [Seen] stops a message that arrived both ways
// from being delivered twice.
// Pure: no hardware (host tested, test_host/test_wifilink.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace WifiLink {
constexpr uint8_t VER = 1;
enum Kind : uint8_t { DATA = 1, ACK = 2 };
constexpr size_t HEAD = 5;
constexpr size_t MAX_MSG = 240;            // ESP-NOW carries up to 250 bytes; sealed messages here are at most 10 + 180 + 8
constexpr uint8_t HOME_CH = 1;             // every detector's hop visits channel 1 every ~1.25 s (core/classify.h HOP_ORDER)

/** [out] gets the frame; its length, 0 if it doesn't fit. */
size_t frame(uint8_t kind, const uint8_t* msg, size_t n, uint8_t* out, size_t cap);
/** True for one of ours (magic and version); [msg] points into [f]. */
bool parse(const uint8_t* f, size_t n, uint8_t& kind, const uint8_t*& msg, size_t& mn);
/** The sender and counter in a sealed message's clear header (ver | type | from | ctr). False if too short. */
bool idOf(const uint8_t* m, size_t n, uint8_t& type, uint32_t& from, uint32_t& ctr);

/** A receipt's body: whose message (sender, counter) arrived. */
size_t putAck(uint32_t from, uint32_t ctr, uint8_t* b, size_t cap);
bool getAck(const uint8_t* b, size_t n, uint32_t& from, uint32_t& ctr);
/** 0.0.14b (Gemini Feature Suggestions 228): what the receiver can do with what it took (a 9th byte). An 8-byte receipt
 *  from older firmware reads as [CAP_ALL], so it still ends the retries as before. */
enum Cap : uint8_t { CAP_PHONE = 1, CAP_LORA = 2, CAP_GW = 4, CAP_ALL = 0xFF };
size_t putAck(uint32_t from, uint32_t ctr, uint8_t caps, uint8_t* b, size_t cap);
bool getAck(const uint8_t* b, size_t n, uint32_t& from, uint32_t& ctr, uint8_t& caps);
/** 0.0.14b (Gemini 227): 15-75 ms, the same for a node and message each time, different between nodes. */
uint32_t ackDelay(uint32_t node, uint32_t ctr);

/** Messages waiting for a receipt. */
struct Out {
    static constexpr int N = 4;
    static constexpr uint32_t GAP = 100, LIMIT = 3500;   // 0.0.5b (Gemini detector): a receiver on battery saver visits channel 1 every ~2.5 s
    struct Slot { uint8_t m[MAX_MSG]; uint16_t n = 0; uint32_t from = 0, ctr = 0, start = 0, next = 0; uint8_t tries = 0, tag = 0; bool used = false; };
    Slot s[N];
    /** Keeps a sealed message; [tag] is the caller's (what to do if it falls back). False when full or too long. */
    bool add(const uint8_t* m, size_t n, uint8_t tag, uint32_t now);
    /** A slot to send now (its next try is set), or -1. */
    int due(uint32_t now);
    /** A receipt: true if it matched a waiting message (which is dropped). */
    bool ack(uint32_t from, uint32_t ctr);
    /** A slot whose time is up (no receipt), or -1. The caller reads it, then drop()s it. */
    int expired(uint32_t now);
    void drop(int i) { if (i >= 0 && i < N) s[i].used = false; }
    bool busy() const;
};

/** Messages delivered lately (by content), so one that came both over Wi-Fi and LoRa is delivered once. */
struct Seen {
    static constexpr int N = 16;
    static constexpr uint32_t KEEP = 120000;
    uint32_t h[N] = {0}, at[N] = {0}; int next = 0;
    /** True the first time [hash] is seen within KEEP ms (and notes it). */
    bool fresh(uint32_t hash, uint32_t now);
};
/** FNV-1a over type, sender and the opened body. */
uint32_t contentHash(uint8_t type, uint32_t from, const uint8_t* body, size_t n);
}  // namespace WifiLink
