// fw 2.28 (owner: GPS boards log where finds were heard with no phone around): a small NMEA reader for the boards'
// own GPS (Heltec Wireless Tracker UC6580, T-Beam L76K / u-blox). Only RMC (position, valid flag) and GGA
// (satellites) from any talker (GP, GN, GL, GA, BD); every sentence's checksum must match. Pure: tested on the host.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct GpsFix { bool valid = false; double lat = 0, lon = 0; int sats = 0; };

class Nmea {
public:
    /** One character from the GPS. True when a sentence just changed the fix (a valid RMC, or a lost fix). */
    bool feed(char c);
    const GpsFix& fix() const { return fix_; }
    /** fw 0.0.34b: how many whole sentences with a good checksum have come in (any type, fix or not): the module is talking. */
    uint32_t heard() const { return heard_; }
    /** Parses one whole sentence ("$GNRMC,...*hh"); same result as feeding it. */
    bool sentence(const char* s);
private:
    GpsFix fix_;
    char buf_[100]; size_t len_ = 0; bool in_ = false; uint32_t heard_ = 0;
};

/** "ddmm.mmmm" / "dddmm.mmmm" and N/S/E/W to signed degrees; false when empty or malformed. */
bool nmeaCoord(const char* v, char hemi, double& out);
/** Metres between two points (haversine). */
double gpsMeters(double lat1, double lon1, double lat2, double lon2);
