// 0.0.7b: crash breadcrumbs (src/core/crumbs.h) and the owner-coming-back check.
#include "../src/core/crumbs.h"
#include <stdio.h>
#include <string.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
int main() {
    crumbs::State s; memset(&s, 0xA5, sizeof s);
    char t[96];
    check(!crumbs::valid(s), "rubbish RTC block is not valid");
    check(crumbs::tail(t, sizeof t, s) == 0 && t[0] == 0, "rubbish gives no tail");
    crumbs::reset(s);
    check(crumbs::valid(s) && strcmp(s.at, "boot") == 0 && s.loops == 0, "reset marks valid at boot");
    crumbs::put(s.at, "lora,loop step"); check(strcmp(s.at, "lora_loop_step") == 0, "commas and spaces become _");
    crumbs::put(s.cb, "averyveryverylongname"); check(strlen(s.cb) == 15, "15 letters at most");
    crumbs::put(s.cb, nullptr); check(s.cb[0] == 0, "null is empty");
    s.loops = 1234; crumbs::heap(s, 50000); crumbs::heap(s, 60000); check(s.minHeap == 50000, "lowest heap kept");
    crumbs::put(s.at, "draw"); crumbs::put(s.cb, "scan");
    crumbs::tail(t, sizeof t, s);
    check(strcmp(t, ",at=draw,cb=scan,loops=1234,heap=50000") == 0, "tail format");
    crumbs::put(s.cb, ""); crumbs::tail(t, sizeof t, s); check(strstr(t, ",cb=-,") != nullptr, "empty step shows -");
    char small[10]; const int w = crumbs::tail(small, sizeof small, s); check(w == 9 && small[9] == 0, "short buffer cut safely");
    crumbs::State f; crumbs::reset(f); f.minHeap = 0xFFFFFFFFu; crumbs::tail(t, sizeof t, f); check(strstr(t, "heap=0") != nullptr, "unset heap reads 0");
    const uint8_t a[6] = {1, 2, 3, 4, 5, 6}, b[6] = {1, 2, 3, 4, 5, 7}, z[6] = {0};
    check(ownerReturning(true, 1, 2, a, a), "same phone, new handle: owner back");
    check(!ownerReturning(true, 1, 2, a, b), "different phone: guest rules");
    check(!ownerReturning(false, 1, 2, a, a), "no main link: nothing to drop");
    check(!ownerReturning(true, 1, 1, a, a), "same handle: not a new connection");
    check(!ownerReturning(true, 1, 2, z, z), "unknown address never matches");
    printf("crumbs: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
