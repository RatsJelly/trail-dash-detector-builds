// fw 2.7: the Meshtastic client API over a serial stream (Serial module in PROTO mode), reduced to what the detector
// needs: stream framing plus a hand-written encoder/decoder for a few protobuf messages. Not the Meshtastic library
// (GPL). Field numbers from meshtastic/protobufs mesh.proto, channel.proto and portnums.proto.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace mp {
constexpr uint32_t BROADCAST = 0xFFFFFFFFu;
enum Port : uint8_t { PORT_TEXT = 1, PORT_POSITION = 3, PORT_ROUTING = 5 };
constexpr size_t MAX_PB = 512;

/** 0x94 0xC3 <len MSB> <len LSB> <pb>. Returns the framed length, or 0 if n > MAX_PB or cap < n + 4. */
size_t frame(const uint8_t* pb, size_t n, uint8_t* out, size_t cap);

/** Finds frames in a byte stream; resyncs on the next 0x94 0xC3 after garbage or an oversized length. */
struct Deframer {
    uint8_t buf[MAX_PB];
    size_t feed(uint8_t b);   // the payload length when a frame completes (payload in buf), else 0
    uint8_t st = 0; size_t want = 0, have = 0;
};

size_t toRadioWantConfig(uint32_t nonce, uint8_t* out, size_t cap);   // ToRadio protobufs, no frame header
size_t toRadioHeartbeat(uint32_t nonce, uint8_t* out, size_t cap);
size_t toRadioText(uint32_t id, uint32_t to, uint8_t channel, bool wantAck, const char* text, uint8_t* out, size_t cap);
/** fw 2.11: sets Position.location_source = LOC_EXTERNAL, so the detector can tell its own pushes from the board's GPS. */
size_t toRadioPosition(uint32_t id, uint32_t to, int32_t latI, int32_t lonI, int32_t altM, uint32_t time,
                       uint8_t* out, size_t cap);

/** fw 2.11: Position.location_source (mesh.proto): a GPS fix is LOC_INTERNAL, a fixed position LOC_MANUAL. */
enum LocSource : uint8_t { LOC_UNSET = 0, LOC_MANUAL = 1, LOC_INTERNAL = 2, LOC_EXTERNAL = 3 };
/** fw 2.11: a Position message (fields 1 latitude_i, 2 longitude_i, 3 altitude, 4 time, 5 location_source). */
struct PosInfo { int32_t latI, lonI, alt; uint32_t time; uint8_t source; bool hasLat, hasLon; };
/** false on malformed input; unknown fields are skipped. */
bool parsePosition(const uint8_t* p, size_t n, PosInfo& out);

struct FromRadio {
    enum Type : uint8_t { NONE, MY_INFO, NODE, CHANNEL, PACKET, CONFIG_DONE, QUEUE, REBOOTED } type;
    uint32_t myNode, configId;
    struct { uint32_t num; char shortName[8]; char longName[40]; } node;
    struct { int index; int role; char name[16]; } chan;
    struct { uint32_t from, to, id, rxTime, requestId; uint8_t channel, port, routingError; bool hasRouting;
             uint8_t payload[240]; uint16_t len; } pkt;
    struct { int res; uint32_t free, packetId; } queue;
};
/** false on malformed input; unknown fields are skipped. */
bool parseFromRadio(const uint8_t* pb, size_t n, FromRadio& out);
}
