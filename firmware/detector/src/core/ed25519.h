// fw 3.02 (owner: "add as much of [MeshCore] to the Dash Detector firmware so it can function as a detector, a
// meshtastic radio, and a meshcore radio at the same time"). MeshCore identities are Ed25519 keys: adverts are signed
// with them and direct messages use an X25519 secret made from them. This is TweetNaCl's crypto_sign (public domain,
// Bernstein et al.) with SHA-512, plus the Ed25519 -> X25519 conversion MeshCore uses (orlp/ed25519's key exchange:
// u = (1 + y) / (1 - y), the private scalar is the clamped first half of SHA-512(seed)). Pure code: host tested
// against RFC 8032 and a Python reference (test_host/test_ed25519.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Ed25519 {
void sha512(const uint8_t* m, size_t n, uint8_t out[64]);
/** [pub] for the 32-byte [seed]. */
void publicKey(uint8_t pub[32], const uint8_t seed[32]);
/** RFC 8032 signature of [m] by the key [seed]/[pub]. */
void sign(uint8_t sig[64], const uint8_t* m, size_t n, const uint8_t seed[32], const uint8_t pub[32]);
/** True when [sig] is [pub]'s signature of [m]. Constant time is not needed (public data). */
bool verify(const uint8_t sig[64], const uint8_t* m, size_t n, const uint8_t pub[32]);
/** The X25519 private scalar for [seed] (clamped). */
void xPrivate(uint8_t x[32], const uint8_t seed[32]);
/** [pub]'s X25519 (Montgomery u) public key. False for a key that isn't on the curve. */
bool xPublic(uint8_t u[32], const uint8_t pub[32]);
/** MeshCore's shared secret with [theirPub] (Ed25519): X25519(xPrivate(seed), xPublic(theirPub)). False on a bad key. */
bool shared(uint8_t out[32], const uint8_t seed[32], const uint8_t theirPub[32]);
}  // namespace Ed25519
