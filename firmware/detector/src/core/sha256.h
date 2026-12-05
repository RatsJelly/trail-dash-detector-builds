// fw 2.20: SHA-256 (FIPS 180-4), small and portable, for checking a firmware image before it is switched to.
// Pure: tested on the host (test_host/test_ota.cpp) against the standard test vectors.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct Sha256 {
    uint32_t h[8]; uint64_t bits; uint8_t buf[64]; size_t n;
    Sha256() { reset(); }
    void reset();
    void update(const uint8_t* d, size_t len);
    void finish(uint8_t out[32]);
};
