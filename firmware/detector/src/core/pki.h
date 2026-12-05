// fw 2.43 (owner chose: direct messages, Meshtastic-compatible): Meshtastic's public-key direct messages (firmware 2.5+).
// Each node has an X25519 key pair and shares the public half in its name tag (User.public_key). A direct message is
// AES-256-CCM (8-byte tag) with key SHA-256(X25519(my private, their public)), nonce = packet id (4 bytes LE), a random
// extra nonce (4 bytes), the sender's node (4 bytes), then zero; the frame header's channel hash is 0 and the payload
// ends with the tag and the extra nonce. Only the two ends can read it. Pure code, no radio: tested on the host.
// X25519 is TweetNaCl's crypto_scalarmult (public domain); CCM is built on core/lora's AES-256.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Pki {

/** RFC 7748 X25519: out = scalar * point (32-byte little-endian u coordinates). */
void x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
/** The public key for [priv] (clamped as X25519 does). */
void publicKey(uint8_t pub[32], const uint8_t priv[32]);
/** Clamps 32 random bytes into a private key. */
void clampPrivate(uint8_t priv[32]);

/** AES-256-CCM, L = 2 (13-byte nonce), tag [m] bytes, no associated data. In place; [tag] gets the tag. */
void ccmEncrypt(const uint8_t key[32], const uint8_t nonce[13], uint8_t* buf, size_t n, uint8_t* tag, size_t m);
/** In place; false (and [buf] left scrambled) if the tag doesn't match. */
bool ccmDecrypt(const uint8_t key[32], const uint8_t nonce[13], uint8_t* buf, size_t n, const uint8_t* tag, size_t m);

/** Meshtastic's DM key: SHA-256 of the X25519 shared secret. False for an all-zero (bad) peer result. */
bool dmKey(uint8_t key[32], const uint8_t myPriv[32], const uint8_t peerPub[32]);

/** A direct text to [to] in Meshtastic's PKI format. Returns the frame length, 0 if it doesn't fit. */
size_t buildDm(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t extraNonce, const char* text,
               const uint8_t myPriv[32], const uint8_t peerPub[32]);
/** fw 2.81: any Data message (from Lora::encodeData) as a PKI frame; [wantAck] asks the recipient for a receipt. */
size_t buildDmData(uint8_t* out, size_t cap, uint32_t from, uint32_t to, uint32_t id, uint32_t extraNonce, const uint8_t* data, size_t dataLen,
                   const uint8_t myPriv[32], const uint8_t peerPub[32], bool wantAck);
/** fw 2.81: decrypts a PKI frame's Data message into [data] (256 bytes) for Lora::parseData. False if it doesn't open. */
bool openDmData(const uint8_t* f, size_t n, const uint8_t myPriv[32], const uint8_t peerPub[32], uint8_t* data, size_t* len);
/** Opens a PKI frame addressed to us with [peerPub] (the sender's key): the text (port 1) into [text]. False otherwise. */
bool openDm(const uint8_t* f, size_t n, const uint8_t myPriv[32], const uint8_t peerPub[32], char* text, size_t cap, uint32_t* port = nullptr);
/** True when a frame is a PKI one (channel hash 0) addressed to [me]. */
bool isDmTo(const uint8_t* f, size_t n, uint32_t me);

} // namespace Pki
