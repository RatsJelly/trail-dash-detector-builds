// fw 2.7: the link to a stock Meshtastic node on a UART (Serial module, PROTO mode): handshake, heartbeat, node and
// channel names, the last 50 text messages, sends with their status, and the phone's GPS as the node's position.
// Pure: bytes in through feed(), bytes out through the Writer, time passed in. See meshproto.h.
#pragma once
#include <stdint.h>
#include <stddef.h>

struct MeshMsg { uint32_t seq, unixTime, from; char fromShort[12]; uint8_t channel; bool dm; char text[238]; };
enum class SendState : uint8_t { QUEUED, OK, ACKED, FAIL };
struct MeshEvent { enum Kind : uint8_t { LINK, CHANNELS, MSG, SENT, FIX } kind; int msgIndex; uint32_t appId; SendState state; uint32_t seq; };
/** fw 2.11: the Meshtastic board's own GPS fix (its position broadcasts marked LOC_INTERNAL), as last heard. */
struct MeshFix { double lat, lon; int alt; uint32_t atMs; bool valid; };

class MeshLink {
 public:
    using Writer = size_t (*)(const uint8_t*, size_t);
    explicit MeshLink(Writer w);
    void feed(uint8_t b, uint32_t nowMs);
    void tick(uint32_t nowMs, uint32_t unixNow);
    bool linked() const { return isLinked; }
    uint32_t myNode() const { return me; }
    int nodeCount() const { return nNodes; }
    int channelCount() const { return nChans; }
    const char* channelName(int index) const;
    void nodeName(uint32_t node, char* out, size_t cap) const;
    bool sendText(uint32_t appId, int channel, uint32_t dest, const char* text, uint32_t nowMs);
    bool setPosition(double lat, double lon, int altM, uint32_t unixT, uint32_t nowMs);
    const MeshFix& nodeFix() const { return fix; }   // fw 2.11
    int msgCount() const { return nMsgs; }
    const MeshMsg& msg(int i) const;
    const MeshMsg* msgBySeq(uint32_t seq) const;   // nullptr once pushed out of the ring
    void seedIds(uint32_t seed) { nextId = seed | 1u; }   // packet ids must not repeat after a reboot
    bool popEvent(MeshEvent& e);
    /** fw 2.9: what the 4 wires look like since start or the last link drop, for the OLED and MESHDIAG?.
     *  CONNECTING for the first 10 s; NO_DATA: not one byte (wires, TX/RX swapped, Serial module off);
     *  BAD_DATA: bytes but no valid frame (wrong baud, or the Serial module isn't in PROTO mode);
     *  NO_CONFIG: frames but the handshake never finished. */
    enum class Diag : uint8_t { LINKED, CONNECTING, NO_DATA, BAD_DATA, NO_CONFIG };
    Diag diag(uint32_t nowMs) const;
    static const char* diagName(Diag d);
    uint32_t rxBytes() const { return nRx; }
    uint32_t framesOk() const { return nOk; }
    uint32_t framesBad() const { return nBad; }
    uint32_t txFrames() const { return nTx; }
    uint32_t lastByteMs() const { return lastByte; }   // 0: never

    static constexpr int RING = 50, NODES = 64, CHANS = 8, EVENTS = 16, PENDING = 8;
 private:
    struct Node { uint32_t num, seenMs; char shortName[8]; };
    struct Chan { bool used; char name[16]; };
    struct Pend { uint32_t appId, packetId, at; bool used, dm; };
    void writeFrame(const uint8_t* pb, size_t n);
    void startConfig(uint32_t nowMs);
    void push(const MeshEvent& e);
    void handle(uint32_t nowMs);
    void linkDown(uint32_t nowMs);
    Node* node(uint32_t num, bool create, uint32_t nowMs);

    Writer out;
    uint8_t rx[600];   // Deframer storage lives in the .cpp (mp::Deframer)
    bool isLinked = false, started = false, chansSent = false;
    uint32_t me = 0, nonce = 0, cfgAt = 0, lastRx = 0, lastHb = 0, unixNow = 0, nextId = 0;
    int nNodes = 0, nChans = 0, nMsgs = 0, head = 0;
    uint32_t seq = 0;
    Node nodes[NODES]; Chan chans[CHANS]; MeshMsg ring[RING]; Pend pend[PENDING];
    MeshEvent evq[EVENTS]; int evHead = 0, evN = 0;
    double posLat = 0, posLon = 0; uint32_t posAt = 0; bool posSet = false;
    MeshFix fix{};   // fw 2.11
    void* deframer;
    uint32_t nRx = 0, nOk = 0, nBad = 0, nTx = 0, diagFrom = 0, lastByte = 0;   // fw 2.9
};
