// fw 2.17: the PRG button: press vs hold; fw 2.24: a 1 s hold turns the screen off, no emergency gesture.
#include "../src/core/button.h"
#include <stdio.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
int main() {
    PressHold b; b.feed(false, 0);   // fw 2.78: up at the first look (a button already down then is ignored until let go)
    check(b.feed(true, 1000) == PressHold::NONE, "down");
    check(b.feed(false, 1200) == PressHold::PRESS, "a short press");
    check(b.feed(true, 2000) == PressHold::NONE && b.feed(true, 2999) == PressHold::NONE, "held under 1 s");
    check(b.feed(true, 3000) == PressHold::HOLD, "1 s: hold");
    check(b.feed(true, 4000) == PressHold::NONE, "hold reported once");
    check(b.feed(false, 4100) == PressHold::NONE, "releasing a hold isn't a press");
    check(b.feed(true, 7000) == PressHold::NONE && b.feed(false, 7010) == PressHold::NONE, "a 10 ms bounce is nothing");
    // fw 2.18: kept down 10 s: LONG, once
    check(b.feed(true, 20000) == PressHold::NONE && b.feed(true, 21000) == PressHold::HOLD && b.feed(true, 22999) == PressHold::NONE, "up to 3 s");
    check(b.feed(true, 23000) == PressHold::OFF && b.feed(true, 24999) == PressHold::NONE, "3 s: off, once (fw 2.69)");
    check(b.feed(true, 25000) == PressHold::MID && b.feed(true, 29999) == PressHold::NONE, "5 s: mid, once (fw 2.47)");
    check(b.feed(true, 30000) == PressHold::LONG && b.feed(true, 31000) == PressHold::NONE && b.feed(false, 31100) == PressHold::NONE, "10 s: long, once");
    check(btnGesture(PressHold::PRESS, false) == BtnDo::NEXT_SCREEN, "press: next screen");
    check(btnGesture(PressHold::HOLD, false) == BtnDo::SCREEN_OFF, "hold: screen off");
    check(btnGesture(PressHold::HOLD, true) == BtnDo::SCREEN_OFF, "hold soon after power-up: screen off too");
    check(btnGesture(PressHold::LONG, true) == BtnDo::NOTHING && btnGesture(PressHold::LONG, false) == BtnDo::NOTHING, "10 s: nothing (fw 2.69)");
    check(btnGesture(PressHold::NONE, true) == BtnDo::NOTHING, "nothing");
    // fw 2.47: restart, add-on buttons, the knob
    // fw 2.69 (owner: PRG as a power button): 3 s turns off, except in the first 2 minutes (the 10 s forget wins there);
    // the board's 5 s restart is gone (off and on again does it); add-on reset keys keep their restart
    check(btnGesture(PressHold::OFF, false) == BtnDo::POWER_OFF && btnGesture(PressHold::OFF, true) == BtnDo::NOTHING, "3 s turns off, except early on");
    check(btnGesture(PressHold::MID, true) == BtnDo::FORGET_PHONE && btnGesture(PressHold::MID, false) == BtnDo::NOTHING, "5 s soon after power-up forgets the phone; later nothing");
    { PressHold j; j.feed(false, 0); j.feed(true, 1); check(j.feed(true, 12000) == PressHold::HOLD && j.feed(true, 12001) == PressHold::LONG, "a late look skips 5 s and goes to 10 s"); }
    check(keyJobOf("page") == KeyJob::PAGE && keyJobOf("reset") == KeyJob::RESET && keyJobOf("pag") == KeyJob::NONE && keyJobOf("pages") == KeyJob::NONE, "job names");
    check(keyGesture(KeyJob::PAGE, PressHold::PRESS, false) == BtnDo::NEXT_SCREEN && keyGesture(KeyJob::PAGE, PressHold::HOLD, false) == BtnDo::NOTHING, "page button");
    check(keyGesture(KeyJob::SCREEN, PressHold::PRESS, false) == BtnDo::SCREEN_OFF, "screen button");
    check(keyGesture(KeyJob::RESET, PressHold::PRESS, true) == BtnDo::NOTHING && keyGesture(KeyJob::RESET, PressHold::HOLD, true) == BtnDo::NOTHING, "reset: a press or 1 s does nothing");
    check(keyGesture(KeyJob::RESET, PressHold::MID, false) == BtnDo::RESTART && keyGesture(KeyJob::RESET, PressHold::MID, true) == BtnDo::FORGET_PHONE, "reset key: 5 s restarts, 5 s early forgets");
    { Knob k; int sum = 0; const bool cw[][2] = {{1,1},{0,1},{0,0},{1,0},{1,1}}; for (auto& p : cw) sum += k.feed(p[0], p[1]); check(sum == -1 || sum == 1, "one detent one way");
      int s2 = 0; const bool ccw[][2] = {{1,0},{0,0},{0,1},{1,1}}; for (auto& p : ccw) s2 += k.feed(p[0], p[1]); check(s2 == -sum, "and back the other way");
      int s3 = 0; const bool jit[][2] = {{0,1},{1,1},{0,1},{1,1}}; for (auto& p : jit) s3 += k.feed(p[0], p[1]); check(s3 == 0, "contact bounce is nothing"); }
    // fw 2.78 (blind review): held at the first look (woken by a hold, or still held through a restart): nothing at
    // all until it's let go, then normal
    { PressHold w; check(w.feed(true, 0) == PressHold::NONE, "down at the first look: nothing");
      bool any = false; for (uint32_t t = 10; t <= 30000; t += 10) any |= w.feed(true, t) != PressHold::NONE;
      check(!any, "a 30 s hold from boot: no screen off, no turn off, no forget");
      check(w.feed(false, 30010) == PressHold::NONE, "letting go isn't a press");
      check(w.feed(true, 31000) == PressHold::NONE && w.feed(false, 31100) == PressHold::PRESS, "then a press works");
      check(w.feed(true, 32000) == PressHold::NONE && w.feed(true, 37000) == PressHold::HOLD, "and holds work again"); }
    { PressHold u; check(u.feed(false, 0) == PressHold::NONE && u.feed(true, 100) == PressHold::NONE && u.feed(true, 1100) == PressHold::HOLD, "up at the first look: normal"); }
    // 0.0.19b (owner 2:53-2:56 PM): Tap = Next, Tap x2 = Back, Hold 1 s (a true 1 s) = Select; no 3 s screen off
    { auto run = [](TapKey& k, bool down, uint32_t from, uint32_t to, TapKey::Ev* got) { for (uint32_t t = from; t <= to; t += 10) { const TapKey::Ev e = k.feed(down, t); if (e != TapKey::NONE) { *got = e; return t; } } return 0u; };
      TapKey k; k.feed(false, 0); TapKey::Ev e = TapKey::NONE;
      run(k, true, 100, 200, &e); check(e == TapKey::NONE, "tap: nothing while down");
      run(k, false, 210, 400, &e); check(e == TapKey::NONE, "tap: waits for a second tap");
      const uint32_t at = run(k, false, 410, 900, &e); check(e == TapKey::NEXT && at >= 510 && at <= 520, "tap: Next 300 ms after letting go");
      e = TapKey::NONE; run(k, true, 1000, 1080, &e); run(k, false, 1090, 1150, &e); run(k, true, 1160, 1240, &e); check(e == TapKey::NONE, "double: nothing yet");
      run(k, false, 1250, 1260, &e); check(e == TapKey::BACK, "tap x2: Back");
      e = TapKey::NONE; run(k, false, 1270, 2000, &e); check(e == TapKey::NONE, "no Next after the Back");
      run(k, true, 3000, 3980, &e); check(e == TapKey::NONE, "0.98 s held: nothing while down");
      run(k, false, 3990, 4000, &e); check(e == TapKey::NONE, "let go under 1 s: a tap");
      run(k, false, 4010, 4500, &e); check(e == TapKey::NEXT, "a 0.99 s press is still a tap");
      e = TapKey::NONE; run(k, true, 6000, 7000, &e); check(e == TapKey::NONE, "held: nothing until let go");
      run(k, false, 7010, 7020, &e); check(e == TapKey::SELECT, "a true 1 s hold: Select");
      e = TapKey::NONE; run(k, true, 8000, 11500, &e); check(e == TapKey::NONE, "3.5 s held: no screen off any more");
      run(k, false, 11510, 11520, &e); check(e == TapKey::SELECT, "a long hold is still Select");
      e = TapKey::NONE; run(k, true, 14000, 19100, &e); check(e == TapKey::FORGET, "5 s: forget (main.cpp only in the first minute)");
      e = TapKey::NONE; run(k, false, 19110, 19500, &e); check(e == TapKey::NONE, "and no Select after it");
      TapKey kn; kn.single = true; kn.feed(false, 0); e = TapKey::NONE; run(kn, true, 100, 200, &e); run(kn, false, 210, 220, &e); check(e == TapKey::SELECT, "knob board: a press is Select at once");
      e = TapKey::NONE; run(kn, true, 1000, 2100, &e); run(kn, false, 2110, 2120, &e); check(e == TapKey::BACK, "knob board: a 1 s hold is Back");
      TapKey h; e = TapKey::NONE; run(h, true, 0, 6000, &e); check(e == TapKey::NONE, "held at power-up: nothing"); run(h, false, 6010, 7000, &e); check(e == TapKey::NONE, "and letting go isn't a tap"); }
    printf("button tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
