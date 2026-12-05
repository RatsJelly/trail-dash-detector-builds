// fw 2.36 (owner: T-Embed CC1101 detections, all four picked plus tire pressures, camp tripwires and a key fob attack
// alert; "everything that can be cross dev board compatible, build it that way"): optional add-on receivers, each
// switched on by the board profile with its own pins, so any board that wires one gets it:
//   TD_HAS_CC1101  (TD_CC1101_CS / GDO0 / SCK / MISO / MOSI, optional band switch TD_CC1101_SW0 / SW1)
//   TD_HAS_PN532   (TD_PN532_SDA / SCL, I2C 0x24)
//   TD_IR_RX       (an IR receiver's output pin)
// All listen only: nothing here ever transmits. Each finding comes back as a line for the phone (or the catch-up log):
//   TDD1,rf,code,<band>,<6 hex>,<dBm>   a fixed-code remote or sensor (EV1527 / PT2262)
//   TDD1,rf,fob,<band>,<dBm>            a rolling-code key fob press
//   TDD1,rf,jam,<band>,<dBm>            a strong carrier held on 315 / 433 MHz (key fob jamming)
//   TDD1,rf,sweep,<busy>,<band>:<dBm>;...  the activity sweep, every 30 s
//   TDD1,tpms,<8 hex id>,<psi x10>,<temp C>,<dBm>   fw 2.38: a factory tire sensor (Toyota / Lexus kind), 30 s apart
//   TDD1,nfc,<uid hex>,<type>           an NFC tag or card held near it (once a minute per tag); fw 2.66: its type
//                                       (core/nfcid.h: "MIFARE Classic 1K", "Phone or watch pay"...)
//   TDD1,ir,nec,<8 hex> | TDD1,ir,pulses,<n>   an IR remote's press
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Addons {
/** Starts whichever add-ons the board has; true if any answered. */
bool begin();
/** The next finding as a line, if any; call often from loop(). */
bool poll(char* line, size_t cap);
/** What's fitted and answering, for the board line and status: e.g. "cc1101,pn532,ir". */
const char* present();
/** fw 2.66 (owner chose a scan page on the T-Embed CC1101's screen): the newest card and remote press, for that page.
 *  [nfcAt] / [irAt] are millis() when last seen (0: never); a card still held keeps [nfcAt] fresh. */
struct Last { char nfcUid[24]; char nfcType[24]; uint32_t nfcAt; char ir[24]; uint32_t irAt; };
const Last& last();
bool hasNfc();   // a PN532 answered at start
bool hasIr();    // the board has an IR receiver
}
