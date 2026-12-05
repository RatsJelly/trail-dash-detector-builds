// fw 1.8: rules for the permanent detection history on the microSD card (owner: keep everything, not just the
// offline gap). No I/O here: main.cpp buffers the lines and writes, prunes and counts the files.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace History {

constexpr uint32_t REPEAT_MS = 60000;   // a device's repeat sightings: at most one line a minute
constexpr uint32_t FLUSH_MS = 10000;    // the RAM buffer is written every 10 s...
constexpr int FLUSH_LINES = 25;         // ...or every 25 lines, whichever comes first
constexpr int MIN_FREE_PCT = 5;         // below 5 % free, the oldest file goes

/** True for detection lines (new, seen, known) and detection events (arrival, floods, spam, deauth, quiet start,
 *  SOS). False for sensor adverts (TDD1,sen), camp watch's NEARBY devices and housekeeping lines. */
bool keep(const char* line);

/** Repeat sightings of one device (by its address) at most once per REPEAT_MS. A TDD1,new line always passes and
 *  restarts that device's minute; lines with no device always pass. Remembers the last 64 devices. */
struct Throttle {
    bool allow(const char* line, uint32_t nowMs);
 private:
    static const int N = 64;
    uint32_t key[N] = {0};
    uint32_t at[N] = {0};
    bool used[N] = {false};
    int next = 0;
};

/** "/history/YYYY-MM-DD.csv" (UTC date) once the board knows the time (unixNow > 0), else "/history/boot-<n>.csv". */
void fileName(char* out, size_t n, long unixNow, unsigned long boot);

/** The order in which files are deleted when the card is full: lower goes first. Boot files (no date) before dated
 *  ones, then the oldest day. -1 for anything else (never deleted). Takes a name or a full path. */
long long pruneRank(const char* name);

}  // namespace History
