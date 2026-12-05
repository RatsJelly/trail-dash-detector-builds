// fw 2.6: the Heltec V4's OLED status page as six text rows (at most 21 characters each). Pure: no hardware.
#pragma once
#include <stdint.h>
struct StatusIn { bool phone; uint32_t total; uint32_t alerts; const char* lastKind; const char* lastDetail;
                  uint32_t lastAgoS; const char* fw;
                  int8_t mesh = -1; uint16_t meshNodes = 0, meshUnread = 0;
                  uint8_t meshHint = 0;   // fw 2.9, when offline: 0 plain, 1 connecting, 2 no data, 3 bad data, 4 no config   // fw 2.7: -1 no mesh, 0 offline, 1 linked
                  // fw 2.17 (owner: PRG press = next page): what the other pages show
                  const char* id = nullptr; uint32_t upS = 0;
                  uint8_t dual = 0;   // fw 2.62 (owner): 2 = dual boot with Meshtastic on it (shown as "DB" and on the About page)
                  int8_t lora = -1; uint32_t loraMesh = 0, loraCore = 0, loraWan = 0; bool jam = false, fpv = false;
                  const char* recent[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };
                  const char* lastSignal = nullptr;   // fw 2.39 (owner): the newest find's app signal word ("Close", "Far"...)
                  // fw 2.55 (owner: a more presentable screen): what the designed pages (oledui) add
                  bool lastAlert = false;                                   // the newest find is a tracker kind
                  const char* recentName[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };   // name and signal word apart
                  const char* recentSig[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };
                  bool recentAlert[5] = { false, false, false, false, false };
                  int16_t battPct = -1;                                     // -1: no battery reading
                  uint8_t gps = 0;                                          // fw 2.78 (owner): 0 no GPS, 1 searching, 2 a fix
                  // fw 2.60 (owner: "keep those what's being heard under it very simple. Google tag, Apple tag, close,
                  // near, far"): the front page's one-line rows: a plain kind name and Close / Near / Far
                  const char* name = nullptr;   // fw 2.60: the name the app gave this detector (null: none)
                  const char* brief[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };
                  const char* briefNear[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };
                  int8_t briefBars[5] = { -1, -1, -1, -1, -1 };   // fw 2.60: 0-4 signal bars (-1: no reading)
                  const char* briefDur[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };   // fw 2.60: how long heard ("22s")
                  const char* briefAt[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };    // fw 2.60: first heard ("425p"; null: no clock)
                  // fw 2.66 (owner chose a scan page on the T-Embed CC1101): its PN532 and IR receiver (0 when not fitted)
                  uint8_t scan = 0;                                        // bit 0 NFC, bit 1 IR
                  const char* nfcType = nullptr; const char* nfcUid = nullptr; int32_t nfcAgoS = -1;   // -1: none yet
                  const char* ir = nullptr; int32_t irAgoS = -1;
                  // fw 2.91 (owner: read-only messages on the OLED boards): the newest texts heard (newest first)
                  bool msgs = false;                                       // this board keeps texts (a LoRa radio)
                  uint8_t msgN = 0; uint16_t msgUnread = 0;
                  // 0.0.17b (owner 10:36 AM: pick and open a text): up to 8, newest first; [msgNew] not read yet
                  const char* msgWho[8] = {};
                  const char* msgText[8] = {};
                  const char* msgAgo[8] = {};
                  bool msgNew[8] = {};
                  // 0.0.17b (owner 10:39-10:54 AM: Nearby at a glance, pick a find for more): up to 10 finds, newest
                  // first: the kind in one short word, the app's name, 0-4 bars, the signal word, how long it's been
                  // heard, when it was first heard (null: no clock yet), how many times, and a real warning
                  uint8_t nearN = 0;
                  const char* nearKind[10] = {};
                  const char* nearName[10] = {};
                  int8_t nearBars[10] = {};
                  const char* nearSig[10] = {};
                  const char* nearDur[10] = {};
                  const char* nearAt[10] = {};
                  uint16_t nearHits[10] = {};
                  bool nearWarn[10] = {};
                  // fw 2.91 (T-Lora Pager keyboard): typing a text on the Messages page
                  bool composing = false; const char* draft = nullptr; const char* toLabel = nullptr; const char* note = nullptr;
                };
/** fw 2.17: the OLED's pages, one press of PRG to the next: 0 summary, 1 recent finds, 2 LoRa, 3 this detector;
 *  fw 2.66: 4 NFC & IR, only on a board with a card reader or an IR receiver (statusPages). */
constexpr int STATUS_PAGES = 6;
/** fw 2.91: 4 Messages on a board that keeps texts (a LoRa radio), then NFC & IR where fitted. */
inline int statusPages(bool scan, bool msgs = false) { return 4 + (msgs ? 1 : 0) + (scan ? 1 : 0); }
inline int statusMsgPage(bool) { return 4; }
/** What a page shows: 0-3 as always, 4 NFC & IR, 5 Messages. */
inline int statusKind(int page, bool msgs) { return page < 4 ? page : msgs && page == 4 ? 5 : 4; }
void statusLines(const StatusIn& in, char out[6][22], int page = 0);

/** fw 2.10: the OLED sits behind a case window and runs all day in the truck: blank it after 10 min with nothing new
 *  (no burn-in); a new detection, a mesh message, the phone connecting or SOS wakes it. */
struct OledSaver {
    static constexpr uint32_t AFTER_MS = 180000;   // fw 2.48 (owner chose, Detector Gemini 34): off after 3 min (was 10)
    static constexpr uint32_t DIM_MS = 45000;      // fw 2.48: dimmed after 45 s
    uint32_t lastWake = 0;
    bool forced = false;   // fw 2.24 (owner): a 1 s hold on PRG turns it off now; a press or something new wakes it
    void wake(uint32_t now) { lastWake = now; forced = false; }
    void off() { forced = true; }
    bool dim(uint32_t now) const { return !blank(now) && (int32_t)(now - lastWake) >= (int32_t)DIM_MS; }
    bool blank(uint32_t now) const { return forced || (int32_t)(now - lastWake) >= (int32_t)AFTER_MS; }   // a wake just after "now" is not 49 days ago
};
