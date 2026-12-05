// fw 2.91: the T-Lora Pager keyboard map.
#include "../src/core/pagerkb.h"
#include <stdio.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
int main() {
    using namespace PagerKb; uint8_t m = 0;
    check(press(1, m) == 'q' && press(10, m) == 'p' && press(11, m) == 'a' && press(28, m) == 'm', "letters");
    check(press(29, m) == 0 && m == SHIFT && press(1, m) == 'Q' && m == 0, "Shift for one key");
    check(press(21, m) == 0 && press(1, m) == '1' && m == 0, "Sym gives numbers");
    check(press(20, m) == K_ENTER && press(30, m) == K_BACK && press(31, m) == ' ', "Enter, Backspace, Space");
    press(21, m); check(press(30, m) == K_ESC, "Sym + Backspace = Esc"); press(21, m); check(press(20, m) == K_TAB, "Sym + Enter = Tab");
    check(press(0, m) == 0 && press(32, m) == 0, "out of range");
    printf("pagerkb tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
