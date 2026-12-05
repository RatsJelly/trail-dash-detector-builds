// fw 2.7: automatic alerts the detector posts to the owner's mesh channel: trackers following, attacks and jamming,
// police gear. Off until the owner turns them on. Each device at most once per 15 min, at most 4 posts per 10 min.
// Pure: fed the detector's own TDD1 lines and tracker snapshots.
#pragma once
#include <stdint.h>
#include <stddef.h>

struct AlertCfg { bool on = false, tracker = true, attack = true, police = true; uint8_t channel = 0; };
struct TrackSnap { const char* name; const char* key; bool known; uint32_t first, at; };

class MeshAlert {
 public:
    AlertCfg cfg;
    void setPosition(double lat, double lon, uint32_t nowMs);
    /** On true, out holds the text and *kindOut "tracker", "attack" or "police". */
    bool fromLine(const char* line, uint32_t nowMs, char* out, size_t cap, const char** kindOut);
    bool fromTracker(const TrackSnap& t, uint32_t nowMs, char* out, size_t cap);
 private:
    bool allow(const char* key, uint32_t nowMs);
    void pos(char* buf, size_t cap, uint32_t nowMs) const;
    struct Key { uint32_t hash, at; bool used; };
    Key keys[32] = {};
    uint32_t posts[4] = {}; int nPosts = 0, postHead = 0;
    double lat = 0, lon = 0; uint32_t posAt = 0; bool hasPos = false;
};
