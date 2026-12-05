// fw 2.17 (owner, Heltec V4 PRG): one button, two gestures (fw 2.24: the hold is 1 s). A press (released before HOLD_MS) and a hold (HOLD_MS
// down; reported once, as soon as it's reached, and its release is not also a press). Pure: no hardware.
#pragma once
#include <stdint.h>

struct PressHold {
    static constexpr uint32_t HOLD_MS = 1000;   // fw 2.24 (owner): a 1 s hold turns the screen off (was 3 s, the emergency)
    static constexpr uint32_t BOUNCE_MS = 30;
    static constexpr uint32_t OFF_MS = 3000;     // fw 2.69 (owner: PRG as a power button): a 3 s hold turns the detector off
    static constexpr uint32_t MID_MS = 5000;     // fw 2.47 (owner): a 5 s hold restarts the detector (add-on reset keys)
    static constexpr uint32_t LONG_MS = 10000;   // fw 2.18: a 10 s hold (fw 2.69: no longer used; forgetting is 5 s)
    enum Ev : uint8_t { NONE, PRESS, HOLD, LONG, MID, OFF };
    bool was = false, held = false, longDone = false, midDone = false, offDone = false;
    // fw 2.78 (blind review, owner picked "Safe PRG hold"): a button already down the first time it's read (held to
    // wake the board, still held through a restart, pressed in a bag) does nothing until it's let go, so a long hold
    // can't run on into "forget the paired phone" or turn it straight off again
    bool started = false, locked = false;
    uint32_t downAt = 0;
    Ev feed(bool down, uint32_t now) {
        if (!started) { started = true; locked = down; }
        if (locked) { if (!down) locked = false; was = false; return NONE; }
        Ev e = NONE;
        if (down && !was) { downAt = now; held = false; longDone = false; midDone = false; offDone = false; }
        if (down && !held && now - downAt >= HOLD_MS) { held = true; e = HOLD; }
        else if (down && held && !offDone && now - downAt >= OFF_MS && now - downAt < MID_MS) { offDone = true; e = OFF; }
        else if (down && held && !midDone && now - downAt >= MID_MS && now - downAt < LONG_MS) { midDone = true; e = MID; }
        else if (down && held && !longDone && now - downAt >= LONG_MS) { longDone = true; e = LONG; }
        if (!down && was && !held && now - downAt > BOUNCE_MS) e = PRESS;
        was = down;
        return e;
    }
};

/** 0.0.19b (owner, Dec 4 2:53-2:56 PM): the one-button screen menu on the OLED boards (Heltec V4, V3, Tracker, T-Beam,
 *  T3-S3, T-Embed) and the V4 touch kit's glass: Tap = Next, Tap x2 = Back, Hold 1 s = Select ("a true 1 second": let go
 *  after 1.00 s or more). The 3 s screen-off hold is gone (Screen off is on the Power stop). A 5 s hold in the first
 *  minute still forgets the paired phone (no Select then). A tap waits DOUBLE_MS for a second one. On a knob board
 *  ([single]) a press is Select at once and a 1 s hold is Back (the knob turns Next / Back). Pure: no hardware. */
struct TapKey {
    static constexpr uint32_t BOUNCE_MS = 30, DOUBLE_MS = 300, HOLD_MS = 1000, FORGET_MS = 5000;
    enum Ev : uint8_t { NONE, NEXT, SELECT, BACK, FORGET };
    bool single = false;
    bool was = false, started = false, locked = false, forgetDone = false;
    uint8_t taps = 0; uint32_t downAt = 0, upAt = 0;
    Ev feed(bool down, uint32_t now) {
        if (!started) { started = true; locked = down; }   // held at power-up: nothing until it's let go (as PressHold)
        if (locked) { if (!down) locked = false; was = false; return NONE; }
        Ev e = NONE;
        if (down && !was) { downAt = now; forgetDone = false; }
        const uint32_t held = now - downAt;
        if (down && !forgetDone && held >= FORGET_MS) { forgetDone = true; taps = 0; e = FORGET; }
        if (!down && was && !forgetDone) {
            if (held >= HOLD_MS) { taps = 0; e = single ? BACK : SELECT; }
            else if (held > BOUNCE_MS) {
                if (single) e = SELECT;
                else if (taps == 1) { taps = 0; e = BACK; }
                else { taps = 1; upAt = now; }
            }
        }
        if (e == NONE && !down && taps == 1 && now - upAt >= DOUBLE_MS) { taps = 0; e = NEXT; }
        was = down;
        return e;
    }
};

/** fw 2.24 (owner: "no SOS anymore"): what each gesture does. A press goes to the next screen (or wakes it), a 1 s
 *  hold turns the screen off, and a 10 s hold soon after power-up forgets the paired phone. The button no longer
 *  starts or cancels an emergency. */
enum class BtnDo : uint8_t { NOTHING, NEXT_SCREEN, SCREEN_OFF, FORGET_PHONE, RESTART, PREV_SCREEN, POWER_OFF };
inline BtnDo btnGesture(PressHold::Ev e, bool soonAfterPowerUp) {
    switch (e) {
        case PressHold::PRESS: return BtnDo::NEXT_SCREEN;
        case PressHold::HOLD: return BtnDo::SCREEN_OFF;
        // fw 2.69 (owner: "make the press and hold to forget phone a 5 second hold after restart"): 5 s in the first
        // minute forgets the paired phone (was 10 s); 10 s does nothing more
        case PressHold::LONG: return BtnDo::NOTHING;
        // fw 2.69 (owner: PRG as a power button, "what about forgetting"): after the first minute a 3 s hold turns the
        // detector off (a press turns it back on, so the 5 s restart is gone); in the first minute 3 s does nothing,
        // so the 10 s hold still reaches "forget the paired phone"
        case PressHold::OFF: return soonAfterPowerUp ? BtnDo::NOTHING : BtnDo::POWER_OFF;
        case PressHold::MID: return soonAfterPowerUp ? BtnDo::FORGET_PHONE : BtnDo::NOTHING;
        default: return BtnDo::NOTHING;
    }
}

// fw 2.47 (owner: buttons on the boards, and add-on buttons on any board): what an add-on button is for. "page" = a press
// goes to the next page (or wakes the screen); "screen" = a press turns the screen off or on; "reset" = a 5 s hold
// restarts, (fw 2.69) a 5 s hold within 1 min of power-up forgets the paired phone (a short press does nothing).
enum class KeyJob : uint8_t { NONE, PAGE, SCREEN, RESET };
inline KeyJob keyJobOf(const char* w) {
    if (!w) return KeyJob::NONE;
    auto eq = [](const char* a, const char* b) { while (*a && *a == *b) { a++; b++; } return *a == 0 && *b == 0; };
    return eq(w, "page") ? KeyJob::PAGE : eq(w, "screen") ? KeyJob::SCREEN : eq(w, "reset") ? KeyJob::RESET : KeyJob::NONE;
}
inline BtnDo keyGesture(KeyJob j, PressHold::Ev e, bool soonAfterPowerUp) {
    switch (j) {
        case KeyJob::PAGE: return e == PressHold::PRESS ? BtnDo::NEXT_SCREEN : BtnDo::NOTHING;
        case KeyJob::SCREEN: return e == PressHold::PRESS ? BtnDo::SCREEN_OFF : BtnDo::NOTHING;
        // fw 2.69: add-on reset keys: 5 s in the first minute forgets the phone, 5 s later restarts
        case KeyJob::RESET: return e == PressHold::MID ? (soonAfterPowerUp ? BtnDo::FORGET_PHONE : BtnDo::RESTART) : BtnDo::NOTHING;
        default: return BtnDo::NOTHING;
    }
}
/** fw 2.47: a knob (EC11 encoder, the T-Embed's): A and B in, +1 / -1 per detent (4 steps), 0 otherwise. */
struct Knob {
    uint8_t prev = 3; int8_t acc = 0;
    int feed(bool a, bool b) {
        static const int8_t T[16] = { 0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0 };
        const uint8_t cur = (uint8_t)((a ? 2 : 0) | (b ? 1 : 0));
        acc += T[(prev << 2) | cur]; prev = cur;
        if (cur == 3 && acc >= 3) { acc = 0; return 1; }
        if (cur == 3 && acc <= -3) { acc = 0; return -1; }
        if (cur == 3) acc = 0;
        return 0;
    }
};
