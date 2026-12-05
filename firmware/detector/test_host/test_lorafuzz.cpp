// fw 2.81 (built-in Meshtastic; strangers' radios send whatever they like): random and mangled frames through every
// decoder, under the address and undefined-behaviour sanitizers. Passing means nothing read or wrote out of bounds.
#include "../src/core/lora.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main() {
    srand(81);
    Lora::MeshKey keys[2]; Lora::meshDefaultKey("LongFast", keys[0]); const uint8_t k[16] = {7}; Lora::meshKey("Team", k, 16, keys[1]);
    uint8_t f[256]; Lora::MeshHeard h; long decoded = 0;
    for (int it = 0; it < 300000; it++) {
        const size_t n = (size_t)(rand() % 256);
        for (size_t i = 0; i < n; i++) f[i] = (uint8_t)rand();
        if (n > 16 && (it & 3) == 0) f[13] = (it & 4) ? 0x08 : keys[1].hash;
        Lora::meshParseKeys(f, n, h, keys, 2); if (h.decoded) decoded++;
        Lora::MeshHeard d; Lora::parseData(f, n, d);
    }
    // valid frames with bytes flipped after encryption: the decoders still stay in bounds
    for (int it = 0; it < 100000; it++) {
        uint8_t tm[200]; const size_t t = (size_t)(rand() % 200); for (size_t i = 0; i < t; i++) tm[i] = (uint8_t)rand();
        const uint32_t ports[] = {1, 3, 4, 5, 8, 67, 70};
        Lora::TxOpt o; o.replyId = (uint32_t)rand();
        size_t n = Lora::meshFrame(f, sizeof f, 5, 6, (uint32_t)it, ports[it % 7], tm, t, (it & 1) ? &keys[1] : nullptr, o);
        if (n) { Lora::meshParseKeys(f, n, h, keys, 2); if (h.decoded) decoded++; }
    }
    printf("lora fuzz: %ld decoded, no faults\n", decoded);
    return 0;
}
