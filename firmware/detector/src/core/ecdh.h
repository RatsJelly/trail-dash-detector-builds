// fw 2.26 (owner: "key exchange without sending the key"): the phone and the detector agree the pairing key by ECDH
// P-256 instead of the phone sending it. Each side makes a fresh key pair for the claim and sends only its public half;
// the shared secret never crosses the air (see owner.h, CLAIMX). Same three builds as otasig: mbedtls on the board,
// OpenSSL in the host tests (-DTD_HOST_OPENSSL), none in the screen sim.
#pragma once
#include <stdint.h>

/** A fresh key pair: [mine] gets its public point (65 bytes, uncompressed); [shared] the x coordinate of the shared
 *  point with [peer] (65 bytes, uncompressed, checked to be on the curve). False if anything fails. */
bool ecdhP256(const uint8_t peer[65], uint8_t mine[65], uint8_t shared[32]);
