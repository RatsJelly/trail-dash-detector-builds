#pragma once
// 0.0.7b (owner 5:07 PM picked "Crash detail"; 5:15 PM "APP chat writes, I build"): where the detector was when it
// crashed. The Arduino IDE build can't add the linker hook a panic handler needs, so instead of the crash address the
// detector leaves breadcrumbs: the step of loop() or setup() it's in, the last Bluetooth scan callback step (a separate
// task), the loops done and the lowest free memory. They live in RTC memory that a crash or watchdog reset keeps, and
// the next boot line carries them: TDD1,boot,<n>,crashed,<up>,at=<step>,cb=<step>,loops=<n>,heap=<bytes>.
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace crumbs {
constexpr uint32_t MAGIC = 0x7DD0C0DEu;
struct State { uint32_t magic; uint32_t loops; uint32_t minHeap; char at[16]; char cb[16]; };

/** Copies [s] into a 16-byte field: at most 15 letters, commas and spaces made '_' so the line stays one CSV field each. */
inline void put(char* dst, const char* s) {
    size_t i = 0;
    if (s) for (; i < 15 && s[i]; i++) dst[i] = (s[i] == ',' || s[i] == ' ' || (uint8_t)s[i] < 32) ? '_' : s[i];
    dst[i] = 0;
}
/** A fresh start (power on, or the RTC block held rubbish): everything cleared, marked valid. */
inline void reset(State& s) { memset(&s, 0, sizeof s); s.magic = MAGIC; s.minHeap = 0xFFFFFFFFu; put(s.at, "boot"); }
/** Whether the block survived from the last run (same magic, and both texts ended inside their fields). */
inline bool valid(const State& s) { return s.magic == MAGIC && memchr(s.at, 0, sizeof s.at) && memchr(s.cb, 0, sizeof s.cb); }
inline void heap(State& s, uint32_t freeNow) { if (freeNow < s.minHeap) s.minHeap = freeNow; }
/** The boot line's tail for the last run, or "" when there is nothing trustworthy to say. Returns the length written. */
inline int tail(char* out, size_t n, const State& last) {
    if (!out || n == 0) return 0;
    out[0] = 0;
    if (!valid(last)) return 0;
    const int w = snprintf(out, n, ",at=%s,cb=%s,loops=%lu,heap=%lu", last.at[0] ? last.at : "-", last.cb[0] ? last.cb : "-",
        (unsigned long)last.loops, (unsigned long)(last.minHeap == 0xFFFFFFFFu ? 0 : last.minHeap));
    return w < 0 ? 0 : (w >= (int)n ? (int)n - 1 : w);
}
}  // namespace crumbs

// 0.0.7b (owner coming back, claude/detector-crash-detail-handoff.md): a new connection from the same phone (the same
// identity address) as the main link, while that link is still up (the detector holds it up to 4 s after the phone
// closes it), is the owner coming back, not a second phone: the stale link is dropped and the new one becomes the main
// link. A different phone, or no main link, changes nothing (the guest slot rules stay).
inline bool ownerReturning(bool connected, uint16_t cur, uint16_t neu, const uint8_t curId[6], const uint8_t newId[6]) {
    if (!connected || cur == neu || !curId || !newId) return false;
    bool any = false; for (int i = 0; i < 6; i++) if (curId[i]) { any = true; break; }
    return any && memcmp(curId, newId, 6) == 0;
}
