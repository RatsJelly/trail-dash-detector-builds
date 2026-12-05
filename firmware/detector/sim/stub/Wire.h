// fw 2.6: host stand-in for the Arduino Wire (I2C) library. simWireNack makes every address refuse.
#pragma once
#include <stdint.h>
#include <stddef.h>
inline bool simWireNack = false;
inline unsigned long simWireWrites = 0;
inline unsigned long simWireTx = 0;   // fw 2.6: transactions ended
struct TwoWire {
    bool begin(int = -1, int = -1, uint32_t = 0) { return true; }
    void setClock(uint32_t) {}
    void setTimeOut(uint16_t) {}
    void beginTransmission(uint8_t) {}
    size_t write(uint8_t) { simWireWrites++; return 1; }
    size_t write(const uint8_t*, size_t n) { simWireWrites += n; return n; }
    uint8_t endTransmission(bool = true) { simWireTx++; return simWireNack ? 2 : 0; }
    uint8_t requestFrom(int, int) { return 0; }   // fw 2.22: nothing answers a read on the host (no accelerometer)
    int read() { return 0; }
};
inline TwoWire Wire;
inline TwoWire Wire1;   // fw 2.28: the T-Beam Supreme's power chip bus
