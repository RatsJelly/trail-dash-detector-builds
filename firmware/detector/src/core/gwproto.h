// fw 2.95 (owner: a detector at the truck on Starlink Wi-Fi, no phone there; picked encrypted alerts to the phone,
// remote commands from the phone, Meshtastic texts both ways). The pure parts, host tested (test_host/test_gwproto.cpp):
// base64, a minimal MQTT 3.1.1 client (CONNECT, PUBLISH QoS 0, SUBSCRIBE, PINGREQ, reading PUBLISH), Meshtastic's MQTT
// ServiceEnvelope to and from a raw LoRa frame, and ntfy's poll answer (one JSON object a line).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Gw {
size_t b64enc(const uint8_t* in, size_t n, char* out, size_t cap);   // NUL-terminated; 0 if it doesn't fit
size_t b64dec(const char* in, size_t n, uint8_t* out, size_t cap);   // 0 on a bad character or no room

// MQTT 3.1.1 ------------------------------------------------------------------------------------------------------
size_t mqttConnect(uint8_t* out, size_t cap, const char* clientId, const char* user, const char* pass, uint16_t keepAlive);
size_t mqttPublish(uint8_t* out, size_t cap, const char* topic, const uint8_t* pay, size_t n);
size_t mqttSubscribe(uint8_t* out, size_t cap, uint16_t id, const char* topic);
size_t mqttPing(uint8_t* out, size_t cap);
/** One whole packet at the start of [b] ([n] bytes): its type (high nibble of byte 0) and total length; 0 if incomplete. */
size_t mqttPacket(const uint8_t* b, size_t n, uint8_t& type);
/** A PUBLISH packet (QoS 0 or 1) into topic and payload pointers inside [b]. */
bool mqttReadPublish(const uint8_t* b, size_t n, const char*& topic, size_t& topicN, const uint8_t*& pay, size_t& payN);

// Meshtastic MQTT -------------------------------------------------------------------------------------------------
/** A heard (still encrypted) LoRa frame ([f], [fn]: 16-byte header + encrypted Data) as a ServiceEnvelope
 *  { packet: MeshPacket{from, to, channel (hash), encrypted, id, hop_limit, hop_start}, channel_id, gateway_id }. */
size_t envelopeFromFrame(const uint8_t* f, size_t fn, const char* channelId, uint32_t gateway, uint8_t* out, size_t cap);
/** The other way: a ServiceEnvelope from the broker as a raw frame to send over LoRa (via_mqtt set, [hops] hops).
 *  False for anything but an encrypted packet, or one sent by [self]. */
bool frameFromEnvelope(const uint8_t* e, size_t en, uint32_t self, uint8_t hops, uint8_t* f, size_t cap, size_t& fn, uint32_t& from, uint32_t& id);

// ntfy ------------------------------------------------------------------------------------------------------------
/** One line of ntfy's JSON poll answer: its "id" and "message" (unescaped; base64 here). False if it has neither. */
bool ntfyLine(const char* line, char* id, size_t idCap, char* msg, size_t msgCap);
}  // namespace Gw
