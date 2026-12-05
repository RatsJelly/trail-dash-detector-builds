# Dash Detector (firmware 2.92)

**By Rockcat Labs** (rockcatlabs.com; rockcatlabs@gmail.com; developer and GitHub: RatsJelly, `github.com/RatsJelly/trail-dash`). The add-on is the **Dash
Detector**, for the **Trail Dash** app. It advertises as "Dash Detector TD-1A2B", its OLED start screen
credits Rockcat Labs, and mesh alerts start "Trail Dash:". Firmware 2.13-2.30 (and 2.11 and older) advertised
"Trail Dash Detector TD-1A2B"; the app recognizes both, and the lines, commands and saved settings never changed.
Arduino sketch: `TrailDashDetector-arduino-vX.Y.zip` (a `TrailDashDetector` folder; `tools/make_arduino.sh`).

Firmware for an ESP32-2432S028R ("Cheap Yellow Display") that listens for trackers, drones, Flock-type cameras and
Axon gear, shows them on its screen, and sends each one to Trail Dash, which adds your GPS position and puts them
on the Trail map. Written from scratch for Trail Dash (no code from other detector projects).

Build: PlatformIO, environment `cyd`. Host tests for the classifier: `sh test_host/run.sh`.
Arduino IDE (v2.1.51, ESP32 core 3.x): install TFT_eSPI (Bodmer) and NimBLE-Arduino (h2zero); make a sketch with
src/main.cpp as a tab (include "classify.h"), src/core/* as tabs, and a `build_opt.h` tab holding the `-D` lines from
platformio.ini (the ESP32 core passes it to every file, libraries included). Board ESP32 Dev Module, Partition Scheme
Huge APP. The backlight PWM works on both cores (blBegin/blWrite).
Pair from Trail Dash: Settings > Connected gear > Dash Detector > Connect (it advertises as
"Dash Detector"; fw 2.13-2.30, "Trail Dash Detector").

## fw 2.92 (LoRa add-on for touch boards)
- fnk0104, waveshare_s3_28: TD_LORA_ADDON. LORAPINS sck,miso,mosi,nss,rst,busy,dio1[,tcxo] / LORAPINS? / LORAPINS OFF (saved as "lpins", used from the next start). The Mesh tab shows once the module answers; its pins are never auto-learned as buttons.
- Detector Gemini 57-58: store and forward advertises only what fits in the queue; signed ages.

## fw 2.91 (OLED Messages page, T-Lora Pager keyboard)
- Every LoRa board keeps the texts it hears (TD_MESH_STORE). The OLED page set gains Messages (page 4) with the two newest; a new text away from the paired phone wakes the screen on it.
- T-Lora Pager: TCA8418 keyboard (0x34, 4 x 10, core/pagerkb) types on the Messages page; the wheel picks quick replies, its press sends.

## fw 2.90 (Mesh tab like the app)
- Conversations (channels 0-7, DM 8), replies (reply id), private messages (PKI), Send with location (Exact/Approximate), quick replies (LQR <i> <text>), LOCSHARE 0|1, pop-up keyboard (core/meshui keyLayout). Heltec V4 / V4-R8 touch kits get TD_MESH_UI. TDD1,lsent,<ch>,<to>,<id>,<reply>,<text>.

## fw 2.89 (privacy switches)
- LFULL <on> <relay> <announce> <pos min> <approx> <telemetry> <neighbor info> <hold> <hold private only>; the lfull line reports all three. Hold private only skips texts on the public default-key channel.

## fw 2.88 (store and forward, neighbor info)
- Full node only. Keeps the last 30 texts heard on your channels and sends up to 5 again to a radio that asks for history (Meshtastic store and forward, port 65); answers pings; a heartbeat every 30 min.
- Every 3 h with announcements on: neighbor info (port 71), the radios heard directly in the last 3 h.

## fw 2.87 (Dashtastic node name)

- Owner: the built-in Meshtastic node is "Dashtastic ####" by default (was "Dash Detector TD-####"); a board still on the old default is renamed, a name you set stays. Host tests and all board sims pass.

## fw 2.86 (pairing re-ask, battery on more boards)

- Owner picked "Re-ask for pairing on demand": a HELLO command from the phone sends the challenge again on an encrypted link that hasn't proven itself (at most once every 2 s); a proven phone gets its board line again. App v2.5.2 sends it after 4 s and 8 s without a challenge, so a missed hello no longer looks like old firmware.
- Owner picked "Battery on more boards": the T-LoRa Pager reads its BQ27220 fuel gauge (0x55 on SDA 3 / SCL 2, per LilyGO's pin map). Boards with no battery reading say so (`TDD1,batt,none` with the board line) and the app shows "No battery reading". T-Beam Supreme / 1.2 (AXP PMU) and T-Beam 1W (2S pack) are left for a later version: their readings need the PMU driver or a 2S percent curve.
- Host tests and all board sims pass.

## fw 2.85 (turn off and restart from the app)

- `POWER OFF` (the same deep sleep as holding the button: press it to turn on; a board whose button can't wake it restarts instead) and `POWER RESTART` (`TDD1,power,restart`). Only from the owner's proven phone link or USB, carried out from loop(). Refused during a firmware update (`TDD1,power,busy,update`) or an emergency (`TDD1,power,busy,sos`). App v2.4.85: Restart / Turn off on each detector's ⋯ menu.

## fw 2.84 (private DM replies)

- `LTXR 8 <to> <reply id> <emoji> <text>`: channel 8 = direct message; encrypted to the person's stored key (PKI) with reply id, emoji and want_ack; "nokey" if their key isn't known. Never falls back to a channel (Gemini 632).

## fw 2.83 (build include fix)

- `v4/oledui.cpp`: `#include "core/lowbatt.h"` (was `"../core/lowbatt.h"`, which the PC build script doesn't map). `test_host/run.sh` now rejects `#include "../` anywhere in `src/`.

## fw 2.82 (full Meshtastic node, radio focus)

- Owner (Dec 2, 06:20): an opt-in "Full Meshtastic node" switch (NVS `lfull`, off by default). `LFULL <on> <relay> <announce> <pos min> <approx> <telemetry>`, `LFULL?` → `TDD1,lfull,on,relay,announce,posmin,approx,tel,relayed,focus`.
- Relay: managed flooding. A 64-entry seen ring keyed by (from, id); first sight of a frame not ours, not to us, with hops left is rebroadcast after 300-1500 ms with hop_limit - 1 and relay byte = our node's low byte; hearing it again first cancels ours. Encrypted frames on unknown channels are passed on unread.
- Announce/answer: node info every 3 h; port 4 want_response answered to the asker (request_id set); port 70 requests to us answered with the route heard. Position every 15-720 min from the board's GPS or the phone's last position (10 min), Approximate = middle of a 1/64° square. Battery (port 67 device metrics) every 30 min.
- Automatic sends only while the send queue has under 4 waiting, so the user's own sends keep room.
- Radio focus (`LFOCUS 0|1|2`, NVS `lfocus`): Messages / Balanced (default) / Detection listen plans in `v4/lorarx`.

## fw 2.81 (built-in Meshtastic)

- Owner (Dec 1, 21:04-21:50): Meshtastic built in; transmits only on a user action (or receipts, opt-in, off by default); never relays; no timed beacons; never answers others' requests on its own.
- `core/meshradio`: Meshtastic's regions (RDEF rows in 863-928 MHz), presets, the djb2 channel-name frequency slot, SX126x image calibration, airtime (Semtech formula) and the per-hour duty budget. Host tested (`test_meshradio`).
- `v4/lorarx`: `configure()` (frequency, SF, bandwidth, coding rate, LDRO, power, band); schedule Meshtastic 34 s, sweep, MeshCore 2 s, 3 rotating LoRaWAN steps (~84% Meshtastic); Meshtastic only outside 902-928 MHz.
- `core/lora`: `parseData` (reply_id, emoji, request_id, want_response; ports 5 routing, 8 waypoint, 67 telemetry, 70 traceroute), `meshParseKeys` (8 channels, hash clashes try the next key), header hops and want_ack, `meshFrame`/`TxOpt`, builders for receipts, waypoints and traceroute. Sanitizer fuzz test (`test_lorafuzz`). `Pki::buildDmData`/`openDmData`.
- `ltx`: 8 channel slots (c<i>n / c<i>k in NVS; lchan/lpsk migrate to slot 1), region / preset / receipts saved (lreg, lpre, lacks), airtime refusal (`TDD1,ltx,<id>,airtime,<min>`), node table (`TDD1,mnode`), `TDD1,lmsg` (every channel and DMs), `mtel`, `mwpt`, `mroute`, `ltx,<id>,delivered|relayed|failed`; commands LCH, LCH?, LRADIO, LRADIO?, LACKS, LTXR, LWPT, LTRACE.
- MESHBOOT and the screen's Start Meshtastic are gone (owner: drop dual boot); a board on the dual-boot layout still never takes a Bluetooth update over Meshtastic.

## fw 2.80 (Bluetooth scan kept running; no finds lost while the phone link is being checked)

- Owner (Dec 1, 20:37): Nearby Bluetooth empty while Nearby Wi-Fi had 16 networks. NimBLE's client connect stops a running scan to connect (NimBLEClient startConnectionAttempt on BLE_HS_EBUSY calls getScan()->stop()) and never restarts it. Relaying a sibling detector is always on (fw 2.68), so the first relay try at a nearby detector left the board deaf to Bluetooth until restarted. `scanKeepAlive()` starts the scan again right after every relay connect try and checks every 5 s (not during an update); a restart is written to the history as `TDD1,scan,restarted`. Not related to the 160 MHz clock (fw 2.27).

- Owner (Dec 1, 20:31): no new finds while the app said "Checking its pairing…", and the "came in while the phone was away" count kept climbing. While a phone was connected but its link wasn't yet encrypted, or the phone hadn't proven it's ours, the detector sent it nothing (by design) and also didn't keep the finds for later: they were lost. `linesReachPhone()` now uses the same checks as `sendToPhone`, and until they pass, finds and events go into the catch-up log, which the phone collects once it's proven. A stranger's phone holding the link no longer hides finds either.

## fw 2.79 ("Turning off" visible on OLED boards)

- Owner: "just a blank screen, nothing is cluing me in that there is a shutdown." The PRG hold passes 1 s (screen
  off) on the way to 3 s (turn off), and the OLED is also dark while the phone is connected, so the "Turning off"
  notice was drawn on a panel that was off. `oledShowNow()` turns the panel on at full contrast before the notice.
  The same for "Pairing cleared" (5 s hold in the first minute).

## fw 2.78 (blind review of power and screens; owner picked all eight fixes, plus a GPS mark)

- **PRG held at start is ignored until let go** (`core/button.h` PressHold `started`/`locked`): holding PRG to wake the
  board, or through a restart, can no longer run on into "forget the paired phone" or turning off.
- **Off waits for the button to be let go** (`sleepUntilPress`, RTC `offAfterRelease`): still held after 15 s, it sleeps
  until the release, then again until a fresh press, so a held or stuck button can't turn it straight back on.
- **Truly off on the T-Beams and the T-Lora Pager:** `pmuDown()` clears the power chip's rails this firmware turned on
  (`pmuOffPlan`, ESP32 rail untouched) and `xlDown()` drives the Pager expander's power lines low.
- **Radio front end held off while off:** `offPins()` (shared by powerOff and setup) adds PA power/enable/CTX, RXEN, the
  T-Beam 1W fan and the T190 panel switch to the deep-sleep holds, driven to their off levels first.
- **The screen goes dark only for the paired phone,** after it has proven itself (encrypted and authenticated:
  `phoneProven()`), and on every board (was the Heltec V4 only, at connect time). `autoWake()` uses the same test.
- **Safer low-battery off** (`core/lowbatt.h`): only after a real cell was seen since start (3.5-4.35 V), on three steady
  readings under 3.3 V within 150 mV, and never during an emergency or a firmware update.
- **Battery on the Heltec V3 and Wireless Tracker V2** (GPIO 1, x4.9 trimmed 1.045; V3 divider on GPIO 37 LOW, Tracker V2
  on GPIO 2 HIGH, as Meshtastic's variant files).
- **Small fixes:** the x4.9 dividers read at 2.5 dB, as Meshtastic; the colour header's battery percent uses the app's
  table (`battPctOf`); "Press the trackball to turn on" on the T-Deck (`TD_BOOT_NAME`); "Restarting" on boards whose
  button can't wake them; the T-Embed's fuel gauge shows on its status page.
- **GPS mark (owner):** a target in the status bar on boards with GPS: filled with a fix, an empty ring while looking
  (or while the module rests because the phone has a fix); none when no module answers. `TDD1,gpsst,<0|1|2>` goes to
  the app on change, on linking and every minute.
- **Wired Meshtastic check (owner: the button "doesn't seem to do anything"):** the V4's mesh receive pin has a pull-up,
  so an unwired pin reads as no data instead of noise.

## fw 2.77 (owner)
- **Low-battery auto off:** `lowBattCheck()` after each battery reading (ADC divider or BQ27220): under `LOW_OFF_MV`
  3300 three times in a row (readings a minute apart; under 2.5 V = no battery, ignored; not during an SOS) calls
  `powerOff(true)`: "Battery low" on the screen, `TDD1,power,off,lowbatt` to the phone, then the usual deep sleep (PRG
  wakes it).

## fw 2.76 (owner)
- **Screen with a phone on Bluetooth:** dark when the phone connects (`screenOffOnLink`, handled in `loop()`); finds,
  alerts and mesh messages don't wake it while `connected` (`autoWake()`); button, tap, keys and trackball still do.
  No phone on Bluetooth: alerts wake it as before. SOS and button notices unchanged.

## fw 2.75 (owner)
- `TDD1,board,...` (BOARD?) ends with the board's Bluetooth address (AA:BB:CC:DD:EE:FF), so the app's USB switch on a
  dual-boot board (v2.4.53, Flash › Dual boot) knows which board it is.

## fw 2.74 (blind review fixes)

- **Guest filter covers relayed lines.** `sendToPhone` checks a `TDD1,via,<id>,<line>` by the line it carries before a guest phone gets it.
- **Notifications retried.** `notifyTo` tries a piece again (up to 4 times, 12 ms apart) when NimBLE has no buffer free, so long lists and the alerts after them aren't dropped.
- **USB-C.** `NETS?` / `BLES?` answers also go to the serial port, and the 900 MHz sweep line goes to it when no phone is on Bluetooth.

## fw 2.73 (owner)

- **Front page spacing.** The V4 OLED's front page rows are name, time heard and signal bars (the first-heard clock time is dropped from the row), with a clear gap before the time and a pixel more after the "!" mark.

## fw 2.72 (owner)

- **Nearby Bluetooth for the app.** The scan keeps the 32 strongest Bluetooth LE devices heard in the last 2 minutes (`core/blenear.h`, memory only): name, connectable, the advert's flags, appearance, maker and the keyboard/mouse service. `BLES?` from the owner's phone answers `TDD1,ble,<mac>,<dBm>,<C|N>,<flags>,<appearance>,<company>,<hid>,<seconds>,<name hex>` per device, then `TDD1,bles,end,<count>` (at most every 3 s). Nothing is connected to or sent to those devices.

## fw 2.71 (owner)

- **Phone mark.** The V4 OLED's title bar shows a small phone (was the Bluetooth rune) while the phone is connected, and the colour screens' header shows the same phone (green with its screen lit when connected, a dim outline when not; was a dot).
- **Band activity for the app.** After each 900 MHz sweep (26 one-MHz slots, 902-928) the detector sends the owner's phone `TDD1,sweep900,902,<dBm>,...`, each slot's strongest reading, for the app's Band activity graph. Listen only; nothing is transmitted.

## fw 2.70 (Detector Gemini 56)

- Turning off also holds the screen backlight pin low through deep sleep (boards whose backlight has no power switch could
  glow faintly). fw 2.69's FW_VERSION was never raised: a 2.69 build reports itself as 2.68; 2.70 reports correctly.

## Power button (fw 2.69, owner; the forget window is the first minute)

PRG / BOOT on the board:

| Gesture | When | What it does |
|---|---|---|
| Press | any time | next screen, or wakes the screen; turns the detector on when it's off |
| Hold 1 s | any time | screen off / on |
| Hold 3 s | after the first minute | turns the detector off: "Turning off · press PRG to turn on" for 2 s, then deep sleep (`TDD1,power,off`) |
| Hold 5 s | first minute after turning on | forgets the paired phone (was 10 s within 2 min) |

Off means the radios, GPS, screen and peripheral power are off and the chip is in deep sleep (microamps). USB-C still
charges a battery while it's off; plugging it in doesn't turn it on. Never during an emergency. Boards whose button
can't wake the chip restart instead.

## fw 2.63 (Detector Gemini 52, 54)
- A microSD card on the bus shared with the screen or CC1101 (`TD_STFT_SHARED`, or `TD_SD_SCK == TD_CC1101_SCK`) uses
  the global `SPI` (one lock for all three) instead of a second `SPIClass(FSPI)`.
- `TD_RESERVED_1/_2`: pins in `pins::USED` the firmware doesn't drive; the T-Embed reserves 14 (WS2812 ring) and 2
  (IR emitter enable) so button auto-learn never pulls them up.

## fw 2.62 (owner: V4 touch kit touch, pairing pop-ups, dual boot shown)
- `v4/chsc6x.*`: the Heltec V4 touch kit's touch, read by the firmware (Arduino `Wire`, SDA 47 / SCL 48, reset 44,
  400 kHz, polled). The chip's report is the FocalTech-style frame from register 0x00 (count in byte 2, 12-bit X/Y in
  bytes 3-6); LovyanGFX's `Touch_CHSC6X` reads the 5-byte layout and never saw a touch. `TD_TOUCH_CHSC6X` no longer
  turns on `TD_TOUCH_LGFX`; `sim/chsc6x_test.cpp` covers the decoder. Untested on hardware.
- The sign-in challenge is sent again when the phone subscribes to the line characteristic (`LineCb::onSubscribe`),
  so a phone still discovering services no longer misses it (the app then took the link for a lost pairing).
- MESHBOOT clears the NimBLE bonds before restarting: Meshtastic shares the NVS bond store and rejects the
  detector's just-works bond (the app drops Android's too).
- Dual boot is gone from the app (owner chose one firmware at a time); a board still on the old layout shows it:
  `StatusIn.dual` ("DB" in the OLED title bar, "dual" on About) and a "DUAL" chip in the big-screen
  header; `dualCached()` reads the partition once.

## T-Lora Pager (fw 2.61, owner chose "Pager board + SX1262 / CC1101", Beta)
- `TLORA_PAGER` (`tlora_pager`): status pages on the ST7796 480x222 (`TD_STATUS_TFT 4`, minitft kind 4, line buffers
  480; offset y 49, MADCTL 0x28, invert: unverified), backlight 42 (AW9364 enable), encoder 40/41 + press 7, BOOT 0.
- XL9555 at 0x20 on I2C SDA 3 / SCL 2 (`xlUp()`): pins 2,3,4,5,7,10,14 driven high (radio, GPS, NFC, keyboard
  power and resets, card power; LilyGO's wiki and quick start disagree on which is which, so all are on).
- One SPI bus SCK 35 / MOSI 34 / MISO 33: screen CS 38 (DC 37), radio CS 36, card CS 21, NFC CS 39 (held high).
- Radio socket: SX1262 (RST 47, BUSY 48, DIO1 14, TCXO left at 1.8 V: unverified) tried first; the CC1101
  (GDO0 14) only when no LoRa chip answered (`TD_CC1101_IF_NO_LORA`). LR1121 / SX1280: not driven.
- GPS MIA-M10Q RX 12 / TX 4 at 38400. Keyboard (TCA8418), NFC (ST25R3916), IMU, haptics, audio: not used.

## Front page and names (fw 2.60, owner)
- Front page (`oledui` summary): Heard / Alerts on one row (label + big count, small when it won't fit), a line at y 27,
  then up to four finds at y 29/38/47/56, one line each: `StatusIn::brief` (`ui::briefKind`: Apple tag, Samsung tag,
  Samsung, Flock cam... at most 10 chars), `briefDur` (first to last heard, `ui::shortSpan`: 22s/5m/2h/3d), `briefAt`
  (first heard as a local clock time "425p"; needs TIME, which now carries the phone's offset: `TIME <unix> <minutes>`)
  and `briefBars` (`ui::signalBars`, the app's 0-4 bands, 4 small bars). `briefNear` is kept but not drawn. "!" and the Alerts count only for `ui::isWarning`
  (tracker "separated", skimmer, Wi-Fi attack, popup spam, beacon flood, fake hotspot, radio quiet, 900 MHz jam).
  The title bar shows a Bluetooth rune (was a phone) while a phone is linked.
- `DNAME <name>` (printable ASCII, 20 chars; `DNAME` alone clears), saved as NVS `dname`, answered `TDD1,dname,<name>`:
  the front page title, an About "Name" row and the big screens' header use it. Not used in the Bluetooth advert.

## Build folders (tools, app v2.4.25)
- `build_all.ps1`: sketch and per-board output live in `%TEMP%\tdd-run-<time>-<id>\` (removed at the end; leftovers
  older than a day cleared at the start), no longer the shared `%TEMP%\TrailDashDetector` and `%TEMP%\tdd-build`.
  `build_all.sh`: output under its own `mktemp -d` folder. Concurrent app and PC builds no longer collide.

## GPS rest and scan window (fw 2.59, owner chose; Gemini detector rows 49-50)
- `PHONEGPS` (no arguments): the paired phone has its own fix; sent by the app every minute. On boards with `TD_GPS_EN`,
  `gpsTick` powers the GPS module off while `phoneLinked()` and a `PHONEGPS` is under 2 minutes old, and back on after.
- BLE scan window 50 ms per 100 ms interval (was 70).

## Vision Master T190 and T-Beam 1W (fw 2.58, owner, Beta)
- `VISION_T190` (`vision_t190`): ST7789 320x170 status panel on its own bus (SCK 38, MOSI 48, CS 39, DC 47, RST 40,
  backlight 17, panel power 7 active low via new `TD_STFT_PWR`/`TD_STFT_PWR_ON`), Vext 5 HIGH, SX1262 on 8-14,
  battery ADC 6 x5.047 with control 46. Pins from Meshtastic's heltec_vision_master_t190 variant.
- `TBEAM_1W` (`tbeam_1w`): SX1262 on 15/13/11/12, RST 3, BUSY 38, DIO1 1; new `TD_LORA_RXEN` (21, high while
  listening, low while sending), `TD_LORA_TCXO` (0x06 = 3.0 V; default 0x02 = 1.8 V), `TD_LORA_TX_DBM` (10 here, 20
  default: the 1 W amplifier adds gain), PA power 40, `TD_FAN_PIN` 41 (on while sending and 60 s after), SH1106 on
  8/9, L76K GPS RX 6 / TX 5 at 9600 with enable 16 (new `TD_GPS_EN_ON`, HIGH here; LOW default). Battery not read.
- Both: `tier` beta, `lora` true in `tools/boards.json`; added to the sim board loop. Web flasher: add both cards.
- Fix: the radio front-end pins (`TD_LORA_PA_*`, RXEN, fan, panel power) are now in the add-on pin USED list.
- Gemini (Detector 46-48, 51): `esp_task_wdt` on loop() (30 s, restart), LED off-timer rollover-safe, `panelSleep()`
  (LovyanGFX `sleep()`/`wakeup()`) with the backlight off, touch polled every 100 ms (25 ms awake) while dark.
- Fix (owner): `gfx.h` uses `lgfx::Touch_CHSC6X` (LovyanGFX 1.3.0's spelling); the Heltec V4 touch-kit build failed
  with "'Touch_CHSC6x' in namespace 'lgfx' does not name a type".

## Board tiers and the Waveshare S3 2.8" (fw 2.57, owner)
- `tools/boards.json` gains `tier`: **supported** (LoRa, tested first: `heltec_v4`, `heltec_v4_tft`, `tdeckplus`),
  **basic** (detection only, no LoRa: `fnk0104`, `waveshare_s3_28`) or **beta** (the rest). build_all (sh and ps1)
  copies it into `web/boards.json`; the app shows and sorts by it. Web flasher: show the tier on each board card.
- New board `waveshare_s3_28` (Waveshare ESP32-S3-Touch-LCD-2.8, Basic, Beta): ST7789 240x320 (SCLK 40, MOSI 45,
  CS 42, DC 41, RST 39, backlight 5), touch on SDA 1 / SCL 3 (INT 4, RST 2). New `v4/cst3xx`: V1's CST328 (0x1A,
  16-bit registers, report 0xD000 with the 0xAB marker) and V2's CST3530 (0x58, 32-bit commands, report 0xD0070000,
  ack 0xD00002AB), whichever answers (looked for again every 2 s until one does); raw panel pixels through the usual
  three-target calibration. Host test `sim/cst3xx_test.cpp`. Untested on hardware: panel inversion/rotation and both
  touch chips.

## Gemini fix (fw 2.56)
- Detector Gemini 45: `uiBattPct` uses the app's `DetectorHealth.percent()` table (3300 mV 0 %, 10 % steps to 4200 mV 100 %; none under 2.5 V), so the screen and the app show the same percentage.

## Designed small screens (fw 2.55, owner: "make the output on the v4 and all the devices more presentable")
- New `v4/oledui`: every 128x64 mono status screen (Heltec V4 / V3 OLED, Tracker, T-Embed, T-Beam, T3-S3, add-on OLEDs
  and add-on colour panels) draws designed pages instead of six text rows: a lit title bar with the phone, mesh (or
  new-message) and battery icons and the page dots; big Heard and Alerts counts (the Alerts tile lights up when there
  are any); the newest find with a lit "!" for trackers, how close on the right, its note and how long ago; lists with
  values lined up on the right and lit "Jamming" / "Heard" / low battery. Short titles ("Detector", "Nearby", "LoRa",
  "About") when the icons need the room. The start-up screen (shield + "Dash Detector"), SOS screens (the sent SOS
  lights the whole screen) and "Pairing cleared" are redrawn too.
- `oled.h` gains pixel drawing (`oledPixel`, `oledFill`, `oledFrame`, `oledHLine`, `oledTextPx` with 2x text,
  `oledIcon`); colour panels show the title bar (rows 0-10) in the accent colour.
- The battery is read every minute with or without a phone (`batMv`; the phone still gets `TDD1,batt` when linked).
- Fixed: the summary's newest tracker name could show another tracker's name (nameOf's two rotating buffers were
  reused by the Heard nearby rows); each name is copied now.
- `statusLines` (the text model) stays for its tests. Host test `sim/oledui_test.cpp`.

## Touch kit tilt (fw 2.54, owner picked Feature Suggestion 222)
- The tilt feature also reads the DA217 accelerometer (0x26 / 0x27, chip id 0x13), as built into Heltec's V4
  Expansion Kit and sold as Heltec's Quick Link tilt module. On the `heltec_v4_tft` build it's on SDA 4 / SCL 3, using
  the second I2C port (the touch panel holds port 0). Turn on Settings > Dash Detector > Tilt from the detector, then
  Set level. Untested on hardware: if pitch and roll swap or flip, Set level with the kit in its mounted position.

## Typing redraw (fw 2.50, Detector Gemini 40)
- `meshpg::bodySig()`: the Mesh tab repaints only when what it shows changed; a keystroke alone redraws the compose row (sim mesh_shots checks it).

## Gemini fixes (fw 2.53)
- The touch-kit check resets the touch controller first (GPIO 44 low 10 ms, high 50 ms; left as input on a plain V4).
- The "touch kit found" note comes with every board line (BOARD? and the phone's), not only at start.
- Learned buttons get next page and screen on/off only; a restart / forget-phone button is set on purpose with KEYS.
- `heltec_v4_tft` is the original V4 (ESP32-S3R2, 2 MB quad PSRAM) Expansion Kit. The V4-R8 Expansion Kit V2 is a
  different board (S3R8, 8 MB octal PSRAM, its own pinout) and isn't supported yet.

## Buttons learn themselves, Heltec V4 touch kit (fw 2.52, owner)
- Unprogrammed buttons: every free GPIO (ESP32-S3 1-21, 38-48; not the board's, the add-on screen's, a saved button's,
  boot straps 3/45/46, 48, LEDs, LoRa front-end or OLED reset; 43/44 only with USB serial) is watched with its pull-up.
  A clean press (40 ms-2 s) and then 5 s untouched makes it a button with the next job not taken: page, then screen
  (fw 2.53: no longer reset). Saved like KEYS; `TDD1,keys,learned,<pin>:<job>`.
  A pin low from the start, or changing on its own (4+ times in a row), is passed over. KEYS still works.
- `heltec_v4_tft`: the V4 in Heltec's Expansion Kit with the 2.8" touch screen (ST7789 SCLK 17, MOSI 33, CS 15, DC 16,
  RST 18, BL 21; CHSC6X touch 0x2E on SDA 47 / SCL 48, RST 44, polled; GPIO 36 LOW powers them). No OLED, no wired
  Meshtastic UART. The `heltec_v4` build checks for the kit's touch chip at start and then reports the board as
  `heltec_v4_tft`; `TDD1,board` has a seventh field, the build that's running, so the app offers the right build.
  Panel inversion and touch orientation are untested.

## Battery and T-Deck Plus USB (fw 2.51, owner)
- `TDD1,batt,<millivolts>` once a minute while a phone is linked, on boards with a known battery divider (pins from
  Meshtastic's maps): Heltec V4 (GPIO 1, divider switched by 37), Heltec Wireless Tracker V1.1 (GPIO 1, switched by 2),
  T-Deck Plus (GPIO 4), T3-S3 (GPIO 1). The app shows the percent. Heltec V3 is left out (its revisions switch the
  divider opposite ways). Those pins are kept from add-ons.
- T-Deck Plus is built with `CDCOnBoot=cdc`: its Serial is the USB-C port (it was UART0 on 43/44).

## Mesh tab on the T-Deck Plus (fw 2.49, owner)
- `TD_MESH_UI` (tdeckplus): `Page::MESH`, tab bar Detect | Mesh (unread count) | gear; `meshpg` (Messages / Nodes / Map, compose, Send, Send my position) laid out from `TD_UI_W` x `TD_UI_H`; data in `core/meshui` (RAM only; test_meshui).
- Keyboard: I2C 0x55 on the touch bus, read through LovyanGFX's I2C (port 0) every 30 ms; Enter sends, Backspace deletes. Trackball 3/15/1/2 scrolls and switches views.
- Sends: `ltx::screenSend` (name tag + text to everyone, public or private channel) and `ltx::screenPos` (position packet); only from the owner pressing Send on the board. `TDD1,lsent,<ch>,<text>` tells the owner's app.
- `MYPOS <lat> <lon>`: the app's position every minute on mesh-screen boards, kept 10 min in memory for Send my position (board GPS first when present).
- Beta: the keyboard read and LovyanGFX I2C call are untested on hardware.
- Detector Gemini 39: `esp_pm.h` is included outside the `TD_HAS_OLED` block (fw 2.48 would not have compiled for main-screen boards).

## Running cooler (fw 2.48, owner chose from Detector Gemini 34-39)
- OLED contrast 0x7F (was 0xCF); `OledSaver` dims after 45 s (contrast 0x10, `oledDim`) and blanks after 3 min (was 10).
- `Det::wakesScreen(kind)`: only trackers, drones, skimmers, glasses, attacks, floods, rogue APs, quiet/arrival and 900 MHz jamming wake a dark screen or restart the main screens' 5-minute quiet clock.
- `esp_pm_configure` 80-160 MHz, no light sleep (prints `TDD1,pm,fixed160` if the core has no power management).
- Not taken: eco Bluetooth scan, Vext/GPS_EN gating, LNA changes (the owner didn't pick them; BLE TX power stays untouched).

## Touch and buttons (fw 2.47, owner)
- `DISP TFT ... TOUCH xpt <miso> <cs> <irq>` or `TOUCH cap <sda> <scl> <rst> <irq>` (-1 = not wired): an add-on color screen's touch (`v4/minitouch`). Tap = next page or wake; hold 1 s = screen off/on. Never restarts or forgets the phone. `TDD1,disp,<saved>,<on|none>,<none|xpt2046|cst816|ft6336|gt911|->`.
- `KEYS <pin>:<page|screen|reset> ...` (up to 4), `KEYS OFF`, `KEYS?` → `TDD1,keys,<saved|off>,<knob|trackball|none>` or `TDD1,keys,error,<form|pins>`. Buttons go from a free pin to ground (pull-up). `reset`: 5 s = restart, or forget the paired phone within 1 min of power-up (fw 2.69). The board's BOOT/PRG no longer restarts; a 3 s hold turns it off (fw 2.69).
- Board extras: T-Embed CC1101 knob A/B 4/5 (pages both ways), side key 6 (screen); T-Deck Plus trackball 3/15/1/2 (wakes the screen). Pins from LilyGO's maps; Beta.
- One pin list (`pins::usable`) for every add-on: board pins, USB, flash, PSRAM and the other add-on's pins are refused.
- Detector Gemini 34/36-38: OLED pushes only changed pages; color status screens push changed rows and sleep (0x28/0x10) when dark; main-screen boards skip drawing while the screen is off.

## Screens on every board (fw 2.45, owner)

The status pages (128x64 text, `v4/oled.*`) go to up to four outputs: the board's own I2C OLED, the board's own small color panel (`v4/minitft.*`: Wireless Tracker V1.1/V2 ST7735 160x80, T-Embed CC1101 ST7789 320x170, scaled and centered, title row in tan), an add-on I2C OLED on Wire1 and an add-on SPI color panel (FSPI).

- `DISP OLED <sda> <scl> <addr hex> <ssd|sh>`, `DISP TFT <st7735|st7789|ili9341> <sck> <mosi> <cs> <dc> <rst> <bl> <w> <h>`, `DISP OFF`, `DISP?` (owner only; saved in NVS `disp`). Replies: `TDD1,disp,<setting|off>,<on|none>`, `TDD1,disp,error,pins|nobus|form`, `TDD1,disp,builtin` on main-screen boards.
- Refused pins: BOOT, USB 19/20, flash 26-32, PSRAM 33-37, and every pin the board profile uses. An add-on color panel needs a free FSPI (no card on its own bus, no built-in color panel).

## LoRa send queue (fw 2.44, Detector Gemini 32)

Texts, pins, name tags and direct messages wait in an 8-frame queue (fw 2.46; 4 in fw 2.44) and go out one every 2.1 s from `loop()` (`ltx::pump`), retrying a busy radio for up to 10 s, so a send never blocks scanning or Bluetooth. The phone hears `TDD1,ltx,<id>,sent|pinned|hello|busy` when each one goes.

## Direct messages (fw 2.43, owner)

Meshtastic's public-key direct messages (firmware 2.5+), in `core/pki` (X25519 from TweetNaCl, public domain; AES-256-CCM on core/lora's AES; tested against RFC 7748 and OpenSSL):

- The detector makes an X25519 key pair once (NVS `xpriv`) and puts the public half in every name tag (User.public_key). `LKEY?` answers `TDD1,lkey,<hex>`.
- `LDM <to 8 hex> <their key 64 hex> <text>`: the app gives the key it trusts. Sent after a name tag, only on Send.
- Heard: `TDD1,ldm,<from>,<to>,<id>,<rssi>,<their key's first 4 bytes>,<text>` (owner's phone only, kept in the catch-up log); `TDD1,ldm?,<from>` when their key hasn't been heard yet.
- Frame: channel hash 0, payload = CCM(Data) + 8-byte tag + 4-byte extra nonce; key SHA-256(X25519); nonce = id, extra nonce, sender.

## Private channel, positions, pins (fw 2.42, owner)

Meshtastic-compatible, on LongFast's frequency (set the same name and key as a secondary channel on your Meshtastic radios):

- `LCHAN <name>|<key hex>`: sets it (key 1, 16 or 32 bytes, as Meshtastic expands them). `LCHAN -` removes it. `LCHAN?` asks. Reply: `TDD1,lchan,<name>,<hash>,<bits>`, `-` or `error`. Saved in NVS.
- `LTXC <0|1> <to 8 hex> <text>`: a text on the public (0) or private (1) channel, with the name tag first.
- `LPIN <0|1> <to> <lat> <lon> [alt m]`: a Position (port 3), only sent with a text the user sends.
- Heard: `TDD1,ltextp,...` (same fields as `ltext`) for the private channel; `TDD1,lpos,<from>,<0|1>,<lat>,<lon>` for any position. AES-256 is `Lora::aes256Encrypt` (FIPS-197 C.3 and SP 800-38A tested).

## Dual boot: Dash Detector + Meshtastic (fw 2.41, owner)

The app's Flash > Dual boot writes `tools/partitions/dualboot_16MB.csv` or `dualboot_8MB.csv` (made into `.bin` by `gen.py`) with the stock bootloader:

| Slot | Holds |
|---|---|
| app0 (ota_0) | Dash Detector |
| mesh (ota_1) | Meshtastic, unchanged official build |
| spiffs | Meshtastic's file system |
| tddlog (fat) | the detector's log |

- **To Meshtastic:** `MESHBOOT` (owner's phone, or the touch Settings button) selects "mesh" and restarts. It replies `TDD1,meshboot,ok` or `error,nomesh|notdual|updating`.
- **Back:** Meshtastic's own "reboot to OTA" admin message lands on app0, or the app erases otadata by USB. A power cycle stays put.
- **Boards:** 16 MB: heltec_v4, tdeckplus. 8 MB: heltec_v3, heltec_tracker, heltec_tracker_v2, tbeam_supreme. The t3s3 (4 MB) takes one or the other. The rest have no LoRa and run the detector only.
- **Updates:** the board line's 6th field is 0 normal, 1 dual layout without Meshtastic, 2 dual with Meshtastic. On the dual layout the detector's Bluetooth updates are off (USB only, settings kept); Meshtastic must not be updated from its own app there.

## A guest phone and camp texts (fw 2.40, owner; ESP32-S3 boards only)

The detector still belongs to one phone (see "Connecting"), and one more phone can now join as a **guest**: on the
guest's phone, Trail Dash offers "Ask to join as a guest" for a detector paired with someone else; the owner's phone
shows Allow / Deny (60 s). The guest key is agreed by ECDH like the owner's (never sent); later visits prove it with a
fresh challenge. A guest gets finds, alerts, camp watch and texts, and may send camp texts; it can't change settings,
update, pair or unpair. Up to 4 guests are remembered; Settings > Dash Detector > Guest phones lists them with Remove,
and forgetting the owner (or the 10 s button reset) forgets them too. Protocol: `src/core/guests.h`.

**Camp texts:** `CAMPMSG` goes over Bluetooth through the detector to the other phone, with a notification and Reply;
no cell, Wi-Fi or LoRa needed. The last 20 are kept in RAM (gone at power off) and sent to a phone that comes back
(`CAMPSINCE`). With the owner away, a guest still gets every find; the catch-up log still keeps them for the owner.

**Boards (owner):** the supported list is now the ESP32-S3 boards only (Heltec V4, V3, Wireless Tracker and Tracker V2,
T-Beam Supreme, T3-S3, T-Deck Plus, Freenove S3 2.8" and 3.5", CrowPanel 7", T-Embed CC1101, Any ESP32-S3), so every
detector can take the second phone. The original ESP32, C3 and C5 profiles stay in `src/boards.h` but aren't built or
offered. `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` is 2.

## The Heltec V4's screen in the app's words (fw 2.39, owner)

The V4's small screen now uses the same words as the app, like the touch screens since fw 2.21: each find by the
app's name ("Wi-Fi camera", "Possible card skimmer", "AirTag Teal Trout"), a tag's "owner not nearby", "Phone:
connected / not connected", "Heard" and "Alerts" counts, the "Heard nearby" page, "Nothing yet", "900 MHz: jamming",
"FPV drone link" and "Mesh: not connected". A name too long for "Last: " shows on its own. **Near or far:** the newest
find and each Heard nearby row carry the app's signal word (Very close, Close, Nearby, Far, Very far), beside the
detail or with "ago" when the line is full; the touch screens' detail page says it before the dBm.

## Heltec Wireless Tracker V2 (fw 2.33, owner, Beta)

Its own build (`heltec_tracker_v2`): the V1.1's pins, plus the V2's KCT8103L front end in front of the SX1262 (power 7,
chip enable 4, CTX 5 held low so it only ever receives, through its LNA) and Vext switched on before the radio, since
it powers that LNA. GPS (UC6580) as on the V1.1. Pins from Meshtastic's heltec_wireless_tracker_v2 variant. Not yet
tried on a board. The V1.1 build doesn't drive the V2's front end, so a V2 needs this build to hear LoRa well.


## Factory tire sensors (fw 2.38, Beta)

Scope: 315 MHz, so North American Toyota / Lexus sensors only for now; 433 MHz (Europe, Asia) versions aren't listened
for yet (a 433 MHz FSK slot could be added).

On a CC1101 board, a third listening slot (after 315 and 433.92 MHz OOK) is 315 MHz 2-FSK (25.4 kHz deviation) for
factory tire sensors. `core/tpms` decodes the Toyota / Lexus (Pacific PMV-C210 family) packet: 72 bits, differential
Manchester at about 10 kbit/s; 32-bit ID, status bit, pressure (psi = raw x 0.25 - 7), temperature (raw - 40 C),
7 status bits, inverted pressure, CRC-8 poly 0x07. All four Manchester readings are tried at every offset; a packet must
pass both the inverted pressure and the CRC. Decoding runs only when something was sending (-95 dBm or stronger).
`TDD1,tpms,<8 hex id>,<psi x10>,<temp C>,<dBm>`, once per sensor every 30 s, to the phone only (not the log).
Our own code; the protocol facts are from public write-ups (rtl_433's notes). Untested on hardware.

## Skimmer names (fw 2.37)

Bluetooth LE serial modules by factory name (HC-0x, RNBT, JDY-, BT05, MLT-BT05, BT04-A; fw 2.37 adds HMSoft, CC41,
BT-05, HC-42, SH-HC-0, HM-10) and, new, serial-to-Wi-Fi modules by their factory network name in a beacon (HC-25,
HC-21, HI-LINK_, HLK-, USR-WIFI232, AI-THINKER_, and ESP_ + exactly 6 hex). Both only at -75 dBm or stronger. Classic
Bluetooth (HC-05/06, RN-42) can't be heard by the ESP32-S3/C3/C5; the phone's Skimmer check covers it.

## Add-on radios: sub-GHz, NFC, IR (fw 2.36, Beta)

Owner: the T-Embed CC1101's extra radios, built as board-profile modules so any board can declare them
(`TD_HAS_CC1101` with its pins, `TD_HAS_PN532`, `TD_IR_RX`); `src/v4/addons.cpp`, decoders in `src/core/subghz.cpp`.
All receive only. The board line gains a fifth field naming the ones that answered: `TDD1,board,<id>,<fw>,<ota>,cc1101+pn532+ir`.

- **CC1101:** OOK, demodulated data straight out on GDO0. Listens on 315 then 433.92 MHz, 2.5 s each; a band is
  left only when it's quiet (at most 6 s), so a press isn't cut off. The level is read every 20 ms and the strongest
  one during a press is reported. `TDD1,rf,code,<band>,<6 hex>,<dBm>` (EV1527 / PT2262 fixed codes),
  `TDD1,rf,fob,<band>,<dBm>` (a rolling-code press, only above -80 dBm), `TDD1,rf,jam,<band>,<dBm>` (at or above
  -45 dBm for about 1 s), and every 30 s `TDD1,rf,sweep,<busy>,<name>:<dBm>;...` over 315, 433, FRS/GMRS, 70 cm,
  915 and 925 MHz (waits up to 5 s while something is sending). Band changes use MCSM0's auto-calibration.
- **Tripwires:** `TRIP LEARN` (the next fixed code in 60 s is saved; up to 8, kept in NVS), `TRIP LIST`,
  `TRIP FORGET <code>`, `TRIP CLEAR`. A learned code arrives as `TDD1,trip,<code>,<band>,<dBm>`.
- **PN532 (I2C 0x24):** polls for an ISO 14443A tag once a second: `TDD1,nfc,<uid>` (once a minute per tag).
- **IR:** NEC decoded low bit first (codes match remote lists), held-button repeats ignored: `TDD1,ir,nec,<8 hex>`,
  anything else `TDD1,ir,pulses,<n>`.
- **Power-up (Gemini, fw 2.34 review):** every chip select on a shared bus (CC1101, screen, microSD) is held high
  before the peripheral power pin is switched on, then the board's settling time (T-Embed: 150 ms) before the bus is
  used.

While the phone is away these lines go to the catch-up log (not the sweep). Untested on hardware.

## Texting through the detector (fw 2.35, Beta)

Owner: "only send when a message has been typed and Send pressed from the app". The paired phone sends `LTX <to 8 hex>
<text>` (to `ffffffff` = everyone): the detector sends its name tag (Meshtastic node info) and then the text, in
Meshtastic's format on the public LongFast channel (US 906.875 MHz, SF11/250 kHz, sync 0x2B, hop limit 3, 20 dBm),
and answers `TDD1,ltx,<id>,sent|busy|noradio`. `LHELLO` sends the name tag alone; `LNAME <long>|<short>` sets it
(saved). At most one frame every 2 s and 20 a minute. Texts heard on LongFast come to the phone as
`TDD1,ltext,<from>,<to>,<id>,<rssi>,<text>` and name tags as `TDD1,lnode,<from>,<long>|<short>,<public key hex or ->`
(both into the catch-up log while the phone is away). Its node number comes from its Bluetooth address. Only the
paired, proven phone can make it send; it never transmits on its own. LongFast is public: anyone on it can read these.

## Relaying far detectors (fw 2.34, Beta)

Owner: "place detectors further away from camp to extend detection range". The phone gives each of its detectors the
same random fleet key over the proven link (`FLEET <32 hex>`; `FLEET 0` clears it; only from the paired, proven phone).
With `RELAY 1` (the app's "Pass on far detectors"), a detector that hears a sibling advertising (a detector out of the
phone's reach) connects to it, answers its challenge with `FAUTH <AES-128(fleet key, nonce)>`, and passes its lines on
as `TDD1,via,<TD-ID>,<line>`: to the phone when it's connected, else into its own catch-up log. The far detector gives
a relay lines only (`TDD1,auth,relay`): no commands, no updates, no pairing changes, and its link is encrypted like the
phone's. One relayed detector at a time, one hop. A detector that isn't in the fleet is left alone for 5 minutes.
Bluetooth reaches about 30-100 m per hop. Untested on hardware.

## Logging while the phone is away (fw 2.32, owner)

- **Every board keeps a catch-up log.** With a microSD card it's on the card as before; with none (the Heltec V4 and
  the other card-less boards) it's in the board's own flash. On the V4 that's its 9 MB file area; on boards with a small
  file area, about 90 KB. The phone reads it back on reconnect (LOG) and the log is cleared, as before.
- **Everything is kept while the phone is away:** detections, events, GPS positions, known trackers and camp watch's
  nearby reports (these stop at 80 % of the space so alerts always have room).
- **It never gets in the firmware's way (owner: "I don't want the logs to interfere with the operating system at
  all"):** the log lives only in the file area, never the firmware's two slots, its settings or the update area; it uses
  at most 70 % of that area (and never more than 1 MB); lines wait in memory and are written together at most every
  30 s (or 3 KB), so flash writes are rare and short; nothing is written during a firmware update; when it's full, new
  lines are dropped rather than taking more room.
- **Camp watch keeps running** when the phone disconnects (it used to stop). Arrivals light the detector and wake its
  screen, and go in the log. Auto watch's quiet mode ends with the phone.

## The Dash Detector name (fw 2.31)

Owner: the add-on is called the **Dash Detector** everywhere. It advertises "Dash Detector TD-1A2B" and its OLED start
screen says "Dash Detector". The app still finds boards that advertise the older name.

**LoRa listening on every LoRa board (owner).** Every supported board with a LoRa radio listens (never transmits):
Heltec V4 and V3, Heltec Wireless Tracker, T-Beam Supreme, T-Beam v1.2 (SX1262), T3-S3 (SX1262) and, new in 2.31, the
**LilyGO T-Deck Plus** (SX1262: CS 9, RST 17, BUSY 13, DIO1 45, from Meshtastic's t-deck map). Its radio shares the
screen's SPI bus, so it uses that bus between screen updates, as the microSD card does (Beta, not yet tried on a board).
SX1276 versions of the T-Beam and T3 aren't supported: that radio needs its own driver.

## Quiet camp reports (fw 2.30)

- `CAMP 1 <rssi> q`: the app's auto watch. Nearby devices are reported as with camp watch, but the detector raises no
  arrival events of its own (lights, new devices) and doesn't wake its screen for them. Older firmware ignores the `q`.
- The 5-minute screen-off clock starts when setup ends.

## Heltec V4 GPS and the Freenove S3 2.8" card (fw 2.29)

- **Heltec V4:** Heltec's optional GPS module (L76K, from the V4 expansion kit, 9600 baud) on the 8-pin GNSS socket:
  power 34 (low = on), reset 42 (held high), wake 40 (high), the ESP32 receives on 39 and sends on 38 (Meshtastic's V4
  map). Works like the GPS boards above. With nothing plugged in, nothing is heard and nothing changes.
- **Freenove ESP32-S3 2.8" (FNK0104):** its card slot is SDMMC, used 1-bit (CLK 38, CMD 40, D0 39, as in Freenove's own
  SD sketch), so the offline log and the permanent history work on it too.
- Boards with no card slot (Heltec V3, V4, Wireless Tracker, T-Beam v1.2, the plain dev boards) keep no offline log.

## More LoRa boards and their GPS (fw 2.28, Beta)

Five more boards, all with the SX1262 LoRa radio (listen only, as on the Heltec V4). Pins come from each maker's map as
Meshtastic's board files use them. None has been tried on hardware yet.

| Board | id | GPS | Screen | microSD |
|---|---|---|---|---|
| Heltec WiFi LoRa 32 V3 | heltec_v3 | no | 0.96" OLED status | no |
| Heltec Wireless Tracker V1.1 | heltec_tracker | UC6580, 115200 baud | not used yet (the app is the screen) | no |
| Heltec Wireless Tracker V2 (fw 2.33) | heltec_tracker_v2 | UC6580, 115200 baud | not used yet (the app is the screen) | no (log in flash) |
| LilyGO T-Beam Supreme | tbeam_supreme | L76K, 9600 baud | 1.3" SH1106 OLED status | yes (own SPI bus) |
| LilyGO T-Beam v1.2 (SX1262 version) | tbeam12 | u-blox, 9600 baud | 0.96" OLED status, if fitted | no |
| LilyGO T3-S3 (SX1262 version) | t3s3 | no | 0.96" OLED status | yes (own SPI bus) |

**LilyGO T-Embed CC1101 (fw 2.34, Beta, `tembed_cc1101`):** Bluetooth and Wi-Fi detection, camp watch and the catch-up log
on its microSD card. Its 1.9" screen isn't used yet (the app is the screen) and its CC1101 sub-GHz radio is held off
(it isn't a LoRa radio, so there's no LoRa listening). The encoder's press is the button.

- **Power chip (T-Beams):** their radio, GPS, screen and card run from an AXP2101 (or a v1.1's AXP192). At power-up only
  the rails each board needs are switched on at 3.3 V (`core/pmu.*`); the ESP32's own rail is never touched.
- **GPS:** with the phone linked, `TDD1,gps,<lat>,<lon>,<sats>` every 10 s (the app uses it when the phone has no fix).
  With no phone, the same line goes into the microSD log every minute or after 100 m, so finds logged while away are
  placed on the map when the phone collects the log. Boards without a card can't keep that log yet.
- **Not supported:** the SX1276 versions of the T-Beam and T3-S3 (listening stays off), the Heltec V4-R8 (different pins).

## What it detects, and where each signature comes from

| Kind | How | Source |
|---|---|---|
| AIRTAG | Manufacturer data, company 0x004C, type 0x12, length 0x19 (offline finding) | OpenHaystack research (SEEMOO, TU Darmstadt) |
| GOOGLE_TAG | Service data 0xFEAA, frame type 0x40/0x41 | Google Find Hub (FMDN) accessory spec; Nordic's FMDN sample |
| TRACKER | Service data 0xFCB2, network ID, near-owner bit | IETF draft "Detecting Unwanted Location Trackers" (Apple and Google) |
| SAMSUNG_TAG | Service UUID 0xFD5A / 0xFD69 | Bluetooth SIG 16-bit UUIDs for members (Samsung) |
| TILE | Service UUID 0xFEEC / 0xFEED | Bluetooth SIG 16-bit UUIDs for members (Tile) |
| DRONE | Service data 0xFFFA (Bluetooth); vendor element FA:0B:BC type 0x0D (Wi-Fi beacon) | ASTM F3411 Remote ID; SIG SDO UUID 0xFFFA |
| FLOCK | Wi-Fi or Bluetooth names containing "flock", or starting "Penguin" / "Pigvision" | Community research (flock-you documentation, DeFlock) |
| AXON | Address block 00:25:DF | IEEE OUI registry (Axon Enterprise) |

Flock has changed its cameras' radios several times; name matching catches older and misconfigured units only.

## More detections (fw 1.0)

| Kind / line | How | Source |
|---|---|---|
| GLASSES | Bluetooth company ID 0x0D53 (Luxottica: Ray-Ban Meta), 0x01AB / 0x058E (Meta; also Quest headsets), 0x03C2 (Snap Spectacles), or service 0xFD5F (Meta) | Bluetooth SIG assigned numbers; Nearby Glasses / Ban-Rays research |
| WIFI_ATTACK, detail "Flipper Zero" | Service UUID 0x3081-0x3083 or a name starting "Flipper " | Flipper's BLE advert, as Marauder's Flipper Sniff and Wall of Flippers read it |
| POLICE | Address blocks 00:1D:96 (WatchGuard Video), 00:23:BD (Digital Ally) | IEEE OUI registry |
| FLEET | Cradlepoint 00:30:44, 00:E0:1C; Sierra Wireless 00:A0:D5, 84:DB:2F, CC:93:4A, 50:13:9D (police cars, ambulances, buses, work trucks) | IEEE OUI registry |
| DRONE, detail "DJI DroneID" or the SSID | Beacon vendor element OUI 26:37:12 (DJI "Enhanced Wi-Fi" DroneID), or DJI's address blocks 60:60:1F, 34:D2:62, 48:1C:B9, E4:7A:2C, 04:A8:5A, 0C:9A:E6, 58:B8:58, 8C:58:23 | Department 13 / NDSS'23 DroneID research; IEEE OUI registry |
| CAMERA, detail = the SSID | Spy-camera setup networks: names starting V380, HDWiFiCam, LookCam, HDLiveCam, WiFiCam, IPCAM, CloudCam, MiniCam, Mini Cam, SpyCam, HIDVCam | Community-observed names (may miss renamed units) |
| ROGUE_AP | Evil twin: a network name first seen secured, now open from another address ("open copy: name"). KARMA: one address answering probe responses for 4+ names in a minute | 802.11 beacon / probe response capability bit |
| `TDD1,blespam,<n>,<rssi>` (BLE_SPAM) | 20+ different addresses sending pairing popups (Apple 0x07/0x0F, Fast Pair 0xFE2C, Samsung 0x0075 42 09, Swift Pair 0x0006 03, HID 0x1812) at -70 dBm or stronger within 10 s; once a minute | Flipper BLE spam research (Wall of Flippers, Bluetooth-LE-Spam) |
| `TDD1,beaconflood,<n>,<ch>` (BEACON_FLOOD) | 15+ random-address beacons within 10 dB of each other in one quarter-second channel dwell; once a minute | Beacon spam from ESP32 attack firmware uses random addresses |
| `TDD1,quiet,1,<bt>,<bt avg>,<wifi>,<wifi avg>` / `TDD1,quiet,0` (QUIET) | Bluetooth adverts and Wi-Fi frames in a 5 s bucket both under a fifth of their slow average (after a minute's warm-up, only where both were busy); 0 when either is back over half | Possible 2.4 GHz jamming; the phone combines it with GPS and cell |
| `TDD1,arrival,<light drop %>,<devices>` (ARRIVAL) | Camp watch on, dark (the light sensor's average past the DIM threshold), a reading under half the average (headlights) within 30 s of a new device; once per 5 minutes | The CYD's light sensor plus the scans |

The groups on the screen: TRACKERS; DRONES; CAMERAS (cameras, spy cams, glasses); FLOCK / ALPR; POLICE (Axon, WatchGuard,
Digital Ally, fleet routers); ALERTS (attack tools, popup spam, beacon floods, rogue hotspots, radio quiet, arrivals,
skimmers). Tap a tile for what the group covers and its latest ones.

## Buttons

- **Cooler and lighter on power (fw 2.27):** the CPU runs at 160 MHz (was 240; Wi-Fi and Bluetooth need only 80).
  Screen boards turn the backlight off after 5 minutes with nothing new heard, and back on for a new find, an alert
  or a tap; turned off by hand with the button, the screen stays off.
- **Screen off and on (BOOT; PRG on the Heltec V4)** (fw 2.24, owner: the detector sits in the vehicle): on every
  board with a BOOT / PRG button, **hold 1 s** to turn the screen off, and hold 1 s again to turn it back on (on the
  Heltec V4 a press or something new heard also wakes it). The button no longer starts or cancels an emergency (fw
  2.17-2.23 did, with 3 s holds); an emergency the phone started still shows and is cancelled from the phone.
  **RESET / RST** (the other button) restarts the board: firmware can't read it.
- **A press at any other time**: on the **Heltec V4**, wakes the OLED, or goes to its next page: summary, recent
  finds, LoRa (mesh nodes, MeshCore, LoRaWAN, 900 MHz, FPV), this detector (ID, firmware, time up); back to the
  summary after 2 minutes. On a board with a main screen, turns the backlight off (detection, logging and the phone
  link keep going); press again or tap to wake it. An emergency question always turns the screen on.
- **No gauges** (fw 2.17, owner: detector only): the Dash page is gone from every screen board; Detect is the only
  tab (and the settings gear). `DASH`, `DASH2`-`DASH4` and `GLIST` from older apps are ignored.

## Commands from the phone

Written to characteristic 7e1a0003-..., or a line on USB: `CAMP 1 <rssi>` / `CAMP 0` (camp watch: report every device
at that strength or stronger as NEARBY, detail `<P|R>/<company>/<name>`; fw 2.15: Wi-Fi probe requests too, detail
`<P|R>/w/<8 hex>`, the hex an FNV-1a hash of the network name asked for, empty for a broadcast probe, at most 2 a
second), and `SOS SENT` / `SOS FAIL <why>` /
`SOS CANCELLED` / `SOS 0` (the phone's answer to the emergency button), and `HUB 1` / `HUB 0` (sensor hub). The
detector sends `TDD1,sos,on|off`.

**Which board is this (fw 2.19, for the web flasher's "Find my board"):** over USB only, `BOARD?` answers
`TDD1,board,<board id>,<firmware version>` (the ids in `tools/boards.json`, e.g. `TDD1,board,heltec_v4,2.19`), and the
same line is printed once at start, after `TDD1,hello`. It says nothing else about the detector (no pairing key, no
finds), and Bluetooth ignores `BOARD?`.

## Screen title (fw 2.23)

The OLED status screen's top line reads "Dash Detector v2.23" (was "Trail Dash v..."), so the detector names itself
on its own screen; the phone app is still Trail Dash.

## Tilt from the detector (fw 2.22, Beta)

An optional I2C accelerometer (MPU-6050 / 6500 / 9250 or ICM-42688, address 0x68 or 0x69; fw 2.54 adds the DA217 at 0x26 / 0x27, built into the Heltec V4 touch kit) makes the detector the
truck's tilt sensor, so pitch and roll stay right when the phone is picked up. Wiring: 2.8" CYD on the CN1 connector
(SDA 27, SCL 22, 3.3 V, GND); Heltec V4 on the OLED's bus (SDA 17, SCL 18). While a phone is linked it sends
`TDD1,grav,<x>,<y>,<z>` (thousandths of a g) 5 times a second; in the app turn on Settings > Dash Detector >
Tilt from the detector, mount the detector firmly, and Set level again. No accelerometer: nothing is sent (it looks
again every 30 s).

## Screen words in line with the app (fw 2.21)

The touch screens use the app's names: each kind by the app's label ("Wi-Fi camera", "Flock-type camera",
"Possible card skimmer"), a tag's "separated" shown as "owner not nearby" (and "owner nearby" where the signal says
so), your own known tags as "My Teal Otter", "Mark known" / "Marked known: no alerts", the group pages with the app's
"What it detects" wording, and "Connected" / "Not connected" for the phone. The Heltec V4's small screen keeps the
short names.

## Screen, microSD and the light sensor (v2.1.48)

- **Pages** (fw 1.1): two tabs, **Detect** and **Dash** (the Radio scan page was removed; `WF`, `WFB` and `WFT`
  lines from older apps are ignored). Tap the tab bar, or swipe left or right, to change tab.
- **Gestures** (fw 1.1): a touch is decided when the finger lifts: a short move is a tap (on what's under it), a long
  one is a swipe. Swipe right on a details, group, Settings or Known page to go back. Swipe up or down on Detect to
  page through Recent, and on Dash to change preset.
- **Dash presets** (fw 1.1): **Overview** (the phone's full Dash), **Engine** (its four readings as big gauges),
  **Trail** (pitch and roll large, with speed and fuel), **My gauges** (up to four picked in Trail Dash, `DASH4`).
  Swipe up or down, or tap the Dash tab again, for the next one; its name shows for 1.5 s and the choice is kept.
  New picks from the phone switch to My gauges.
- **Known trackers in Recent** (fw 1.1): a tracker marked Known still shows in Recent (updated in place, it doesn't
  jump to the top) with a ring-and-check mark and a green KNOWN chip, and KNOWN beside its name on its page. It still
  adds nothing to the counts and doesn't flash the light.
- **Many boards, phase 3** (fw 2.5, owner: find the 3 held-back pinouts; start phase 3, 480×320 + S3 boards). New
  Beta profiles: `PHANTOM24` (Sunton ESP32-2432S024R: ILI9341, backlight 27, XPT2046 on the screen's bus), `AWOK24`
  (Marauder v6.1 wiring: ILI9341 on VSPI, CS 17, DC 16, RST 5, backlight 32, touch CS 21, microSD CS 14, all one bus),
  `FNK0103` (Freenove 3.2" FNK0103L: ST7789 IPS, backlight 27, XPT2046 on the screen's bus, RGB LED 22/16/17),
  `CYD35R` / `CYD35C` (Sunton ESP32-3248S035: ST7796 480×320, XPT2046 or GT911), `FNK0104` (Freenove ESP32-S3 2.8":
  ILI9341, FT6336) and `TDECKPLUS` (LilyGO T-Deck Plus: ST7789, GT911, GPIO 10 powers the screen, backlight on/off
  only, microSD and LoRa share the screen's bus). Panels that aren't 240×320 draw into a 320×240 canvas (`tft`) that is
  pushed to the panel (`lcd`) scaled to fill after each draw: 16-bit in PSRAM on S3 boards, 8-bit (77 KB, made before
  Wi-Fi and Bluetooth) on the 3.5" CYD; the Dash redraws at most every 200 ms there. XPT2046 on a shared bus goes
  through LovyanGFX (raw 0-4095) with the same three-target calibration. Not built yet: Freenove S3 3.5" FNK0104N
  (its QSPI ST77922 panel has no LovyanGFX driver), CrowPanel 7" (RGB panel, a later phase), ESP32-C5 screen boards.
- **Heltec V4 detector, phase 1** (fw 2.6, owner: keep the OBDLink CX for OBD2; two Heltec V4s do detection and
  Meshtastic). New Beta profile `HELTEC_V4` (Heltec WiFi LoRa 32 V4, ESP32-S3R2): no main screen; a status page on
  the 0.96" SSD1306 OLED (I2C SDA 17, SCL 18, RST 21, address 0x3C, powered by Vext on GPIO 36, LOW = on): phone
  link, devices seen, alerts, the last detection and how long ago, once a second. If the OLED doesn't answer the
  firmware runs without it. The SX1262 is held off the bus (NSS 8 high) and never transmits. The white LED on 35 is
  lit HIGH and flashes for every kind of detection (`TD_LED_ON` / `TD_LED_OFF` per board; the CYDs are unchanged).
  GPIO 4 and 33 are kept for the Meshtastic UART (phase 2). Built with native USB serial (`CDCOnBoot=cdc`), 16 MB
  flash and the 2 MB PSRAM. Flashing: if the 5V pin is wired to the Meshtastic board, never plug USB into both.
- **Heltec V4 + Meshtastic, phase 2** (fw 2.7, owner: two V4s, the detector plus a stock Meshtastic node, wired).
  The detector talks to the node over UART1 using Meshtastic's own client API (the Serial module in PROTO mode), with
  its own small encoder (`src/v4/meshproto.*`, no Meshtastic library). Wiring, V4 #1 (detector) to V4 #2 (Meshtastic):
  5V to 5V, GND to GND, GPIO 4 (TX) to GPIO 33, GPIO 33 (RX) to GPIO 4; power one board by USB only (never both while
  5V is jumpered). On V4 #2, in the Meshtastic app: Module config > Serial: enabled, mode PROTO, RX 33, TX 4, baud
  115200. Make your private group channel the PRIMARY channel (index 0): Meshtastic sends the node's position on the
  primary channel, so the truck's location stays off the public one. Also on V4 #2: give that channel a position
  precision other than off (or the node never sends a position), set Position > GPS mode to Not present / Disabled
  with Fixed position off (so the phone's position is used; with the case's GPS module and fw 2.11, set it to Enabled instead), and don't keep the Meshtastic phone app connected to it
  over Bluetooth while the detector is linked (the node shares one queue between its clients, so messages could go to
  the app instead of the detector). The detector:
  - passes every received text message to the phone (`TDD1,mesh,msg,...`) and keeps the last 50 (`MESHLOG?` replays);
  - sends the phone's messages and replies (`MSG <id> <channel|!node> <text>`, status `TDD1,mesh,sent,<id>,queued|ok|acked|fail`);
  - forwards the phone's GPS as the node's position (`MESHPOS lat,lon,alt,unix`, altitude in metres, decimals allowed; at most every 30 s unless moved 50 m);
  - can post automatic alerts to the alert channel (`MESHCFG on,tracker,attack,police,channel`, saved on the board,
    OFF until turned on): trackers following for 20+ min, Wi-Fi attacks and jamming, police gear; each device at most
    once per 15 min, at most 4 posts per 10 min; never cameras or Flock; only while the mesh is linked. Each post is echoed as
    `TDD1,mesh,alert,...`. A tracker counts from when it was first heard even if the Recent list pushed it out and back
    (heard again within 15 min). `MESHLOG?` replays 6 lines a loop pass.
  The OLED's last row shows the mesh ("Mesh: linked 7 nodes", "Mesh: offline", "Mesh: 7 nodes, 2 new"). On boards
  without a main screen the BOOT / PRG emergency question shows on the OLED and the LED blinks fast while it's open.
- **Many boards, phase 2** (fw 2.4, owner: phase 2 adds the other 320×240 boards and the no-screen builds). New
  profiles, all **Beta** until someone runs one: `CYD28_ST7789` (the 2.8" CYD's 2-USB batch, ST7789 + resistive),
  `JC2432W328C` (Guition 2.8", ST7789 + CST820 capacitive), `CYD32C` (Sunton ESP32-2432S032C 3.2", ST7789 + GT911
  capacitive), and no-screen builds for any ESP32 / ESP32-S3 / ESP32-C3 / ESP32-C5 (`HEADLESS_*`: scanning, the phone
  link and history run as before; BOOT is the SOS button; the app is the screen). Capacitive panels go through
  LovyanGFX's touch drivers and use the same three-target calibration (raw panel pixels), so a turned or mirrored
  panel still maps right. Pins a board doesn't have (LED, light sensor, backlight, microSD) are `-1` and left alone;
  with no light sensor, Dim is Off/On only and there are no headlight arrivals. The ESP32-C5 also hops the common
  5 GHz channels between the 2.4 GHz ones; that makes one full sweep about 56% longer (39 hops instead of 25), so
  each 2.4 GHz channel comes round a little less often (fw 2.7 note, Gemini). CYD draw logs identical to fw 2.3 except the version; `sim/board_test.cpp`
  builds every profile on the host with its own checks. Held back (pins not confirmed from two sources): Freenove
  FNK0103, AWOK 2.4" and RL Phantom 2.4".
- **Many boards + a web installer, phase 1** (fw 2.3, owner: a web flashing tool for a variety of ESP32 boards).
  Graphics moved from TFT_eSPI to **LovyanGFX**; `src/boards.h` holds one profile per board, picked by
  `-DTD_BOARD_<NAME>` (default the CYD 2.8" ILI9341); `src/gfx.h` gives the UI its drawing target plus three
  helpers for the calls that differ (`textW`, `arcTE`, the TD_* colours). 320×240 boards without PSRAM draw straight
  to the panel (a full off-screen copy doesn't fit next to Wi-Fi and Bluetooth); other sizes will draw a 320×240
  canvas pushed scaled (later phases). Settings shows the board name. On the CYD every screen draws exactly as fw 2.2
  (render harness op logs identical). `tools/boards.json` lists all boards (status tested / beta / planned);
  `tools/build_all.ps1` (Windows) or `tools/build_all.sh` compiles every built board with arduino-cli and writes
  `web/firmware/<id>.bin` (merged, offset 0), `web/manifest/<id>.json` and `web/boards.json`; `web/index.html` is the
  installer (ESP Web Tools; Chrome/Edge on a computer). Publish `web/` on GitHub Pages: see `web/README.md`.
  Design: `docs/superpowers/specs/2026-11-27-multi-board-and-web-flasher-design.md`.
- **One 4-gauge Dash, picked on the board** (fw 2.2, owner: simplify the Dash to one page of 4 gauges, selectable on
  the device, readings from the app). The Overview/Engine/Trail/My gauges presets are gone. Tap a gauge for its
  picker: None, then every gauge the app can read, six a page (swipe up/down), the current one marked; tap one to
  pick it. Picks are kept on the board and sent to the phone. Until the owner picks on the board, the app's own picks
  show; the first pick on the board keeps the other three as they were. Link (see the design in
  `docs/superpowers/specs/2026-11-27-detector-four-gauge-dash-design.md`): app -> board
  `GLIST <part>/<parts> <id>,<label>,<unit>|...` (up to 64; ids A-Z a-z 0-9 . _, 15 max); board -> app
  `TDD1,picks,<id1>,<id2>,<id3>,<id4>` (on connect and on change) and `TDD1,glist?` (no list yet); app -> board
  `DASH4 4|...` in slot order with the list's labels. DASH2/DASH3 are no longer shown. Rules in `src/core/gauges.*`,
  tested in `test_host/test_gauges.cpp`; picker checks in the render harness.
- **No more blinking every few seconds** (fw 2.1, owner: "still a screen flicker every 3-5 seconds"): parts of the
  screen were blanked and then drawn again, and the blank showed as a blink.
  - Detect: a repeat sighting (count or signal changed) wiped and repainted its whole Recent row; now only the
    second line and the bars are drawn over the old ones (with text padding, one pass). The 3 s age tick blanked
    the age column first; now it draws over it. A chip whose count changes redraws just the number.
  - Dash: every detection asked for a redraw, and every phone update repainted every gauge. Detections now redraw
    only the Detect page, and each gauge remembers what it showed and repaints only when its reading changes
    (a gauge whose reading changes still repaints itself).
  - Harness checks: a repeat sighting, the age tick, an unchanged Dash on three presets, one changed reading, and a
    detection while on the Dash.
- **Review and link tuning** (fw 2.0, owner: debug and review; optimize the connection to the app and the refresh
  timing):
  - Phone commands are queued by the Bluetooth task and run by the main loop. They ran on the Bluetooth task, so
    the Dash could draw half-updated numbers, LOG opened the microSD card while the loop was writing it (the SD
    library isn't safe for that), and saving the preset held up the link.
  - Commands up to 512 bytes (was 200, which cut long DASH3 lines); a trailing newline is ignored.
  - Redraws: the Dash at most every 100 ms, other pages every 250 ms (was 500 ms for everything).
  - After connecting, the board asks for a 15-30 ms connection interval and a 4 s supervision timeout; MTU 247.
  - Advertising is fast (30-60 ms) for 30 s after power-up or a disconnect, then 200-300 ms: the phone finds the
    board again sooner without slowing scanning for long.
  - A 37-39 byte Wi-Fi beacon made the Wi-Fi callback read past the frame and hand the classifier a negative
    (huge) length: one short beacon could crash the board. Fixed; tested under AddressSanitizer.
  - "SOS FAIL" with no reason read past the end of the command. Learn's results are copied under its lock.
  - `sim/`: the host render harness, the regression checks, a short-beacon test and a fuzzer (Bluetooth adverts,
    Wi-Fi frames, phone commands) for AddressSanitizer/UBSan builds; see `sim/run.sh`.
- **No ages over other pages** (fw 1.9, owner photo: "56s", "6s", "2m" on the Settings page): the Recent list's
  ages tick every 3 s, and that ticker only checked that the Detect tab was selected, so it also drew over Settings,
  a details page, Known and Learn (which cover the Detect page). It now runs only while the Detect page itself is
  showing. Regression test in the render harness for all four pages.
- **Permanent history on the microSD card** (fw 1.8, owner: keep everything on the card): besides the offline
  buffer `/tdd.log` (still collected and cleared by the phone), every detection is kept in `/history/YYYY-MM-DD.csv`
  (UTC date; `/history/boot-<n>.csv` until the phone has sent the time), phone linked or not, known devices
  included (as `TDD1,known`), plus detection events (arrival, floods, BLE spam, deauth, quiet start, SOS). A
  device's repeat sightings are kept at most once a minute; sensor adverts (`TDD1,sen`) and camp watch's NEARBY
  devices are not kept. Line: `<unix or 0>,<boot>,<uptime s>,<line>`. Lines wait in RAM and are written every
  10 s or 25 lines (a power cut can lose up to 10 s). Below 5 % free space the oldest file goes (boot files
  first). Settings shows the days and size. Rules in `src/core/history.*`, tested in `test_host/test_history.cpp`.
- **Back clears the screen** (fw 1.7, owner: "seems buggy", photo of the Detect page drawn over a tag's page): going
  Back from a details, group or Settings page now repaints the whole screen. The Detect page is drawn in place
  (fw 1.1 flicker fix) and only knew about its own last draw, so after Back it redrew only what had changed and the
  old page stayed underneath. `draw()` now notes which screen it drew last; any change repaints fully.
- **Tag nicknames** (fw 1.6, owner: tell many Apple or Google tags apart): each tracker gets a short nickname from
  its address, the same every time that address is heard; since fw 2.18 (owner: easy to tell apart at a glance) a
  colour and an animal ("AirTag Teal Otter", "Google tag Purple Newt", 1,024 names; was a word and a digit),
  in Recent, the group page, its own page, Known and Learn. (A tag that changes its address, as AirTags do near
  their owner, gets a new nickname with it.) Other kinds keep their plain names.
- **Simpler Detect page** (fw 1.4, owner: less cluttered, easier to read): one row of six group chips (icon and
  count, labelled under it since fw 1.5: TRACKERS, DRONES, CAMERAS, ALPR, POLICE, ALERTS; tinted while one in that group was heard in the last minute; tap for the group), then three large rows:
  the group's icon in a soft circle, the name, and one plain line under it (its detail and "heard N times", or
  "known, only logged" in green), with the age and signal on the right. Page dots under the list; swipe up or down
  (or tap the dots) for the next three. Empty: a radar mark and "Listening...".
- **Known devices and Learn my devices** (fw 1.3): any device with an address can be marked known (not only
  trackers); the list holds 48 (an older list of 12 is kept). Settings > **Learn my devices** listens for 2, 5, 10
  or 30 minutes and collects every device heard at -75 dBm or stronger: anything it detects, plus your other gear
  with a fixed address (a public or static Bluetooth address; phones' changing addresses aren't kept). Save now ends
  it early, Cancel drops what it heard; at the end everything is added to Known (as many as fit) and only logged
  from then on (`TDD1,known,...`, every 5 min at most, no count, light or alert). Known gear doesn't set off camp
  watch arrivals either.
- **Detect page look** (fw 1.2): a radar mark in the header; each group tile has a line icon (tag, drone, camera,
  plate, shield, warning), its label in the group colour, the count large, an accent bar while any were heard and a
  glowing dot for one in the last minute; Recent is one card with hairline-split rows, each with its group's icon,
  and a count beside RECENT; the empty state has a radar mark.
- **No full-screen repaints** (fw 1.1): the Detect page clears the screen only when it opens; after that only the
  tiles, rows, header and chip that changed are redrawn, so a new detection no longer wipes down the screen.
- **Auto-dim**: the CYD's light sensor (GPIO34; 0 bright, higher darker, smoothed) dims the backlight (GPIO21, PWM)
  past a threshold, with a gap before it brightens again. The phone shows the live reading and sets the threshold
  ("Dark now: set"). Pins from the CYD project's PINS.md and examples (witnessmenow/ESP32-Cheap-Yellow-Display).
- **microSD log** (VSPI: CS 5, SCK 18, MISO 19, MOSI 23): with no phone connected (no Bluetooth link and no USB
  command in 15 s), detections are appended to /tdd.log with the phone's last clock (TIME) or the power-up number and
  uptime; up to 1 MB. At each connect the phone asks (LOG); the detector sends them and clears the file.

## More detections (v2.1.48)

- **CAMERA**: a Wi-Fi device sending data (or a beacon / probe) from an address block registered to a camera maker:
  Hikvision, Dahua, EZVIZ, Uniview, Amcrest, Lorex, Swann, Reolink, Axis, Arlo, Ring, Wyze, Blink (176 prefixes,
  src/core/camera_oui.h, generated from the IEEE registry as carried in Wireshark's manuf data). Random (locally
  administered) addresses are skipped. Data frames are now captured too, for cameras on someone else's network.
- **Wi-Fi attack**: 10+ deauthentication / disassociation frames in one quarter-second channel dwell (attack tools
  send hundreds a second) -> `TDD1,deauth,<count>,<channel>`, at most once a minute.
- **Card skimmers** are checked by the phone, not the detector: skimmer modules (HC-05/06, RN-41/42) are Bluetooth
  Classic, which this firmware's Bluetooth Low Energy stack can't hear.

## LoRa listening (fw 2.16, Heltec V4, tested)

The V4's SX1262 radio only listens: the driver has no transmit command and keeps the front end on its receive
path (V4.2's GC1109 and, from fw 2.17, V4.3's KCT8103L; one image runs on both). Only the default LongFast
channel is read; other Meshtastic channels show as private nodes. One receiver, round and round (about 70 s): Meshtastic LongFast (US 906.875 MHz, SF11, 250 kHz, sync 0x2B) for
20 s; a band sweep; MeshCore (US 910.525 MHz, SF7, 62.5 kHz, sync 0x12) for 8 s; a sweep; the LoRaWAN uplink channels
(sub-band 2, 903.9-905.3 MHz, SF7-SF10, 125 kHz) 1.2 s each, with a sweep halfway and at the end. A sweep reads the
signal level on 26 channels (902.5-927.5 MHz, 40 ms each).

- `MESH_NODE`: a Meshtastic packet on the default LongFast key, detail `<name>|<lat>|<lon>` (its own shared position,
  blank when none; `!<node> priv` on a private channel). Address `02:4D:<node>`. The wired board's own node is skipped.
- `MESHCORE`: a MeshCore advert (signed, not encrypted), detail `<name>|<lat>|<lon>`. Address `02:43:<first 4 key bytes>`.
- `LORA_TAG`: a LoRaWAN uplink by its in-the-clear DevAddr (`LoRaWAN 26011FAB`), address `02:4C:<addr>`. A tracker only
  if it follows you (the app decides, as for any tag).
- `TDD1,jam900,1,<median dBm>` / `TDD1,jam900,0`: the band's median level over -90 dBm on 3 sweeps in a row.
- `TDD1,fpv,1,<channels>,<peak dBm>` / `TDD1,fpv,0`: 4 or more channels over -80 dBm on 2 sweeps in a row (a hopping
  ExpressLRS / Crossfire-type link close by), not while the band reads as jammed. Best effort: other 900 MHz hopping gear
  can look the same.

Tested on the host (`test_host/test_lora.cpp`: AES vectors, mesh, MeshCore, LoRaWAN, jamming and FPV rules); needs a
real-board test. Tire sensors can't be heard: US ones send on 315 MHz, outside the V4's radio and antenna.

## Camp watch over Wi-Fi (fw 2.15)

- **Phones heard by their Wi-Fi too.** With camp watch on, a Wi-Fi probe request (a phone looking for a network it knows, which most Android phones keep doing with no service) at the camp watch strength or stronger is reported as NEARBY with detail `<P|R>/w/<hash>`. The network name a stranger's phone asks for is hashed on the board and never sent or logged. Probes come in bursts on a new random address each time, so they're limited to 2 a second; Trail Dash (2.3.11+) works out which are new: a phone asking for a network name not heard while camp watch settled in, or phone Wi-Fi searches starting up after 3 quiet minutes.

## For the V4 case (fw 2.10)

- **Position from the Meshtastic board's GPS, automatically (fw 2.11).** With the case's L76K module on V4 #2, set Position > GPS mode to **Enabled** there (Fixed position off), and give the private primary channel full position precision. The node copies each of its own position broadcasts to the detector; a GPS fix is marked `LOC_INTERNAL`, so the detector uses only those (its own pushes are now sent as `LOC_EXTERNAL`, and a fixed position is `LOC_MANUAL`). `MESHGPS auto` (the new default) uses the board's fix while it's under 20 minutes old and, when the phone has sent a position in the last 2 minutes, within 500 m of it (a board that loses lock keeps re-sending its cached fix); otherwise the phone's. `MESHGPS phone` / `MESHGPS node` force one. The reply is now `TDD1,mesh,gps,<auto|phone|node>,<source in use: phone|node>`, sent again whenever the source in use changes, and each new board fix is passed on as `TDD1,mesh,fix,<lat>,<lon>,<alt m>`. Alerts' "@ lat,lon" come from the source in use. The phone keeps sending `MESHPOS`; it's forwarded to the mesh only while the phone is the source in use. Trail Dash 2.2.89 or newer shows all of this.
- **Where the node's position comes from.** (fw 2.10) `MESHGPS phone` (the default in fw 2.7–2.10): the detector forwards the phone's position (`MESHPOS`) to the Meshtastic board. `MESHGPS node`: the Meshtastic board uses its own GPS (the case's L76K module) and the detector stops forwarding, so two sources don't fight. `MESHGPS?` asks. Every form answers `TDD1,mesh,gps,<phone|node>`, also sent after the phone connects. Saved on the board. Automatic alerts still use the phone's position for their "@ lat,lon".
- **OLED screen saver.** The OLED sits behind a case window and runs all day in the truck, so it turns off after 10 minutes with nothing new and comes back on for a new detection, a new mesh message, the phone connecting, or SOS (an SOS is never hidden). It stays off 10 minutes after power-up if nothing happens.

## Mesh link check (fw 2.9)

When the Meshtastic board isn't linked, the OLED's last row says what to check on the 4 wires:

| OLED | Meaning | Check |
|---|---|---|
| Mesh: connecting | The first 10 s after power-up or a dropped link | Wait |
| Mesh: no data (wires) | Not one byte has come back | TX and RX crossed (detector 4 to node 33, node 4 to detector 33), ground wired, the node powered, Serial module enabled |
| Mesh: check mode/baud | Bytes arrive but no Meshtastic frames | Serial module mode PROTO, baud 115200 |
| Mesh: no config yet | Frames arrive but the handshake never finishes | Reboot the node; Meshtastic 2.7.20 or newer |
| Mesh: offline | Linked before, now down | As above |

The app can ask with `MESHDIAG?`; the reply is
`TDD1,mesh,diag,<linked|connecting|no-data|bad-data|no-config>,<bytes in>,<good frames>,<bad frames>,<frames out>,<s since the last byte, -1 never>`.
Counts start again when the link drops.

## More detections (fw 2.8)

| Kind | What it catches | Signature | Source |
|---|---|---|---|
| `VEHICLE` "Tesla <16 hex>" | A Tesla nearby | Its phone-key Bluetooth name, `S` + 16 hex + `C`/`D`/`P`/`R`. The 16 hex come from the VIN, so the same car always shows the same ID | trifinite / TEMPA research |
| `VEHICLE` (the SSID) | A GM car with its hotspot on | The default hotspot names `myChevrolet`, `myGMC`, `myCadillac`, `myBuick` | GM service bulletin 18-NA-283 |
| `WIFI_ATTACK` "Multi-name AP" | A WiFi Pineapple's SSID pool, or another KARMA tool | One access point beaconing 3+ different network names within 30 s (reported once per 10 min) | PineScan's MultiSSID rule |
| `WIFI_ATTACK` "WiFi Pineapple" | WiFi Pineapple MK7 | Address prefix 00:13:37 | the MK7's radio maker prefix |

The detector logs vehicles quietly, with no alert and no tile. The phone decides whether a car is following you: the same ID, seen over a long time and distance.

**Not included:** Classic Bluetooth card skimmers (HC-05/HC-06 over Classic SPP). The detector uses the NimBLE Bluetooth stack, which can only scan Bluetooth LE, and swapping stacks would put the phone link at risk. Bluetooth LE skimmer names are still caught as before. Some sources say most pump skimmers use Classic modules, so treat a "no skimmer" result as incomplete.

## Connecting

The screen shows the detector's ID (`TD-1A2B`, from its Bluetooth address); it advertises as
"Dash Detector TD-1A2B" ("Trail Dash Detector TD-1A2B" on fw 2.13-2.30). Trail Dash's Detector page looks for it by itself and offers "Found TD-1A2B: Connect".

**One phone per detector (fw 2.18, owner; app v2.3.32+).** Only one phone can be connected at a time (a second
connection is dropped straight away), and the detector belongs to one phone:
- **Encrypted link (fw 2.26, owner):** the detector asks every phone to encrypt (Bluetooth LE Secure Connections,
  bonded, Just Works: Android may ask "Pair?" once). Nothing is sent and no command or update is taken until the
  link is encrypted; a phone that doesn't encrypt within 30 s is dropped and counts as a failed try. Clearing the
  pairing (Forget or the 10 s button hold) also deletes the detector's bonds.
- The first Trail Dash to connect claims it. **fw 2.26: by ECDH, the key is never sent:** the app sends
  `CLAIMX <130 hex>` (a fresh P-256 public key), the detector answers `TDD1,auth,claimx,<130 hex>` (its own), and both
  take the key as the first 16 bytes of SHA-256("TDD claim v1" || shared x || the connection's nonce). The detector
  keeps it in flash (`tdd/owner`). (fw 2.18-2.25's `CLAIM <32 hex key>` sent it in the open and is now refused.)
- Every connection after that gets a fresh challenge, `TDD1,auth,<32 hex nonce>,1`. The phone answers
  `AUTH <32 hex>` = AES-128(key, nonce), so the key never crosses the air again and an old answer can't be replayed.
  One try per connection, checked in constant time. Until it's answered (6 s at most, fw 2.25) the detector sends nothing but
  the challenge and takes no commands; a wrong answer gets `TDD1,auth,denied` and the link is dropped. A phone that
  fails twice (wrong answer or no answer) is turned away for a minute (fw 2.25).
- **Forget** in the app sends `UNCLAIM` (only the owner can) so another phone can claim it.
- **A lost or replaced phone:** hold the button (PRG / BOOT) **5 s within 1 minute of power-up** (fw 2.69; was 10 s within 2 minutes); the screen says
  "Phone pairing cleared" and the next Trail Dash to connect claims it.
- An unclaimed detector (fresh, or cleared) serves whoever connects, as before; a USB cable is trusted (it needs the
  board in hand). Code: `src/core/owner.*`, host tests `test_host/test_owner.cpp`.

## Updates from the phone (fw 2.20, app v2.3.36, Beta)

Trail Dash's Detector page > **Firmware** installs firmware that **comes inside the app** (app v2.3.37+): the app
build packs every supported board (app v2.3.43+): what `tools/build_all` wrote to `web/` first (signed images, so
those boards also take Bluetooth updates), then any other board fetched at build time from the live web flasher
(cable install only until its published manifest carries a signed `ota` image). Gradle `-PdetectorFwBoards=a,b` limits
the boards, `-PdetectorFwDir=<folder>` uses another build folder. From app v2.3.44 the PC builder's finished builds
(TrailDashNightly `status\full.txt` / `status\v4.txt`, OK only) are packed automatically, newest version first. Nothing is downloaded; every file is still checked against the size and SHA-256 in its
manifest first.
- **By USB cable:** any board the web flasher supports. The app asks the board which it is (`BOARD?`, fw 2.19+) or
  you pick it; it reads the chip from the board's ROM and refuses a mismatch, then writes the same merged image the web
  flasher does (ESP32 ROM bootloader, offset 0; `EspRom.kt`). A board that won't start its installer: hold BOOT while
  plugging it in.
- **By Bluetooth:** the paired phone only (`OTA` commands are refused otherwise). `OTA BEGIN <size> <sha256>
  <signature> <version>` (fw 2.26+: the signature, `vsig` in the manifest, covers SHA-256(sha256 || "TDDv" || version),
  and a version older than the running one is refused with `older`; fw 2.20-2.25 take the plain `sig` with no
  version). The detector checks the **ECDSA P-256 signature** against the public key built into it before
  writing anything, then takes `[offset][data]` chunks on characteristic `7e1a0004-…` and checks the SHA-256 at
  `OTA END`. Replies `TDD1,ota,ready|<bytes>|done|error,<why>`. A failed or cut-off update leaves the old firmware
  running (ESP32 A/B app slots). `TDD1,board,<id>,<fw>,<1 if it takes Bluetooth updates>` follows `auth ok`.
- **The signing key** lives only on the build PC: `build_all.ps1` makes a non-exportable Windows key named
  `TrailDashOtaSigning` (CNG) the first time; `build_all.sh` keeps a PEM in `~/.config/trail-dash/ota-signing.pem`
  (or `$TRAIL_DASH_OTA_KEY`). Its public key goes into each build as `otakey.h`; each manifest gets `ota.sig`. A
  build without `otakey.h` (the Arduino sketch, PlatformIO) refuses every Bluetooth update. **If the key is lost**,
  install each board once by cable with a build from the new key.
- **Flash layout:** Bluetooth updates need two app slots (`min_spiffs`; Heltec V4 `app3M_fat9M_16MB`). Boards
  installed before fw 2.20 need one cable install first.
Code: `src/core/ota.*`, `otasig.*`, `sha256.*`; host tests `test_host/test_ota.cpp` (22, OpenSSL stands in for mbedtls).

## Line sent to the phone

`TDD1,<new|seen>,<KIND>,<aa:bb:cc:dd:ee:ff>,<rssi>,<channel>,<detail>` (detail: "separated" for a tracker away
from its owner, and/or the matched name). "seen" repeats a device at most every 15 s while it's heard.

Raw lines the phone decodes (shared core `RemoteId.kt`, `BleSensors.kt`):

- `TDD1,rid,<mac>,<rssi>,<channel>,<hex>`: Remote ID, at most once a second per drone. From Bluetooth service data
  0xFFFA (after app code 0x0D and the counter), a Wi-Fi beacon's vendor element FA:0B:BC type 0x0D, or a Wi-Fi NAN
  service discovery frame (to 51:6F:9A:01:00:00, service ID 88:69:19:9D:92:09). Layouts: opendroneid-core-c
  (Apache 2.0). NAN frames are on channel 6; the hop covers it a quarter second at a time.
- `TDD1,sen,<mac>,<rssi>,0,<advert hex>`: with the hub on, RuuviTag (0x0499), Govee (0xEC88, 0x8801, 0x0001, H5xxx /
  GVH5xxx names), Mopeka (0x0059) and BLE TPMS adverts, at most every 5 s per sensor.
