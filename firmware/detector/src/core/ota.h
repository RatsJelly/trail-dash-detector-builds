// fw 2.20 (owner: update the detector from the phone, Beta): a firmware update over Bluetooth, only from the paired
// phone (see owner.h). The phone sends:
//   OTA BEGIN <size> <64 hex sha256> <128 hex signature>   on the command characteristic. The signature (ECDSA
//                                           P-256, r||s) of that SHA-256 by the build PC's key is checked first: an
//                                           unsigned or wrongly signed image is refused before a byte is written
//                                           (otasig.h); END then checks the image really has that SHA-256
//   fw 2.26 (owner: "block older firmware"): OTA BEGIN <size> <sha256> <signature> <version>. The signature now
//                                           covers SHA-256(image sha256 || "TDDv" || version), so the version can't be
//                                           changed, and a version older than the running one is refused ("older").
//                                           The same version may be put on again. (A cable install can still go back.)
//   <4-byte little-endian offset><bytes>   on the OTA characteristic (7e1a0004-...), in order, write with response
//   OTA END                                 then the detector checks the size and SHA-256 and only then switches
//   OTA ABORT                               (or 30 s without data, or a disconnect) throws the half-written image away
// Replies: TDD1,ota,ready,<max chunk> | TDD1,ota,<bytes so far> (every 32 KB) | TDD1,ota,done | TDD1,ota,error,<why>.
// The new image goes into the other app slot; the running one stays until the new one is complete and checked.
// Pure: the flash writes go through [Sink] (Update.* on the board, a buffer in the host tests, test_host/test_ota.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "sha256.h"

struct OtaSink {
    virtual bool begin(uint32_t size) = 0;
    virtual bool write(const uint8_t* d, size_t n) = 0;
    virtual bool commit() = 0;      // the image is complete and checked: boot from it next time
    virtual void abort() = 0;
    virtual ~OtaSink() {}
};

class OtaSession {
public:
    static constexpr uint32_t MAX_SIZE = 4u * 1024 * 1024;
    static constexpr uint32_t IDLE_MS = 30000;
    /** [verify]: the signature check (null: this firmware has no key, so every update is refused). */
    using Verify = bool (*)(const uint8_t hash[32], const uint8_t sig[64]);
    /** [current]: this firmware's version (fw 2.26+: BEGIN must then carry a signed version, not older than this);
     *  null keeps fw 2.20's unversioned form (host tests of that form only). */
    OtaSession(OtaSink& s, Verify v, const char* current = nullptr) : sink(s), verify(v), cur(current) {}
    /** fw 2.26: what the build PC signs for [version]: SHA-256(hash || "TDDv" || version). */
    static void signedDigest(const uint8_t hash[32], const char* version, uint8_t out[32]);
    /** fw 2.26: compares "2.26"-style versions number by number (<0, 0, >0). */
    static int versionCmp(const char* a, const char* b);
    /** "OTA ..." commands: false if it isn't one. [reply] gets the line for the phone (may be empty). */
    bool command(const char* c, uint32_t now, char* reply, size_t n);
    /** A chunk from the OTA characteristic; [reply] gets an error line, or a progress line every 32 KB. */
    void chunk(const uint8_t* d, size_t len, uint32_t now, char* reply, size_t n);
    /** Call often: gives up after IDLE_MS without data. */
    bool idleTimeout(uint32_t now, char* reply, size_t n);
    void cancel() { if (active) { sink.abort(); active = false; } }
    bool running() const { return active; }
    bool finished() const { return done; }   // checked and committed: restart soon
    uint32_t received() const { return got; }
private:
    OtaSink& sink;
    Verify verify;
    const char* cur;
    bool active = false, done = false;
    uint32_t size = 0, got = 0, lastAt = 0, lastReport = 0;
    uint8_t want[32] = {0};
    Sha256 sha;
    void fail(const char* why, char* reply, size_t n);
};
