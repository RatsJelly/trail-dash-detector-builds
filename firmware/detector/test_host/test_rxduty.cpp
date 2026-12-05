// 0.0.4b: duty-cycled receive windows (core/rxduty.h)
#include "../src/core/rxduty.h"
#include <cstdio>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
int main() {
    check(RxDuty::symbolUs(11, 250000) == 8192, "LongFast symbol 8.192 ms");
    check(RxDuty::symbolUs(7, 62500) == 2048, "MeshCore symbol 2.048 ms");
    check(RxDuty::bwHzOf(0x05) == 250000 && RxDuty::bwHzOf(0x09) == 0, "bandwidth codes");
    uint32_t w = 0, s = 0;
    check(RxDuty::windows(11, 250000, 16, 8, w, s), "LongFast windows");
    check(s == 8192u * 9 - 1000 && w == 8192u * 9, "LongFast: sleep 72.7 ms, wake 73.7 ms");
    check(s <= 8192u * 17 - 8192u * 8, "a preamble that starts as the radio sleeps still has 8 symbols left when it wakes");
    check(!RxDuty::windows(11, 250000, 8, 8, w, s), "too short a preamble: not used");
    check(!RxDuty::windows(11, 0, 16, 8, w, s), "unknown bandwidth: not used");
    check(RxDuty::steps(1000) == 64 && RxDuty::steps(0x7FFFFFFF) == 0xFFFFFF, "15.625 us steps");
    printf("rxduty tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
