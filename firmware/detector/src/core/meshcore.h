// fw 3.02 (owner: the Dash Detector as "a detector, a meshtastic radio, and a meshcore radio at the same time"; picked
// channel texts, direct messages, adverts and contacts, repeating for others, "keep the same rules for not sending
// location unless confirmed by user"). MeshCore's over-the-air protocol (MIT, meshcore-dev/MeshCore v1.12):
//   frame:   header(1) [transport codes(4)] path_len(1) path(hash_size x count) payload
//   header:  bits 0-1 route (0 transport flood, 1 flood, 2 direct, 3 transport direct), 2-5 payload type, 6-7 version
//   path_len: bits 0-5 count, 6-7 hash size - 1 (we send 1-byte hashes, read 1-3)
//   crypto:  AES-128-ECB (zero padded) with the first 16 bytes of a 32-byte secret, then a 2-byte HMAC-SHA256 (all 32
//            bytes as the key) over the ciphertext: [mac 2][ciphertext]
//   channels: secret 16 bytes (the Public channel's is published; "#name" is SHA-256("#name")[0:16]); hash = SHA-256(key)[0]
//   adverts: pub(32) ts(4) Ed25519 sig(64) app data (flags, [lat lon int32 x 1e6], name); signed: pub ts app data
//   direct:  dest hash(1) src hash(1) [mac][cipher]; secret = X25519 from the two Ed25519 keys (core/ed25519)
//   ACK:     4 bytes: SHA-256(ts flags text, sender pub)[0:4]
//   dedup:   SHA-256(type byte, payload)[0:8]
// Pure code, no radio: host tested (test_host/test_meshcore.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace MeshCore {
constexpr size_t MTU = 255, MAX_PATH = 64, MAX_PAYLOAD = 184;
enum Route : uint8_t { R_TFLOOD = 0, R_FLOOD = 1, R_DIRECT = 2, R_TDIRECT = 3 };
enum Type : uint8_t { T_REQ = 0, T_RESP = 1, T_TXT = 2, T_ACK = 3, T_ADVERT = 4, T_GRP_TXT = 5, T_GRP_DATA = 6, T_ANON = 7, T_PATH = 8, T_TRACE = 9 };
enum Kind : uint8_t { K_CHAT = 1, K_REPEATER = 2, K_ROOM = 3, K_SENSOR = 4 };

struct Packet {
    uint8_t route = 0, type = 0, ver = 0;
    bool transport = false; uint16_t tc[2] = {0, 0};
    uint8_t hashSize = 1, count = 0, pathLen = 0;   // pathLen = hashSize x count bytes
    const uint8_t* path = nullptr;
    const uint8_t* payload = nullptr; size_t payloadLen = 0;
    bool flood() const { return route == R_FLOOD || route == R_TFLOOD; }
};
/** Reads a frame; [p] points into [f]. False for anything that isn't a valid MeshCore frame. */
bool parse(const uint8_t* f, size_t n, Packet& p);
/** A frame with 1-byte path hashes ([pathCount] of them). 0 if it doesn't fit. */
size_t build(uint8_t* out, size_t cap, uint8_t route, uint8_t type, const uint8_t* path, uint8_t pathCount, const uint8_t* pay, size_t payLen);
/** The 8-byte dedup hash (same packet heard twice, or relayed, has the same hash). */
void packetHash(const Packet& p, uint8_t out[8]);

/** Repeating (owner picked "Repeat for others"): a flood frame with this node's hash added to the path, or a direct
 *  frame whose next hop is this node with that hop removed. 0 when it shouldn't be repeated. */
size_t forward(const uint8_t* f, size_t n, uint8_t myHash, uint8_t* out, size_t cap);

// ---------------------------------------------------------------- crypto
void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* d, size_t n, uint8_t out[32]);
void aes128Decrypt(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);
/** [mac 2][AES-128-ECB(zero padded)]; 0 if it doesn't fit. */
size_t encryptThenMac(const uint8_t secret[32], const uint8_t* plain, size_t n, uint8_t* out, size_t cap);
/** Checks the MAC and decrypts into [plain] (a multiple of 16, zero padding kept). */
bool macThenDecrypt(const uint8_t secret[32], const uint8_t* in, size_t n, uint8_t* plain, size_t& plainLen);

// ---------------------------------------------------------------- channels
struct Channel { uint8_t secret[32] = {0}; uint8_t keyLen = 16; uint8_t hash = 0; };
void channelFromKey(Channel& c, const uint8_t* key, size_t len);   // 16 or 32 bytes
void channelHashtag(Channel& c, const char* name);                  // "#offroad"
void channelPublic(Channel& c);                                     // MeshCore's published Public channel
/** A channel text ("[sender]: [text]") as a flood frame. 0 if it doesn't fit. */
size_t groupText(uint8_t* out, size_t cap, const Channel& c, uint32_t ts, const char* sender, const char* text);
/** Opens a GRP_TXT payload with [c]: its time and "[sender]: [text]" (printable, no commas kept as-is). */
bool openGroup(const Packet& p, const Channel& c, uint32_t& ts, char* text, size_t cap);
/** 0.0.4b (Gemini idea 6): raw bytes on a channel as a GRP_DATA flood frame (length(1) + data, encrypted with the
 *  channel; repeaters pass it on without reading it). Up to GROUP_DATA_MAX bytes so the frame stays in MeshCore's limit. */
constexpr size_t GROUP_DATA_MAX = 175;
size_t groupData(uint8_t* out, size_t cap, const Channel& c, const uint8_t* data, size_t n);
bool openGroupData(const Packet& p, const Channel& c, uint8_t* data, size_t cap, size_t& n);

// ---------------------------------------------------------------- adverts
struct Advert { uint8_t pub[32] = {0}; uint32_t ts = 0; uint8_t kind = 0; bool hasLoc = false; int32_t lat6 = 0, lon6 = 0; char name[33] = ""; };
/** A signed flood advert. Location only when [loc] (the caller asked the owner first). */
size_t advert(uint8_t* out, size_t cap, const uint8_t seed[32], const uint8_t pub[32], uint32_t ts, uint8_t kind, const char* name,
              bool loc, int32_t lat6, int32_t lon6);
/** Reads an advert and checks its Ed25519 signature. False when it doesn't verify. */
bool openAdvert(const Packet& p, Advert& a);

// ---------------------------------------------------------------- direct messages and ACKs
/** The ACK value the receiver sends back for plaintext [ts flags text] from [senderPub]. */
uint32_t ackOf(const uint8_t* plain, size_t n, const uint8_t senderPub[32]);
/** A direct text, flooded (no known path) or along [path] (direct). [ack] gets the ACK to wait for. */
size_t directText(uint8_t* out, size_t cap, const uint8_t secret[32], uint8_t destHash, const uint8_t myPub[32], uint32_t ts,
                  uint8_t attempt, const char* text, const uint8_t* path, uint8_t pathCount, uint32_t* ack);
/** Opens a TXT_MSG for [myHash] with [secret] (tried for each contact whose hash matches the source). */
bool openDirect(const Packet& p, uint8_t myHash, const uint8_t secret[32], uint32_t& ts, uint8_t& attempt, char* text, size_t cap,
                uint8_t* plain = nullptr, size_t* plainLen = nullptr);
size_t ack(uint8_t* out, size_t cap, uint32_t crc);
bool openAck(const Packet& p, uint32_t& crc);
}  // namespace MeshCore
