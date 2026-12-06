#include "addons.h"
#include "lorarx.h"
#include "boards.h"
#include "core/subghz.h"
#include "core/tpms.h"
#include "core/nfcid.h"
#include <stdio.h>
#include <string.h>

#if (TD_HAS_CC1101 || TD_HAS_PN532 || defined(TD_IR_RX)) && !defined(TD_HOST)
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>

namespace Addons {
Last lastSeen = {};   // fw 2.66
namespace {
char presentBuf[32] = "";
// ---------------------------------------------------------------- pulse capture (CC1101 GDO0 and the IR receiver)
struct Pulses {
    volatile uint16_t d[256]; volatile int n = 0; volatile uint32_t last = 0;
    void IRAM_ATTR edge() {
        const uint32_t t = micros(), dt = t - last; last = t;
        if (n < 256) d[n++] = (uint16_t)(dt > 65000 ? 65000 : dt);
    }
    // a finished burst: some edges and then quiet for [gapUs]; copies it out and starts over
    int take(uint16_t* out, uint32_t gapUs, int minEdges) {
        if (n == 0 || (n < 256 && micros() - last < gapUs)) return 0;   // a full buffer (an unsquelched receiver's noise) is taken too
        noInterrupts(); const int m = n; for (int i = 0; i < m; i++) out[i] = d[i]; n = 0; interrupts();
        return m >= minEdges ? m : 0;
    }
};

#if TD_HAS_CC1101
Pulses rf;
void IRAM_ATTR rfEdge() { rf.edge(); }
SPIClass& spi = SPI;
const SPISettings SET(4000000, MSBFIRST, SPI_MODE0);
bool ccUp = false;
void ccSel(bool on) { digitalWrite(TD_CC1101_CS, on ? LOW : HIGH); if (on) { const uint32_t t = millis(); while (digitalRead(TD_CC1101_MISO) && millis() - t < 5) {} } }
uint8_t ccXfer(uint8_t a, uint8_t v) { spi.beginTransaction(SET); ccSel(true); spi.transfer(a); const uint8_t r = spi.transfer(v); ccSel(false); spi.endTransaction(); return r; }
void ccWrite(uint8_t reg, uint8_t v) { ccXfer(reg, v); }
uint8_t ccStatus(uint8_t reg) { return ccXfer(reg | 0xC0, 0); }
void ccStrobe(uint8_t s) { spi.beginTransaction(SET); ccSel(true); spi.transfer(s); ccSel(false); spi.endTransaction(); }
void ccBand(uint32_t khz) {
#if defined(TD_CC1101_SW0) && defined(TD_CC1101_SW1)
    // T-Embed CC1101's antenna switch: 315 MHz (SW1 1, SW0 0), 433 (1, 1), 868/915 (0, 1)
    const bool sw1 = khz < 700000, sw0 = khz > 400000;
    digitalWrite(TD_CC1101_SW1, sw1 ? HIGH : LOW); digitalWrite(TD_CC1101_SW0, sw0 ? HIGH : LOW);
#endif
    ccStrobe(0x36);                                                  // idle
    const uint32_t f = SubGhz::freqWord(khz);
    ccWrite(0x0D, (uint8_t)(f >> 16)); ccWrite(0x0E, (uint8_t)(f >> 8)); ccWrite(0x0F, (uint8_t)f);
    // fw 2.36 (timing): no separate calibrate strobe; MCSM0 (0x18) calibrates on the way from idle into receive,
    // so a band change costs one calibration (about 0.7 ms) instead of two plus a 1 ms wait
    ccStrobe(0x34);                                                  // receive
}
bool ccBegin() {
    pinMode(TD_CC1101_CS, OUTPUT); digitalWrite(TD_CC1101_CS, HIGH); pinMode(TD_CC1101_GDO0, INPUT);
#if defined(TD_CC1101_SW0) && defined(TD_CC1101_SW1)
    pinMode(TD_CC1101_SW0, OUTPUT); pinMode(TD_CC1101_SW1, OUTPUT);
#endif
    spi.begin(TD_CC1101_SCK, TD_CC1101_MISO, TD_CC1101_MOSI);
    ccStrobe(0x30); delay(2);                                        // reset
    if (ccStatus(0x31) == 0 || ccStatus(0x31) == 0xFF) return false;   // VERSION reads 0x14 (or 0x04) on a real chip
    // receive only, OOK, the demodulated data straight out on GDO0 (asynchronous serial), no packets
    const uint8_t cfg[][2] = {{0x02, 0x0D}, {0x08, 0x32}, {0x0B, 0x06}, {0x10, 0x87}, {0x11, 0x32}, {0x12, 0x30},
        {0x13, 0x22}, {0x18, 0x18}, {0x1B, 0x07}, {0x1C, 0x00}, {0x1D, 0x91}, {0x21, 0x56}, {0x22, 0x11}};
    for (auto& r : cfg) ccWrite(r[0], r[1]);
    attachInterrupt(digitalPinToInterrupt(TD_CC1101_GDO0), rfEdge, CHANGE);
    return true;
}
// the schedule: listen on 315 MHz, then 433.92, then (fw 2.38) 315 MHz FSK for factory tire sensors, 2.5 s each,
// with the activity sweep every 30 s
int listenBand = 0; uint32_t bandAt = 0, sweepAt = 0, sampleAt = 0, peekAt = 0, busyAt = 0;
int16_t peakR = -127;   // fw 2.36 (timing): the strongest level heard while a press was coming in
// 0.0.44b (owner 7:43 AM: "Look into why sub ghz may not be picking up"; a fob and a garage remote showed nothing):
// 390 MHz joins the listening (many US garage openers: Security+ 310 / 315 / 390), and a press is also caught by its
// level, whatever its modulation (Toyota and many newer fobs send FSK, which the OOK edge decoder can't see)
// 0.0.44b (owner: "stock adt window sensors, it didnt seem to sense those"): home alarm door and window sensors send
// on 345 MHz (Honeywell 5800, 2GIG; most ADT installs) and 319.5 MHz (GE, Interlogix, Qolsys); DSC ones on 433.92.
// Both join the listening; the receiver's 200 kHz filter can't hear them from 315.
constexpr int LISTEN_N = 6;
const uint32_t LISTEN_KHZ[LISTEN_N] = {315000, 433920, 315000, 390000, 345000, 319500};
const char* const LISTEN_NAME[LISTEN_N] = {"315", "433", "315", "390", "345", "319.5"};
SubGhz::CarrierWatch jam[LISTEN_N]; bool jamOn[LISTEN_N] = {};
const char* bandName(int b) { return LISTEN_NAME[b]; }
uint32_t gateAt = 0;
uint32_t lvlStart = 0, lvlLast = 0, lvlSaid[LISTEN_N] = {}; int16_t lvlTop = -127; bool edgeSaid = false;
// fw 2.38: OOK for remotes and fobs, 2-FSK (about 25 kHz deviation) for tire sensors; same async output on GDO0
void ccListen(int b) {
    ccStrobe(0x36);
    ccWrite(0x12, b == 2 ? 0x00 : 0x30);                               // MDMCFG2: 2-FSK or OOK, no sync word
    ccWrite(0x15, 0x40);                                               // DEVIATN: 25.4 kHz
    ccBand(LISTEN_KHZ[b]);
    lvlStart = 0; lvlTop = -127; edgeSaid = false;
}
// tire sensors repeat each reading several times: one line per sensor every 30 s
struct TireSeen { uint32_t id; uint32_t at; } tireSeen[8]; int tireNext = 0;
bool tireNew(uint32_t id, uint32_t now) {
    for (auto& t : tireSeen) if (t.id == id) { if (now - t.at < 30000) return false; t.at = now; return true; }
    tireSeen[tireNext] = {id, now}; tireNext = (tireNext + 1) % 8; return true;
}
int16_t ccRssi() { return SubGhz::rssiDbm(ccStatus(0x34)); }
bool ccPoll(char* line, size_t cap) {
    if (!ccUp) return false;
    const uint32_t now = millis();
    uint16_t buf[256];
    const int n = rf.take(buf, 8000, 40);
    if (n) {
        // fw 2.36 (timing): the level is the strongest one heard during the press, not after it (by then it's gone)
        SubGhz::Code c; const int16_t r0 = ccRssi(); const int16_t r = r0 > peakR ? r0 : peakR; peakR = -127;
        if (listenBand == 2) {   // fw 2.38: a factory tire sensor (only when something was actually sending: saves time)
            Tpms::Reading t;
            if (r > -95 && Tpms::decodeToyota(buf, n, t) && tireNew(t.id, now)) {
                snprintf(line, cap, "TDD1,tpms,%08lX,%d,%d,%d", (unsigned long)t.id, (int)(t.psi * 10 + 0.5f), t.tempC, (int)r); return true; }
            return false;
        }
        if (SubGhz::decodeFixed(buf, n, c)) { edgeSaid = true; snprintf(line, cap, "TDD1,rf,code,%s,%06lX,%d", bandName(listenBand), (unsigned long)c.code, (int)r); return true; }
        // a fob: only a real signal, not the receiver's own noise
        if (r > -80 && SubGhz::fobBurst(buf, n)) { edgeSaid = true; lvlSaid[listenBand] = now; snprintf(line, cap, "TDD1,rf,fob,%s,%d", bandName(listenBand), (int)r); return true; }
    }
    if (now - peekAt >= 20) {   // fw 2.36 (timing): the level every 20 ms, so a short press's peak is caught
        peekAt = now; const int16_t v = ccRssi();
        if (v > peakR) peakR = v;
        if (v > SubGhz::BUSY_DBM) busyAt = now;
        // 0.0.44b (Gemini detector row 102): the receiver isn't squelched, so its own noise toggles the data pin all the
        // time and fills the edge buffer before a press starts; while the level sits near the floor the buffer is
        // emptied, so a real press is captured from its start (remotes repeat their code, so the first 20 ms lost is fine)
        if (v > SubGhz::EDGE_GATE_DBM) gateAt = now;
        else if (now - gateAt > 60) { noInterrupts(); rf.n = 0; interrupts(); }
        // 0.0.44b: a burst by level: above FOB_LEVEL_DBM for 40 ms to 3 s, then quiet for 150 ms, is a press (any
        // modulation); not when the edge decoder already named it, and at most one every 2 s per band
        if (v > SubGhz::FOB_LEVEL_DBM) { if (!lvlStart) { lvlStart = now; lvlTop = -127; } lvlLast = now; if (v > lvlTop) lvlTop = v; }
        else if (lvlStart && now - lvlLast >= 150) {
            const uint32_t len = lvlLast - lvlStart; const bool said = edgeSaid; lvlStart = 0; edgeSaid = false;
            if (len >= 40 && len <= 3000 && !said && now - lvlSaid[listenBand] >= 2000) {
                lvlSaid[listenBand] = now; snprintf(line, cap, "TDD1,rf,fob,%s,%d", bandName(listenBand), (int)lvlTop); return true; }
        }
    }
    if (now - sampleAt >= 125) {   // a held strong carrier: key fob jamming
        sampleAt = now; const int16_t r = ccRssi();
        if (jam[listenBand].feed(r)) { jamOn[listenBand] = true; snprintf(line, cap, "TDD1,rf,jam,%s,%d", bandName(listenBand), (int)r); return true; }
        if (jam[listenBand].streak == 0) jamOn[listenBand] = false;
    }
    // fw 2.36 (timing): the sweep waits (up to 5 s) while something is sending on the band being listened to
    const bool busyNow = now - busyAt < 400;
    if (now - sweepAt >= 30000 && (!busyNow || now - sweepAt >= 35000)) {   // the activity sweep (about 0.15 s)
        sweepAt = now; int busy = 0; int at = snprintf(line, cap, "TDD1,rf,sweep,");
        char parts[200] = ""; int pn = 0;
        for (int i = 0; i < SubGhz::SWEEP_N; i++) {
            ccBand(SubGhz::SWEEP[i].khz); delay(4);
            int16_t top = -127; for (int k = 0; k < 6; k++) { const int16_t v = ccRssi(); if (v > top) top = v; delay(2); }
            if (top > SubGhz::BUSY_DBM) busy++;
            pn += snprintf(parts + pn, sizeof parts - pn, "%s%s:%d", i ? ";" : "", SubGhz::SWEEP[i].name, (int)top);
        }
        snprintf(line + at, cap - at, "%d,%s", busy, parts);
        ccListen(listenBand); rf.n = 0; peakR = -127;
        return true;
    }
    // fw 2.36 (timing): a band is left only when it's quiet, so a press isn't cut off halfway (at most 6 s on one band,
    // so a held carrier can't keep the other band from being heard; the jam watch reports that one)
    if (now - bandAt >= 2500 && (!busyNow || now - bandAt >= 6000)) {
        bandAt = now; listenBand = (listenBand + 1) % LISTEN_N; ccListen(listenBand); rf.n = 0; peakR = -127;
    }
    return false;
}
#endif

#if TD_HAS_PN532
// ---------------------------------------------------------------- PN532 over I2C: tag and card IDs
bool nfcUp = false; uint32_t nfcAt = 0; bool nfcWaiting = false; uint32_t nfcSentAt = 0;
char lastUid[24] = ""; uint32_t lastUidAt = 0;
void pnWrite(const uint8_t* d, uint8_t n) {
    uint8_t f[40]; uint8_t k = 0, sum = 0xD4;
    f[k++] = 0x00; f[k++] = 0x00; f[k++] = 0xFF; f[k++] = (uint8_t)(n + 1); f[k++] = (uint8_t)(~(n + 1) + 1); f[k++] = 0xD4;
    for (uint8_t i = 0; i < n; i++) { f[k++] = d[i]; sum += d[i]; }
    f[k++] = (uint8_t)(~sum + 1); f[k++] = 0x00;
    Wire.beginTransmission(0x24); Wire.write(f, k); Wire.endTransmission();
}
bool pnReady() { Wire.requestFrom(0x24, 1); return Wire.available() && (Wire.read() & 1); }
int pnRead(uint8_t* out, int n) {   // the status byte, then the frame
    Wire.requestFrom(0x24, n + 1); if (!Wire.available() || !(Wire.read() & 1)) return 0;
    int k = 0; while (Wire.available() && k < n) out[k++] = Wire.read(); return k;
}
bool pnCmd(const uint8_t* d, uint8_t n) {   // a command and its ACK
    pnWrite(d, n); const uint32_t t = millis();
    while (millis() - t < 30) { if (pnReady()) { uint8_t a[6]; return pnRead(a, 6) == 6 && a[3] == 0x00 && a[4] == 0xFF; } delay(2); }
    return false;
}
bool nfcBegin() {
#ifdef TD_PN532_RST
    pinMode(TD_PN532_RST, OUTPUT); digitalWrite(TD_PN532_RST, HIGH); delay(10);
#endif
    Wire.begin(TD_PN532_SDA, TD_PN532_SCL);
    const uint8_t sam[] = {0x14, 0x01, 0x14, 0x01};                 // SAMConfiguration: normal
    if (!pnCmd(sam, 4)) return false;
    delay(5); uint8_t r[12]; pnRead(r, 12);
    const uint8_t retries[] = {0x32, 0x05, 0xFF, 0x01, 0x02};        // a quick InListPassiveTarget
    pnCmd(retries, 5); delay(5); pnRead(r, 12);
    return true;
}
bool nfcPoll(char* line, size_t cap) {
    if (!nfcUp) return false;
    const uint32_t now = millis();
    if (!nfcWaiting) {
        if (now - nfcAt < 1000) return false;
        nfcAt = now; const uint8_t list[] = {0x4A, 0x01, 0x00};      // one ISO 14443A target
        nfcWaiting = pnCmd(list, 3); nfcSentAt = now; return false;
    }
    if (!pnReady()) { if (now - nfcSentAt > 300) nfcWaiting = false; return false; }
    nfcWaiting = false;
    uint8_t r[32]; const int k = pnRead(r, 32);
    // 00 00 FF LEN LCS D5 4B NbTg Tg SENS_RES(2) SEL_RES UIDlen UID...
    if (k < 13 || r[5] != 0xD5 || r[6] != 0x4B || r[7] == 0) return false;
    const int ul = r[12]; if (ul < 4 || ul > 10 || 13 + ul > k) return false;
    char uid[24] = ""; for (int i = 0; i < ul; i++) snprintf(uid + 2 * i, 3, "%02X", r[13 + i]);
    // fw 2.66 (owner chose "Identify cards"): its type from the answer it already gave (nothing more is read from it)
    const char* type = Nfc::cardType((uint16_t)(r[9] << 8 | r[10]), r[11], r + 13, ul);
    snprintf(lastSeen.nfcUid, sizeof lastSeen.nfcUid, "%s", uid); snprintf(lastSeen.nfcType, sizeof lastSeen.nfcType, "%s", type);
    lastSeen.nfcAt = now | 1;   // every read, so the scan page shows a card still held as "now"
    if (strcmp(uid, lastUid) == 0 && now - lastUidAt < 60000) return false;
    snprintf(lastUid, sizeof lastUid, "%s", uid); lastUidAt = now;
    snprintf(line, cap, "TDD1,nfc,%s,%s", uid, type); return true;
}
#endif

#ifdef TD_IR_RX
// ---------------------------------------------------------------- an IR receiver: remote presses
Pulses ir; uint32_t irAt = 0;
void IRAM_ATTR irEdge() { ir.edge(); }
bool irPoll(char* line, size_t cap) {
    uint16_t b[256]; const int n = ir.take(b, 20000, 10);
    if (!n) return false;
    // fw 2.36 (timing): a held button's NEC repeat (9 ms mark, 2.25 ms space, nothing else) isn't a new press
    if (n <= 6) for (int i = 0; i + 1 < n; i++) if (b[i] >= 7000 && b[i] <= 11000 && b[i + 1] >= 1800 && b[i + 1] <= 2700) return false;
    if (millis() - irAt < 2000) return false;
    irAt = millis();
    // NEC: 9 ms mark, 4.5 ms space, then 32 bits (560 us mark; 560 us space = 0, 1690 us = 1)
    for (int i = 0; i + 2 + 64 <= n; i++) {
        if (b[i] < 7000 || b[i] > 11000 || b[i + 1] < 3500 || b[i + 1] > 5500) continue;
        uint32_t code = 0; bool ok = true;
        for (int k = 0; k < 32; k++) { const uint16_t sp = b[i + 3 + 2 * k]; if (sp < 300 || sp > 2200) { ok = false; break; } if (sp > 1100) code |= 1ul << k; }   // fw 2.36: NEC sends the low bit first, so codes match remote lists
        if (ok) { snprintf(line, cap, "TDD1,ir,nec,%08lX", (unsigned long)code);
            snprintf(lastSeen.ir, sizeof lastSeen.ir, "NEC %08lX", (unsigned long)code); lastSeen.irAt = irAt | 1; return true; }
    }
    snprintf(lastSeen.ir, sizeof lastSeen.ir, "Other remote (%d)", n); lastSeen.irAt = irAt | 1;   // fw 2.66
    snprintf(line, cap, "TDD1,ir,pulses,%d", n); return true;
}
#endif
} // namespace

bool begin() {
    int at = 0;
#if TD_HAS_CC1101
#if TD_CC1101_IF_NO_LORA
    if (!LoraRx::ok())   // fw 2.61: the T-Lora Pager's socket holds one module: the CC1101 only when the LoRa chip didn't answer
#endif
    ccUp = ccBegin(); if (ccUp) { at += snprintf(presentBuf + at, sizeof presentBuf - at, "%scc1101", at ? "+" : ""); ccListen(0); bandAt = sweepAt = millis(); }
#endif
#if TD_HAS_PN532
    nfcUp = nfcBegin(); if (nfcUp) at += snprintf(presentBuf + at, sizeof presentBuf - at, "%spn532", at ? "+" : "");
#endif
#ifdef TD_IR_RX
    pinMode(TD_IR_RX, INPUT); attachInterrupt(digitalPinToInterrupt(TD_IR_RX), irEdge, CHANGE);
    at += snprintf(presentBuf + at, sizeof presentBuf - at, "%sir", at ? "+" : "");
#endif
    return at > 0;
}
bool poll(char* line, size_t cap) {
#if TD_HAS_CC1101
    if (ccPoll(line, cap)) return true;
#endif
#if TD_HAS_PN532
    if (nfcPoll(line, cap)) return true;
#endif
#ifdef TD_IR_RX
    if (irPoll(line, cap)) return true;
#endif
    return false;
}
const char* present() { return presentBuf; }
const Last& last() { return lastSeen; }
bool hasNfc() {
#if TD_HAS_PN532
    return nfcUp;
#else
    return false;
#endif
}
bool hasIr() {
#ifdef TD_IR_RX
    return true;
#else
    return false;
#endif
}
} // namespace Addons

#else
namespace Addons {
bool begin() { return false; }
bool poll(char*, size_t) { return false; }
const char* present() { return ""; }
const Last& last() { static const Last none = {}; return none; }
bool hasNfc() { return false; }
bool hasIr() { return false; }
}
#endif
