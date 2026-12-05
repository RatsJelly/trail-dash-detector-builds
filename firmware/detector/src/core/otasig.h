// fw 2.20 (owner: "signing the firmware the app sends would stop the board from accepting tampered firmware over
// Bluetooth"): every Bluetooth update must carry an ECDSA P-256 signature, made on the build PC, over the image's
// SHA-256. The public key is built into the firmware; the private key never leaves the build PC (see the README,
// "Updates from the phone"). A firmware built without a key (otakey.h missing) refuses every Bluetooth update.
#pragma once
#include <stdint.h>

/** True if [sig] (r||s, 32 bytes each) is a valid P-256 signature by [pub] (65-byte uncompressed point) of [hash]. */
bool otaSigVerify(const uint8_t pub[65], const uint8_t hash[32], const uint8_t sig[64]);
