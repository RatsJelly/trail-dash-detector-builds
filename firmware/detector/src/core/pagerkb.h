// fw 2.91 (owner picked "T-Lora Pager: read its keyboard and scroll wheel"): the T-Lora Pager's 31-key keyboard as the
// TCA8418 key controller reports it (4 rows x 10 columns; key number = row * 10 + column + 1). Layout per LilyGO's
// T-Lora Pager keyboard (the same map Meshtastic's T-Lora Pager support reads): letters, Enter, Sym, Shift, Backspace
// and Space; Shift and Sym apply to the next key. Pure: no hardware, so it's tested on the PC.
#pragma once
#include <stdint.h>
namespace PagerKb {
enum : uint8_t { SHIFT = 1, SYM = 2 };          // modifier bits
enum : uint8_t { K_ENTER = 0x0D, K_BACK = 0x08, K_ESC = 0x1B, K_TAB = 0x09 };
constexpr uint8_t ADDR = 0x34;                  // the TCA8418's I2C address
/** A key press (1-31): the character or code to type, or 0 (a modifier, or nothing). [mods] is updated: Shift and Sym
 *  set a bit; any other key uses them and clears them. */
uint8_t press(uint8_t key, uint8_t& mods);
}
