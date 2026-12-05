#include "lorarx.h"
#include "boards.h"
#include "core/rxduty.h"   // 0.0.4b

#if TD_HAS_LORA_RX && !defined(TD_HOST)
#include <Arduino.h>
#include <SPI.h>

#ifndef TD_LORA_TCXO
#define TD_LORA_TCXO 0x02   // fw 2.58: TCXO 1.8 V (the T-Beam 1W: 0x06, 3.0 V)
#endif
#ifndef TD_LORA_TX_DBM
#define TD_LORA_TX_DBM 20   // fw 2.58: the SX1262's own output (lower behind an external PA)
#endif

#if TD_LORA_ADDON   // fw 2.92: a module on pins the owner set in the app (saved on the board), not the board's own
namespace LoraRx { int8_t addonPins[7] = { -1, -1, -1, -1, -1, -1, -1 }; uint8_t addonTcxo = 0; }
#define TD_LORA_SCK  LoraRx::addonPins[0]
#define TD_LORA_MISO LoraRx::addonPins[1]
#define TD_LORA_MOSI LoraRx::addonPins[2]
#define TD_LORA_NSS  LoraRx::addonPins[3]
#define TD_LORA_RST  LoraRx::addonPins[4]
#define TD_LORA_BUSY LoraRx::addonPins[5]
#define TD_LORA_DIO1 LoraRx::addonPins[6]
#undef TD_LORA_TCXO
#define TD_LORA_TCXO (LoraRx::addonTcxo ? LoraRx::addonTcxo : 0x02)
#endif
namespace LoraRx {
namespace {
#ifdef TD_FAN_PIN
uint32_t fanUntil = 0;   // fw 2.58: when the T-Beam 1W's fan turns off again
#endif
#if TD_LORA_SHARED_BUS
SPIClass& spi = SPI;   // fw 2.31: the T-Deck Plus's radio shares the screen's bus (already begun for the SD card)
#else
SPIClass spi(HSPI);
#endif
const SPISettings SET(8000000, MSBFIRST, SPI_MODE0);
bool up = false;
uint32_t nMesh = 0, nWan = 0, nBad = 0, nMc = 0;

bool waitBusy(uint32_t ms = 50) { const uint32_t t = millis(); while (digitalRead(TD_LORA_BUSY)) { if (millis() - t > ms) return false; delay(0); } return true; }
void cmd(const uint8_t* b, size_t n, uint8_t* rx = nullptr, size_t rxn = 0) {
    waitBusy();
    spi.beginTransaction(SET); digitalWrite(TD_LORA_NSS, LOW);
    for (size_t i = 0; i < n; i++) spi.transfer(b[i]);
    for (size_t i = 0; i < rxn; i++) rx[i] = spi.transfer(0);
    digitalWrite(TD_LORA_NSS, HIGH); spi.endTransaction();
}
void c2(uint8_t op, uint8_t a) { uint8_t b[2] = {op, a}; cmd(b, 2); }
void writeReg(uint16_t addr, uint8_t v) { uint8_t b[4] = {0x0D, (uint8_t)(addr >> 8), (uint8_t)addr, v}; cmd(b, 4); }
uint8_t readReg(uint16_t addr) { uint8_t b[4] = {0x1D, (uint8_t)(addr >> 8), (uint8_t)addr, 0}; uint8_t r[1] = {0}; cmd(b, 4, r, 1); return r[0]; }

// a listening setting: frequency, spreading factor, bandwidth code (0x03 62.5, 0x04 125, 0x05 250, 0x06 500 kHz),
// sync word, preamble
struct Tune { uint32_t hz; uint8_t sf, bw; uint8_t sync; uint16_t pre; bool wan; uint8_t cr = 1; int8_t ldro = -1; };   // fw 2.81: coding rate 1..4 (4/5..4/8), LDRO forced on/off (-1: by SF and bandwidth)

// 0.0.4b (owner picked LoRa CAD for sentries): duty-cycled receive on Meshtastic (core/rxduty.h); everything else stays continuous
bool dutyWant = false; bool dutyNow = false; uint8_t dutyCmd[7] = {0x94, 0, 0, 0, 0, 0, 0};
void rxArm() { if (dutyNow) cmd(dutyCmd, 7); else { uint8_t rx[4] = {0x82, 0xFF, 0xFF, 0xFF}; cmd(rx, 4); } }
void tune(const Tune& t) {
    c2(0x80, 0x00);                                                  // standby (RC)
    const uint32_t f = (uint32_t)(((uint64_t)t.hz << 25) / 32000000ULL);
    uint8_t rf[5] = {0x86, (uint8_t)(f >> 24), (uint8_t)(f >> 16), (uint8_t)(f >> 8), (uint8_t)f}; cmd(rf, 5);
    const bool ldro = t.ldro >= 0 ? t.ldro == 1 : (t.sf >= 11 && t.bw == 0x04);   // symbols over 16 ms
    uint8_t mp[5] = {0x8B, t.sf, t.bw, t.cr, (uint8_t)(ldro ? 1 : 0)}; cmd(mp, 5);
    uint8_t pp[7] = {0x8C, (uint8_t)(t.pre >> 8), (uint8_t)t.pre, 0x00 /* explicit header */, 0xFF, 0x01 /* CRC on */, 0x00 /* IQ normal */};
    cmd(pp, 7);
    writeReg(0x0740, (uint8_t)((t.sync & 0xF0) | 0x04)); writeReg(0x0741, (uint8_t)(((t.sync & 0x0F) << 4) | 0x04));
    uint8_t ba[3] = {0x8F, 0x00, 0x00}; cmd(ba, 3);
    uint8_t clr[3] = {0x02, 0xFF, 0xFF}; cmd(clr, 3);
    dutyNow = false;
    if (dutyWant && !t.wan && t.sync == 0x2B) {   // Meshtastic only: windows that still catch a 16-symbol preamble
        uint32_t w = 0, sl = 0;
        if (RxDuty::windows(t.sf, RxDuty::bwHzOf(t.bw), 16, 8, w, sl)) {
            const uint32_t a = RxDuty::steps(w), b = RxDuty::steps(sl);
            dutyCmd[1] = (uint8_t)(a >> 16); dutyCmd[2] = (uint8_t)(a >> 8); dutyCmd[3] = (uint8_t)a;
            dutyCmd[4] = (uint8_t)(b >> 16); dutyCmd[5] = (uint8_t)(b >> 8); dutyCmd[6] = (uint8_t)b; dutyNow = true;
        }
    }
    rxArm();                                                          // receive: continuous, or duty-cycled (0.0.4b)
}

// fw 2.81 (owner picked "listen most of the time", built-in Meshtastic): Meshtastic for 34 s, then a band sweep (~1 s),
// MeshCore 2 s and three LoRaWAN steps (1.2 s each, rotating through all 32 over about 11 rounds): about 84% of the
// time on Meshtastic (was about 28%). Outside the 902-928 MHz regions it's Meshtastic only (the sweeps, US915 LoRaWAN
// and MeshCore's US frequency don't apply there).
Tune MESH = {906875000, 11, 0x05, 0x2B, 16, false};
bool usBand = true; int8_t txDbm = TD_LORA_TX_DBM; uint8_t img1 = 0xE1, img2 = 0xE9;
const Tune MCORE = {910525000, 7, 0x03, 0x12, 8, false};
Tune wanStep(int s) { return Tune{903900000u + (uint32_t)(s % 8) * 200000u, (uint8_t)(7 + s / 8), 0x04, 0x34, 8, true}; }
Tune sweepCh(int c) { return Tune{902500000u + (uint32_t)c * 1000000u, 7, 0x06, 0x12, 8, false}; }
enum : int8_t { P_MESH = -1, P_MC = -2, P_SWEEP = -3, P_WAN = -4 };
// fw 2.82 (owner: "increase the scanning ... if two detectors are connected one should focus more on detecting"):
// three plans. Messages (fw 2.81's, ~84% Meshtastic); Balanced (~50%, the default for one detector); Detection (~23%:
// a 900 MHz sweep every ~9 s and all 32 LoRaWAN steps in 4 rounds, about a minute).
const int8_t PLAN_MSG[] = {P_MESH, P_SWEEP, P_MC, P_WAN, P_WAN, P_WAN};
const int8_t PLAN_BAL[] = {P_MESH, P_SWEEP, P_MC, P_WAN, P_WAN, P_WAN, P_SWEEP, P_WAN, P_WAN, P_WAN};
const int8_t PLAN_DET[] = {P_SWEEP, P_WAN, P_WAN, P_WAN, P_WAN, P_SWEEP, P_WAN, P_WAN, P_WAN, P_WAN, P_MC, P_MESH};
// fw 3.02 (owner: "one should auto run meshtastic, one should run meshcore, and both should scan to fill in gaps"):
// MeshCore first (~80% on MeshCore, Meshtastic 2 s a round), and Shared (one detector covering both, ~40% each: the
// app warns messages may be missed while it listens to the other)
const int8_t PLAN_MCF[] = {P_MC, P_SWEEP, P_MESH, P_WAN, P_WAN, P_WAN};
const int8_t PLAN_SHR[] = {P_MESH, P_SWEEP, P_MC, P_WAN, P_WAN};
const int8_t* PLAN = PLAN_BAL; int PLAN_N = sizeof PLAN_BAL;
uint32_t meshDwell = 12000, mcDwell = 2000;
uint8_t focusNow = 1;
int wanNext = 0;
int planAt = 0; int step = P_MESH; uint32_t phaseAt = 0;
// the sweep in progress
int swCh = 0; int32_t swSum = 0; int swN = 0; int16_t swPeak = -127; uint32_t swAt = 0;
Sweep swBuf; bool swReady = false;
int16_t rssiNow() { uint8_t q[2] = {0x15, 0}; uint8_t r[1] = {0}; cmd(q, 2, r, 1); return (int16_t)(-(int)r[0] / 2); }   // fw 2.25: RssiInst is the byte after the NOP (was read one byte late)
void enter(int s, uint32_t now) {
    step = s; phaseAt = now;
    if (!usBand && s != P_MESH) { step = P_MESH; tune(MESH); return; }   // fw 2.81: Meshtastic only outside 902-928
    if (s == P_MESH) tune(MESH); else if (s == P_MC) tune(MCORE);
    else if (s == P_SWEEP) { swCh = 0; swSum = 0; swN = 0; swPeak = -127; swAt = now; tune(sweepCh(0)); }
    else { step = wanNext; wanNext = (wanNext + 1) % 32; tune(wanStep(step)); }
}
} // namespace

bool begin() {
#if TD_LORA_ADDON
    for (int i = 0; i < 7; i++) if (addonPins[i] < 0) return false;   // not set up: no radio
#endif
#ifdef TD_LORA_VEXT   // fw 2.33: Tracker V2: Vext powers the LNA, so it's on before the radio
    pinMode(TD_VEXT_PIN, OUTPUT); digitalWrite(TD_VEXT_PIN, TD_VEXT_ON); delay(20);
#endif
#ifdef TD_LORA_PA_POWER   // fw 2.28: only boards with an external front end (V4, Tracker V2); the others switch on DIO2
    pinMode(TD_LORA_PA_POWER, OUTPUT); digitalWrite(TD_LORA_PA_POWER, HIGH);   // front end: power
#endif
#ifdef TD_LORA_PA_EN
    pinMode(TD_LORA_PA_EN, OUTPUT); digitalWrite(TD_LORA_PA_EN, HIGH);         // chip enable (V4 GC1109; Tracker V2 KCT8103L CSD)
#endif
#ifdef TD_LORA_PA_MODE
    pinMode(TD_LORA_PA_MODE, OUTPUT); digitalWrite(TD_LORA_PA_MODE, LOW);      // receive path (never the PA)
#endif
#ifdef TD_LORA_PA_CTX
    pinMode(TD_LORA_PA_CTX, OUTPUT); digitalWrite(TD_LORA_PA_CTX, LOW);        // fw 2.17: V4.3 KCT8103L: CTX low = receive (LNA)
#endif
#ifdef TD_LORA_RXEN
    pinMode(TD_LORA_RXEN, OUTPUT); digitalWrite(TD_LORA_RXEN, HIGH);          // fw 2.58: T-Beam 1W: the LNA on while listening
#endif
#ifdef TD_FAN_PIN
    pinMode(TD_FAN_PIN, OUTPUT); digitalWrite(TD_FAN_PIN, LOW);               // fw 2.58: T-Beam 1W cooling fan: off until a send
#endif
    pinMode(TD_LORA_NSS, OUTPUT); digitalWrite(TD_LORA_NSS, HIGH);
    pinMode(TD_LORA_RST, OUTPUT); pinMode(TD_LORA_BUSY, INPUT); pinMode(TD_LORA_DIO1, INPUT);
    spi.begin(TD_LORA_SCK, TD_LORA_MISO, TD_LORA_MOSI, TD_LORA_NSS);
    digitalWrite(TD_LORA_RST, LOW); delay(2); digitalWrite(TD_LORA_RST, HIGH); delay(10);
    if (!waitBusy(200)) return false;
    c2(0x80, 0x00);                                                  // standby
    uint8_t tcxo[5] = {0x97, TD_LORA_TCXO, 0x00, 0x01, 0x40 /* 5 ms */}; cmd(tcxo, 5);
    c2(0x89, 0x7F);                                                  // calibrate everything
    delay(5); if (!waitBusy(100)) return false;
    c2(0x96, 0x01);                                                  // DC-DC regulator
    c2(0x9D, 0x01);                                                  // DIO2 drives the RF switch
    c2(0x8A, 0x01);                                                  // LoRa
    uint8_t img[3] = {0x98, img1, img2}; cmd(img, 3);                // image calibration (fw 2.81: for the region's band)
    writeReg(0x08AC, 0x96);                                          // boosted receive gain
#ifdef TD_LORA_PA_MODE
    writeReg(0x08B5, readReg(0x08B5) | 0x01);                        // as Meshtastic does on this board (V4 only)
#endif
    // 0.0.14b: CadDone / CadDetected enabled too (read by polling before a send; not routed to DIO1)
    uint8_t irq[9] = {0x08, 0x03, 0xC3, 0x02, 0x43, 0, 0, 0, 0};     // RxDone, CRC error, timeout (fw 2.35: and TxDone) on DIO1
    cmd(irq, 9);
    // the chip answers: its LoRa sync word register reads back what was written
    tune(MESH);
    up = readReg(0x0740) == 0x24;
    planAt = 0; step = P_MESH; phaseAt = millis();
    return up;
}

bool poll(Frame& out) {
#ifdef TD_FAN_PIN
    if (fanUntil && (int32_t)(millis() - fanUntil) >= 0) { digitalWrite(TD_FAN_PIN, LOW); fanUntil = 0; }
#endif
    if (!up) return false;
    const uint32_t now = millis();
    bool got = false;
    if (step == P_SWEEP) {   // signal levels only; nothing is decoded during a sweep
        const int16_t v = rssiNow(); swSum += v; swN++; if (v > swPeak) swPeak = v;
        if (now - swAt >= 40) {
            swBuf.avg[swCh] = (int16_t)(swN ? swSum / swN : -127); swBuf.peak[swCh] = swPeak;
            swSum = 0; swN = 0; swPeak = -127; swAt = now;
            if (++swCh < SWEEP_CH) tune(sweepCh(swCh));
            else { swReady = true; planAt = (planAt + 1) % PLAN_N; enter(PLAN[planAt], now); }
        }
        return false;
    }
    if (digitalRead(TD_LORA_DIO1)) {
        uint8_t q[2] = {0x12, 0}; uint8_t st[3] = {0}; cmd(q, 2, st, 2);  // status, irq hi, irq lo (after the NOP)
        const uint16_t irqs = (uint16_t)(st[0] << 8 | st[1]);
        uint8_t clr[3] = {0x02, 0xFF, 0xFF}; cmd(clr, 3);
        if (irqs & 0x0040) nBad++;
        else if (irqs & 0x0002) {
            uint8_t b[2] = {0x13, 0}; uint8_t bs[2] = {0}; cmd(b, 2, bs, 2);          // length, start
            uint8_t rd[3] = {0x1E, bs[1], 0}; out.len = bs[0]; cmd(rd, 3, out.data, out.len);
            uint8_t p[2] = {0x14, 0}; uint8_t ps[3] = {0}; cmd(p, 2, ps, 3);          // rssi, snr, signal rssi
            out.rssi = (int16_t)(-(int)ps[0] / 2); out.snr = (int8_t)((int8_t)ps[1] / 4);
            out.src = step >= 0 ? Src::LORAWAN : step == P_MC ? Src::MESHCORE : Src::MESH;
            if (out.src == Src::LORAWAN) nWan++; else if (out.src == Src::MESHCORE) nMc++; else nMesh++;
            got = out.len > 0;
        }
        if (dutyNow && (irqs & 0x0042)) rxArm();   // 0.0.4b: duty-cycled receive stops after a frame (read above): listen again
    }
    // step the schedule (never in the middle of a frame just taken)
    const uint32_t dwell = step == P_MESH ? meshDwell : step == P_MC ? mcDwell : 1200;   // fw 2.81: was 20 s / 8 s; fw 2.82: by focus
    if (!got && now - phaseAt >= dwell) { planAt = (planAt + 1) % PLAN_N; enter(PLAN[planAt], now); }
    return got;
}
namespace { uint32_t txLast = 0, txMinute = 0; int txInMinute = 0;
bool sendOn(const Tune& t, uint16_t pre, const uint8_t* f, uint8_t n);
int8_t home() { return focusNow == 3 ? P_MC : P_MESH; }   // fw 3.02: where listening resumes after a send
}
bool send(const uint8_t* f, uint8_t n) { return sendOn(MESH, 16, f, n); }
/** fw 3.02: one MeshCore frame (US 910.525 MHz, SF7, 62.5 kHz, 4/5, sync 0x12, preamble 8). US band only. */
bool sendCore(const uint8_t* f, uint8_t n) { if (!usBand) return false; return sendOn(MCORE, 8, f, n); }
bool lastAirBusy = false;
bool airBusy() { return lastAirBusy; }
namespace {
/** 0.0.14b (Gemini Feature Suggestions 229, owner picked it): listen before talking: a channel-activity check (CAD, 4
 *  symbols) on the frequency just tuned. True when a LoRa preamble or frame is on the air. Gives up after 200 ms. */
bool cadBusy(const Tune& t) {
    uint8_t cp[8] = {0x88, 0x02, (uint8_t)(t.sf + 13), 10, 0x00, 0, 0, 0}; cmd(cp, 8);   // 4 symbols, peak by SF, min 10, CAD only
    uint8_t clr[3] = {0x02, 0xFF, 0xFF}; cmd(clr, 3);
    { uint8_t sc[1] = {0xC5}; cmd(sc, 1); }                            // SetCad
    const uint32_t t0 = millis();
    while (millis() - t0 < 200) {
        uint8_t q[2] = {0x12, 0}; uint8_t st[3] = {0}; cmd(q, 2, st, 2);
        const uint16_t irqs = (uint16_t)(st[0] << 8 | st[1]);
        if (irqs & 0x0080) { cmd(clr, 3); return (irqs & 0x0100) != 0; }   // CadDone (CadDetected)
        delay(1);
    }
    cmd(clr, 3); return false;
}
bool sendOn(const Tune& t, uint16_t pre, const uint8_t* f, uint8_t n) {
    lastAirBusy = false;
    if (!up || n == 0) return false;
    const uint32_t now = millis();
    if (txLast && now - txLast < 2000) return false;
    if (now - txMinute >= 60000) { txMinute = now; txInMinute = 0; }
    if (txInMinute >= 20) return false;
    tune(t);                                                         // the network's frequency and settings, then standby
    c2(0x80, 0x00);
    if (cadBusy(t)) { lastAirBusy = true; enter(home(), millis()); return false; }   // 0.0.14b: someone's talking: wait
    txLast = now; txInMinute++;
    uint8_t pa[5] = {0x95, 0x04, 0x07, 0x00, 0x01}; cmd(pa, 5);     // SX1262 high-power PA
    uint8_t tp[3] = {0x8E, (uint8_t)txDbm, 0x04}; cmd(tp, 3);   // fw 2.81: within the region's limit (20 dBm max; less behind an external PA), 200 us ramp
    uint8_t pp[7] = {0x8C, (uint8_t)(pre >> 8), (uint8_t)pre, 0x00, n, 0x01, 0x00}; cmd(pp, 7);   // preamble, explicit, this length, CRC on
    uint8_t wb[2 + 255]; wb[0] = 0x0E; wb[1] = 0x00; memcpy(wb + 2, f, n); cmd(wb, (size_t)n + 2);
#ifdef TD_LORA_PA_MODE
    digitalWrite(TD_LORA_PA_MODE, HIGH);                             // front end: transmit path (V4)
#endif
#ifdef TD_LORA_PA_CTX
    digitalWrite(TD_LORA_PA_CTX, HIGH);                              // KCT8103L: CTX high = transmit
#endif
#ifdef TD_LORA_RXEN
    digitalWrite(TD_LORA_RXEN, LOW);                                 // fw 2.58: LNA off while the PA sends
#endif
#ifdef TD_FAN_PIN
    digitalWrite(TD_FAN_PIN, HIGH); fanUntil = millis() + 60000;     // fw 2.58: cool the PA during and a minute after
#endif
    uint8_t clr[3] = {0x02, 0xFF, 0xFF}; cmd(clr, 3);
    uint8_t tx[4] = {0x83, 0x02, 0xEE, 0x00}; cmd(tx, 4);           // transmit, 3 s safety timeout
    const uint32_t t0 = millis(); bool done = false;
    while (millis() - t0 < 3500) {
        if (digitalRead(TD_LORA_DIO1)) {
            uint8_t q[2] = {0x12, 0}; uint8_t st[3] = {0}; cmd(q, 2, st, 2);
            if ((uint16_t)(st[0] << 8 | st[1]) & 0x0201) { done = ((uint16_t)(st[0] << 8 | st[1]) & 0x0001) != 0; break; }
        }
        delay(5);
    }
#ifdef TD_LORA_PA_MODE
    digitalWrite(TD_LORA_PA_MODE, LOW);                              // back to the receive path
#endif
#ifdef TD_LORA_PA_CTX
    digitalWrite(TD_LORA_PA_CTX, LOW);
#endif
#ifdef TD_LORA_RXEN
    digitalWrite(TD_LORA_RXEN, HIGH);
#endif
    planAt = 0; enter(home(), millis());                             // listening again where this detector's role listens most
    return done;
}
}  // namespace
bool sweep(Sweep& s) { if (!swReady) return false; s = swBuf; swReady = false; return true; }
void configure(uint32_t hz, uint8_t sf, uint16_t bwKHz, uint8_t cr, bool ldroOn, bool us, int8_t dbm, uint8_t f1, uint8_t f2) {
    MESH.hz = hz; MESH.sf = sf; MESH.bw = bwKHz >= 500 ? 0x06 : bwKHz >= 250 ? 0x05 : bwKHz >= 125 ? 0x04 : 0x03;
    MESH.cr = (uint8_t)(cr >= 5 && cr <= 8 ? cr - 4 : 1); MESH.ldro = ldroOn ? 1 : 0;
    usBand = us; txDbm = dbm;
    const bool newImg = f1 != img1 || f2 != img2; img1 = f1; img2 = f2;
    if (!up) return;
    if (newImg) { c2(0x80, 0x00); uint8_t img[3] = {0x98, img1, img2}; cmd(img, 3); delay(5); }
    planAt = 0; enter(P_MESH, millis());
}
uint32_t meshHz() { return MESH.hz; }
void dutyCycle(bool on) { dutyWant = on; }   // 0.0.4b: used from the next Meshtastic phase
bool dutyCycling() { return dutyNow; }
void focus(uint8_t f) {
    if (f > 4) f = 1;   // fw 3.02: 3 MeshCore first, 4 shared
    focusNow = f;
    if (f == 0) { PLAN = PLAN_MSG; PLAN_N = sizeof PLAN_MSG; meshDwell = 34000; }
    else if (f == 1) { PLAN = PLAN_BAL; PLAN_N = sizeof PLAN_BAL; meshDwell = 12000; }
    else if (f == 2) { PLAN = PLAN_DET; PLAN_N = sizeof PLAN_DET; meshDwell = 4000; }
    else if (f == 3) { PLAN = PLAN_MCF; PLAN_N = sizeof PLAN_MCF; meshDwell = 2000; }
    else { PLAN = PLAN_SHR; PLAN_N = sizeof PLAN_SHR; meshDwell = 15000; }
    mcDwell = f == 3 ? 30000 : f == 4 ? 15000 : 2000;
    if (planAt >= PLAN_N) planAt = 0;
}
uint8_t focusOf() { return focusNow; }
bool ok() { return up; }
void sleep() {   // fw 2.69: SetSleep, cold start (the radio is set up from scratch at the next begin())
    if (!up) return;
    c2(0x80, 0x00); c2(0x84, 0x00); up = false;
#ifdef TD_LORA_PA_POWER
    digitalWrite(TD_LORA_PA_POWER, LOW);   // the front end's power too
#endif
}
uint32_t heardMesh() { return nMesh; } uint32_t heardWan() { return nWan; } uint32_t heardBad() { return nBad; }
uint32_t heardMeshCore() { return nMc; }
} // namespace LoraRx

#else
namespace LoraRx {
#if TD_LORA_ADDON
int8_t addonPins[7] = { -1, -1, -1, -1, -1, -1, -1 }; uint8_t addonTcxo = 0;
#endif
bool begin() { return false; }
bool poll(Frame&) { return false; }
bool send(const uint8_t*, uint8_t) { return false; }
bool airBusy() { return false; }
bool sendCore(const uint8_t*, uint8_t) { return false; }
bool sweep(Sweep&) { return false; }
void configure(uint32_t, uint8_t, uint16_t, uint8_t, bool, bool, int8_t, uint8_t, uint8_t) {}
uint32_t meshHz() { return 0; }
void focus(uint8_t) {}
uint8_t focusOf() { return 1; }
void dutyCycle(bool) {}
bool dutyCycling() { return false; }
bool ok() { return false; }
void sleep() {}
uint32_t heardMesh() { return 0; } uint32_t heardWan() { return 0; } uint32_t heardBad() { return 0; }
uint32_t heardMeshCore() { return 0; }
}
#endif
