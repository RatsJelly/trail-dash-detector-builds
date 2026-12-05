// fw 2.16 (owner): the Heltec V4's SX1262 as a receiver. fw 2.35: it transmits only through send(), for the paired
// phone's typed message or Say hello; otherwise it never transmits, and the GC1109 front end is kept in receive (CPS low). A schedule shares the one receiver:
// Meshtastic LongFast (US 906.875 MHz, SF11/250 kHz, sync 0x2B) for 20 s, then a LoRaWAN sweep (US915 sub-band 2,
// 903.9-905.3 MHz, SF7-SF10 at 125 kHz, sync 0x34), 1.2 s on each channel and spreading factor, 32 steps.
// fw 2.16 (owner): MeshCore too (US 910.525 MHz, 62.5 kHz, SF7, sync 0x12) for 8 s, and a band sweep between
// them (signal level on 26 channels, 902.5-927.5 MHz, 40 ms each) for 900 MHz jamming and FPV drone links.
#pragma once
#include <stdint.h>

namespace LoraRx {
enum class Src : uint8_t { MESH, LORAWAN, MESHCORE };
struct Frame { uint8_t data[256]; uint8_t len = 0; int16_t rssi = 0; int8_t snr = 0; Src src = Src::MESH; };
constexpr int SWEEP_CH = 26;
/** One band sweep: each channel's average and strongest signal level (dBm). */
struct Sweep { int16_t avg[SWEEP_CH]; int16_t peak[SWEEP_CH]; };
/** A finished sweep since the last call, if any. */
bool sweep(Sweep& s);
/** Starts the radio; false when the board has none or it didn't answer (then poll() never returns frames). */
bool begin();
/** A frame heard since the last call, if any; also steps the schedule. Call often from loop(). */
bool poll(Frame& f);
/** Whether it's listening, for the status page and MESHDIAG-style checks. */
bool ok();
/**
 * fw 2.35 (owner: texting through the detector, "only send when a message has been typed and Send pressed from the
 * app"): sends one frame on Meshtastic LongFast (US 906.875 MHz) at 20 dBm, then goes back to listening. The only way
 * this radio ever transmits; called only for the paired phone's Send / Say hello. False with no radio or too soon
 * (at most one frame every 2 s and 20 a minute). Blocks for the frame's airtime (about 1 s).
 */
bool send(const uint8_t* f, uint8_t n);
/** 0.0.14b: true when the last send was held back because a channel-activity check heard someone on the air. */
bool airBusy();
/** fw 3.02 (owner: the Dash Detector as "a meshcore radio at the same time"): the same rules for one MeshCore frame
 *  (US 910.525 MHz, SF7, 62.5 kHz). False outside the 902-928 MHz regions. */
bool sendCore(const uint8_t* f, uint8_t n);
/** fw 2.69 (owner: PRG as a power button): puts the radio to sleep (a few hundred nA) before the board turns off;
 *  the next start wakes it. Nothing when there's no radio. */
void sleep();
/** fw 2.81 (owner: built-in Meshtastic, "region and preset"): where Meshtastic is heard and sent: centre frequency,
 *  spreading factor, bandwidth (kHz), coding rate (5..8 = 4/5..4/8), low data rate optimisation; [usBand] keeps the
 *  900 MHz sweeps, LoRaWAN and MeshCore in the schedule (902-928 MHz regions only); the chip's send power (already
 *  within the region's limit); the band's image calibration. Starts listening there again. */
void configure(uint32_t hz, uint8_t sf, uint16_t bwKHz, uint8_t cr, bool ldro, bool usBand, int8_t dbm, uint8_t img1, uint8_t img2);
/** fw 2.82 (owner): how the LoRa radio's time is shared: 0 messages (~84% Meshtastic), 1 balanced (~50%), 2 detection
 *  (~23%, sweeps and LoRaWAN tracker checks far more often); fw 3.02: 3 MeshCore first (~80% MeshCore), 4 shared
 *  (~40% each). Bluetooth and Wi-Fi scanning are separate and never paused. */
void focus(uint8_t f);
uint8_t focusOf();
/** 0.0.4b (owner picked LoRa CAD for sentries): duty-cycled receive on Meshtastic (the chip's SetRxDutyCycle, windows
 *  that still catch a normal 16-symbol preamble; about half the receive current). Applied from the next Meshtastic
 *  phase. The sweeps, LoRaWAN and MeshCore steps stay continuous. */
void dutyCycle(bool on);
bool dutyCycling();
/** The Meshtastic frequency in use (Hz). */
uint32_t meshHz();
/** Frames heard so far: Meshtastic, LoRaWAN, and bad (CRC) ones. */
uint32_t heardMesh(); uint32_t heardWan(); uint32_t heardBad(); uint32_t heardMeshCore();
/** fw 2.92 (TD_LORA_ADDON boards): the add-on module's pins (SCK, MISO, MOSI, NSS, RST, BUSY, DIO1; -1 = not set) and
 *  its TCXO voltage code (0: the usual 1.8 V), set before begin(). */
extern int8_t addonPins[7];
extern uint8_t addonTcxo;
}
