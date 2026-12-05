// fw 2.78 (blind review): the low-battery turn-off rule (core/lowbatt.h).
#include <cstdio>
#include "../src/core/lowbatt.h"
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
int main() {
    { LowBatt b; b.feed(3900, false); check(!b.feed(3290, false) && !b.feed(3280, false) && b.feed(3270, false), "a real cell running down: off on the third low reading"); }
    { LowBatt b; check(!b.feed(3200, false) && !b.feed(3190, false) && !b.feed(3180, false) && !b.feed(3170, false), "no real battery seen since start: never"); }
    { LowBatt b; b.feed(4100, false); bool any = false; const unsigned swing[] = {3100, 2900, 3250, 2700, 3200, 2800, 3150};
      for (unsigned v : swing) { any |= b.feed(v, false); }
      check(!any, "a charger with no cell swinging about: never"); }
    { LowBatt b; b.feed(3800, false); b.feed(3290, false); b.feed(3280, false); check(!b.feed(3270, true), "busy (emergency or update): not now");
      check(b.feed(3260, false), "and once it's free, off"); }
    { LowBatt b; b.feed(3800, false); b.feed(3290, false); b.feed(3280, false); b.feed(3400, false); check(!b.feed(3270, false), "a reading back over 3.3 V starts again"); }
    { LowBatt b; b.feed(3800, false); check(!b.feed(0, false) && !b.feed(2400, false), "0 or under 2.5 V: no battery reading, nothing"); }
    { LowBatt b; check(!b.feed(4600, false) && !b.sawCell, "over 4.35 V isn't a cell (a charger or a bad read)"); }
    printf("lowbatt tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
