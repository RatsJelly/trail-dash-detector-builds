// fw 2.47 (owner: "can we add touch interface to screens if they support it?"; chose tap controls, resistive and
// capacitive touch chips): the touch layer of an add-on color screen, used like the board's button. A tap goes to the
// next page (or wakes the screen); a 1 s hold turns the screen off, or back on. Only "is a finger down" is read, so no
// calibration is needed. A touch never forgets the paired phone: that stays on the physical button.
//   Resistive: XPT2046 on the color screen's own SPI wires, plus its MISO, its chip select and (optional) its IRQ pin.
//   Capacitive: CST816 / CST820, FT6236 / FT6336 or GT911 on two I2C wires (Wire1), found by address.
#pragma once
#include <stdint.h>

struct TouchCfg {
    uint8_t kind = 0;                        // 0 none, 1 resistive (XPT2046), 2 capacitive
    int8_t a = -1, b = -1, c = -1, d = -1;   // resistive: MISO, CS, IRQ. capacitive: SDA, SCL, RST, IRQ
};
enum TouchChip : uint8_t { TC_NONE, TC_XPT, TC_CST, TC_FT, TC_GT };

/** Reads the optional "TOUCH xpt <miso> <cs> <irq>" or "TOUCH cap <sda> <scl> <rst> <irq>" tail of a DISP TFT
 *  setting. An empty tail is no touch. False if it's malformed. Pin checks are the caller's. */
bool touchParse(const char* tail, TouchCfg& t);
/** XPT2046 pressure from its two Z readings (12-bit): a finger is down above the threshold. */
bool xptDown(uint16_t z1, uint16_t z2);
/** Fingers from a capacitive chip's status register; -1 when the reading says nothing new (GT911 buffer not ready). */
int capFingers(TouchChip chip, uint8_t status);

bool touchBegin(const TouchCfg& t, int tftSlot);   // the color screen must already be started (resistive shares its bus)
bool touchDown();                                  // false when nothing is set up or the chip doesn't answer
TouchChip touchChip();                             // what was found (a sleeping CST816 shows TC_NONE until first touched)
void touchEnd();
