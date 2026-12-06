// Dash Detector (by Rockcat Labs), for the ESP32-2432S028R ("Cheap Yellow Display").
//
// Listens on Bluetooth (trackers, Remote ID drones, camera names, Axon gear) and Wi-Fi (camera network names,
// Remote ID beacons, Axon gear), shows what it hears on its screen, and sends every detection to Trail Dash:
//   Bluetooth: service 7e1a0001-4c3b-4f6e-9a2d-5351574252f1, characteristic 7e1a0002-... (notify), one line per
//              detection, split at the link's MTU (the app joins them at '\n').
//   USB:       the same lines on the serial port at 115200.
// Line: TDD1,<new|seen>,<KIND>,<aa:bb:cc:dd:ee:ff>,<rssi>,<channel>,<detail>   (core/classify.h)
// Other lines: TDD1,deauth,<count>,<channel>[,<sender>,<network>,<target|*>,<dBm>,<share %>,<senders>,<known 0-2>,<name hex>]
//   a Wi-Fi deauthentication flood heard on that channel (0.0.30b: who sent it and whether it is a nearby access point)
//              TDD1,batt,<millivolts>          fw 2.51: the battery, once a minute (boards with a known divider)
//              TDD1,batt,none                  fw 2.86: with the board line, on boards with no battery reading
//   phone -> HELLO                             fw 2.86: the challenge again (unproven link) or the board line (proven)
//              TDD1,light,<reading>            the light sensor, every 30 s (0 bright, higher darker), for tuning DIM
// Raw lines the phone decodes: TDD1,rid,<mac>,<rssi>,<channel>,<hex>  Remote ID message (pack), at most 1 a second
//                              TDD1,sen,<mac>,<rssi>,0,<hex>           a sensor's advert (hub on), at most every 5 s
// "seen" repeats a device at most every REPEAT_MS while it's heard, so Trail Dash can tell a tracker that moves
// with the vehicle (it pins those, with GPS) from one passed once. The detector has no GPS; the phone adds it.
//
// Commands from the phone (written to 7e1a0003-..., or a line on USB):
//   CAMP 1 <rssi>   camp watch on: also report every other device heard at <rssi> dBm or stronger, as NEARBY
//                   (fw 2.15: Wi-Fi probe requests too, detail "<P|R>/w/<hash of the asked-for name>")
//   CAMP 0          camp watch off
//   TIME <unix s>   the phone's clock, so detections logged to microSD while it's away carry the time
//   LOG             send the microSD log (TDD1,log,<unix s or 0>,<age s or -1>,<line>) then TDD1,logend,<n>, then clear it
//   DASH <pitch> <roll> <mph> <heading> [<alert text>]   the second-screen dash page (older phones)
//   DASH2 / DASH3 ...                                     the phone-style Dash page (v2.1.54, see DetectorLink.dashPanels)
//   DASH4 <n>|LABEL,value,unit,min,max,sev|...            up to four simple gauges instead (v2.1.67; DASH4 0: the full Dash)
//   WF <hex>        one Scan pass for the waterfall page: a hex digit (0-F) per channel, at most 80
//   WF, WFB, WFT                      ignored since fw 1.1 (the Radio scan page was removed)
//   DIM <auto|on|off> [<dark>]   screen dimming by the light sensor (dark: the reading that counts as dark)
//   HUB 1 | HUB 0   sensor hub on/off: forward RuuviTag, Govee, Mopeka and BLE TPMS adverts (TDD1,sen,...) so the
//                   phone's own Bluetooth doesn't have to scan for them
//   SOS SENT | SOS FAIL <why> | SOS CANCELLED | SOS 0   the phone's answer to the emergency button (SOS 0: cancelled on the phone)
//
// The emergency button (the BOOT button on the back; the other one, RESET, restarts the board and can't be read):
//   fw 2.24 (owner): BOOT (PRG on the Heltec V4): a press = next screen, a 1 s hold = screen off, 10 s soon after
//   power-up = forget the paired phone. The button no longer starts an emergency (fw 2.17-2.23 did, with 3 s holds).
//   A press at any other time: on the Heltec V4's OLED, wake it or go to its next page (summary, recent finds, LoRa,
//   this detector; back to the summary after 2 min); on a main screen, turn it off or back on.
//
// v2.1.67 (owner: a production-grade screen like Trail Dash): a tab bar along the bottom (Detect, Dash, Radio and a
// settings gear); tap a group tile or a Recent row for what it is, its address, signal, channel and how often it was
// heard; a tracker heard more than once can be marked Known (saved on the board, up to 12). A known tracker gets no
// light, count, Recent row or phone pin: it's only logged, as TDD1,known,<KIND>,<mac>,<rssi>,<channel>,<detail>, at
// most every 5 min. Settings: screen brightness, the detection light, known trackers, touch calibration, about.
// Touch is calibrated on first start (three targets) and again from Settings.
#include <Arduino.h>
#include <esp_mac.h>   // 0.0.33b: esp_read_mac for the ID in the Bluetooth name
#include <NimBLEDevice.h>
#include "gfx.h"   // fw 2.3: LovyanGFX on every board (was TFT_eSPI), plus the board profile
#include <WiFi.h>
#include <esp_wifi.h>
#ifndef TD_HOST
#include <esp_now.h>            // 0.0.2b: the direct Wi-Fi hop between detectors
#endif
#ifndef TD_HOST
#include <esp_sleep.h>          // fw 2.69: the power button
#if !defined(TD_HOST)
#include <esp_system.h>         // 0.0.10b: esp_reset_reason
#endif
#include <driver/rtc_io.h>
#endif
#ifndef TD_HOST
#include <soc/soc_caps.h>   // fw 2.4: SOC_WIFI_SUPPORT_5G
#endif
#include <SD.h>
#if TD_SD_MMC
#include <SD_MMC.h>   // fw 2.29: boards whose card slot is SDMMC (Freenove S3 2.8")
#define SDFS SD_MMC
#else
#define SDFS SD
#endif
#include <FFat.h>      // fw 2.32: the catch-up log in the board's own flash when there's no microSD
#include <LittleFS.h>
#include <SPI.h>
#include <Preferences.h>
#include "core/classify.h"
#include "core/crumbs.h"   // 0.0.7b: crash breadcrumbs, owner coming back
#include "core/wifinets.h"
#include "core/fleetlora.h"   // fw 2.94
#include "core/wifilink.h"    // 0.0.2b
#include "core/gwproto.h"     // fw 2.95
#ifndef TD_HOST
#include <WiFiClientSecure.h>
#include "core/gwca.h"
#endif   // fw 2.66
#include "core/blenear.h"    // fw 2.72
#include "core/history.h"   // fw 1.8: the permanent microSD history
#include "core/lowbatt.h"   // fw 2.78
#include "core/gauges.h"    // fw 2.2: the app's gauge list and the four picks
#include "truck_art.h"   // v2.1.54: the phone's cartoon 4Runner (generated by tools/make_truck_art.py)
#ifdef ESP_PLATFORM
#include <esp_random.h>   // the hardware random number generator (true random while the radio is on)
#endif
#if TD_HAS_MESH
#include "v4/meshlink.h"   // fw 2.7: the Meshtastic node on UART1
#include "v4/meshalert.h"
#include "v4/meshproto.h"
#endif
#include "v4/addons.h"   // fw 2.36: optional CC1101 / PN532 / IR add-ons (stubs on boards without them)
#if TD_HAS_OLED || TD_HAS_LORA_RX
#include "v4/lorarx.h"   // fw 2.16: the V4's LoRa radio, listen-only (fw 2.28: any board with one)
#include "core/lora.h"
#include "core/pki.h"   // fw 2.43: direct messages
#include "core/meshradio.h"   // fw 2.81: built-in Meshtastic regions and presets
#include "core/meshcore.h"    // fw 3.02: a MeshCore node on the same radio
#include "core/ed25519.h"
#endif
#include "v4/cst3xx.h"   // fw 2.57: the Waveshare S3 2.8" touch (any board may hold it; only its build calls it)
#include "v4/chsc6x.h"   // fw 2.62: the Heltec V4 touch kit's touch (likewise)
#if TD_HAS_OLED
#include "v4/oled.h"     // fw 2.6: the Heltec V4's status screen
#include "v4/minitouch.h" // fw 2.47: add-on screen touch
#include "v4/status.h"
#include "v4/oledui.h"   // fw 2.55: the designed pages
#endif
#if !defined(TD_HOST) && __has_include("esp_pm.h")
#include "esp_pm.h"         // fw 2.48: CPU 80-160 MHz (every board; Detector Gemini 39: was inside the OLED-only block)
#endif
#include "core/owner.h"    // fw 2.18: one phone per detector
#include "core/guests.h"   // fw 2.40: a guest phone and camp texts
#include "core/ota.h"      // fw 2.20: firmware updates over Bluetooth from the paired phone (Beta)
#include "core/otasig.h"   // fw 2.20: ... and only images signed on the build PC
#if __has_include("otakey.h")
#include "otakey.h"        // written into the sketch by tools/build_all on the build PC: #define TD_OTA_PUBKEY "04..."
#endif
#ifdef ESP_PLATFORM
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>   // fw 2.41: dual boot
#ifndef TD_HOST
#include <esp_task_wdt.h>    // fw 2.58 (Gemini, detector row 46): a stuck loop restarts the detector
#endif
#endif
#include "core/button.h"   // fw 2.17: the BOOT / PRG button: press or hold (every board)
#include "core/oledmenu.h"   // 0.0.17b: the one-button screen menu
#include "core/nmea.h"     // fw 2.28: the GPS boards' own GPS
#include "core/pmu.h"      // fw 2.28: the T-Beams' power chip
#include "core/meshui.h"   // fw 2.49: the T-Deck Plus mesh pages
#include "core/pagerkb.h"  // fw 2.91: the T-Lora Pager keyboard
// 0.0.28b (owner 9:55 AM log: Detector A435 crashed 7 times right after a phone connected, with ~37 KB free; picked
// "Free memory on the V4"): the V4 builds carry ~56 KB more tables than the T-Embed (mesh link, store-and-forward,
// gateway, contacts). On boards with PSRAM those tables live there (EXT_RAM_BSS_ATTR), leaving internal RAM to Bluetooth.
// Nothing touched from an interrupt is moved. Boards without PSRAM keep them in internal RAM as before.
#if defined(BOARD_HAS_PSRAM) && !defined(TD_HOST)
#include <esp_attr.h>
#define TD_PSRAM EXT_RAM_BSS_ATTR
#else
#define TD_PSRAM
#endif
static_assert(sizeof(ART_SIDE) == ART_SIDE_LEN && sizeof(ART_REAR) == ART_REAR_LEN, "truck_art.h arrays don't match their lengths");

void ownerReset();   // fw 2.18 (defined after the namespace, with the other pairing code)
void powerOff(bool lowBatt = false);     // fw 2.69: the power button (defined after ownerReset); fw 2.77: or a flat battery
// fw 2.85 (owner: "put a detector into deep sleep / power / restart it from the app"): POWER OFF / POWER RESTART from
// the owner's phone (command() is only reached on the owner's proven link or USB), done from loop(), never mid-callback
volatile uint8_t powerAsk = 0;   // 1 = off (deep sleep), 2 = restart
void ownerSave();   // fw 2.34: used by RELAY in command()
void ownPhoneRemember();   // 0.0.41b: the owner's phone's Bluetooth identity, kept through bond tidying
void bondTidy(uint32_t now, bool force);
/** D0.01 (owner 8:33 AM picked "Relaxed detector link" and "Detectors send only events when app is off screen"): the
 *  phone says IDLE 1 when Trail Dash goes off screen and IDLE 0 when it comes back. While idle the link runs at
 *  100-200 ms with 4 skippable events (was 15-30 ms), and routine status lines stay home: band graphs, detector-heard-
 *  detector and GPS-state lines are not sent, GPS and battery once every 5 minutes. Events (finds, alerts, messages)
 *  still go at once. A new link starts not idle. */
namespace phoneIdle {
bool on = false; uint32_t gpsAt = 0, battAt = 0;
bool routine(const char* l, uint32_t now) {
    if (!on) return false;
    if (strncmp(l, "TDD1,sweep900,", 14) == 0 || strncmp(l, "TDD1,rf,sweep,", 14) == 0 || strncmp(l, "TDD1,ddet,", 10) == 0
        || strncmp(l, "TDD1,gpsst,", 11) == 0 || strncmp(l, "TDD1,wlpeer,", 12) == 0) return true;
    if (strncmp(l, "TDD1,gps,", 9) == 0) { if (gpsAt && now - gpsAt < 300000) return true; gpsAt = now | 1; return false; }
    if (strncmp(l, "TDD1,batt,", 10) == 0) { if (battAt && now - battAt < 300000) return true; battAt = now | 1; return false; }
    return false;
}
}  // namespace phoneIdle
void guestPhoneRemember();   // 0.0.41b: and each approved guest phone's
void guestPhoneForget(uint32_t id, bool all);   // 0.0.42b (Gemini detector 101): a removed guest's phone isn't kept
namespace ltx { void command(const char* c); }   // fw 2.35: texting
namespace ltx { void guestSos(const char* c, const char* name); bool floraHears(uint32_t n); }   // fw 2.96, 2.99
namespace ltx { bool fleetPosOn(); void fleetPosSet(bool on); void fleetSos(); }   // 0.0.17b: the screen menu
namespace ltx { void floraHit(uint8_t kind, int rssi, const char* detail, const uint8_t mac[6], bool isNew); void floraRekey(); bool floraRx(const uint8_t* f, size_t n, int rssi, int snr); void floraTick(uint32_t now); }   // fw 2.94
namespace ltx { void gwTick(uint32_t now); void gwHeard(const uint8_t* f, size_t n, uint8_t channel); }   // fw 2.95
namespace mc { void command(const char* c); void load(); void fleetOut(const uint8_t* m, size_t mn); }   // fw 3.02: the MeshCore node (0.0.4b: fleetOut)
void campSend(const char* from, const char* text, uint16_t fromH, bool fleet = true);   // fw 3.04 (below)
namespace saver { extern uint32_t fullUntil; }   // 0.0.2b: battery saver (below)
// 0.0.2b: the direct Wi-Fi hop (below)
namespace wlink { void rekey(); void tick(uint32_t now); bool wantHome(); bool fresh(uint8_t type, uint32_t from, const uint8_t* body, size_t bn);
    bool sendCamp(const uint8_t* body, size_t bn, uint32_t seq, uint16_t fromH); void hit(uint8_t kind, int rssi, const char* detail, const uint8_t mac[6]);
    bool sendFleetEvent(const uint8_t* body, size_t bn); }   // 0.0.9b
namespace trips { void command(const char* c); }   // fw 2.36: camp tripwires
// fw 2.49: the phone's position (MYPOS, every minute from the app on boards with mesh pages; memory only)
double phoneLat = 0, phoneLon = 0; uint32_t phonePosAt = 0;
uint32_t phoneGpsAt = 0;   // fw 2.59 (owner chose, Gemini detector row 50): the paired phone has its own GPS fix (PHONEGPS)
#if TD_MESH_STORE
TD_PSRAM MeshUi::Store meshUi;   // 0.0.28b: in PSRAM on boards that have it. fw 2.49: what the mesh pages show (RAM only); fw 2.91: also the OLED boards' Messages page
#endif
#if TD_MESH_STORE
// fw 2.90: what the Mesh tab asks of the texting code (defined in namespace ltx below); fw 2.91 also the Pager's keyboard
namespace ltx { const char* screenText(const MeshUi::Conv& c, const char* text, uint32_t replyTo, bool withPos, double lat, double lon);
                const char* chanLabel(int i); bool chanSet(int i); bool keyKnown(uint32_t who); bool locShare(); }
#endif
namespace {
#if TD_HAS_OLED
namespace scr { bool active(); void key(omenu::Key k, uint32_t now); void button(TapKey::Ev e, bool early, uint32_t now); }   // 0.0.17b (below)
#endif
#if TD_MESH_STORE && defined(TD_KB_TCA8418)
// fw 2.91 (owner picked "T-Lora Pager: read its keyboard and scroll wheel"): typing a text on the Messages page
namespace pcomp { bool on = false; char draft[MeshUi::TEXT] = ""; char note[48] = ""; uint32_t at = 0, noteAt = 0; int qr = -1; uint8_t convI = 0;
                  const char* label(char* b, size_t n); }
#endif

constexpr uint32_t REPEAT_MS = 15000;
constexpr uint32_t HOP_MS = 250;
const char* SVC_UUID  = "7e1a0001-4c3b-4f6e-9a2d-5351574252f1";
const char* LINE_UUID = "7e1a0002-4c3b-4f6e-9a2d-5351574252f1";
const char* CMD_UUID  = "7e1a0003-4c3b-4f6e-9a2d-5351574252f1";
const char* OTA_UUID  = "7e1a0004-4c3b-4f6e-9a2d-5351574252f1";   // fw 2.20: firmware update chunks (see core/ota.h)
volatile bool campOn = false;
volatile bool campQuiet = false;   // fw 2.30 (Gemini, detector row 22): the app's auto watch: report NEARBY, no detector-side arrival events
volatile int campRssi = -70;

// The emergency button
constexpr int BOOT_BTN = TD_BOOT_PIN;   // fw 2.3: pins from the board profile
constexpr int TOUCH_CLK = TD_T_CLK, TOUCH_MOSI = TD_T_MOSI, TOUCH_MISO = TD_T_MISO, TOUCH_CS = TD_T_CS;
enum class Sos : uint8_t { IDLE, ASK_SEND, ACTIVE, ASK_CANCEL };
Sos sos = Sos::IDLE;
uint32_t sosAskAt = 0;
bool sosPending = false;          // sent while no phone was connected: goes out when one connects
char sosStatus[40] = "";          // the phone's answer, on screen
volatile bool sosRedraw = false;
// The CYD's RGB light (lit low)
constexpr int LED_R = TD_LED_R, LED_G = TD_LED_G, LED_B = TD_LED_B;
// fw 2.4: a pin a board doesn't have is -1, and is left alone
inline void pinOut(int p) { if (p >= 0) pinMode(p, OUTPUT); }
inline void pinW(int p, int v) { if (p >= 0) digitalWrite(p, v); }

NimBLEServer* server = nullptr;
NimBLECharacteristic* lines = nullptr;
volatile bool connected = false;
// 0.0.7b (owner picked "Crash detail"): breadcrumbs kept through a crash or watchdog reset (crumbs.h)
#ifndef RTC_NOINIT_ATTR
#define RTC_NOINIT_ATTR
#endif
RTC_NOINIT_ATTR crumbs::State crumbRtc;
char crumbTail[96] = "";   // the last run's breadcrumbs, for the boot line (only after a crash or watchdog)
#define CRUMB(x) crumbs::put(crumbRtc.at, x)
uint8_t mainId[6] = {0};   // 0.0.7b: the identity address on the main link (ownerReturning)
volatile uint16_t connHandle = 0xFFFF;
// fw 2.76 (owner: "If there's Bluetooth connected, I don't want the screen to turn on at all ... you have to manually
// turn on the screen. If there's no Bluetooth connection to a phone, then it should turn on for alerts"): with a phone on
// Bluetooth, finds, alerts and mesh messages never wake the screen, and it goes dark when the phone connects. The button
// or a tap still turns it on by hand; an SOS and the owner's own button actions (turning off, forgetting) still show.
volatile bool screenOffOnLink = false;   // set by the connect callback, acted on in loop()
uint8_t gpsState();   // fw 2.78 (owner): 0 no GPS, 1 searching (or resting), 2 a fix; defined with the GPS code
bool phoneProven();   // fw 2.78: defined below, once the link and owner state exist
// fw 2.78 (blind review, owner picked "Dark only for your phone"): only the paired phone, on an encrypted link that has
// proven itself, keeps the screen from waking by itself; any other connection (an unproven or stranger's phone) can't
inline bool autoWake() { return !phoneProven(); }

struct Hit { char line[96]; uint8_t kind; bool isNew; bool known; uint8_t mac[6]; };   // fw 2.96: mac, for the fleet's device hash
// fw 2.94: a find line's signal and detail ("TDD1,new,<kind>,<mac>,<dBm>,<ch>,<detail>"), for the fleet over LoRa
int hitRssi(const char* l) { const char* p = l; for (int i = 0; i < 4 && p; i++) { p = strchr(p, ','); if (p) p++; } return p ? atoi(p) : -100; }
const char* hitDetail(const char* l) { const char* p = l; for (int i = 0; i < 6 && p; i++) { p = strchr(p, ','); if (p) p++; } return p ? p : ""; }
QueueHandle_t hits;
volatile bool hubOn = false;
// The second screen: tap the screen (when no emergency question is up) to go Detections -> Dash -> Waterfall
enum class Page : uint8_t { DETECT, DASH, MESH };   // fw 1.1: Radio scan removed; fw 2.49: MESH (T-Deck Plus)
Page page = Page::DETECT;
// v2.1.67: screens over the three pages (the tab bar stays, except while calibrating)
enum class Over : uint8_t { NONE, DETAIL, SETTINGS, KNOWN, CAL, LEARN, PICK, NETS, QMENU, SOSASK, PAIR };   // 0.0.17b: the menu, its SOS question, pairing   // fw 2.66: NETS (Nearby Wi-Fi)   // fw 1.3: LEARN; fw 2.2: PICK (a gauge's picker)
Over over = Over::NONE;
const char* FW_VERSION = "D0.01";   // Dash Detector firmware numbering (own line from v2.1.67 of the app; built in the Trail Dash project chat with the app since fw 2.11)
char dashLine[96] = "";
uint32_t dashAt = 0;
// v2.1.54 (owner: the detector's Dash like the phone's): DASH2 / DASH3 carry the phone Dash's own readings
struct DialV { char label[10]; char value[8]; char unit[6]; float mn, mx; int8_t sev; uint8_t nz; float zf[3], zt[3]; uint8_t zs[3]; };
struct TileV { char label[10]; char value[8]; char unit[6]; int8_t sev; };
struct DashV { bool hasP, hasR; float pitch, roll; int hdg; int8_t psev, rsev; float plim, rlim, margin; DialV dial[3]; TileV tile[4]; char alert[40]; uint32_t at; };
DashV dv = {};
bool dashFull = true;   // the next Dash draw clears the screen first (page just opened)
bool detectFull = true; // fw 1.1: the same for the Detect page (it is otherwise drawn in place)
// fw 2.2 (owner: simplify the Dash to one page of 4 gauges, picked on the board, readings from the app). The four
// presets are gone. The app sends its gauge list (GLIST); the board keeps four picks and tells the app (TDD1,picks);
// the app sends those readings in slot order (DASH4).
Gauges::List glist;
char picks[4][Gauges::ID] = {};
bool picksSet = false;          // the owner has picked on the board (until then the app's own picks show)
int pickSlot = 0, pickPage = 0; // the picker: which gauge, which page of the list
#if TD_HAS_OLED
void oledWake(uint32_t now);   // fw 2.10: the screen saver (defined with oledTick)
void pressOled(uint32_t now);  // fw 2.17: PRG pressed
void oledOffNow();             // fw 2.24: PRG held 1 s
void oledShowNow();            // fw 2.79: panel on now, for a message
bool oledBlankNow(uint32_t now);
#endif
volatile uint32_t meshHelloAt = 0;   // fw 2.7: after the phone connects: the mesh link state, channels and settings
// fw 2.18 (owner: "a detector can only be paired with a single phone at a time"): see core/owner.h
OwnerLock owner;
// fw 2.20: the update goes into the other app slot through the Arduino Update library; the running image stays
// until the new one is complete and its SHA-256 matches (core/ota.h)
#ifdef ESP_PLATFORM
/** fw 2.41: a dual-boot layout's other OTA slot is Meshtastic's: no Bluetooth updates of the detector there (USB). */
inline bool dualBootLayout() { return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, "mesh") != nullptr; }
#endif
struct UpdateSink : OtaSink {
#ifdef ESP_PLATFORM
    bool begin(uint32_t size) override { return !dualBootLayout() && esp_ota_get_next_update_partition(nullptr) != nullptr && Update.begin(size, U_FLASH); }   // fw 2.41: never over Meshtastic
    bool write(const uint8_t* d, size_t n) override { return Update.write(const_cast<uint8_t*>(d), n) == n; }
    bool commit() override { return Update.end(true); }
    void abort() override { Update.abort(); }
#else
    bool begin(uint32_t) override { return false; }   // host sim: no OTA slot
    bool write(const uint8_t*, size_t) override { return false; }
    bool commit() override { return false; }
    void abort() override {}
#endif
} updateSink;
#ifdef TD_OTA_PUBKEY
uint8_t otaPub[65]; const bool otaPubOk = hexBytes(TD_OTA_PUBKEY, otaPub, 65);
bool otaVerify(const uint8_t h[32], const uint8_t s[64]) { return otaPubOk && otaSigVerify(otaPub, h, s); }
OtaSession ota(updateSink, otaVerify, FW_VERSION);   // fw 2.26: signed versions, none older
#else
OtaSession ota(updateSink, nullptr);   // built without a signing key: no Bluetooth updates (cable installs only)
#endif
bool otaCapable() {
#ifdef ESP_PLATFORM
#ifdef TD_OTA_PUBKEY
    return otaPubOk && !dualBootLayout() && esp_ota_get_next_update_partition(nullptr) != nullptr;   // fw 2.41
#else
    return false;
#endif
#else
    return false;
#endif
}
portMUX_TYPE otaMux = portMUX_INITIALIZER_UNLOCKED;
char otaReply[80] = "";            // a line for the phone from the Bluetooth task, sent by the loop
volatile uint32_t otaRestartAt = 0;  // fw 2.20: after a checked update, restart into it
#ifdef ESP_PLATFORM
inline uint32_t rnd32() { return esp_random(); }
#else
inline uint32_t rnd32() { return (uint32_t)rand() * 2654435761u ^ (uint32_t)rand(); }   // host sim only
#endif
volatile uint32_t connGen = 0;
// fw 2.26 (owner: "encrypt the link"): LE Secure Connections, bonded (Just Works: ECDH, so nobody listening nearby can
// read the link). Nothing is sent and no command or update is taken until the link is encrypted; a phone that doesn't
// encrypt within 30 s is dropped (and counts as a failed try).
volatile bool linkSecure = false; volatile uint32_t secureDeadline = 0;
bool phoneProven() { return connected && linkSecure && owner.allows(); }
// fw 2.40 (owner: "a second phone at camp", ESP32-S3 boards): one guest phone beside the owner's (core/guests.h).
// The owner's phone keeps the slot above (connected / connHandle / owner); a guest has its own small slot here.
#ifndef TD_TWO_PHONES
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(TD_HOST)
#define TD_TWO_PHONES 1
#else
#define TD_TWO_PHONES 0
#endif
#endif
Guests guests;
CampLog campLog;
namespace gslot {
volatile uint16_t h = 0xFFFF;
volatile bool secure = false, drop = false;
volatile uint32_t gen = 0, secureDeadline = 0, helloAt = 0, deadline = 0;
NimBLEAddress addr;
Guests::Session s;
}
uint32_t bondsClearAt = 0;   // fw 2.26: after UNCLAIM, once the phone has dropped the link   // fw 2.25: bumped on every connect and disconnect; older queued commands are dropped
volatile uint32_t authHelloAt = 0, authDeadline = 0;   // after connecting: the challenge, and how long the phone has
volatile bool dropLink = false;                        // the loop drops a phone that failed (or ran out of time)
// fw 2.17: the LoRa radio's state, also for the OLED's LoRa page
bool loraOn = false; bool loraJam = false, loraFpv = false;
#if TD_LORA_ADDON
/** fw 2.92 (owner picked "Any touch board + LoRa add-on"): the SX1262 module's pins, saved as "sck,miso,mosi,nss,rst,
 *  busy,dio1,tcxo" (from LORAPINS); used from the next start. A Mesh tab only appears once the module answers. */
void loraPinsLoad() {
    Preferences pr; pr.begin("tdd", true); char v[48] = ""; pr.getString("lpins", v, sizeof v); pr.end();
    int p[8] = { -1, -1, -1, -1, -1, -1, -1, 0 };
    if (sscanf(v, "%d,%d,%d,%d,%d,%d,%d,%d", &p[0], &p[1], &p[2], &p[3], &p[4], &p[5], &p[6], &p[7]) >= 7)
        for (int i = 0; i < 7; i++) LoraRx::addonPins[i] = (int8_t)p[i];
    LoraRx::addonTcxo = (uint8_t)(p[7] >= 0 && p[7] <= 7 ? p[7] : 0);
}
bool loraAddonPin(int p) { for (int i = 0; i < 7; i++) if (LoraRx::addonPins[i] == p && p >= 0) return true; return false; }
#endif
/** fw 2.92: the Mesh tab shows on a board with its own LoRa radio, or with an add-on module that answered. */
bool meshTabOn() {
#if TD_LORA_ADDON
    return loraOn;
#else
    return true;
#endif
}
int oledPage = 0; uint32_t oledPageAt = 0;   // fw 2.17: PRG steps through the OLED's pages; back to the summary after 2 min
volatile uint32_t picksDueAt = 0;   // after connecting: send the picks (and ask for the list) a moment later
/** The next field up to [sep] (the separator is overwritten); empty fields are kept, unlike strtok. */
char* field(char*& p, char sep) {
    char* f = p;
    if (!p) return (char*)"";
    char* e = strchr(p, sep);
    if (e) { *e = 0; p = e + 1; } else p = nullptr;
    return f;
}
void copyField(char* dst, size_t cap, const char* src) { snprintf(dst, cap, "%s", src); }
void parseDial(char* t, DialV& d) {
    char* p = t;
    copyField(d.label, sizeof d.label, field(p, ',')); copyField(d.value, sizeof d.value, field(p, ','));
    copyField(d.unit, sizeof d.unit, field(p, ','));
    d.mn = atof(field(p, ',')); d.mx = atof(field(p, ',')); if (d.mx <= d.mn) d.mx = d.mn + 1;
    d.sev = (int8_t)atoi(field(p, ','));
    d.nz = 0;
    char* z = field(p, ',');
    while (z && *z && d.nz < 3) {
        char* zz = field(z, '/');
        float f = 0, to = 0; int sv = 0;
        if (sscanf(zz, "%f-%f:%d", &f, &to, &sv) == 3) { d.zf[d.nz] = f; d.zt[d.nz] = to; d.zs[d.nz] = (uint8_t)sv; d.nz++; }
    }
}
void parseDash2(const char* c) {
    static char buf[220]; snprintf(buf, sizeof buf, "%s", c);
    char* p = buf;
    const char* ps = field(p, '|'); dv.hasP = ps[0] && ps[0] != 'x'; dv.pitch = atof(ps);
    const char* rs = field(p, '|'); dv.hasR = rs[0] && rs[0] != 'x'; dv.roll = atof(rs);
    dv.hdg = atoi(field(p, '|')); dv.psev = (int8_t)atoi(field(p, '|')); dv.rsev = (int8_t)atoi(field(p, '|'));
    dv.plim = atof(field(p, '|')); dv.rlim = atof(field(p, '|')); dv.margin = atof(field(p, '|'));
    if (dv.plim < 10) dv.plim = 42;
    if (dv.rlim < 10) dv.rlim = 42;
    if (dv.margin < 1) dv.margin = 10;
    for (int i = 0; i < 3; i++) parseDial(field(p, '|'), dv.dial[i]);
}
// v2.1.67 (owner): up to four simple gauges instead of the full Dash, picked in Trail Dash (DASH4)
struct SimpleG { char label[14]; char value[8]; char unit[6]; float mn, mx; int8_t sev; };   // fw 2.2: label 14 (the list's)
SimpleG g4[4]; int g4N = 0; uint32_t g4At = 0;
void parseDash4(const char* c) {
    static char buf[200]; snprintf(buf, sizeof buf, "%s", c);
    char* p = buf;
    const int n = atoi(field(p, '|'));
    g4N = 0;
    for (int i = 0; i < n && i < 4 && p; i++) {
        char* t = field(p, '|'); char* q = t; SimpleG& g = g4[g4N];
        copyField(g.label, sizeof g.label, field(q, ',')); copyField(g.value, sizeof g.value, field(q, ','));
        copyField(g.unit, sizeof g.unit, field(q, ','));
        g.mn = atof(field(q, ',')); g.mx = atof(field(q, ',')); g.sev = (int8_t)atoi(field(q, ','));
        g4N++;
    }
    g4At = millis();
}
void parseDash3(const char* c) {
    static char buf[220]; snprintf(buf, sizeof buf, "%s", c);
    char* p = buf;
    for (int i = 0; i < 4; i++) {
        char* t = field(p, '|'); char* q = t;
        TileV& v = dv.tile[i];
        copyField(v.label, sizeof v.label, field(q, ',')); copyField(v.value, sizeof v.value, field(q, ','));
        copyField(v.unit, sizeof v.unit, field(q, ',')); v.sev = (int8_t)atoi(field(q, ','));
    }
    copyField(dv.alert, sizeof dv.alert, field(p, '|'));
    dv.at = millis();
}
// fw 1.1 (owner): the Radio scan page is removed: the detector is Detect and Dash only (WF lines are ignored)
bool wfFull = true;   // kept so older callers compile; unused
// Auto-dim (the CYD's light sensor on GPIO34: 0 bright, higher darker; backlight PWM on GPIO21)
constexpr int LDR_PIN = TD_LDR_PIN, BL_CH = 0, BL_PIN = TD_BL_PIN;
// Backlight PWM on both Arduino cores: 3.x drives LEDC by pin, 2.x (PlatformIO espressif32 6.x) by channel
static void blBegin() {
    if (BL_PIN < 0) return;   // fw 2.4: no backlight pin (or no screen)
    if (TD_BL_ONOFF) { pinMode(BL_PIN, OUTPUT); return; }   // fw 2.5: a pulse-counting driver (T-Deck): on or off only
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(BL_PIN, 5000, 8);
#else
    ledcSetup(BL_CH, 5000, 8); ledcAttachPin(BL_PIN, BL_CH);
#endif
}
static void blWrite(uint32_t v) {
    if (BL_PIN < 0) return;
    if (TD_BL_ONOFF) { digitalWrite(BL_PIN, v > 0 ? HIGH : LOW); return; }
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BL_PIN, v);
#else
    ledcWrite(BL_CH, v);
#endif
}
enum class Dim : uint8_t { AUTO, ON, OFF };
Dim dimMode = Dim::AUTO;
int darkAt = 800;   // tunable by DIM auto <n>; the phone shows the live reading
float ldr = 0; bool dimmed = false;
// v2.1.55 (owner: the back button just turns the screen off): a short press of BOOT turns the backlight off or back on
// (detection keeps running); a tap on the screen also wakes it, and an emergency question turns it on
bool screenOff = false;
// fw 2.27 (owner chose "Screen off after 5 min quiet"): a screen board's backlight goes off when nothing new has been
// heard for 5 minutes, and comes back for a new find, an alert or a tap. Turned off by hand (the button), it stays off.
constexpr uint32_t QUIET_OFF_MS = 5UL * 60 * 1000;
bool quietOff = false; uint32_t lastNewAt = 0;
// fw 2.58 (Gemini, detector row 48): with the backlight off, the panel itself sleeps too (it keeps what's drawn and
// still takes drawing; the touch chip stays awake so a tap wakes it)
void panelSleep(bool s) {
#if TD_HAS_DISPLAY && !defined(TD_HOST)
    static bool asleep = false;
    if (s == asleep) return;
    asleep = s;
    if (s) touchDev().sleep(); else touchDev().wakeup();
#else
    (void)s;
#endif
}
void setScreen(bool off) {
    screenOff = off; quietOff = false; if (!off) lastNewAt = millis();
    if (!off) panelSleep(false);
    blWrite(off ? 0 : (dimmed ? 18 : 255));
    if (off) panelSleep(true);
}
void heardNew() { lastNewAt = millis(); if (quietOff && autoWake()) setScreen(false); }   // fw 2.76: not with a phone on Bluetooth
// Wi-Fi attack check
Det::DeauthMeter deauth;
Det::DeauthMeter authFlood;   // authentication floods (0xB0): many fake clients hammering an access point
// fw 1.0: more attacks and events (core/classify.h): pairing-popup spam, beacon floods, evil twins and KARMA
// hotspots, Bluetooth and Wi-Fi going quiet together, and someone arriving at camp at night
Det::SpamMeter spam;   portMUX_TYPE spamMux = portMUX_INITIALIZER_UNLOCKED;
Det::FloodMeter flood; portMUX_TYPE floodMux = portMUX_INITIALIZER_UNLOCKED;
Det::MultiSsidMeter multiSsid;   // fw 2.8, guarded by floodMux
Det::WifiNets wifiNets; portMUX_TYPE netsMux = portMUX_INITIALIZER_UNLOCKED;   // fw 2.66: nearby networks (memory only)
Det::BleNear bleNear; portMUX_TYPE bleNearMux = portMUX_INITIALIZER_UNLOCKED;   // fw 2.72: nearby Bluetooth (memory only)
Det::RogueMeter rogue;   // Wi-Fi task only
Det::QuietMeter quiet;
Det::ArrivalMeter arrival;
int hopIdx = 0;
// microSD log of detections while no phone is connected
bool sdOk = false;
uint32_t bootNo = 0;
long epochBase = 0;   // unix seconds at millis() 0, once the phone has sent TIME
long tzOffsetS = 0;   // fw 2.60: the phone's local time offset ("TIME <unix> <minutes>"), for clock times on the screen
File logRead; int logSent = 0; bool logSending = false; bool logToBle = false;   // fw 2.25: who asked
constexpr uint32_t LOG_MAX = 1024UL * 1024UL;
// fw 2.32 (owner: "if the phone disconnects the detector should log everything it can while disconnected"): where the
// catch-up log lives: the microSD card when there is one, else the board's own flash (the FAT area on boards built with
// one, like the Heltec V4's 9 MB; else the LittleFS area). The phone reads it back with LOG either way.
enum class LogStore : uint8_t { Off, OnCard, InFat, InLfs };
LogStore logStore = LogStore::Off;
uint32_t logCap = 0;   // bytes the log may grow to (a part of a small flash area, so the board keeps room)
File logOpen(const char* mode) {
    switch (logStore) {
        case LogStore::OnCard: return SDFS.open("/tdd.log", mode);
        case LogStore::InFat: return FFat.open("/tdd.log", mode);
        case LogStore::InLfs: return LittleFS.open("/tdd.log", mode);
        default: return File();
    }
}
void logRemove() {
    if (logStore == LogStore::OnCard) SDFS.remove("/tdd.log");
    else if (logStore == LogStore::InFat) FFat.remove("/tdd.log");
    else if (logStore == LogStore::InLfs) LittleFS.remove("/tdd.log");
}
void logFlush();   // below: writes the lines waiting in memory
/** At start, after the card: the card if it mounted, else flash (its own file area, formatted the first time; the firmware and settings areas are separate and never touched). */
// fw 2.41 (owner: Dash Detector and full Meshtastic on one board, switched through the app by USB or Bluetooth;
// tools/partitions/dualboot_*.csv): the detector in app0 (ota_0), Meshtastic in "mesh" (ota_1), Meshtastic's own LittleFS
// in "spiffs", the detector's catch-up log in "tddlog". The stock bootloader boots what otadata selects. 0 = no dual-boot
// layout, 1 = layout but no Meshtastic in it yet, 2 = ready to switch.
int dualBoot() {
#ifdef ESP_PLATFORM
    const esp_partition_t* m = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, "mesh");
    if (!m) return 0;
    uint8_t magic = 0; if (esp_partition_read(m, 0, &magic, 1) != ESP_OK) return 1;
    return magic == 0xE9 ? 2 : 1;   // an ESP app image starts 0xE9
#else
    return 0;
#endif
}
void logStoreSetup() {
    if (sdOk) { logStore = LogStore::OnCard; logCap = LOG_MAX; return; }
    if (dualBoot()) {   // fw 2.41: never Meshtastic's own "spiffs"
        if (FFat.begin(true, "/ffat", 10, "tddlog")) { logStore = LogStore::InFat; const uint64_t c = (uint64_t)FFat.totalBytes() * 7 / 10; logCap = (uint32_t)(c < LOG_MAX ? c : LOG_MAX); }
        Serial.printf("TDD1,logstore,%s,%lu\n", logStore == LogStore::InFat ? "flash" : "none", (unsigned long)logCap);
        return;
    }
    if (sdOk) { logStore = LogStore::OnCard; logCap = LOG_MAX; }
    else if (FFat.begin(true)) { logStore = LogStore::InFat; const uint64_t c = (uint64_t)FFat.totalBytes() * 7 / 10; logCap = (uint32_t)(c < LOG_MAX ? c : LOG_MAX); }
    else if (LittleFS.begin(true)) { logStore = LogStore::InLfs; const uint64_t c = (uint64_t)LittleFS.totalBytes() * 7 / 10; logCap = (uint32_t)(c < LOG_MAX ? c : LOG_MAX); }
    Serial.printf("TDD1,logstore,%s,%lu\n", logStore == LogStore::OnCard ? "card" : logStore == LogStore::InFat ? "flash" : logStore == LogStore::InLfs ? "flash" : "none",
        (unsigned long)logCap);
}
// fw 1.8 (owner: keep everything on the card): a permanent history, one file a day in /history, beside the offline
// buffer above (which the phone still collects and clears). Lines wait in RAM and are written in batches.
char histBuf[4096]; size_t histLen = 0; int histLines = 0; uint32_t histAt = 0;
char histFile[40] = "";            // the file the buffered lines belong in
History::Throttle histThr;
int histFiles = 0; uint64_t histBytes = 0;   // for Settings
char userName[21] = "";        // fw 2.60 (owner: a detector renamed in the app shows that name on its own screen too)
char devId[8] = "TD-0000";      // shown on screen and in the advertised name, so the phone shows the same one
char devName[32] = "Dash Detector";   // fw 2.31 (owner): the Dash Detector everywhere (fw 2.13-2.30 said Trail Dash Detector); made by Rockcat Labs
// Raw lines (Remote ID, hub sensors): longer, fewer, each address at most every [gap] ms
struct Raw { char line[540]; };
QueueHandle_t raws;
struct RawSeen { uint8_t mac[6]; uint32_t at; };
RawSeen rawSeen[48];
int rawNext = 0;
portMUX_TYPE rawMux = portMUX_INITIALIZER_UNLOCKED;
Raw bleRaw, wifiRaw;   // one each for the Bluetooth and Wi-Fi tasks (540 bytes is too much for the Wi-Fi task's stack)
void reportRaw(Raw& r, const char* tag, const uint8_t mac[6], int rssi, int ch, const uint8_t* d, size_t n, uint32_t gap) {
    const uint32_t now = millis();
    bool send = true;
    portENTER_CRITICAL(&rawMux);
    int hit = -1;
    for (int i = 0; i < 48; i++) if (rawSeen[i].at && memcmp(rawSeen[i].mac, mac, 6) == 0) { hit = i; break; }
    if (hit >= 0) { if (now - rawSeen[hit].at < gap) send = false; else rawSeen[hit].at = now; }
    else { RawSeen& r = rawSeen[rawNext]; rawNext = (rawNext + 1) % 48; memcpy(r.mac, mac, 6); r.at = now ? now : 1; }
    portEXIT_CRITICAL(&rawMux);
    if (!send) return;
    if (Det::formatRaw(r.line, sizeof r.line, tag, mac, rssi, ch, d, n) > 0) xQueueSend(raws, &r, 0);
}

// Each address's last line, for "new" and the repeat limit (shared by the Bluetooth and Wi-Fi tasks)
constexpr int SEEN_N = 128;
struct Seen { uint8_t mac[6]; uint32_t at; bool used; };
Seen seen[SEEN_N];
int seenNext = 0;
portMUX_TYPE seenMux = portMUX_INITIALIZER_UNLOCKED;

uint32_t counts[(int)Det::Kind::COUNT] = {0};
// v2.1.67 (owner): known trackers (yours, your group's): remembered by address on the board; logged only.
// fw 1.3 (owner): any device can be known (not just trackers), 48 of them, and "Learn my devices" adds everything
// heard close by over a few minutes.
constexpr int KNOWN_N = 48;
constexpr uint32_t KNOWN_REPEAT_MS = 300000;
struct Known { uint8_t mac[6]; uint8_t kind; uint8_t pad; };
Known known[KNOWN_N]; int knownN = 0;
portMUX_TYPE knownMux = portMUX_INITIALIZER_UNLOCKED;
bool isKnown(const uint8_t mac[6]) {
    bool k = false;
    portENTER_CRITICAL(&knownMux);
    for (int i = 0; i < knownN; i++) if (memcmp(known[i].mac, mac, 6) == 0) { k = true; break; }
    portEXIT_CRITICAL(&knownMux);
    return k;
}
void saveKnown() {
    Preferences pr; pr.begin("tdd", false);
    pr.putUChar("knownN", (uint8_t)knownN); pr.putBytes("known", known, sizeof(Known) * KNOWN_N); pr.end();
}
void loadKnown() {
    Preferences pr; pr.begin("tdd", true);
    const int n = pr.getUChar("knownN", 0);
    const size_t len = pr.getBytesLength("known");   // fw 1.3: older firmware kept 12; read what's there
    if (n > 0 && n <= KNOWN_N && len >= sizeof(Known) * (size_t)n && len <= sizeof known && pr.getBytes("known", known, len) == len) knownN = n;
    pr.end();
}
bool addKnown(const uint8_t mac[6], uint8_t kind) {
    if (isKnown(mac)) return true;
    if (knownN >= KNOWN_N) return false;
    portENTER_CRITICAL(&knownMux);
    memcpy(known[knownN].mac, mac, 6); known[knownN].kind = kind; known[knownN].pad = 0; knownN++;
    portEXIT_CRITICAL(&knownMux);
    saveKnown(); return true;
}
void forgetKnown(int i) {
    if (i < 0 || i >= knownN) return;
    portENTER_CRITICAL(&knownMux);
    memmove(&known[i], &known[i + 1], sizeof(Known) * (knownN - i - 1)); knownN--;
    portEXIT_CRITICAL(&knownMux);
    saveKnown();
}
// fw 1.3: Learn my devices: while it runs, every device heard close by (any detection, plus other gear with a fixed
// address) is collected; at the end they're all added to Known.
volatile bool learning = false;
// fw 2.98 (owner picked Gemini detector 62: background gateway): true while the Starlink check-in runs in its own task;
// the Wi-Fi channel hop waits meanwhile (one radio)
volatile bool gwBusy = false;
uint32_t learnStart = 0, learnUntil = 0; uint8_t learnMin = 5;
constexpr int LEARN_N = KNOWN_N; constexpr int LEARN_RSSI = -75;
Known learnBuf[LEARN_N]; volatile int learnN = 0; int learnAdded = 0, learnSkipped = 0; bool learnDone = false;
portMUX_TYPE learnMux = portMUX_INITIALIZER_UNLOCKED;
void learnHeard(const uint8_t mac[6], uint8_t kind, int rssi) {
    if (!learning || rssi < LEARN_RSSI || isKnown(mac)) return;
    portENTER_CRITICAL(&learnMux);
    bool have = false; for (int i = 0; i < learnN; i++) if (memcmp(learnBuf[i].mac, mac, 6) == 0) { have = true; break; }
    if (!have && learnN < LEARN_N) { memcpy(learnBuf[learnN].mac, mac, 6); learnBuf[learnN].kind = kind; learnBuf[learnN].pad = 0; learnN++; }
    portEXIT_CRITICAL(&learnMux);
}
/** Ends a learn: adds what it heard to Known (as many as fit) and saves once. */
void learnFinish(bool keep) {
    learning = false;
    learnAdded = 0; learnSkipped = 0;
    if (keep) {
        static Known got[LEARN_N];   // fw 2.0: copied under the lock (a scan callback could still be adding one)
        portENTER_CRITICAL(&learnMux);
        const int n = learnN; memcpy(got, learnBuf, sizeof(Known) * (size_t)n);
        portEXIT_CRITICAL(&learnMux);
        for (int i = 0; i < n; i++) {
            if (isKnown(got[i].mac)) continue;
            if (knownN >= KNOWN_N) { learnSkipped++; continue; }
            portENTER_CRITICAL(&knownMux);
            known[knownN] = got[i]; knownN++;
            portEXIT_CRITICAL(&knownMux);
            learnAdded++;
        }
        saveKnown();
    }
    learnDone = keep;
}
bool ledFlash = true;   // v2.1.67: Settings > Detection light
void saveSettings();
// v2.1.54 (owner: a nicer screen): the recent list keeps what it needs to draw a row (kind, short id, detail, signal,
// when), newest first
// v2.1.67: and its full address, Wi-Fi channel, when first heard and how many times, for the detail screen
constexpr int RECENT_N = 12;
struct Recent { uint8_t kind; uint8_t mac[6]; bool hasMac; char id[9]; char detail[20]; int rssi; uint8_t ch; uint32_t at, first; uint16_t hits; };
Recent recent[RECENT_N];
int recentN = 0;
int detailIdx = -1; uint8_t detailKind = 0;   // the open detail: a Recent row, or (-1) a group tile's kind
bool parseMac(const char* s, uint8_t m[6]) {
    unsigned v[6];
    if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
    for (int i = 0; i < 6; i++) m[i] = (uint8_t)v[i];
    return true;
}
void pushRecent(uint8_t kind, const char* id, const char* detail, int rssi, uint8_t ch = 0) {
    uint8_t m[6]; const bool hasMac = parseMac(id, m);
    if (hasMac) for (int i = 0; i < recentN; i++) if (recent[i].hasMac && memcmp(recent[i].mac, m, 6) == 0) {
        // heard again: count it, move it to the top
        Recent r = recent[i]; r.hits++; r.rssi = rssi; r.at = millis(); if (detail[0]) snprintf(r.detail, sizeof r.detail, "%s", detail);
        memmove(&recent[1], &recent[0], sizeof(Recent) * i); recent[0] = r;
        if (detailIdx == i) detailIdx = 0; else if (detailIdx >= 0 && detailIdx < i) detailIdx++;
        return;
    }
    memmove(&recent[1], &recent[0], sizeof(Recent) * (RECENT_N - 1));
    if (detailIdx >= 0) detailIdx = detailIdx + 1 < RECENT_N ? detailIdx + 1 : -1;
    Recent& r = recent[0]; r.kind = kind; r.rssi = rssi; r.at = r.first = millis(); r.hits = 1; r.ch = ch;
    r.hasMac = hasMac; if (hasMac) memcpy(r.mac, m, 6);
    snprintf(r.id, sizeof r.id, "%.8s", id); snprintf(r.detail, sizeof r.detail, "%s", detail);
    if (recentN < RECENT_N) recentN++;
}
bool redraw = true;

/** Queues a detection (any task; never blocks). */
void report(const Det::Result& r, const uint8_t mac[6], int rssi, int channel) {
    if (r.kind == Det::Kind::NONE) return;
    const uint32_t now = millis();
    learnHeard(mac, (uint8_t)r.kind, rssi);   // fw 1.3
    const bool kn = isKnown(mac);   // known (fw 1.3: any device, not just trackers): logged every 5 min, quietly
    bool isNew = true, send = true;
    portENTER_CRITICAL(&seenMux);
    int hit = -1;
    for (int i = 0; i < SEEN_N; i++) if (seen[i].used && memcmp(seen[i].mac, mac, 6) == 0) { hit = i; break; }
    if (hit >= 0) { isNew = false; if (now - seen[hit].at < (kn ? KNOWN_REPEAT_MS : REPEAT_MS)) send = false; else seen[hit].at = now; }
    else { Seen& s = seen[seenNext]; seenNext = (seenNext + 1) % SEEN_N; memcpy(s.mac, mac, 6); s.at = now; s.used = true; }
    portEXIT_CRITICAL(&seenMux);
    if (!send) return;
    Hit h; h.kind = (uint8_t)r.kind; h.isNew = isNew; h.known = kn; memcpy(h.mac, mac, 6);
    Det::formatLine(h.line, sizeof h.line, isNew, r, mac, rssi, channel);
    if (kn) {   // TDD1,new,... / TDD1,seen,... -> TDD1,known,...
        const char* rest = strchr(h.line + 5, ',');
        if (rest) { char t[96]; snprintf(t, sizeof t, "TDD1,known%s", rest); snprintf(h.line, sizeof h.line, "%s", t); }
    }
    xQueueSend(hits, &h, 0);
}

// ---------------------------------------------------------------- fw 2.34: relaying a sibling detector
// Owner: "place detectors further away from camp to extend detection range". With RELAY 1 (from the owner's phone)
// and the fleet key the phone gave every one of its detectors (FLEET, see core/owner.h), this detector connects to a
// sibling it hears advertising (one at a time), proves it's in the same fleet (FAUTH), and passes the sibling's lines
// on as "TDD1,via,<its ID>,<line>": to the phone when it's connected, else into the catch-up log. The sibling gives a
// relay lines only: no commands, no updates, no pairing changes. Its link is encrypted like the phone's.
namespace relay {
bool on = false;                       // saved
NimBLEAddress peer; bool heard = false; uint32_t seenAt = 0; char peerId[10] = "";
NimBLEClient* cl = nullptr; NimBLERemoteCharacteristic* cmdc = nullptr;
uint32_t tryAt = 0, holdUntil = 0, upAt = 0; bool proven = false;
struct Line { char s[240]; };
QueueHandle_t q = nullptr;
char acc[260]; size_t accN = 0;
/** 0.0.15b (owner 5:47 AM picked "Relay freeze guard"; the T-Embed restarted by the watchdog at=relay, cb=scan): the
 *  connect, encryption, service lookup and subscribe to a sibling can each wait on the Bluetooth stack (encryption
 *  with no time limit), which froze loop() until the 30 s watchdog. They run in their own short task now; loop() only
 *  watches it, and drops the attempt after [WORK_MS]. 0 idle, 1 working, 2 up, 3 failed. */
volatile uint8_t work = 0; uint32_t workAt = 0; TaskHandle_t workTask = nullptr;
constexpr uint32_t WORK_MS = 12000;
void workRun(void*);
// the service UUID as it appears in an advert (128-bit, least significant byte first)
const uint8_t SVC_LE[16] = { 0xf1,0x52,0x42,0x57,0x51,0x53,0x2d,0x9a,0x6e,0x4f,0x3b,0x4c,0x01,0x00,0x1a,0x7e };
bool isSibling(const uint8_t* p, size_t n) {
    for (size_t i = 0; i + 16 <= n; i++) if (memcmp(p + i, SVC_LE, 16) == 0) return true;
    return false;
}
void onNotify(NimBLERemoteCharacteristic*, uint8_t* d, size_t n, bool) {   // the Bluetooth task: split into lines, queue
    for (size_t i = 0; i < n; i++) {
        const char ch = (char)d[i];
        if (ch == '\n') { acc[accN] = 0; Line l; strncpy(l.s, acc, sizeof l.s - 1); l.s[sizeof l.s - 1] = 0; accN = 0; if (q && l.s[0]) xQueueSend(q, &l, 0); }
        else if (ch != '\r' && accN < sizeof acc - 1) acc[accN++] = ch;
    }
}
}  // namespace relay

// ---------------------------------------------------------------- Bluetooth: scanning

/** 0.0.14b (owner picked "Instant 'new detector nearby'"): another Dash Detector advertising close by (one that isn't
 *  linked to a phone, so it's free to add). Its scan sees it within a second or two; the phone's own search can take
 *  15-30 s. Noted in the Bluetooth task, told to the owner's phone from loop(), each one at most every 15 s. */
bool ownerHere(); void sendToOwner(const char* line);
namespace ddet {
struct Seen { uint8_t mac[6]; int8_t rssi; uint32_t heardAt, toldAt; bool pending; } seen[4];
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
void heard(const uint8_t mac[6], int rssi) {
    const uint32_t now = millis();
    portENTER_CRITICAL(&mux);
    int k = -1;
    for (int i = 0; i < 4; i++) if (memcmp(seen[i].mac, mac, 6) == 0) { k = i; break; }
    if (k < 0) { k = 0; for (int i = 1; i < 4; i++) if ((int32_t)(seen[i].heardAt - seen[k].heardAt) < 0) k = i; memcpy(seen[k].mac, mac, 6); seen[k].toldAt = 0; }
    seen[k].rssi = (int8_t)(rssi < -127 ? -127 : rssi > 0 ? 0 : rssi); seen[k].heardAt = now | 1;
    if (!seen[k].toldAt || now - seen[k].toldAt >= 15000) seen[k].pending = true;
    portEXIT_CRITICAL(&mux);
}
void tick() {
    if (!ownerHere()) return;
    for (int i = 0; i < 4; i++) {
        portENTER_CRITICAL(&mux); const bool go = seen[i].pending; Seen c = seen[i]; if (go) { seen[i].pending = false; seen[i].toldAt = millis() | 1; } portEXIT_CRITICAL(&mux);
        if (!go) continue;
        char l[48]; snprintf(l, sizeof l, "TDD1,ddet,%02X:%02X:%02X:%02X:%02X:%02X,%d", c.mac[0], c.mac[1], c.mac[2], c.mac[3], c.mac[4], c.mac[5], c.rssi);
        sendToOwner(l);
    }
}
}  // namespace ddet

class ScanCb : public NimBLEScanCallbacks {
    void onResult(const NimBLEAdvertisedDevice* d) override {
        crumbs::put(crumbRtc.cb, "scan");   // 0.0.7b: the Bluetooth task's breadcrumb (left as "scan" if it crashes in here)
        const std::vector<uint8_t>& p = d->getPayload();
        const uint8_t* le = d->getAddress().getVal();   // least significant byte first
        uint8_t mac[6] = { le[5], le[4], le[3], le[2], le[1], le[0] };
        if (d->isConnectable() && relay::isSibling(p.data(), p.size())) ddet::heard(mac, d->getRSSI());   // 0.0.14b
        if (relay::on && relay::isSibling(p.data(), p.size())) {   // fw 2.34: a sibling detector to relay
            relay::peer = d->getAddress(); relay::heard = true; relay::seenAt = millis();
            snprintf(relay::peerId, sizeof relay::peerId, "TD-%02X%02X", le[1], le[0]);
            return;
        }
        // 0.0.29b (owner picked "Fix the T-Embed scan crash": 090D restarted at 10:08 AM with cb=scan): finer crumbs, so the
        // next crash says which step of a scan result it was in, and "scan.ok" once it's done (a crash after that is
        // in the Bluetooth stack, not here). The parsers here passed 400,000 random and broken adverts (test_blefuzz).
        crumbs::put(crumbRtc.cb, "scan.near");
        {   // fw 2.72 (owner): every device for the app's Nearby Bluetooth list (memory only)
            const Det::BleNear::Info bi = Det::BleNear::parse(p.data(), p.size());
            portENTER_CRITICAL(&bleNearMux); bleNear.add(mac, bi, d->getRSSI(), d->isConnectable(), millis()); portEXIT_CRITICAL(&bleNearMux);
        }
        crumbs::put(crumbRtc.cb, "scan.cls");
        Det::Result r = Det::classifyBle(p.data(), p.size(), mac);
        quiet.ble();
        if (d->getRSSI() >= -70 && Det::popupType(p.data(), p.size())) { portENTER_CRITICAL(&spamMux); spam.add(mac, d->getRSSI(), millis()); portEXIT_CRITICAL(&spamMux); }
        if (r.kind == Det::Kind::SKIMMER && d->getRSSI() < -75) r.kind = Det::Kind::NONE;   // only close by (not a passing car)
        const uint8_t* m = nullptr; size_t mn = 0;
        if (r.kind == Det::Kind::DRONE && Det::ridBle(p.data(), p.size(), &m, &mn)) reportRaw(bleRaw, "rid", mac, d->getRSSI(), 0, m, mn, 1000);
        if (hubOn && r.kind == Det::Kind::NONE && Det::hubSensor(p.data(), p.size())) reportRaw(bleRaw, "sen", mac, d->getRSSI(), 0, p.data(), p.size(), 5000);
        // fw 1.3: while learning, your other gear close by too (a public or static address: one that doesn't change)
        if (learning && r.kind == Det::Kind::NONE && d->getRSSI() >= LEARN_RSSI &&
            (d->getAddress().getType() == BLE_ADDR_PUBLIC || (mac[0] & 0xC0) == 0xC0)) learnHeard(mac, (uint8_t)Det::Kind::NEARBY, d->getRSSI());
        // Camp watch: anything else close by, with what it says about itself
        if (r.kind == Det::Kind::NONE && campOn && d->getRSSI() >= campRssi) {
            r.kind = Det::Kind::NEARBY;
            Det::nearbyDetail(r.detail, sizeof r.detail, p.data(), p.size(), d->getAddress().getType() != BLE_ADDR_PUBLIC);
        }
        crumbs::put(crumbRtc.cb, "scan.rep");
        report(r, mac, d->getRSSI(), 0);
        crumbs::put(crumbRtc.cb, "scan.ok");
    }
} scanCb;

// ---------------------------------------------------------------- Bluetooth: the phone link

// fw 2.0: advertising: fast (30-60 ms) for 30 s after start or a disconnect, then 200-300 ms (lighter on the radio
// the scan shares). Managed by the loop only.
volatile bool advKick = false; uint32_t advFastUntil = 0;
void advStart(bool fast) {
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->stop();
    adv->setMinInterval(fast ? 48 : 320); adv->setMaxInterval(fast ? 96 : 480);
    adv->start();
    advFastUntil = fast ? (millis() + 30000) | 1 : 0;
}
// 0.0.17b (owner 10:44 AM: "pair a phone so its not broadcasting to pair all the time"): on the one-button screen boards
// a detector with no phone paired doesn't advertise until Menu > Pair a phone opens a 2-minute window; while it's open
// a new phone pairs with the 6-digit code on the screen (LE Secure Connections with passkey entry, so the link is
// protected against a man in the middle). A board whose screen isn't there keeps advertising as before.
// 0.0.27b (owner 9:2x AM, picked "Require the passkey always": three erased detectors were claimed this morning with no
// numbers): an unclaimed detector that can show a code takes a claim only over a link paired with that code
volatile bool linkMitm = false;
// 0.0.35b (owner 5:44 PM: "I forgot phone on the detectors but I never had to enter a pin to login"): a MITM-protected
// link can come from an older pairing the phone still holds; the first claim now needs a code typed on this link.
// [linkFresh]: this main link was paired just now with the code on the screen (onPassKeyDisplay ran for it).
volatile bool linkFresh = false;
volatile uint32_t passkeyAt = 0;   // when Bluetooth last asked for the on-screen code (a new pairing, not a reconnect)
namespace pairwin {
bool open = false, paired = false; uint32_t until = 0; char code[8] = ""; volatile bool authed = false;
uint8_t fails = 0;   // 0.0.32b: pairing tries without the code while the window is open
bool gated() {
#if TD_HAS_OLED && !TD_HAS_DISPLAY
    return oledPresent();
#else
    return false;
#endif
}
}
namespace pairwin { void rotate(); void failed(); }
/** 0.0.32b (blind review Dec 5): an unclaimed detector that can show a code takes a claim, and serves anything at all,
 *  only over a link paired with that code (OwnerLock::setGate). A board with no screen can't show one. */
bool needsCode() {
#if TD_HAS_DISPLAY
    return true;
#else
    return pairwin::gated();
#endif
}
/** fw 2.40: still advertising while the owner's phone is on, so a guest can join (claimed detectors only). */
bool slotFree() { return (!connected || (TD_TWO_PHONES && owner.claimed() && gslot::h == 0xFFFF)) && (!pairwin::gated() || owner.claimed() || pairwin::open); }
void advTick(uint32_t now) {
    if (advKick) { advKick = false; if (slotFree()) advStart(true); else NimBLEDevice::getAdvertising()->stop(); return; }
    if (advFastUntil && (int32_t)(now - advFastUntil) >= 0) { advFastUntil = 0; if (slotFree()) advStart(false); }
}
// fw 2.25: a phone that fails the challenge twice (wrong answer, or no answer in time) is turned away for a minute,
// so a stranger can't keep the only connection busy and lock the paired phone out
namespace strikes {
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
struct S { uint8_t a[6]; uint8_t n; uint32_t until; } t[4] = {};
NimBLEAddress cur;   // the connected phone's address
int find(const uint8_t* a) { for (int i = 0; i < 4; i++) if (t[i].n && !memcmp(t[i].a, a, 6)) return i; return -1; }
bool blocked(const NimBLEAddress& ad, uint32_t now) {
    portENTER_CRITICAL(&mux); const int i = find(ad.getVal());
    const bool b = i >= 0 && t[i].until && (int32_t)(now - t[i].until) < 0; portEXIT_CRITICAL(&mux); return b;
}
void add(uint32_t now, const NimBLEAddress& who = cur) {   // fw 2.40: the guest slot's phone too
    portENTER_CRITICAL(&mux);
    int i = find(who.getVal());
    if (i < 0) { i = 0; for (int k = 1; k < 4; k++) if (t[k].n == 0 || (t[i].n && t[k].until < t[i].until)) i = k; t[i] = {}; memcpy(t[i].a, who.getVal(), 6); }
    if (t[i].until && (int32_t)(now - t[i].until) >= 0) { t[i].n = 0; t[i].until = 0; }   // the last minute is over: start again
    if (++t[i].n >= 2) t[i].until = (now + 60000) | 1;
    portEXIT_CRITICAL(&mux);
}
}  // namespace strikes
/** 0.0.15b (owner 5:47 AM picked "Harden Bluetooth connect"; Detector 1381 crashed right after a connection on 0.0.11b
 *  and 0.0.14b, cb=connect): a connection, its encryption and its end are no longer handled in the Bluetooth task, where
 *  they changed the link state while loop() was using it. The callbacks only queue them; loop() handles them in order
 *  (linkTick), so the link state is changed by one task. */
struct LinkEv { uint8_t type; uint16_t h; NimBLEAddress addr; uint8_t id[6]; bool enc; bool mitm; };
enum : uint8_t { LE_CONNECT = 1, LE_AUTH = 2, LE_DISCONNECT = 3 };
QueueHandle_t linkQ = nullptr;
volatile uint32_t linkQLost = 0;
void linkPost(const LinkEv& e) {
    if (!linkQ || xQueueSend(linkQ, &e, 0) != pdTRUE) linkQLost++;
}
void linkConnect(NimBLEServer* s, const LinkEv& c) {
    // 0.0.7b (owner's log 5:04 PM: the phone closed the link and came back 2.5 s later, while this detector still held
    // the old link, so it was taken as a second phone and never got the owner's question): the same phone (identity
    // address) coming back while its old link is up drops the old link and takes the main link (ownerReturning)
    // 0.0.22b (owner 7:54 PM picked "Pinpoint it": On me and Embed both crashed at lk.connect at 7:51 PM): a crumb at
    // each step, so the next crash report names the step (lc.*)
    CRUMB("lc.return");
    if (ownerReturning(connected, connHandle, c.h, mainId, c.id)) {
        const uint16_t old = connHandle;
        owner.onDisconnect(); connected = false; phoneIdle::on = false; connHandle = 0xFFFF; linkSecure = false; secureDeadline = 0; authHelloAt = 0; authDeadline = 0;
        CRUMB("lc.retdrop"); s->disconnect(old);
    }
    CRUMB("lc.relay");
    // fw 2.68 (owner: detectors of the same phone talk to each other by default): a sibling relaying this detector
    // never keeps its phone out: when a connection comes in while the main link is a relay, the relay is let go and
    // the newcomer takes the main link (the relay finds this detector again later, if the phone isn't on it)
    if (connected && c.h != connHandle && owner.relay()) {
        const uint16_t old = connHandle;
        owner.onDisconnect(); connected = false; phoneIdle::on = false; connHandle = 0xFFFF; linkSecure = false; secureDeadline = 0; authHelloAt = 0; authDeadline = 0;
        CRUMB("lc.reldrop"); s->disconnect(old);
    }
    CRUMB("lc.second");
    // fw 2.18: one phone at a time: a second connection while one is up is dropped straight away
    if (connected && c.h != connHandle) {
        // fw 2.40: a second phone takes the guest slot (it must prove a guest key or ask the owner to join)
        if (TD_TWO_PHONES && owner.claimed() && gslot::h == 0xFFFF && !strikes::blocked(c.addr, millis())) {
            CRUMB("lc.guest");
            uint8_t n[16]; for (int i = 0; i < 16; i += 4) { const uint32_t r = rnd32(); memcpy(n + i, &r, 4); }
            gslot::s.reset(n); gslot::addr = c.addr; gslot::gen++; gslot::secure = false; gslot::drop = false;
            gslot::helloAt = 0; gslot::deadline = 0; gslot::secureDeadline = (millis() + 30000) | 1;
            gslot::h = c.h;
            CRUMB("lc.gsec"); NimBLEDevice::startSecurity(c.h);
            // 0.0.24b (owner's 10:09 PM log: the Embed crashed at lc.gparam 6 s after starting, the phone on the guest
            // slot): asking for faster link timing while the phone is still pairing ran two link procedures at once.
            // The timing request now waits until the link is encrypted (linkAuth), for both slots
            return;
        }
        CRUMB("lc.full"); s->disconnect(c.h); return;
    }
    CRUMB("lc.block");
    if (owner.claimed() && strikes::blocked(c.addr, millis())) { s->disconnect(c.h); return; }   // fw 2.25
    CRUMB("lc.main");
    strikes::cur = c.addr; connGen++; linkSecure = false; linkMitm = false; linkFresh = false; passkeyAt = 0;
    memcpy(mainId, c.id, 6);   // 0.0.7b: who holds the main link (for ownerReturning)
    connHandle = c.h; connected = true; redraw = true; sosRedraw = true;
    {   // fw 2.18: a fresh challenge for this connection; until it's answered the phone gets nothing
        uint8_t n[16]; for (int i = 0; i < 16; i += 4) { const uint32_t r = rnd32(); memcpy(n + i, &r, 4); }
        CRUMB("lc.onconn"); owner.onConnect(n); owner.setGate(needsCode());   // 0.0.32b
        pairwin::rotate();   // 0.0.32b (blind review): a fresh code for each pairing attempt
        // fw 2.26: the challenge (and its 6 s) once the link is encrypted (onAuthenticationComplete)
        authHelloAt = 0; authDeadline = 0; secureDeadline = (millis() + 30000) | 1;
    }
    CRUMB("lc.sec"); NimBLEDevice::startSecurity(c.h);   // fw 2.26: ask the phone to encrypt (pairs once, then bonded)
    picksDueAt = millis() + 1500; if (!picksDueAt) picksDueAt = 1;   // fw 2.2: once the phone has subscribed
#if TD_HAS_MESH
    meshHelloAt = (millis() + 1500) | 1;   // fw 2.7
#endif
    // fw 2.78 (blind review): the screen no longer goes dark at connect; loop() darkens it once the phone has proven
    // it's ours (encrypted and authenticated), on every board (was the Heltec V4 only)
    // fw 2.0: ask for a 15-30 ms connection interval (phone commands and our lines go out sooner) and a 4 s
    // supervision timeout (a phone that walks away is noticed in seconds, not the default 20+)
    // 0.0.24b: the faster link timing is asked for once encrypted (linkAuth), not while pairing starts (lc.gparam crash)
    CRUMB("lc.done");
    advKick = true;   // fw 2.40: keep advertising for a guest while the slot is free
}
void histAdd(const char* line);   // fw 1.8 (below)
void linkAuth(const LinkEv& c) {   // fw 2.26
    if (c.h == gslot::h) {   // fw 2.40: the guest slot, same rules
        if (!c.enc) return;
        // 0.0.20b (owner's 4:00 PM log: Vehicle answered "busy" to its own phone twice at 3:51 PM and the app gave up):
        // the phone came back while this detector still held its old link, and its new link's identity was only known
        // once encrypted (a private address isn't resolved at connect, so ownerReturning missed it). Now, once the guest
        // slot's link is encrypted and it is the main link's phone, the stale main link is dropped and this one becomes
        // the main link, with a fresh question (no "busy")
        if (ownerReturning(connected, connHandle, c.h, mainId, c.id)) {
            const uint16_t old = connHandle;
            owner.onDisconnect(); linkSecure = false; secureDeadline = 0; authHelloAt = 0; authDeadline = 0; dropLink = false;
            const NimBLEAddress a = gslot::addr;
            gslot::h = 0xFFFF; gslot::gen++; gslot::secure = false; gslot::secureDeadline = 0; gslot::helloAt = 0; gslot::deadline = 0;
            gslot::drop = false; gslot::s = Guests::Session();
            strikes::cur = a; connGen++; memcpy(mainId, c.id, 6); connHandle = c.h; connected = true; redraw = true; sosRedraw = true;
            uint8_t n[16]; for (int i = 0; i < 16; i += 4) { const uint32_t r = rnd32(); memcpy(n + i, &r, 4); }
            owner.onConnect(n); linkMitm = c.mitm; linkFresh = false; owner.setGate(needsCode());   // 0.0.32b; 0.0.35b: a returning link brings no fresh code
            linkSecure = true;
            const uint32_t t = millis(); authHelloAt = (t + 300) | 1; authDeadline = (t + 6000) | 1;
            picksDueAt = t + 1500; if (!picksDueAt) picksDueAt = 1;
#if TD_HAS_MESH
            meshHelloAt = (t + 1500) | 1;   // 0.0.23b (Gemini detector 91): the mesh lines, as on a fresh connect
#endif
            advKick = true;                 // 0.0.23b (Gemini detector 91): the guest slot is free again
            if (server) server->disconnect(old);
            histAdd("TDD1,link,returned");
            return;
        }
        gslot::secure = true; gslot::secureDeadline = 0;
        const uint32_t t = millis(); gslot::helloAt = (t + 300) | 1; gslot::deadline = (t + 6000) | 1;
        CRUMB("la.gparam"); if (server) server->updateConnParams(c.h, 12, 24, 0, 400);   // 0.0.24b: once encrypted
        return;
    }
    if (!connected || c.h != connHandle) return;
    // 0.0.32b (blind review): a pairing while the code is shown that didn't use the code is a failed try: new code, and
    // the window closes after 3
    if (pairwin::open && (!c.enc || !c.mitm)) pairwin::failed();
    if (!c.enc) return;   // not encrypted: secureDeadline drops it
    linkMitm = c.mitm;
    // 0.0.35b: the code counts only if it was asked for during this link's pairing, with the pairing window open
    linkFresh = c.mitm && pairwin::open && passkeyAt && (int32_t)(millis() - passkeyAt) < 120000;
    owner.setGate(needsCode() && !linkFresh);   // 0.0.32b: per main link
    { bool any = false; for (int i = 0; i < 6; i++) if (c.id[i]) { any = true; break; } if (any) memcpy(mainId, c.id, 6); }   // 0.0.20b: the resolved identity
    linkSecure = true; secureDeadline = 0;
    const uint32_t t = millis(); authHelloAt = (t + 300) | 1; authDeadline = (t + 6000) | 1;   // fw 2.25: 6 s (was 15)
    // 0.0.24b (owner's 10:09 PM log, crash at lc.gparam): the 15-30 ms interval and 4 s timeout are asked for here, once
    // the link is encrypted, instead of at connect while pairing was still starting
    CRUMB("la.param"); if (server) server->updateConnParams(c.h, 12, 24, 0, 400);
}
void linkDisconnect(const LinkEv& c) {
    if (c.h == gslot::h) {   // fw 2.40: the guest left
        gslot::h = 0xFFFF; gslot::gen++; gslot::secure = false; gslot::secureDeadline = 0; gslot::helloAt = 0; gslot::deadline = 0;
        gslot::drop = false; gslot::s = Guests::Session(); redraw = true; advKick = true; return;
    }
    if (connected && c.h != connHandle) return;   // fw 2.18: the second phone we turned away
    connected = false; phoneIdle::on = false; connHandle = 0xFFFF; redraw = true; connGen++; linkSecure = false; secureDeadline = 0; linkMitm = false; linkFresh = false;
    owner.onDisconnect(); authHelloAt = 0; authDeadline = 0; dropLink = false;
    if (ota.running()) { ota.cancel(); NimBLEDevice::getScan()->start(0, false, false); }   // fw 2.20: a half update is thrown away
    // fw 2.32 (owner): camp watch keeps running while the phone is away (it was off until the phone came back);
    // arrivals light the detector and go into the catch-up log. Quiet (auto watch) ends: nobody's there to ask.
    campQuiet = false;
    hubOn = false;
    advKick = true;   // fw 2.0: the loop restarts advertising, fast for 30 s so the phone finds us again quickly
}
class ServerCb : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer*, NimBLEConnInfo& c) override {
        crumbs::put(crumbRtc.cb, "connect");
        LinkEv e{}; e.type = LE_CONNECT; e.h = c.getConnHandle(); e.addr = c.getAddress(); memcpy(e.id, c.getIdAddress().getVal(), 6); linkPost(e);
        crumbs::put(crumbRtc.cb, "connect.ok");   // 0.0.25b (owner picked "Crumbs in Bluetooth callbacks"): left ours; a crash after this is in the Bluetooth stack
    }
    void onAuthenticationComplete(NimBLEConnInfo& c) override {
        crumbs::put(crumbRtc.cb, "secured");
        LinkEv e{}; e.type = LE_AUTH; e.h = c.getConnHandle(); e.enc = c.isEncrypted(); e.mitm = c.isAuthenticated(); memcpy(e.id, c.getIdAddress().getVal(), 6); linkPost(e);
        if (pairwin::open && c.isAuthenticated() && passkeyAt) pairwin::authed = true;   // 0.0.17b: paired with the screen's code (0.0.35b: a new pairing)
        // 0.0.32b (blind review 7a): linkMitm is set for the main link only, in linkAuth (it was one flag any link changed)
        crumbs::put(crumbRtc.cb, "secured.ok");   // 0.0.25b
    }
    /** 0.0.35b: Bluetooth asks for the code to show only for a new pairing (never for a reconnect with a stored pairing):
     *  the mark that a code was used on this link. Returns the code on the screen. */
    uint32_t onPassKeyDisplay() override {
        passkeyAt = millis() | 1;
        return pairwin::open ? (uint32_t)strtoul(pairwin::code, nullptr, 10) : 0;
    }
    void onDisconnect(NimBLEServer*, NimBLEConnInfo& c, int) override {
        crumbs::put(crumbRtc.cb, "disconnect");
        LinkEv e{}; e.type = LE_DISCONNECT; e.h = c.getConnHandle(); linkPost(e);
        crumbs::put(crumbRtc.cb, "disconnect.ok");   // 0.0.25b
    }
} serverCb;
void histAdd(const char* line);   // fw 1.8 (below)
namespace pairwin {
void start(uint32_t now) {
    snprintf(code, sizeof code, "%06lu", (unsigned long)(rnd32() % 1000000UL));
    // 0.0.38b (owner 8:04 PM: code typed, "it pairs ... then ... lose connection"): NimBLE asks onPassKeyDisplay for the
    // code only while the fixed passkey is the default 123456; with the code set here the callback never ran, so a real
    // new pairing never counted as fresh (0.0.35b-0.0.37b refused every first claim). The fixed passkey stays the
    // default and onPassKeyDisplay hands over the screen's code.
    NimBLEDevice::setSecurityPasskey(123456);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
    NimBLEDevice::setSecurityAuth(true, true, true);
    open = true; authed = false; paired = false; fails = 0; until = (now + 120000) | 1; advKick = true;
    histAdd("TDD1,pair,open,button");
}
void stop(const char* why) {
    if (!open) return;
    open = false; until = 0; code[0] = 0;
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
    advKick = true;
    char l[40]; snprintf(l, sizeof l, "TDD1,pair,closed,%s", why); histAdd(l);
}
int secsLeft(uint32_t now) { return open ? (int)((int32_t)(until - now) / 1000) : 0; }
/** 0.0.32b (blind review Dec 5): a passkey reused across tries can be worked out a bit at a time, so each pairing try
 *  gets a fresh code (the screen shows the new one). */
void rotate() {
    if (!open) return;
    snprintf(code, sizeof code, "%06lu", (unsigned long)(rnd32() % 1000000UL));
    // 0.0.38b (owner 8:04 PM: code typed, "it pairs ... then ... lose connection"): NimBLE asks onPassKeyDisplay for the
    // code only while the fixed passkey is the default 123456; with the code set here the callback never ran, so a real
    // new pairing never counted as fresh (0.0.35b-0.0.37b refused every first claim). The fixed passkey stays the
    // default and onPassKeyDisplay hands over the screen's code.
    NimBLEDevice::setSecurityPasskey(123456);
    redraw = true;
}
/** A pairing try that didn't use the code: new code; the window closes after 3. */
void failed() {
    if (!open) return;
    if (++fails >= 3) { fails = 0; stop("tries"); return; }
    rotate();
}
}
/** 0.0.15b: the queued connections, encryptions and ends, in order, on loop()'s task. */
void linkTick() {
    if (!linkQ) return;
    LinkEv e;
    for (int k = 0; k < 6 && xQueueReceive(linkQ, &e, 0) == pdTRUE; k++) {
        if (e.type == LE_CONNECT) { CRUMB("lk.connect"); linkConnect(server, e); }
        else if (e.type == LE_AUTH) { CRUMB("lk.auth"); linkAuth(e); }
        else if (e.type == LE_DISCONNECT) { CRUMB("lk.disc"); linkDisconnect(e); }
    }
}

void sendLine(const char* line);
void sendToPhone(const char* line);
void sendToOwner(const char* line);   // fw 2.66: NETS?
void histAdd(const char* line);   // fw 1.8
void histFlush();   // fw 2.41
void drawSos();
// fw 2.19 (owner, for the web flasher's "Find my board"): which board this is, over USB only: printed once at start
// and as the answer to BOARD?. Board ids as in tools/boards.json. Nothing private (no pairing key, no finds).
#ifndef TD_BOARD_ID
#define TD_BOARD_ID "unknown"
#endif
// fw 2.20: a fifth field says whether this flash layout can take updates over Bluetooth (1) or needs a cable install (0)
bool otaCapable();
// fw 2.36: a fifth field lists the add-on radios that answered at start (cc1101+pn532+ir), empty when none
int dualBoot();   // fw 2.41
/** fw 2.62: read once (the partition doesn't change while running; a flash restarts the board). */
int dualCached() { static int v = -1; if (v < 0) v = dualBoot(); return v; }
// fw 2.52 (owner: "would the flasher be able to auto detect between the two?"): the V4 (OLED) build checks at start
// for the touch kit's touch controller (I2C 0x2E on 47/48) and, finding it, names the board heltec_v4_tft, so the app
// installs the touch-kit build. The seventh field is the build that's running (TD_BOARD_ID).
#if defined(TD_BOARD_HELTEC_V4)
bool v4Kit = false;
const char* boardId() { return v4Kit ? "heltec_v4_tft" : TD_BOARD_ID; }
#else
const char* boardId() { return TD_BOARD_ID; }
#endif
/** 0.0.10b: the last start's reason in one word (TD_HOST builds say "host"). */
const char* bootWhy() {
#if defined(TD_HOST)
    return "host";
#else
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power";
        case ESP_RST_EXT: return "button";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "crash";
        case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "watchdog";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_DEEPSLEEP: return "sleep";
        default: return "other";
    }
#endif
}
void boardLine(bool toPhone = false) {
#if defined(TD_BOARD_HELTEC_V4)
    if (v4Kit) { const char* n = "TDD1,note,touch kit found: install the heltec_v4_tft build for its screen";   // fw 2.53 (Detector Gemini 42): with every BOARD? answer
        if (toPhone) sendToPhone(n); else Serial.println(n); }
#endif
    // fw 2.75 (owner: Flash > Dual boot by USB switches sides): the Bluetooth address last, so the app knows which board it is
    const uint8_t* ba = NimBLEDevice::getAddress().getVal();   // least significant byte first
    char l[140]; snprintf(l, sizeof l, "TDD1,board,%s,%s,%d,%s,%d,%s,%02X:%02X:%02X:%02X:%02X:%02X", boardId(), FW_VERSION, otaCapable() ? 1 : 0, Addons::present(), dualBoot(), TD_BOARD_ID,
        ba[5], ba[4], ba[3], ba[2], ba[1], ba[0]);   // fw 2.41: dual boot 0/1/2
    if (toPhone) sendToPhone(l); else Serial.println(l);
    // 0.0.10b (owner picked "1381 drops every 2 min": find the cause): why it last started and how long it has been up,
    // "TDD1,boot,<start number>,<reason>,<seconds up>" (power, button, crash, watchdog, brownout, sleep, software, other)
    { char b[160]; const char* why = bootWhy();
      // 0.0.7b: after a crash or watchdog, where it was (at=, cb=, loops=, heap=) at the end; older apps read the first 5 fields
      snprintf(b, sizeof b, "TDD1,boot,%lu,%s,%lu%s", (unsigned long)bootNo, why, (unsigned long)(millis() / 1000),
          (strcmp(why, "crash") == 0 || strcmp(why, "watchdog") == 0) ? crumbTail : "");
      if (toPhone) sendToPhone(b); else Serial.println(b); }
#if !defined(TD_BAT_ADC) && !defined(TD_BAT_BQ27220)
    // fw 2.86 (owner: "say plainly that it can't be read"): this board has no battery reading
    if (toPhone) sendToPhone("TDD1,batt,none"); else Serial.println("TDD1,batt,none");
#endif
}
uint32_t serialCmdAt = 0;   // last command over USB: a phone on the cable counts as connected for the log
bool phoneLinked() { return connected || (serialCmdAt && millis() - serialCmdAt < 15000); }
/** fw 2.80 (owner: "no updated findings" while the app showed "Checking its pairing…"): the phone actually gets lines
 *  (encrypted, and the phone proved it's ours), or USB is in use. While a link is up but not secured or not proven,
 *  finds went neither to the phone nor into the catch-up log and were lost; now they're logged until it is. */
bool linesReachPhone();

/** A command from the phone (CAMP 1 <rssi> / CAMP 0 / SOS ...). */
#if TD_HAS_MESH
bool meshCommand(const char* c);
#endif
namespace disp { void command(const char* c); void load(); }   // fw 2.45: add-on screens (defined with oledTick)
namespace keys { void command(const char* c); void load(); void tick(uint32_t now); }   // fw 2.47: add-on buttons
void command(const char* c) {
#if TD_HAS_MESH
    if (meshCommand(c)) return;   // fw 2.7
#endif
    if (strncmp(c, "DISP", 4) == 0) { disp::command(c); return; }   // fw 2.45
    if (strncmp(c, "KEYS", 4) == 0) { keys::command(c); return; }   // fw 2.47
#if TD_LORA_ADDON
    // fw 2.92 (owner picked "Any touch board + LoRa add-on"): LORAPINS? | LORAPINS OFF | LORAPINS sck,miso,mosi,nss,rst,busy,dio1[,tcxo]
    if (strncmp(c, "LORAPINS", 8) == 0) {
        Preferences pr;
        if (strcmp(c, "LORAPINS?") == 0) { pr.begin("tdd", true); char v[48] = ""; pr.getString("lpins", v, sizeof v); pr.end();
            char l[96]; snprintf(l, sizeof l, "TDD1,lorapins,%s,%s", v[0] ? v : "off", loraOn ? "on" : "off"); sendToPhone(l); return; }
        if (strcmp(c, "LORAPINS OFF") == 0) { pr.begin("tdd", false); pr.remove("lpins"); pr.end(); sendToPhone("TDD1,lorapins,saved,restart"); return; }
        int p[8] = { -1, -1, -1, -1, -1, -1, -1, 0 };
        const int got = c[8] == ' ' ? sscanf(c + 9, "%d,%d,%d,%d,%d,%d,%d,%d", &p[0], &p[1], &p[2], &p[3], &p[4], &p[5], &p[6], &p[7]) : 0;
        bool ok = got >= 7 && p[7] >= 0 && p[7] <= 7;
        for (int i = 0; i < 7 && ok; i++) { if (p[i] < 0 || p[i] > 48) ok = false; for (int j = 0; j < i; j++) if (p[i] == p[j]) ok = false; }
        if (!ok) { sendToPhone("TDD1,lorapins,error"); return; }
        char v[48]; snprintf(v, sizeof v, "%d,%d,%d,%d,%d,%d,%d,%d", p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
        pr.begin("tdd", false); pr.putString("lpins", v); pr.end();
        sendToPhone("TDD1,lorapins,saved,restart"); return;
    }
#endif
    if (strcmp(c, "POWER OFF") == 0) { powerAsk = 1; return; }       // fw 2.85
    if (strcmp(c, "POWER RESTART") == 0) { powerAsk = 2; return; }   // fw 2.85
    if (strcmp(c, "PHONEGPS") == 0) { phoneGpsAt = millis() | 1; return; }   // fw 2.59: sent every minute while the phone has a fix
    if (strncmp(c, "IDLE ", 5) == 0) {   // D0.01: Trail Dash off screen (1) or back (0)
        const bool idle = c[5] == '1';
        if (idle != phoneIdle::on) { phoneIdle::on = idle; phoneIdle::gpsAt = phoneIdle::battAt = 0;
            if (server && connected && connHandle != 0xFFFF) server->updateConnParams(connHandle, idle ? 80 : 12, idle ? 160 : 24, idle ? 4 : 0, idle ? 600 : 400); }
        return;
    }   // fw 2.59: sent every minute while the phone has a fix
    if (strncmp(c, "MYPOS ", 6) == 0) {   // fw 2.49: the phone's position, for "Send my position" on the board (memory only)
        char* e = nullptr; const double la = strtod(c + 6, &e); const double lo = e ? strtod(e, nullptr) : 0;
        if (la >= -90 && la <= 90 && lo >= -180 && lo <= 180 && !(la == 0 && lo == 0)) { phoneLat = la; phoneLon = lo; phonePosAt = millis() | 1; }
        return;
    }
    if (strncmp(c, "SOS ", 4) == 0) {
        if (strncmp(c + 4, "SENT", 4) == 0) snprintf(sosStatus, sizeof sosStatus, "Beacon sent by Trail Dash");
        else if (strncmp(c + 4, "FAIL", 4) == 0) snprintf(sosStatus, sizeof sosStatus, "NOT SENT: %.24s", strlen(c) > 9 ? c + 9 : "");   // fw 2.0: "SOS FAIL" alone read past the end
        else if (strncmp(c + 4, "CANCELLED", 9) == 0) { sos = Sos::IDLE; snprintf(sosStatus, sizeof sosStatus, "Emergency cancelled"); }
        else if (c[4] == '0') { sos = Sos::IDLE; snprintf(sosStatus, sizeof sosStatus, "Cancelled on the phone"); }
        sosRedraw = true;
        return;
    }
    if (strncmp(c, "TRIP", 4) == 0) { trips::command(c); return; }   // fw 2.36
#if TD_HAS_LORA_RX
    if (strncmp(c, "MC", 2) == 0 && (c[2] == '?' || c[2] == 'N' || c[2] == 'R' || c[2] == 'T' || c[2] == 'D' || c[2] == 'A' || c[2] == 'C')) { mc::command(c); return; }   // fw 3.02
#endif
    if (strncmp(c, "GWON ", 5) == 0 || strncmp(c, "GWWIFI ", 7) == 0 || strncmp(c, "GWTOPIC ", 8) == 0 || strncmp(c, "GWMQ ", 5) == 0 || strcmp(c, "GW?") == 0) { ltx::command(c); return; }   // fw 2.95
    if (c[0] == 'L' && (strncmp(c, "LTX ", 4) == 0 || strcmp(c, "LHELLO") == 0 || strncmp(c, "LNAME ", 6) == 0 || strncmp(c, "LTXC ", 5) == 0
        || strncmp(c, "LPIN ", 5) == 0 || strncmp(c, "LCHAN", 5) == 0 || strncmp(c, "LDM ", 4) == 0 || strcmp(c, "LKEY?") == 0
        || strncmp(c, "LCH", 3) == 0 || strncmp(c, "LRADIO", 6) == 0 || strncmp(c, "LACKS ", 6) == 0 || strncmp(c, "LTRACE ", 7) == 0
        || strncmp(c, "LWPT ", 5) == 0 || strncmp(c, "LTXR ", 5) == 0 || strncmp(c, "LFULL", 5) == 0 || strncmp(c, "LFOCUS ", 7) == 0
        || strncmp(c, "LQR", 3) == 0 || strncmp(c, "LOCSHARE ", 9) == 0 || strncmp(c, "LFL", 3) == 0)) { ltx::command(c); return; }   // fw 2.94: LFL (fleet LoRa)   // fw 2.90   // fw 2.81, 2.82   // fw 2.43: LDM, LKEY?   // fw 2.35 (fw 2.42: LTXC, LPIN, LCHAN)
    if (strcmp(c, "DNAME?") == 0) {   // 0.0.26b: the app asks for the name it keeps (a phone that lost its own copy takes it back)
        char l[48]; snprintf(l, sizeof l, "TDD1,dname,%s", userName); Serial.println(l); sendToPhone(l); return;
    }
    if (strncmp(c, "DNAME", 5) == 0 && (c[5] == ' ' || c[5] == 0)) {   // fw 2.60: the name the app gave it ("DNAME" alone clears it)
        const char* s = c[5] ? c + 6 : ""; int n = 0;
        char nm[sizeof userName];
        for (; *s && n < (int)sizeof nm - 1; s++) if (*s >= 32 && *s < 127) nm[n++] = *s;
        while (n && nm[n - 1] == ' ') n--;
        nm[n] = 0;
        if (strcmp(nm, userName) != 0) {
            snprintf(userName, sizeof userName, "%s", nm);
            Preferences pr; pr.begin("tdd", false); pr.putString("dname", userName); pr.end();
            redraw = true;
        }
        char l[48]; snprintf(l, sizeof l, "TDD1,dname,%s", userName); Serial.println(l); sendToPhone(l); return;
    }
    if (strncmp(c, "SCAN FULL ", 10) == 0) {   // 0.0.2b: full-speed scanning for <minutes> (the app's Wardrive recording); 0 ends it
        const long m = strtol(c + 10, nullptr, 10);
        saver::fullUntil = m > 0 && m <= 240 ? (millis() + (uint32_t)m * 60000UL) | 1 : 0;
        char l[40]; snprintf(l, sizeof l, "TDD1,scanfull,%ld", m > 0 && m <= 240 ? m : 0L); sendToPhone(l); return;
    }
    if (strncmp(c, "RELAY ", 6) == 0) {   // fw 2.34 (owner): relay a sibling detector out of the phone's reach
        relay::on = c[6] == '1'; ownerSave();
        char l[48]; snprintf(l, sizeof l, "TDD1,relay,%s,%s", relay::on ? "on" : "off", owner.hasFleet() ? "fleet" : "nofleet");
        Serial.println(l); sendToPhone(l); return;
    }
    if (strncmp(c, "TIME ", 5) == 0) {
        char* e = nullptr; const long t = strtol(c + 5, &e, 10);
        if (t > 1600000000L) epochBase = t - (long)(millis() / 1000);
        if (e && *e == ' ') { const long m = strtol(e + 1, nullptr, 10); if (m >= -14 * 60 && m <= 14 * 60) tzOffsetS = m * 60; }   // fw 2.60
        return;
    }
    if (strcmp(c, "NETS?") == 0) {   // fw 2.66 (owner: the nearby networks list in the app): the owner's phone only
        static uint32_t at = 0; const uint32_t now = millis();
        if (at && now - at < 3000) return;
        at = now | 1;
        static Det::WifiNets::Net l[Det::WifiNets::N];
        portENTER_CRITICAL(&netsMux); const int m = wifiNets.list(l, Det::WifiNets::N, now); portEXIT_CRITICAL(&netsMux);
        for (int i = 0; i < m; i++) {
            char hx[65]; int k = 0; for (const char* q = l[i].ssid; *q && k < 64; q++) k += snprintf(hx + k, sizeof hx - k, "%02X", (uint8_t)*q);
            hx[k] = 0;
            // fw 2.93: the security code (0 open, 1 WEP, 2 WPA, 3 WPA2, 4 WPA3, 5 WPA2/WPA3) after the name
            char ln[136]; snprintf(ln, sizeof ln, "TDD1,net,%02X:%02X:%02X:%02X:%02X:%02X,%u,%d,%c,%lu,%s,%u", l[i].mac[0], l[i].mac[1], l[i].mac[2], l[i].mac[3],
                l[i].mac[4], l[i].mac[5], l[i].ch, l[i].rssi, l[i].locked ? 'L' : 'O', (unsigned long)((now - l[i].at) / 1000), hx, (unsigned)l[i].sec);
            sendToOwner(ln); Serial.println(ln);   // fw 2.74 (blind review): a phone on USB-C gets it too
        }
        char e[32]; snprintf(e, sizeof e, "TDD1,nets,end,%d", m); sendToOwner(e); Serial.println(e);
        return;
    }
    if (strcmp(c, "BLES?") == 0) {   // fw 2.72 (owner: nearby Bluetooth devices in the app): the owner's phone only
        static uint32_t at = 0; const uint32_t now = millis();
        if (at && now - at < 3000) return;
        at = now | 1;
        static Det::BleNear::Dev l[Det::BleNear::N];
        portENTER_CRITICAL(&bleNearMux); const int m = bleNear.list(l, Det::BleNear::N, now); portEXIT_CRITICAL(&bleNearMux);
        for (int i = 0; i < m; i++) {
            char hx[41]; int k = 0; for (const char* q = l[i].name; *q && k < 40; q++) k += snprintf(hx + k, sizeof hx - k, "%02X", (uint8_t)*q);
            hx[k] = 0;
            char ln[160]; snprintf(ln, sizeof ln, "TDD1,ble,%02X:%02X:%02X:%02X:%02X:%02X,%d,%c,%02X,%04X,%04X,%d,%lu,%s",
                l[i].mac[0], l[i].mac[1], l[i].mac[2], l[i].mac[3], l[i].mac[4], l[i].mac[5], l[i].rssi, l[i].connectable ? 'C' : 'N',
                l[i].flags, l[i].appearance, l[i].company, l[i].hid ? 1 : 0, (unsigned long)((now - l[i].at) / 1000), hx);
            sendToOwner(ln); Serial.println(ln);   // fw 2.74 (blind review): a phone on USB-C gets it too
        }
        char e[32]; snprintf(e, sizeof e, "TDD1,bles,end,%d", m); sendToOwner(e); Serial.println(e);
        return;
    }
    if (strcmp(c, "LOG") == 0) {
        if (logSending) return;
        if (logStore != LogStore::Off) { logFlush(); logRead = logOpen(FILE_READ); logSent = 0; logSending = (bool)logRead; logToBle = connected; }   // fw 2.32: card or flash
        if (!logSending) { Serial.println("TDD1,logend,0"); sendToPhone("TDD1,logend,0"); }
        return;
    }
    // fw 2.17 (owner: "detector only, no gauges"): the Dash page is gone from every screen board; DASH, DASH2-4 and
    // GLIST from older apps are ignored
    if (strncmp(c, "DASH", 4) == 0 || strncmp(c, "GLIST ", 6) == 0) return;
    if (strncmp(c, "WF", 2) == 0) return;   // fw 1.1: Radio scan page removed (WF, WFB, WFT from older apps ignored)
    if (strncmp(c, "DIM ", 4) == 0) {
        dimMode = strncmp(c + 4, "on", 2) == 0 ? Dim::ON : strncmp(c + 4, "off", 3) == 0 ? Dim::OFF : Dim::AUTO;
        const char* sp = strchr(c + 4, ' '); if (sp && atoi(sp + 1) > 0) darkAt = atoi(sp + 1);
        return;
    }
    if (strncmp(c, "CAMP 1", 6) == 0) {
        campOn = true;
        campQuiet = strstr(c + 6, " q") != nullptr;   // fw 2.30: "CAMP 1 <rssi> q" (older firmware ignores the q)
        const int r = atoi(c + 6);
        if (r < -30 && r > -100) campRssi = r;
        Serial.printf("TDD1,camp,on,%d\n", campRssi);
    } else if (strncmp(c, "CAMP 0", 6) == 0) { campOn = false; campQuiet = false; Serial.println("TDD1,camp,off"); }
    else if (strncmp(c, "HUB ", 4) == 0) { hubOn = c[4] == '1'; Serial.println(hubOn ? "TDD1,hub,on" : "TDD1,hub,off"); }
    redraw = true;
}

// fw 2.0: commands from the phone are queued and run by the main loop. They used to run on the Bluetooth task,
// at the same time as the loop drew the Dash from the same numbers, wrote the microSD card (LOG opened it there)
// and saved settings, which also held up the Bluetooth link while flash was written.
constexpr int CMD_MAX = 512;   // a long DASH3 is over 200 characters; Android sends longer writes in parts
struct Cmd { char c[CMD_MAX]; uint32_t gen; uint16_t h; };   // fw 2.40: which phone sent it
QueueHandle_t cmds;
volatile uint32_t cmdDropped = 0;
class CmdCb : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& ci) override {
        crumbs::put(crumbRtc.cb, "cmd");   // 0.0.25b
        static Cmd in;   // (the Bluetooth task's own; too big for its stack)
        const NimBLEAttValue v = c->getValue();
        const size_t n = v.length() < CMD_MAX - 1 ? v.length() : CMD_MAX - 1;
        memcpy(in.c, v.data(), n); in.c[n] = 0;
        for (size_t e = n; e && (in.c[e - 1] == '\n' || in.c[e - 1] == '\r'); e--) in.c[e - 1] = 0;
        in.h = ci.getConnHandle(); in.gen = in.h == gslot::h ? gslot::gen : connGen;
        if (xQueueSend(cmds, &in, 0) != pdTRUE) cmdDropped++;
        crumbs::put(crumbRtc.cb, "cmd.ok");
    }
} cmdCb;

// fw 2.20: firmware chunks from the paired phone only (write with response, so the phone waits for each one)
class OtaCb : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* c, NimBLEConnInfo& ci) override {
        crumbs::put(crumbRtc.cb, "ota");   // 0.0.25b
        if (ci.getConnHandle() != connHandle) return;   // fw 2.40: never from the guest slot
        if (!linkSecure || !owner.claimed() || !owner.allows() || !ota.running()) return;   // fw 2.26: encrypted only
        const NimBLEAttValue v = c->getValue();
        char r[80]; ota.chunk((const uint8_t*)v.data(), v.length(), millis(), r, sizeof r);
        if (r[0]) { portENTER_CRITICAL(&otaMux); strncpy(otaReply, r, sizeof otaReply - 1); portEXIT_CRITICAL(&otaMux); }
    }
} otaCb;

// fw 2.62 (owner: the pairing pop-up for an already paired detector kept coming back): the challenge went out once,
// 300 ms after encryption; a phone still setting up (MTU, services) subscribed after it and never saw it, so the app took
// the link for a lost pairing and dropped the phone's good one. Now it goes out again the moment the phone subscribes.
class LineCb : public NimBLECharacteristicCallbacks {
    void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo& ci, uint16_t sub) override {
        crumbs::put(crumbRtc.cb, "sub");   // 0.0.25b
        if (!(sub & 1)) return;
        const uint32_t t = millis();
        if (ci.getConnHandle() == gslot::h) { if (gslot::secure && gslot::deadline) { gslot::helloAt = (t + 50) | 1; gslot::deadline = (t + 6000) | 1; } return; }   // still unanswered
        if (ci.getConnHandle() != connHandle || !linkSecure || owner.linesOk()) return;
        authHelloAt = (t + 50) | 1; authDeadline = (t + 6000) | 1;
    }
} lineCb;

void startLink() {
    NimBLEDevice::setMTU(247);   // fw 2.0: was 185; 247 fills a data-length-extended packet
    if (!linkQ) linkQ = xQueueCreate(12, sizeof(LinkEv));   // 0.0.15b: connections handled in loop() (linkTick)
    server = NimBLEDevice::createServer();
    server->setCallbacks(&serverCb, false);
    server->advertiseOnDisconnect(false);   // 0.0.18b: advTick() restarts advertising after a drop, through slotFree()
    NimBLEService* svc = server->createService(SVC_UUID);
    lines = svc->createCharacteristic(LINE_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY, 180);
    lines->setCallbacks(&lineCb);   // fw 2.62
    NimBLECharacteristic* cmd = svc->createCharacteristic(CMD_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR, CMD_MAX);
    cmd->setCallbacks(&cmdCb);
    NimBLECharacteristic* otaCh = svc->createCharacteristic(OTA_UUID, NIMBLE_PROPERTY::WRITE, 256);   // fw 2.20
    otaCh->setCallbacks(&otaCb);
    svc->start();
    // 0.0.21b (owner 6:02 PM: "when i try to enter pairing on the v4 .20b it restarts and crashes", the Embed too): since
    // 0.0.18b the boot no longer starts advertising, and advertising's first start is what registered this GATT server.
    // A detector with no phone first advertised from Menu > Pair a phone, with the Bluetooth scan already running, and
    // the server had to be set up then. It is set up here now, before the scan starts, as before 0.0.18b
    server->start();
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    NimBLEAdvertisementData d;
    d.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    d.setCompleteServices(NimBLEUUID(SVC_UUID));
    adv->setAdvertisementData(d);
    NimBLEAdvertisementData sr;
    sr.setName(devName);
    adv->setScanResponseData(sr);
    adv->enableScanResponse(true);
    adv->setConnectableMode(BLE_GAP_CONN_MODE_UND);
    // 0.0.18b (owner 2:33 PM: "Detector paired and I didnt need to enter the code"): the boot started advertising here
    // without asking slotFree(), so a screen board fresh from the web flasher (nothing paired) was open to pairing
    // without Menu > Pair a phone. The loop's first advTick() starts it now, only when slotFree() allows (fast for 30 s)
    advKick = true;
}

/** A line to the phone on both links (USB and Bluetooth). */
void sendLine(const char* line) { Serial.println(line); }

void (*sendHook)(const char*) = nullptr;   // fw 2.7: host tests see what would go to the phone
// fw 2.22 (owner: "detector as tilt sensor"): an optional accelerometer on I2C (MPU-6050 / 6500 / 9250 or ICM-42688,
// address 0x68 or 0x69), bolted to the truck with the detector, so the app's pitch and roll stay right when the phone
// is picked up. While a phone is linked it sends the direction of gravity 5 times a second as
// TDD1,grav,<x>,<y>,<z> (thousandths of a g, the board's own axes); the app levels and smooths it like the phone's
// own sensor (Set level once with the detector mounted). Nothing found: it looks again every 30 s; no line is sent.
// fw 2.54 (owner picked Feature Suggestion 222): also the DA217 (MiraMEMS, address 0x26 / 0x27, chip id 0x13), the
// accelerometer built into Heltec's V4 Expansion Kit and sold as Heltec's Quick Link tilt module. On the kit it sits on
// I2C SDA 4 / SCL 3 (Meshtastic's heltec_v4_tft pins) and uses the second I2C port, since the touch panel holds port 0.
#if defined(TD_IMU_SDA) || defined(TD_IMU_SHARED)
#include <Wire.h>
#ifndef TD_IMU_WIRE
#define TD_IMU_WIRE Wire
#endif
namespace imu {
enum Chip : uint8_t { NONE, MPU, ICM, DA };
TwoWire& W = TD_IMU_WIRE;
Chip chip = NONE; uint8_t addr = 0; uint32_t probeAt = 0, readAt = 0, sendAt = 0; bool begun = false;
float fx = 0, fy = 0, fz = 0; bool have = false;
bool rd(uint8_t reg, uint8_t* b, int n) {
    W.beginTransmission(addr); W.write(reg);
    if (W.endTransmission(false) != 0) return false;
    if (W.requestFrom((int)addr, n) != n) return false;
    for (int i = 0; i < n; i++) b[i] = (uint8_t)W.read();
    return true;
}
bool wr(uint8_t reg, uint8_t v) { W.beginTransmission(addr); W.write(reg); W.write(v); return W.endTransmission() == 0; }
void probe() {
#if !defined(TD_IMU_SHARED)
    if (!begun) { W.begin(TD_IMU_SDA, TD_IMU_SCL); W.setClock(400000); W.setTimeOut(10); begun = true; }
#endif
    static const uint8_t ADDRS[2] = { 0x68, 0x69 };
    for (uint8_t a : ADDRS) {
        addr = a; uint8_t who = 0;
        if (!rd(0x75, &who, 1)) continue;
        if (who == 0x68 || who == 0x70 || who == 0x71 || who == 0x73) {   // MPU-6050 / 6500 / 9250 / 9255: wake, +-2 g, 20 Hz filter
            chip = MPU; wr(0x6B, 0x00); wr(0x1C, 0x00); wr(0x1A, 0x04); have = false; return;
        }
        if (who == 0x47) { chip = ICM; wr(0x4E, 0x0F); have = false; return; }   // ICM-42688: accel + gyro on (+-16 g)
    }
    static const uint8_t DA_ADDRS[2] = { 0x26, 0x27 };   // fw 2.54: DA217
    for (uint8_t a : DA_ADDRS) {
        addr = a; uint8_t id = 0;
        if (!rd(0x01, &id, 1) || id != 0x13) continue;
        chip = DA; wr(0x0F, 0x00); wr(0x10, 0x06); wr(0x11, 0x1C); have = false; return;   // 14 bit +-2 g, 62.5 Hz, awake, 100 Hz filter
    }
    chip = NONE;
}
void tick(uint32_t now) {
    if (!phoneLinked()) return;
    if (chip == NONE) { if (now - probeAt > 30000 || probeAt == 0) { probeAt = now ? now : 1; probe(); } return; }
    if (now - readAt < 40) return;
    readAt = now;
    uint8_t b[6];
    if (!rd(chip == MPU ? 0x3B : chip == DA ? 0x02 : 0x1F, b, 6)) { chip = NONE; probeAt = now; return; }
    const float s = chip == ICM ? 2048.f : 16384.f;   // DA217: 14 bit left-justified at +-2 g reads as 16384 per g
    float x, y, z;
    if (chip == DA) { x = (int16_t)((b[1] << 8) | b[0]) / s; y = (int16_t)((b[3] << 8) | b[2]) / s; z = (int16_t)((b[5] << 8) | b[4]) / s; }   // low byte first
    else { x = (int16_t)((b[0] << 8) | b[1]) / s; y = (int16_t)((b[2] << 8) | b[3]) / s; z = (int16_t)((b[4] << 8) | b[5]) / s; }
    if (!have) { fx = x; fy = y; fz = z; have = true; } else { fx += (x - fx) * 0.3f; fy += (y - fy) * 0.3f; fz += (z - fz) * 0.3f; }
    if (now - sendAt < 200) return;
    // 0.0.42b (owner 5:13 AM: Samsung "Trail Dash is using too much battery in the background"; picked "send tilt only
    // when it changes"): 5 a second only while it moves (15 thousandths of a g, about 1 degree, on any axis); still, once a
    // second, which keeps the app's 2 s "heard" window (and older apps) on the detector's tilt
    const int gx = (int)(fx * 1000), gy = (int)(fy * 1000), gz = (int)(fz * 1000);
    static int sx = 0, sy = 0, sz = 0;
    const bool moved = abs(gx - sx) >= 15 || abs(gy - sy) >= 15 || abs(gz - sz) >= 15;
    if (!moved && now - sendAt < 1000) return;
    sendAt = now; sx = gx; sy = gy; sz = gz;
    char l[48]; snprintf(l, sizeof l, "TDD1,grav,%d,%d,%d", gx, gy, gz);
    sendToPhone(l);
}
}  // namespace imu
#endif

/** fw 2.74: one notification; true when the stack took it (a library whose notify returns nothing counts as taken). */
template <class C> auto notifyChunk(C* c, const uint8_t* p, size_t n, uint16_t h, int) -> decltype(bool(c->notify(p, n, h))) { return c->notify(p, n, h); }
template <class C> bool notifyChunk(C* c, const uint8_t* p, size_t n, uint16_t h, long) { c->notify(p, n, h); return true; }
/** fw 2.40: one line to one connection (lines->notify with no handle would reach every phone subscribed). */
void notifyTo(uint16_t h, const char* line) {
    if (!lines || !server || h == 0xFFFF) return;
    char buf[560];
    int n = snprintf(buf, sizeof buf, "%s\n", line);
    if (n < 0) return;
    if (n >= (int)sizeof buf) { n = (int)sizeof buf - 1; buf[n - 1] = '\n'; }   // fw 2.25: never read past buf
    const uint16_t mtu = server->getPeerMTU(h);
    const int part = (mtu > 23 ? mtu : 23) - 3;
    // fw 2.74 (blind review): NimBLE refuses a notification when its buffers are full (a long list in a burst): wait a
    // moment and try that piece again, so the end of a list or an alert after it isn't lost
    for (int at = 0; at < n; at += part) {
        const size_t len = (size_t)((n - at) < part ? (n - at) : part);
        for (int tries = 0; tries < 4 && !notifyChunk(lines, (const uint8_t*)buf + at, len, h, 0); tries++) delay(12);
    }
}
/** fw 2.40: what a guest phone may see: finds, alerts, camp watch and texts. Never settings, pairing, updates, the
 *  mesh radio's setup (channel keys), known devices or the catch-up log. */
bool guestMay(const char* l) {
    static const char* const OK[] = { "TDD1,new,", "TDD1,seen,", "TDD1,via,", "TDD1,camp,", "TDD1,arrival", "TDD1,quiet",
        "TDD1,jam900", "TDD1,fpv", "TDD1,deauth", "TDD1,authflood", "TDD1,blespam", "TDD1,beaconflood", "TDD1,rf,",
        "TDD1,trip,", "TDD1,nfc,", "TDD1,ir,", "TDD1,ltext,", "TDD1,ltextp,", "TDD1,lpos,", "TDD1,lnode,", "TDD1,sos,", "TDD1,mesh,msg,", "TDD1,mesh,alert,",
        "TDD1,campmsg,", "TDD1,guest,bye" };
    for (const char* p : OK) if (strncmp(l, p, strlen(p)) == 0) return true;
    return false;
}
bool guestOn() { return gslot::h != 0xFFFF && gslot::secure && gslot::s.authed; }
/** fw 2.96: the lines a guest gets because of a permission the owner gave it. Never the owner's DMs (ldm), the
 *  detectors' own positions or settings (flora,st needs fleet commands, as the roll-call's answer). */
bool guestPermMay(const char* l) {
    const uint8_t p = guests.permsOf(gslot::s);
    if ((p & Guests::P_TEXTS) && (strncmp(l, "TDD1,lmsg,", 10) == 0 || strncmp(l, "TDD1,ltx,", 9) == 0)) return true;
    if ((p & Guests::P_TEXTS) && (strncmp(l, "TDD1,mcmsg,", 11) == 0 || strncmp(l, "TDD1,mcsent,", 12) == 0)) return true;   // fw 3.02 (never mcdm)
    if ((p & (Guests::P_FLEET | Guests::P_CMDS | Guests::P_SOS)) && strncmp(l, "TDD1,flora,sos", 14) == 0) return true;
    if ((p & Guests::P_FLEET) && (strncmp(l, "TDD1,flora,ev", 13) == 0 || strncmp(l, "TDD1,flora,pass,", 16) == 0)) return true;
    if ((p & Guests::P_CMDS) && (strncmp(l, "TDD1,flora,st,", 14) == 0 || strncmp(l, "TDD1,flora,cmd,", 15) == 0 || strncmp(l, "TDD1,flora,sent", 15) == 0)) return true;
    return false;
}
/** fw 3.02 (blind review H2): a guest never gets a sibling detector's place: the latitude and longitude of fleet event
 *  and status lines read 0 on a guest's phone (an SOS keeps its exact place, as intended). */
const char* guestScrub(const char* l, char* buf, size_t cap) {
    int la = -1;
    if (strncmp(l, "TDD1,flora,ev", 13) == 0) la = 6; else if (strncmp(l, "TDD1,flora,st,", 14) == 0) la = 7; else return l;
    size_t o = 0; int f = 0;
    for (const char* q = l; *q && o + 2 < cap; q++) {
        if (*q == ',') { f++; buf[o++] = ','; if (f == la || f == la + 1) { buf[o++] = '0'; while (q[1] && q[1] != ',') q++; } continue; }
        buf[o++] = *q;
    }
    buf[o] = 0; return buf;
}
void sendToPhone(const char* line) {
    if (sendHook) sendHook(line);
    // fw 2.74 (blind review): a relayed line ("TDD1,via,<id>,<line>") is checked by what it carries, so a guest never
    // gets a sibling detector's position, battery, tilt or channel settings
    char gsb[360];
    if (guestOn() && !guestMay(line) && guestPermMay(line)) notifyTo(gslot::h, guestScrub(line, gsb, sizeof gsb));   // fw 2.96; fw 3.02: no places
    if (guestOn() && guestMay(line)) {
        const char* inner = line;
        if (strncmp(line, "TDD1,via,", 9) == 0) { const char* c = strchr(line + 9, ','); inner = c ? c + 1 : ""; }
        if (inner == line || (strncmp(inner, "TDD1,via,", 9) != 0 && guestMay(inner))) notifyTo(gslot::h, line);
    }
    if (!connected || !lines || !linkSecure) return;   // fw 2.26: nothing over an unencrypted link
    if (phoneIdle::routine(line, millis())) return;   // D0.01: the owner's phone is off screen
    if (!owner.linesOk() && strncmp(line, "TDD1,auth,", 10) != 0) return;   // fw 2.18: nothing for a phone that isn't ours (fw 2.34: or a proven sibling relay)
    notifyTo(connHandle, line);
}
/** fw 2.40: the owner's phone only (guest requests, the guest list). */
void sendToOwner(const char* line) {
    if (sendHook) sendHook(line);
    char gsb[360];
    if (guestOn() && guestPermMay(line)) notifyTo(gslot::h, guestScrub(line, gsb, sizeof gsb));   // fw 2.96: LoRa texts for a guest allowed them; fw 3.02: no places
    if (connected && linkSecure && owner.claimed() && owner.allows()) notifyTo(connHandle, line);
}
bool ownerHere() { return connected && owner.allows(); }
bool linesReachPhone() {   // fw 2.80: the same checks sendToPhone makes, plus USB
    return (connected && lines && linkSecure && owner.linesOk()) || (serialCmdAt && millis() - serialCmdAt < 15000);
}

#if TD_HAS_MESH
// ---------------------------------------------------------------- fw 2.7: the Meshtastic node on UART1
namespace ui { const char* nameOf(uint8_t kind, const uint8_t mac[6], bool hasMac, bool brief); }
void meshEvents();
size_t meshWrite(const uint8_t* p, size_t n) { return Serial1.write(p, n); }
TD_PSRAM MeshLink meshLink(meshWrite);   // 0.0.28b: in PSRAM on boards that have it (15.5 KB)
MeshAlert meshAlert;
uint16_t meshUnread = 0;
uint32_t meshLogNext = 0;   // MESHLOG?: the next message seq to replay (0 = none)
struct TrackSeen { uint8_t mac[6]; uint32_t first, last; bool used; };
TrackSeen trackSeen[32];   // review: when each tracker was first heard, kept past Recent's 12 rows
uint32_t meshUnix() { return epochBase ? (uint32_t)(epochBase + (long)(millis() / 1000)) : 0; }

void meshLinkLine() {
    char l[64]; snprintf(l, sizeof l, "TDD1,mesh,link,%d,%08lx,%d", meshLink.linked() ? 1 : 0, (unsigned long)meshLink.myNode(), meshLink.nodeCount());
    sendLine(l); sendToPhone(l);
}
void meshChanLines() {
    for (int i = 0; i < meshLink.channelCount(); i++) {
        char l[64]; snprintf(l, sizeof l, "TDD1,mesh,chan,%d,%s", i, meshLink.channelName(i)); sendToPhone(l);
    }
}
void meshCfgLine() {
    const AlertCfg& c = meshAlert.cfg; char l[48];
    snprintf(l, sizeof l, "TDD1,mesh,cfg,%d,%d,%d,%d,%u", c.on, c.tracker, c.attack, c.police, (unsigned)c.channel);
    sendLine(l); sendToPhone(l);
}
void meshMsgLine(const MeshMsg& m) {
    char who[12]; snprintf(who, sizeof who, "%s", m.fromShort); for (char* p = who; *p; p++) if (*p == ',') *p = ' ';
    char l[320];
    snprintf(l, sizeof l, "TDD1,mesh,msg,%lu,%lu,%08lx,%s,%u,%d,%s", (unsigned long)m.seq, (unsigned long)m.unixTime,
             (unsigned long)m.from, who, (unsigned)m.channel, m.dm ? 1 : 0, m.text);
    sendToPhone(l);
}
void meshSent(uint32_t appId, SendState st) {
    static const char* const N[] = { "queued", "ok", "acked", "fail" };
    char l[48]; snprintf(l, sizeof l, "TDD1,mesh,sent,%lu,%s", (unsigned long)appId, N[(int)st]); sendToPhone(l);
}
void meshPost(const char* kind, const char* text) {   // an automatic alert to the owner's channel (only while linked)
    meshLink.sendText(0, meshAlert.cfg.channel, mp::BROADCAST, text, millis()); meshEvents();
    char l[260]; snprintf(l, sizeof l, "TDD1,mesh,alert,%s,%s", kind, text); sendLine(l); sendToPhone(l);
}
/** Every detection and event line the detector produces (from histAdd) is offered to the alert rules. */
void meshOnLine(const char* line) {
    if (!meshLink.linked()) return;   // review: an alert with no mesh would be lost and still use up its 15 min
    char t[220]; const char* kind = nullptr;
    if (meshAlert.fromLine(line, millis(), t, sizeof t, &kind)) meshPost(kind, t);
}
// fw 2.11 (owner): where the mesh position comes from. AUTO (the default): the Meshtastic board's own GPS (the case's
// L76K) while it has a fresh fix, else the phone's. PHONE / NODE: as fw 2.10's switch. Saved as "meshgps" 1 phone,
// 0 node, 2 auto (fw 2.10 boards saved 0 or 1 only when changed, so an unchanged one starts on auto).
enum GpsMode : uint8_t { GPS_NODE = 0, GPS_PHONE = 1, GPS_AUTO = 2 };
uint8_t meshGpsMode = GPS_AUTO;
double phoneLat = 0, phoneLon = 0; uint32_t phoneAt = 0; bool phoneSet = false;   // the phone's last MESHPOS
static double gpsDistM(double la1, double lo1, double la2, double lo2) {
    const double R = 6371000.0, k = M_PI / 180.0, dLa = (la2 - la1) * k, dLo = (lo2 - lo1) * k;
    const double a = sin(dLa / 2) * sin(dLa / 2) + cos(la1 * k) * cos(la2 * k) * sin(dLo / 2) * sin(dLo / 2);
    return 2 * R * atan2(sqrt(a), sqrt(1 - a));
}
/** fw 2.11: in auto mode, is the board's fix the one to use? Fresh (20 min) and, if the phone has a recent fix (2 min),
 *  within 500 m of it: when the board loses lock it keeps re-sending its cached last fix, still marked as GPS. */
bool gpsNodeInUse(uint32_t now, bool fixValid, double fLat, double fLon, uint32_t fixAt,
                  bool phSet, double pLat, double pLon, uint32_t phAt) {
    if (!fixValid || now - fixAt > 1200000UL) return false;
    if (phSet && now - phAt <= 120000UL && gpsDistM(fLat, fLon, pLat, pLon) > 500.0) return false;
    return true;
}
bool meshNodeInUse(uint32_t now) {
    if (meshGpsMode == GPS_PHONE) return false;
    if (meshGpsMode == GPS_NODE) return true;
    const MeshFix& f = meshLink.nodeFix();
    return gpsNodeInUse(now, f.valid, f.lat, f.lon, f.atMs, phoneSet, phoneLat, phoneLon, phoneAt);
}
bool meshNodeWasInUse = false;
void meshGpsLine() {   // fw 2.11: TDD1,mesh,gps,<mode>,<source in use> (fw 2.10 sent the mode only)
    static const char* const N[] = { "node", "phone", "auto" };
    meshNodeWasInUse = meshNodeInUse(millis());
    char l[40]; snprintf(l, sizeof l, "TDD1,mesh,gps,%s,%s", N[meshGpsMode < 3 ? meshGpsMode : 2], meshNodeWasInUse ? "node" : "phone");
    sendLine(l); sendToPhone(l);
}
/** fw 2.11: the position alerts use ("@ lat,lon"): the board's fix while it's the source in use, else the phone's. */
void meshAlertPosition(uint32_t now) {
    const MeshFix& f = meshLink.nodeFix();
    if (meshNodeInUse(now) && f.valid) meshAlert.setPosition(f.lat, f.lon, now);
    else if (phoneSet) meshAlert.setPosition(phoneLat, phoneLon, now);
}
void meshSaveCfg() {
    const AlertCfg& c = meshAlert.cfg; const uint8_t b[5] = { c.on, c.tracker, c.attack, c.police, c.channel };
    Preferences pr; pr.begin("tdd", false); pr.putBytes("meshcfg", b, sizeof b); pr.end();
}
void meshSetup() {
    Serial1.setRxBufferSize(4096);   // review: the node's config dump at link-up is several KB back to back
    Serial1.begin(TD_MESH_BAUD, SERIAL_8N1, TD_MESH_RX, TD_MESH_TX);
#ifdef ESP_PLATFORM
    // fw 2.78 (owner: the wired check said "Data but no Meshtastic frames" with nothing wired): a pull-up holds the
    // receive pin at the idle level, so an unwired pin reads as no data instead of noise (the pin mux is left alone)
    gpio_pullup_en((gpio_num_t)TD_MESH_RX);
    meshLink.seedIds(esp_random());   // review: packet ids must not repeat after a restart (the mesh drops duplicates)
#endif
    uint8_t b[5] = {0, 1, 1, 1, 0};
    Preferences pr; pr.begin("tdd", true);
    if (pr.getBytesLength("meshcfg") == sizeof b) pr.getBytes("meshcfg", b, sizeof b);
    pr.end();
    AlertCfg& c = meshAlert.cfg; c.on = b[0]; c.tracker = b[1]; c.attack = b[2]; c.police = b[3]; c.channel = b[4] < 8 ? b[4] : 0;
    Preferences pg; pg.begin("tdd", true); meshGpsMode = pg.getUChar("meshgps", GPS_AUTO); pg.end();   // fw 2.10 / 2.11
    if (meshGpsMode > GPS_AUTO) meshGpsMode = GPS_AUTO;
}
void meshEvents() {
    MeshEvent e;
    while (meshLink.popEvent(e)) {
        switch (e.kind) {
            case MeshEvent::LINK: meshLinkLine(); break;
            case MeshEvent::CHANNELS: meshChanLines(); break;
            case MeshEvent::MSG: {
                const MeshMsg* m = meshLink.msgBySeq(e.seq);
                if (m) meshMsgLine(*m);
                if (!phoneLinked() && meshUnread < 999) meshUnread++;
#if TD_HAS_OLED
                if (autoWake()) oledWake(millis());   // fw 2.10; fw 2.76: not with a phone on Bluetooth
#endif
                break;
            }
            case MeshEvent::SENT: meshSent(e.appId, e.state); break;
            case MeshEvent::FIX: {   // fw 2.11: the board's own GPS fix, to the phone, and for alerts when it's in use
                const MeshFix& f = meshLink.nodeFix();
                char l[64]; snprintf(l, sizeof l, "TDD1,mesh,fix,%.6f,%.6f,%d", f.lat, f.lon, f.alt); sendToPhone(l);
                meshAlertPosition(millis());
                if (meshNodeInUse(millis()) != meshNodeWasInUse) meshGpsLine();
                break;
            }
        }
    }
}
/** The mesh commands from the phone; true if c was one of them. */
bool meshCommand(const char* c) {
    if (strncmp(c, "MSG ", 4) == 0) {
        char* end; const unsigned long id = strtoul(c + 4, &end, 10);
        const uint32_t appId = end != c + 4 ? (uint32_t)id : 0;
        if (end == c + 4 || *end != ' ') { meshSent(appId, SendState::FAIL); return true; }
        const char* to = end + 1; const char* sp = strchr(to, ' ');
        if (!sp || !sp[1]) { meshSent(appId, SendState::FAIL); return true; }
        if (*to == '!') {
            char* e2; const unsigned long node = strtoul(to + 1, &e2, 16);
            if (e2 != sp || !node) { meshSent(appId, SendState::FAIL); return true; }
            meshLink.sendText(appId, 0, (uint32_t)node, sp + 1, millis()); meshEvents();
        } else {
            char* e2; const long ch = strtol(to, &e2, 10);
            if (e2 != sp || ch < 0 || ch > 7) { meshSent(appId, SendState::FAIL); return true; }
            meshLink.sendText(appId, (int)ch, mp::BROADCAST, sp + 1, millis()); meshEvents();
        }
        return true;
    }
    if (strncmp(c, "MESHPOS ", 8) == 0) {
        double lat, lon, alt; unsigned long t;
        if (sscanf(c + 8, "%lf,%lf,%lf,%lu", &lat, &lon, &alt, &t) == 4 && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 &&
            !(lat == 0 && lon == 0)) {
            phoneLat = lat; phoneLon = lon; phoneAt = millis(); phoneSet = true;   // fw 2.11
            // fw 2.10 / 2.11: forwarded only while the phone is the source in use (else the board's own GPS)
            if (!meshNodeInUse(millis())) meshLink.setPosition(lat, lon, (int)lrint(alt), (uint32_t)t, millis());
            meshAlertPosition(millis());
        }
        return true;
    }
    if (strncmp(c, "MESHLOG?", 8) == 0) { meshLogNext = 1; return true; }
    if (strncmp(c, "MESHGPS", 7) == 0) {   // fw 2.10 / 2.11: MESHGPS auto|phone|node, or MESHGPS? to ask
        const char* v = c + 7; while (*v == ' ') v++;
        int m = -1;
        if (strncmp(v, "phone", 5) == 0) m = GPS_PHONE; else if (strncmp(v, "node", 4) == 0) m = GPS_NODE; else if (strncmp(v, "auto", 4) == 0) m = GPS_AUTO;
        if (m >= 0 && m != meshGpsMode) {
            meshGpsMode = (uint8_t)m; Preferences pr; pr.begin("tdd", false); pr.putUChar("meshgps", meshGpsMode); pr.end();
            meshAlertPosition(millis());
        }
        meshGpsLine(); return true;
    }
    if (strncmp(c, "MESHDIAG?", 9) == 0) {   // fw 2.9: the link check (state, bytes in, good and bad frames, frames out, s since a byte)
        const uint32_t now = millis(), lb = meshLink.lastByteMs();
        char l[96]; snprintf(l, sizeof l, "TDD1,mesh,diag,%s,%lu,%lu,%lu,%lu,%ld", MeshLink::diagName(meshLink.diag(now)),
                             (unsigned long)meshLink.rxBytes(), (unsigned long)meshLink.framesOk(), (unsigned long)meshLink.framesBad(),
                             (unsigned long)meshLink.txFrames(), lb ? (long)((now - lb) / 1000) : -1L);
        sendLine(l); sendToPhone(l); return true;
    }   // replayed 6 a loop pass, like LOG
    if (strncmp(c, "MESHCFG ", 8) == 0) {
        int a, t, w, p, ch;
        if (sscanf(c + 8, "%d,%d,%d,%d,%d", &a, &t, &w, &p, &ch) == 5 && ch >= 0 && ch <= 7) {
            AlertCfg& g = meshAlert.cfg; g.on = a != 0; g.tracker = t != 0; g.attack = w != 0; g.police = p != 0; g.channel = (uint8_t)ch;
            meshSaveCfg();
        }
        meshCfgLine();
        return true;
    }
    return false;
}
void meshLoop(uint32_t now) {
    for (int i = 0; i < 4096 && Serial1.available() > 0; i++) meshLink.feed((uint8_t)Serial1.read(), now);
    meshLink.tick(now, meshUnix());
    meshEvents();
    if (phoneLinked()) meshUnread = 0;
    if (meshLogNext) {   // MESHLOG?: the stored messages, oldest first, 6 a pass
        int sent = 0;
        while (sent < 6) {
            const MeshMsg* m = nullptr;
            for (int i = 0; i < meshLink.msgCount(); i++) if (meshLink.msg(i).seq >= meshLogNext) { m = &meshLink.msg(i); break; }
            if (!m) { meshLogNext = 0; break; }
            meshMsgLine(*m); meshLogNext = m->seq + 1; sent++;
        }
    }
    if (meshHelloAt && connected && (int32_t)(now - meshHelloAt) >= 0) { meshHelloAt = 0; meshLinkLine(); meshChanLines(); meshCfgLine(); meshGpsLine(); }
    static uint32_t gpsCheckAt = 0;   // fw 2.11: in auto, the source changes when the board's fix goes stale or wanders off
    if (now - gpsCheckAt >= 10000) { gpsCheckAt = now; if (meshNodeInUse(now) != meshNodeWasInUse) { meshGpsLine(); meshAlertPosition(now); } }
    static uint32_t scanAt = 0;
    if (now - scanAt >= 30000) {   // trackers that have been with us 20+ minutes
        scanAt = now;
        for (int i = 0; i < recentN; i++) {
            const Recent& r = recent[i];
            if (!r.hasMac || !Det::isTracker((Det::Kind)r.kind)) continue;
            char key[18]; snprintf(key, sizeof key, "%02x:%02x:%02x:%02x:%02x:%02x", r.mac[0], r.mac[1], r.mac[2], r.mac[3], r.mac[4], r.mac[5]);
            // a tracker heard again within 15 min keeps its first time, even if Recent pushed it out and back
            TrackSeen* ts = nullptr; TrackSeen* oldest = &trackSeen[0];
            for (auto& x : trackSeen) {
                if (x.used && memcmp(x.mac, r.mac, 6) == 0) { ts = &x; break; }
                if (!x.used) { if (oldest->used) oldest = &x; } else if (oldest->used && x.last < oldest->last) oldest = &x;
            }
            if (ts && r.at - ts->last > 15 * 60000UL) ts->first = r.first;
            if (!ts) { ts = oldest; memcpy(ts->mac, r.mac, 6); ts->used = true; ts->first = r.first; }
            if (r.first < ts->first && ts->first - r.first < 0x80000000UL) ts->first = r.first;
            ts->last = r.at;
            const TrackSnap t{ ui::nameOf(r.kind, r.mac, true, true), key, isKnown(r.mac), ts->first, r.at };
            char txt[220]; if (meshAlert.fromTracker(t, now, txt, sizeof txt)) meshPost("tracker", txt);
        }
    }
}
#endif

// ---------------------------------------------------------------- Wi-Fi: beacons and probe requests

uint8_t channel = 1;

void IRAM_ATTR onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
    const wifi_promiscuous_pkt_t* p = (const wifi_promiscuous_pkt_t*)buf;
    quiet.wifi();
    const uint8_t* f = p->payload;
    const int len = p->rx_ctrl.sig_len;
    if (type == WIFI_PKT_DATA) {
        // Hidden cameras: a device on any network sending data, by its maker's registered prefix (transmitter)
        if (len < 24) return;
        const uint8_t* tx = f + 10;
        static uint8_t lastCam[6]; static uint32_t lastCamAt = 0;   // a streaming camera sends hundreds a second
        if (millis() - lastCamAt < 1000 && memcmp(lastCam, tx, 6) == 0) return;
        if (Det::cameraMaker(tx) < 0) return;
        memcpy(lastCam, tx, 6); lastCamAt = millis();
        Det::Result r; r.kind = Det::Kind::CAMERA;
        const char* m = Det::cameraMakerName(Det::cameraMaker(tx)); strncpy(r.detail, m, sizeof r.detail - 1);
        report(r, tx, p->rx_ctrl.rssi, p->rx_ctrl.channel);
        return;
    }
    if (type != WIFI_PKT_MGMT) return;
    if (len < 24) return;
    const uint8_t sub = f[0] & 0xF0;
    // deauthentication / disassociation (fw 2.25: locked like flood). 0.0.30b: with who sent it (addr2), its network
    // (addr3) and who it was for (addr1), so the report can name the sender and whether it's a nearby access point
    if (sub == 0xC0 || sub == 0xA0) { portENTER_CRITICAL(&floodMux); deauth.add(f + 10, f + 16, f + 4, p->rx_ctrl.rssi); portEXIT_CRITICAL(&floodMux); return; }
    if (sub == 0xB0) { portENTER_CRITICAL(&floodMux); authFlood.add(); portEXIT_CRITICAL(&floodMux); return; }                // authentication
    if (len < 28) return;
    const uint8_t* m = nullptr; size_t mn = 0;   // Remote ID: beacons and NAN action frames, decoded by the phone
    if ((sub == 0x80 || sub == 0xD0) && Det::ridWifi(f, (size_t)(len - 4), &m, &mn)) reportRaw(wifiRaw, "rid", f + 10, p->rx_ctrl.rssi, p->rx_ctrl.channel, m, mn, 1000);
    int ies;
    if (sub == 0x80 || sub == 0x50) ies = 24 + 12;   // beacon / probe response: timestamp, interval, capabilities
    else if (sub == 0x40) ies = 24;        // probe request
    else return;
    // fw 2.0: room for at least one element header before the 4-byte FCS. (It used to check only ies < len: a
    // 37-39 byte beacon read past the frame, and len - 4 - ies went negative, which the classifier took as a huge
    // length: one short beacon from anyone nearby could crash the board.)
    if (ies + 2 + 4 > len) return;
    const uint8_t* mac = f + 10;           // transmitter (address 2)
    char ssid[33] = {0};
    if (f[ies] == 0 && ies + 2 + f[ies + 1] <= len - 4) {
        const int sl = f[ies + 1] > 32 ? 32 : f[ies + 1];
        memcpy(ssid, f + ies + 2, sl);
    }
    Det::Result r = Det::classifyWifi(ssid, f + ies, (size_t)(len - 4 - ies), mac);   // less the FCS
    if (sub == 0x40 && r.kind == Det::Kind::VEHICLE) r.kind = Det::Kind::NONE;   // fw 2.8: a phone looking for its car's hotspot, not the car
    // fw 2.37: a Wi-Fi skimmer name only from its own beacon and only close by (at the pump, not across the lot)
    if (r.kind == Det::Kind::SKIMMER && (sub == 0x40 || p->rx_ctrl.rssi < -75)) r.kind = Det::Kind::NONE;
    // fw 2.15 (owner): camp watch hears phones over Wi-Fi too: a probe request (a phone looking for a network it knows,
    // as most Androids do even with no service) close enough. The app works out what's new from these.
    // At most 2 a second: phones send probes in bursts on every channel, on a new address each time, and these mustn't
    // crowd the real detections out of the queue or the seen list.
    static uint32_t probeAt = 0;
    if (sub == 0x40 && r.kind == Det::Kind::NONE && campOn && p->rx_ctrl.rssi >= campRssi && millis() - probeAt >= 500) {
        probeAt = millis();
        r.kind = Det::Kind::NEARBY;
        Det::probeDetail(r.detail, sizeof r.detail, ssid, (mac[0] & 0x02) != 0);
    }
    report(r, mac, p->rx_ctrl.rssi, p->rx_ctrl.channel);
    if (sub == 0x80) { portENTER_CRITICAL(&floodMux); flood.add(mac, p->rx_ctrl.rssi); portEXIT_CRITICAL(&floodMux); }
    if (sub == 0x80) {   // fw 2.8: one access point beaconing 3+ network names (WiFi Pineapple SSID pool, KARMA)
        portENTER_CRITICAL(&floodMux); const bool multi = multiSsid.add(mac, ssid, millis()); portEXIT_CRITICAL(&floodMux);
        if (multi) { Det::Result x; x.kind = Det::Kind::WIFI_ATTACK; snprintf(x.detail, sizeof x.detail, "Multi-name AP"); report(x, mac, p->rx_ctrl.rssi, p->rx_ctrl.channel); }
    }
    if (sub == 0x80 || sub == 0x50) {   // fw 1.0: evil twins (an open copy of a secured name) and KARMA hotspots
        const bool secured = (f[24 + 10] & 0x10) != 0;   // capabilities: privacy bit
        // fw 2.93: security read from the elements (beacon/probe answer fixed fields are 12 bytes after the header)
        const uint8_t sec = Det::WifiNets::secOf(f + ies, len - 4 - ies, secured);
        portENTER_CRITICAL(&netsMux); wifiNets.add(mac, ssid, p->rx_ctrl.channel, p->rx_ctrl.rssi, secured, millis(), sec); portEXIT_CRITICAL(&netsMux);   // fw 2.66
        const int rg = rogue.beacon(ssid, strlen(ssid), mac, secured, sub == 0x50, millis(), 4, 60000);
        if (rg) {
            Det::Result x; x.kind = Det::Kind::ROGUE_AP;
            snprintf(x.detail, sizeof x.detail, rg == 1 ? "open copy: %.11s" : "KARMA: answers many", ssid);
            for (char* c = x.detail; *c; c++) if (*c == ',') *c = ' ';
            report(x, mac, p->rx_ctrl.rssi, p->rx_ctrl.channel);
        }
    }
}

// fw 2.4: chips with 5 GHz Wi-Fi (ESP32-C5) also hop the common 5 GHz channels, between the 2.4 GHz busy ones
#if defined(SOC_WIFI_SUPPORT_5G) && SOC_WIFI_SUPPORT_5G
constexpr bool HAS_5G = true;
static const uint8_t HOPS[] = { 1, 6, 11, 36, 2, 3, 1, 6, 11, 40, 4, 5, 1, 6, 11, 44, 7, 8, 1, 6, 11, 48, 9, 10,
                                1, 6, 11, 149, 12, 13, 1, 6, 11, 153, 157, 161, 165, 52, 100 };
#else
constexpr bool HAS_5G = false;
static const uint8_t (&HOPS)[sizeof(Det::HOP_ORDER)] = Det::HOP_ORDER;
#endif

void startWifi() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
#if defined(SOC_WIFI_SUPPORT_5G) && SOC_WIFI_SUPPORT_5G
    esp_wifi_set_band_mode(WIFI_BAND_MODE_AUTO);   // both bands, so 5 GHz channels can be set
#endif
    wifi_promiscuous_filter_t filt = { .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA };
    esp_wifi_set_promiscuous_filter(&filt);
    esp_wifi_set_promiscuous_rx_cb(&onFrame);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
}

// ---------------------------------------------------------------- the emergency button

#if TD_TOUCH_XPT_BITBANG
/** Any touch on the screen (pressure only, so the panel's orientation doesn't matter). Bit-banged XPT2046. */
uint16_t xpt(uint8_t cmd) {
    digitalWrite(TOUCH_CS, LOW);
    for (int i = 7; i >= 0; i--) { digitalWrite(TOUCH_MOSI, (cmd >> i) & 1); digitalWrite(TOUCH_CLK, HIGH); delayMicroseconds(1); digitalWrite(TOUCH_CLK, LOW); delayMicroseconds(1); }
    uint16_t v = 0;
    for (int i = 0; i < 16; i++) { digitalWrite(TOUCH_CLK, HIGH); delayMicroseconds(1); v = (uint16_t)((v << 1) | digitalRead(TOUCH_MISO)); digitalWrite(TOUCH_CLK, LOW); delayMicroseconds(1); }
    digitalWrite(TOUCH_CS, HIGH);
    return (v >> 3) & 0x0FFF;
}
bool touched() { return (int)xpt(0xB0) + 4095 - (int)xpt(0xC0) > 400; }
#elif TD_TOUCH_LGFX
// fw 2.4: capacitive panels (fw 2.5: and XPT2046 on the screen's own bus, raw 0-4095) (CST820 / GT911) through LovyanGFX, read raw (panel pixels, portrait); the same
// three-target calibration maps them to the screen, so a panel mounted turned or mirrored still works.
bool touched() { lgfx::touch_point_t p; return touchDev().getTouchRaw(&p, 1) > 0; }
#elif TD_TOUCH_CST3XX
bool touched() { int x, y; return cst::read(x, y); }   // fw 2.57: the Waveshare board (CST328 or CST3530)
#elif TD_TOUCH_CHSC6X
bool touched() { int x, y; return chs::read(x, y); }   // fw 2.62: the Heltec V4 touch kit
#else
bool touched() { return false; }   // no touch panel
#endif

// v2.1.67 (owner: tap things): where a touch is. The panel's raw X and Y (0xD0, 0x90) are mapped to the screen by a
// calibration from three targets (first start, or Settings > Calibrate touch), which also finds a swapped or
// mirrored panel; until then the usual CYD values in landscape.
struct TouchCal { int16_t x0, x1, y0, y1; uint8_t swap, ok; };
// fw 2.65: a portrait screen keeps its own calibration (one made in landscape would put every tap in the wrong place)
#define TCAL_KEY (TD_UI_H > TD_UI_W ? "tcalp" : "tcal")
#if TD_TOUCH_PIXELS && TD_UI_H > TD_UI_W
TouchCal tcal = { 0, TD_PANEL_W, 0, TD_PANEL_H, 0, 0 };          // fw 2.65: shown portrait (rotation 0): the chip's own pixels
constexpr float CAL_MIN = 0.5f;
#elif TD_TOUCH_PIXELS
TouchCal tcal = { 0, TD_PANEL_H, TD_PANEL_W - 1, -1, 1, 0 };   // portrait panel shown landscape (rotation 1)
constexpr float CAL_MIN = 0.5f;                          // raw units per screen pixel, at least
#else
TouchCal tcal = { 3700, 200, 3800, 240, 0, 0 };
constexpr float CAL_MIN = 3.0f;
#endif
bool touchRaw(int& rx, int& ry) {
    if (!touched()) return false;
    long ax = 0, ay = 0;
#if TD_TOUCH_XPT_BITBANG
    for (int i = 0; i < 4; i++) { ax += xpt(0xD0); ay += xpt(0x90); }
#elif TD_TOUCH_LGFX
    for (int i = 0; i < 4; i++) { lgfx::touch_point_t p; if (!touchDev().getTouchRaw(&p, 1)) return false; ax += p.x; ay += p.y; }
#elif TD_TOUCH_CST3XX
    for (int i = 0; i < 4; i++) { int x, y; if (!cst::read(x, y)) return false; ax += x; ay += y; }
#elif TD_TOUCH_CHSC6X
    for (int i = 0; i < 4; i++) { int x, y; if (!chs::read(x, y)) return false; ax += x; ay += y; }
#endif
    rx = (int)(ax / 4); ry = (int)(ay / 4);
    return touched();   // still pressed: the reading is good
}
bool touchPoint(int& x, int& y) {
    int rx, ry; if (!touchRaw(rx, ry)) return false;
    const int a = tcal.swap ? ry : rx, b = tcal.swap ? rx : ry;
    x = (int)((long)(a - tcal.x0) * TD_UI_W / (tcal.x1 - tcal.x0 ? tcal.x1 - tcal.x0 : 1));
    y = (int)((long)(b - tcal.y0) * TD_UI_H / (tcal.y1 - tcal.y0 ? tcal.y1 - tcal.y0 : 1));
    x = x < 0 ? 0 : x > TD_UI_W - 1 ? TD_UI_W - 1 : x; y = y < 0 ? 0 : y > TD_UI_H - 1 ? TD_UI_H - 1 : y;
    return true;
}
// Calibration: targets 20 px in from three corners (top left, top right, bottom left)
int calStep = 0; int calRaw[3][2];
const int CAL_PT[3][2] = { { 20, 20 }, { TD_UI_W - 20, 20 }, { 20, TD_UI_H - 20 } };
void calFinish() {
    const int dxX = abs(calRaw[1][0] - calRaw[0][0]), dxY = abs(calRaw[1][1] - calRaw[0][1]);
    const uint8_t sw = dxY > dxX ? 1 : 0;   // the raw Y moves with screen X: a swapped panel
    auto A = [&](int i) { return sw ? calRaw[i][1] : calRaw[i][0]; };
    auto B = [&](int i) { return sw ? calRaw[i][0] : calRaw[i][1]; };
    const float sx = (A(1) - A(0)) / (float)(TD_UI_W - 40), sy = (B(2) - B(0)) / (float)(TD_UI_H - 40);   // raw per pixel
    if (fabsf(sx) < CAL_MIN || fabsf(sy) < CAL_MIN) return;   // a bad set of taps: keep the old calibration
    tcal.swap = sw; tcal.ok = 1;
    tcal.x0 = (int16_t)lroundf(A(0) - sx * 20); tcal.x1 = (int16_t)lroundf(A(0) + sx * (TD_UI_W - 20));
    tcal.y0 = (int16_t)lroundf(B(0) - sy * 20); tcal.y1 = (int16_t)lroundf(B(0) + sy * (TD_UI_H - 20));
    Preferences pr; pr.begin("tdd", false); pr.putBytes(TCAL_KEY, &tcal, sizeof tcal); pr.end();
}

void saveSettings() {
    Preferences pr; pr.begin("tdd", false);
    pr.putUChar("dim", (uint8_t)dimMode); pr.putUChar("led", ledFlash ? 1 : 0); pr.end();
}
/** fw 2.2: the picks are kept on the board and told to the phone, which then sends those four readings. */
void savePicks() {
    char sv[80]; Gauges::picksSave(sv, sizeof sv, picks);
    Preferences pr; pr.begin("tdd", false); pr.putString("picks", sv); pr.putUChar("picksSet", 1); pr.end();
}
void sendPicks() {
    if (!picksSet) return;
    char l[96]; Gauges::picksFormat(l, sizeof l, picks);
    Serial.println(l); sendToPhone(l);
}
void loadSettings() {
    Preferences pr; pr.begin("tdd", true);
    const uint8_t d = pr.getUChar("dim", 0); dimMode = d <= 2 ? (Dim)d : Dim::AUTO;
    ledFlash = pr.getUChar("led", 1) != 0;
    {   // fw 2.2: the four gauges picked on the board
        char sv[80] = ""; pr.getString("picks", sv, sizeof sv);
        picksSet = pr.getUChar("picksSet", 0) != 0;
        Gauges::picksParse(sv, picks);
    }
    TouchCal c; if (pr.getBytes(TCAL_KEY, &c, sizeof c) == sizeof c && c.ok) tcal = c;
    pr.end();
}

void sosSend() {
    sos = Sos::ACTIVE;
    snprintf(sosStatus, sizeof sosStatus, connected ? "Sending..." : "No phone: sends when it connects");
    sosPending = !connected;
    const char* l = "TDD1,sos,on";
    sendLine(l); sendToPhone(l); histAdd(l);
    pinW(LED_R, TD_LED_ON); pinW(LED_G, TD_LED_OFF); pinW(LED_B, TD_LED_OFF);   // red stays on while active
}
void sosCancel() {
    sos = Sos::IDLE; sosPending = false;
    snprintf(sosStatus, sizeof sosStatus, "Cancelling...");
    const char* l = "TDD1,sos,off";
    sendLine(l); sendToPhone(l); histAdd(l);
    pinW(LED_R, TD_LED_OFF);
}

bool earlyOn(uint32_t now) { static bool e = true; if (e && now >= 60000UL) e = false; return e; }   // fw 2.47; fw 2.69 (owner): the first minute (was 2 min)
/** fw 2.47: what any button (the board's own, an add-on, a knob, the trackball, touch) does. */
void btnDo(BtnDo d, uint32_t now) {
    (void)now;
    switch (d) {
        case BtnDo::NEXT_SCREEN:
        case BtnDo::PREV_SCREEN:
#if TD_HAS_OLED
            if (!TD_HAS_DISPLAY && scr::active()) {   // 0.0.17b: the strip and menu (a knob turn, an add-on page key)
                if (oledBlankNow(now)) oledWake(now); else scr::key(d == BtnDo::PREV_SCREEN ? omenu::Key::PREV : omenu::Key::NEXT, now);
                break;
            }
            if (!TD_HAS_DISPLAY) {
                if (d == BtnDo::PREV_SCREEN && !oledBlankNow(now)) { const int np = statusPages(Addons::hasNfc() || Addons::hasIr(), TD_MESH_STORE); oledPage = (oledPage + np - 2) % np; }   // fw 2.66: the scan page where fitted
                pressOled(now); break;
            }
#endif
            if (d == BtnDo::PREV_SCREEN) { if (screenOff) setScreen(false); break; }
            setScreen(!screenOff); break;   // v2.1.55 (owner): a main screen turns off (or back on)
        case BtnDo::SCREEN_OFF:   // fw 2.24 (owner): on every board with a BOOT / PRG button, a 1 s hold turns the screen off, or back on
#if TD_HAS_OLED
            if (!TD_HAS_DISPLAY) { if (oledBlankNow(now)) oledWake(now); else oledOffNow(); break; }
#endif
            setScreen(!screenOff); break;
        case BtnDo::FORGET_PHONE: ownerReset(); break;
        case BtnDo::POWER_OFF: if (sos == Sos::IDLE) powerOff(); break;   // fw 2.69: never in the middle of an emergency
        case BtnDo::RESTART: {   // fw 2.47 (owner): a 5 s hold restarts the detector
            const char* l = "TDD1,restart,button";
            Serial.println(l); sendToPhone(l); histAdd(l); histFlush(); delay(300); ESP.restart(); break;
        }
        default: break;
    }
}
/** 0.0.17b (owner 10:33-10:57 AM): what a menu item does, on the one-button screens and the touch screens alike. */
void menuDo(omenu::Act a, uint32_t now) {
    switch (a) {
        case omenu::Act::SOS:   // owner 10:33 AM: "Send SOS with your exact location?", answered on the detector
            if (sos == Sos::IDLE) { histAdd("TDD1,sos,button"); sosSend(); ltx::fleetSos(); }
            break;
        case omenu::Act::CAMP:
            campOn = !campOn; campQuiet = false;
            sendToPhone(campOn ? "TDD1,flora,btn,camp,1" : "TDD1,flora,btn,camp,0");   // the app's Camp watch switch follows
            histAdd(campOn ? "TDD1,camp,on,button" : "TDD1,camp,off,button");
            break;
        case omenu::Act::FLEET_POS: ltx::fleetPosSet(!ltx::fleetPosOn()); break;
        case omenu::Act::PAIR_OPEN: pairwin::start(now); break;
        case omenu::Act::PAIR_CLOSE: pairwin::stop("button"); break;
        case omenu::Act::POWER_OFF: btnDo(BtnDo::POWER_OFF, now); break;
        case omenu::Act::RESTART: btnDo(BtnDo::RESTART, now); break;
        case omenu::Act::SCREEN_OFF: btnDo(BtnDo::SCREEN_OFF, now); break;   // 0.0.19b (owner 2:53 PM): on the Power stop
        // 0.0.31b (owner 1:00 PM: "put a forget phone under the pair a phone. once a phone has been forgotten, a new No
        // phone paired yet screen should pop up"): the menu now shows "No phone paired yet" next (Nav did that)
        case omenu::Act::FORGET: btnDo(BtnDo::FORGET_PHONE, now); break;
        default: break;
    }
}
/** 0.0.17b: the pairing window ends after 2 min, or once a phone has paired with its code (or claimed this detector). */
void pairTick(uint32_t now) {
    static bool claimedAtOpen = false, wasOpen = false;
    if (pairwin::open && !wasOpen) claimedAtOpen = owner.claimed();
    wasOpen = pairwin::open;
    if (!pairwin::open) return;
    if (pairwin::authed || (!claimedAtOpen && owner.claimed())) { pairwin::paired = true; pairwin::stop("paired"); redraw = true; }
    else if (pairwin::secsLeft(now) <= 0) { pairwin::paired = false; pairwin::stop("timeout"); redraw = true; }
#if TD_HAS_DISPLAY
    static int lastS = -1; const int sl = pairwin::secsLeft(now);
    if (over == Over::PAIR && sl != lastS) { lastS = sl; redraw = true; }   // the countdown
#endif
}
/** fw 2.24 (owner: "no SOS anymore"): PRG on the Heltec V4: a press goes to the next screen (or wakes it); a 1 s hold
 *  turns the screen off; 10 s within 2 minutes of power-up forgets the paired phone. The button no longer starts an
 *  emergency (an emergency the phone started still shows and can be cancelled from the phone). */
void sosTick(uint32_t now) {
    const bool early = earlyOn(now);   // fw 2.25: stays closed after millis() wraps
#if TD_HAS_OLED
    if (!TD_HAS_DISPLAY && scr::active()) {   // 0.0.19b (owner 2:53-2:56 PM): Tap Next, Tap x2 Back, Hold 1 s (a true 1 s) Select; Screen off on the Power stop
        static TapKey tk;
#if defined(TD_KNOB_A)
        tk.single = true;   // owner 10:20 AM: on the T-Embed the knob turns Next / Back and its press selects
#endif
        scr::button(tk.feed(digitalRead(BOOT_BTN) == LOW, now), early, now);
    } else
#endif
    {
        static PressHold btn;
        const PressHold::Ev ev = btn.feed(digitalRead(BOOT_BTN) == LOW, now);
        btnDo(btnGesture(ev, early), now);
    }
    if (screenOff && sos != Sos::IDLE && sos != Sos::ACTIVE) setScreen(false);   // a question needs to be seen
    if ((sos == Sos::ASK_SEND || sos == Sos::ASK_CANCEL) && (now - sosAskAt > 10000 || (now - sosAskAt > 600 && touched()))) {
        sos = sos == Sos::ASK_SEND ? Sos::IDLE : Sos::ACTIVE; sosRedraw = true;   // backed out
    }
    if (sosPending && connected) {
        sosPending = false; sendToPhone("TDD1,sos,on"); snprintf(sosStatus, sizeof sosStatus, "Sending..."); sosRedraw = true;
    }
}

/** fw 2.7 (Gemini row 9): with no main screen, the LED blinks fast (4 Hz) while an SOS question is open. */
void sosBlink(uint32_t now) {
    static bool blinking = false;
    if (TD_HAS_DISPLAY) return;
    const bool ask = sos == Sos::ASK_SEND || sos == Sos::ASK_CANCEL;
    if (ask) { blinking = true; pinW(LED_R, (now / 125) % 2 ? TD_LED_ON : TD_LED_OFF); return; }
    if (blinking) { blinking = false; pinW(LED_R, sos == Sos::ACTIVE ? TD_LED_ON : TD_LED_OFF); }
}

void drawSos() {
    if (sos == Sos::IDLE) return;
    const uint16_t bg = sos == Sos::ASK_CANCEL ? TD_DARKGREY : TD_RED;
    const int y0 = TD_UI_H / 2, big = TD_UI_W >= 300 ? 4 : 2;   // fw 2.65: laid out from the screen's size
    tft.fillRect(0, y0, TD_UI_W, TD_UI_H - y0, bg);
    tft.setTextColor(TD_WHITE, bg); tft.setTextDatum(TL_DATUM);
    const char *a, *b, *c;
    if (sos == Sos::ASK_SEND) { a = "Send emergency beacon?"; b = "Hold BOOT 3 s again to SEND."; c = "Press BOOT or tap to back out."; }
    else if (sos == Sos::ASK_CANCEL) { a = "Cancel the emergency?"; b = "Hold BOOT 3 s again to cancel it."; c = "Press BOOT or tap to keep it."; }
    else { a = "EMERGENCY ACTIVE"; b = sosStatus; c = "Hold BOOT 3 s to cancel it."; }
    tft.drawString(a, 8, y0 + 8, big);
    tft.drawString(b, 8, y0 + 46, 2);
    tft.drawString(c, 8, y0 + 66, 2);
}

// ---------------------------------------------------------------- screen and light

// v2.1.54 (owner: "make this a nicer user interface"): a dark theme with a header bar (link state and the detector's
// ID), six coloured tiles by group, a recent list with signal bars and age, and page dots
uint32_t batMv = 0;   // fw 2.55: the last battery reading (mV; 0 until read); fw 2.65: also in the screen header
namespace ui {
uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return tft.color565(r, g, b); }
uint16_t BG, BAR, CARD, LINE, DIM, MUTED, TEXT, GOOD, ACC, WARN;
// fw 2.65 (owner: portrait, "more professional ... in line with the design cues of the website and the Heltec V4 display",
// and liked the mockup's "white orange grey and the green dot for active"): the website's warm near-black, white ink,
// warm greys, a tan-orange accent, orange for warnings and green only for "heard in the last 2 minutes"
void init() {
    BG = rgb(20, 17, 16); BAR = rgb(13, 11, 10); CARD = rgb(33, 29, 26); LINE = rgb(54, 48, 43);
    DIM = rgb(96, 88, 80); MUTED = rgb(170, 161, 150); TEXT = rgb(245, 242, 237); GOOD = rgb(107, 191, 89);
    ACC = rgb(232, 176, 104); WARN = rgb(236, 116, 64);
}
// fw 2.65: the screen's size, so every page lays itself out (portrait 240 x 320 on the touch kits, else 320 x 240)
constexpr int UW = TD_UI_W, UH = TD_UI_H, HEAD_H = 30, TAB_H = 29, TAB_Y = UH - TAB_H;
constexpr bool TALL = UH > UW;
/** fw 1.2: halfway between two RGB565 colours (a soft glow). */
uint16_t blend(uint16_t a, uint16_t b) {
    const uint16_t r = (((a >> 11) & 31) + ((b >> 11) & 31)) / 2, g = (((a >> 5) & 63) + ((b >> 5) & 63)) / 2, bl = ((a & 31) + (b & 31)) / 2;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}
uint16_t kindColor(uint8_t k) {
    switch ((Det::Kind)k) {
        case Det::Kind::DRONE: return rgb(38, 198, 218);
        case Det::Kind::FLOCK: return rgb(239, 83, 80);
        case Det::Kind::CAMERA: return rgb(186, 104, 200);
        case Det::Kind::AXON: return rgb(66, 165, 245);
        case Det::Kind::SKIMMER: return rgb(255, 82, 82);
        case Det::Kind::WIFI_ATTACK: case Det::Kind::BLE_SPAM: case Det::Kind::BEACON_FLOOD: case Det::Kind::ROGUE_AP:
        case Det::Kind::QUIET: case Det::Kind::ARRIVAL: case Det::Kind::JAM_900: return rgb(255, 213, 79);
        case Det::Kind::FPV_LINK: return rgb(38, 198, 218);
        case Det::Kind::MESH_NODE: case Det::Kind::MESHCORE: return rgb(102, 187, 106);
        case Det::Kind::GLASSES: return rgb(186, 104, 200);
        case Det::Kind::POLICE: case Det::Kind::FLEET: return rgb(66, 165, 245);
        case Det::Kind::VEHICLE: return MUTED;
        default: return Det::isTracker((Det::Kind)k) ? ACC : MUTED;
    }
}
const char* kindName(uint8_t k) {
    switch ((Det::Kind)k) {
        case Det::Kind::AIRTAG: return "AirTag";
        case Det::Kind::GOOGLE_TAG: return "Google tag";
        case Det::Kind::SAMSUNG_TAG: return "SmartTag";
        case Det::Kind::TILE: return "Tile";
        case Det::Kind::TRACKER: return "Tracker";
        case Det::Kind::DRONE: return "Drone";
        case Det::Kind::FLOCK: return "Flock camera";
        case Det::Kind::AXON: return "Axon";
        case Det::Kind::CAMERA: return "Camera";
        case Det::Kind::SKIMMER: return "Skimmer?";
        case Det::Kind::WIFI_ATTACK: return "Attack tool";
        case Det::Kind::GLASSES: return "Camera glasses";
        case Det::Kind::POLICE: return "Police video";
        case Det::Kind::FLEET: return "Fleet router";
        case Det::Kind::BLE_SPAM: return "Popup spam";
        case Det::Kind::BEACON_FLOOD: return "Fake Wi-Fi";
        case Det::Kind::ROGUE_AP: return "Rogue hotspot";
        case Det::Kind::QUIET: return "Radio quiet";
        case Det::Kind::ARRIVAL: return "Arrival";
        case Det::Kind::VEHICLE: return "Vehicle";
        case Det::Kind::MESH_NODE: return "Meshtastic";
        case Det::Kind::LORA_TAG: return "LoRa device";
        case Det::Kind::MESHCORE: return "MeshCore";
        case Det::Kind::JAM_900: return "900 MHz jam";
        case Det::Kind::FPV_LINK: return "FPV link";
        default: return "Device";
    }
}
/** fw 2.39 (owner: the same words as the app): a signal's strength as the app's Heard nearby says it
 *  (DetectorPage.signalWord: >= -55 Very close, >= -67 Close, >= -78 Nearby, >= -90 Far, else Very far). */
const char* signalWord(int rssi) {
    return rssi >= -55 ? "Very close" : rssi >= -67 ? "Close" : rssi >= -78 ? "Nearby" : rssi >= -90 ? "Far" : "Very far";
}
/** fw 2.60 (owner: "close, near, far ... simple information"): the front page's three words (the app's bands folded:
 *  Very close/Close, Nearby, Far/Very far). */
const char* nearWord(int rssi) { return rssi >= -67 ? "Close" : rssi >= -78 ? "Near" : "Far"; }
/** fw 2.60 (owner: "a little signal bar"): 0-4 lit bars on the app's bands (DetectorPage.signalLevel). */
/** fw 2.60: a span as at most 3 characters: 22s, 5m, 2h, 3d. */
void shortSpan(char* b, int n, uint32_t s) {
    if (s < 60) snprintf(b, n, "%lus", (unsigned long)s);
    else if (s < 3600) snprintf(b, n, "%lum", (unsigned long)(s / 60));
    else if (s < 86400) snprintf(b, n, "%luh", (unsigned long)(s / 3600));
    else snprintf(b, n, "%lud", (unsigned long)(s / 86400 > 99 ? 99 : s / 86400));
}
int signalBars(int rssi) { return rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : rssi >= -90 ? 1 : 0; }
/** fw 2.60 (owner: "exclamation only if there is an alert for that detection"): a find worth a warning: a tracker
 *  away from its owner ("separated"), an attack tool or flood, a fake hotspot, a card skimmer, or jamming. */
bool isWarning(uint8_t k, const char* detail) {
    switch ((Det::Kind)k) {
        case Det::Kind::SKIMMER: case Det::Kind::WIFI_ATTACK: case Det::Kind::BLE_SPAM: case Det::Kind::BEACON_FLOOD:
        case Det::Kind::ROGUE_AP: case Det::Kind::QUIET: case Det::Kind::JAM_900: return true;
        default: return Det::isTracker((Det::Kind)k) && detail && strncmp(detail, "separated", 9) == 0;
    }
}
/** fw 2.60 (owner: "Google tag, Apple tag"): the front page's plain kind names. */
const char* briefKind(uint8_t k) {
    switch ((Det::Kind)k) {   // at most 10 characters, so a row keeps its time and bars
        case Det::Kind::AIRTAG: return "Apple tag";
        case Det::Kind::SAMSUNG_TAG: return "Samsung";
        case Det::Kind::FLOCK: return "Flock cam";
        case Det::Kind::WIFI_ATTACK: return "Wi-Fi tool";
        case Det::Kind::GLASSES: return "Cam glass";
        case Det::Kind::POLICE: return "Police cam";
        case Det::Kind::FLEET: return "Fleet rtr";
        case Det::Kind::ROGUE_AP: return "Evil twin";
        case Det::Kind::JAM_900: return "900 jam";
        default: return kindName(k);
    }
}
/** 0.0.17b (owner 10:40 AM: Nearby, "less text"): the kind in one short word: AirTag, Google tag, SmartTag, Tile, Router,
 *  Drone, else the brief name. */
const char* glanceKind(uint8_t k) {
    switch ((Det::Kind)k) {
        case Det::Kind::AIRTAG: return "AirTag";
        case Det::Kind::GOOGLE_TAG: return "Google tag";
        case Det::Kind::SAMSUNG_TAG: return "SmartTag";
        case Det::Kind::TILE: return "Tile";
        case Det::Kind::FLEET: return "Router";
        case Det::Kind::DRONE: return "Drone";
        default: return briefKind(k);
    }
}
/** fw 2.21 (owner: the screen's words in line with the app): each kind's name as the app's Detector.Kind.label has it.
 *  [kindName] stays the short form for the Heltec V4's small OLED. */
const char* kindLabel(uint8_t k) {
    switch ((Det::Kind)k) {
        case Det::Kind::DRONE: return "Drone (Remote ID)";
        case Det::Kind::FLOCK: return "Flock-type camera";
        case Det::Kind::AXON: return "Axon gear";
        case Det::Kind::CAMERA: return "Wi-Fi camera";
        case Det::Kind::SKIMMER: return "Possible card skimmer";
        case Det::Kind::WIFI_ATTACK: return "Wi-Fi attack";
        case Det::Kind::POLICE: return "Police video gear";
        case Det::Kind::BEACON_FLOOD: return "Wi-Fi beacon flood";
        case Det::Kind::ROGUE_AP: return "Fake Wi-Fi hotspot";
        case Det::Kind::QUIET: return "Possible jamming";
        case Det::Kind::ARRIVAL: return "Arrival at camp";
        case Det::Kind::MESH_NODE: return "Meshtastic node";
        case Det::Kind::MESHCORE: return "MeshCore node";
        case Det::Kind::JAM_900: return "900 MHz jamming";
        case Det::Kind::FPV_LINK: return "FPV drone link";
        case Det::Kind::AIRTAG: return "AirTag / Find My";   // fw 2.39: the app's full names for these too
        case Det::Kind::SAMSUNG_TAG: return "Samsung SmartTag";
        case Det::Kind::NEARBY: return "Nearby device";
        default: return kindName(k);   // Google tag, Tile, Tracker, Camera glasses, Fleet router, Popup spam, Vehicle, LoRa device: the same
    }
}
/** fw 2.21: a detection's detail as the app shows it: a tag's "separated" becomes "owner not nearby", and a Google
 *  tag or standard tracker advert without it "owner nearby" (the app's Detector.ownerNote). */
const char* detailText(uint8_t k, const char* detail) {
    static char buf[2][48]; static int which = 0;
    if (!Det::isTracker((Det::Kind)k)) return detail;
    const bool sep = strncmp(detail, "separated", 9) == 0;
    const char* rest = sep ? detail + 9 : detail; while (*rest == ' ') rest++;
    const char* note = sep ? "owner not nearby" : (k == (uint8_t)Det::Kind::GOOGLE_TAG || k == (uint8_t)Det::Kind::TRACKER) ? "owner nearby" : "";
    if (!note[0]) return rest;
    char* b = buf[which ^= 1];
    snprintf(b, 48, "%s%s%s", note, rest[0] ? "  -  " : "", rest);
    return b;
}
/** fw 2.65: the Dash Detector shield (the app's and the V4 screen's mark), about 14 x 16, centred on (cx, cy). */
void shieldMark(int cx, int cy, uint16_t col) {
    tft.drawLine(cx - 6, cy - 6, cx + 6, cy - 6, col); tft.drawLine(cx - 6, cy - 5, cx + 6, cy - 5, col);
    tft.drawLine(cx - 6, cy - 6, cx - 6, cy + 1, col); tft.drawLine(cx + 6, cy - 6, cx + 6, cy + 1, col);
    tft.drawLine(cx - 6, cy + 1, cx, cy + 7, col); tft.drawLine(cx + 6, cy + 1, cx, cy + 7, col);
    tft.drawLine(cx - 5, cy + 1, cx, cy + 6, col); tft.drawLine(cx + 5, cy + 1, cx, cy + 6, col);
    tft.fillCircle(cx, cy + 1, 2, col);
}
/** fw 2.71 (owner): a small phone, about 7 x 12, centred on (cx, cy): green with its screen lit when the phone is
 *  connected, a dim outline when not (the same mark as the V4 OLED's title bar). */
void phoneMark(int cx, int cy, bool on) {
    const uint16_t col = on ? GOOD : DIM;
    tft.drawRoundRect(cx - 3, cy - 6, 7, 12, 2, col);
    if (on) tft.fillRect(cx - 1, cy - 4, 3, 6, col);
    tft.drawPixel(cx, cy + 4, col);
}
const char* fit(const char* in, int maxW, uint8_t font);
void header(const char* title) {
    tft.fillRect(0, 0, UW, HEAD_H, BAR);
    tft.drawFastHLine(0, HEAD_H, UW, LINE);
    // right: the detector's name (or ID) and its link dot, with CAMP / HUB / DUAL chips before them
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(connected ? TEXT : MUTED, BAR);
    const char* shownId = userName[0] ? userName : devId;   // fw 2.60: the name the app gave it, else its ID
    tft.drawString(fit(shownId, TALL ? 64 : 100, 1), UW - 8, HEAD_H / 2, 1);
    int x = UW - 8 - (int)textW(fit(shownId, TALL ? 64 : 100, 1), 1) - 9;
    phoneMark(x, HEAD_H / 2, connected);   // fw 2.71 (owner: "an image of a phone, like a phone connected"; was a dot)
    x -= 9;
    if (const uint8_t g = gpsState()) {   // fw 2.78 (owner): a GPS target, filled with a fix, a dim ring while looking
        const uint16_t col = g == 2 ? GOOD : DIM;
        tft.drawCircle(x - 4, HEAD_H / 2, 5, col);
        if (g == 2) tft.fillCircle(x - 4, HEAD_H / 2, 2, col);
        x -= 14;
    }
#if defined(TD_BAT_ADC) || defined(TD_BAT_BQ27220)
    if (batMv > 2500 && batMv < 4600) {   // fw 2.65 (owner asked about the touch kit's battery): its level on the screen too
        const int pct = battPctOf(batMv) < 0 ? 0 : battPctOf(batMv);   // fw 2.78 (blind review): the app's table, like the OLED
        const int bx = x - 22, by = HEAD_H / 2 - 5;
        tft.drawRoundRect(bx, by, 19, 10, 2, MUTED); tft.fillRect(bx + 19, by + 3, 2, 4, MUTED);
        const int f = pct * 15 / 100; if (f > 0) tft.fillRect(bx + 2, by + 2, f, 6, pct <= 15 ? WARN : GOOD);
        x -= 28;
    }
#endif
    const char* chips[3] = { hubOn ? "HUB" : nullptr, campOn ? "CAMP" : nullptr, dualCached() == 2 ? "DUAL" : nullptr };   // fw 2.62 (owner): dual boot shows
    for (const char* c : chips) {
        if (!c) continue;
        const int w = textW(c, 1) + 10;
        if (x - w < 120) break;   // fw 2.65: the title keeps its room on a narrow screen
        tft.fillRoundRect(x - w, HEAD_H / 2 - 7, w, 15, 4, LINE);
        tft.setTextColor(ACC, LINE); tft.setTextDatum(MC_DATUM); tft.drawString(c, x - w / 2, HEAD_H / 2 + 1, 1);
        x -= w + 4;
    }
    // left: the shield and the title ("Dash Detector" on the Detect page)
    const bool det = strcmp(title, "Detector") == 0;
    if (det) shieldMark(14, HEAD_H / 2, ACC);
    tft.setTextDatum(ML_DATUM); tft.setTextColor(TEXT, BAR);
    tft.drawString(fit(det ? "Dash Detector" : title, x - (det ? 30 : 8) - 6, 2), det ? 28 : 8, HEAD_H / 2, 2);
    tft.setTextDatum(TL_DATUM);
}
/** v2.1.67: what each kind is, in two short lines, for the detail screen. */
void kindInfo(uint8_t k, const char*& a, const char*& b) {
    switch ((Det::Kind)k) {
        case Det::Kind::AIRTAG: a = "Apple Find My tag: its owner sees where"; b = "it is. Not yours and moving with you? Check."; return;
        case Det::Kind::GOOGLE_TAG: a = "Google Find My tag (Chipolo, Pebblebee...)."; b = "Reports where it is to its owner."; return;
        case Det::Kind::SAMSUNG_TAG: a = "Samsung Galaxy SmartTag. Reports where it"; b = "is through nearby Galaxy phones."; return;
        case Det::Kind::TILE: a = "Tile tracker. Its owner sees where phones"; b = "with the Tile app last heard it."; return;
        case Det::Kind::TRACKER: a = "A Bluetooth tracking tag of another make."; b = "It can report where it is to its owner."; return;
        case Det::Kind::DRONE: a = "A drone sending Remote ID (its serial and"; b = "position). Trail Dash puts it on the map."; return;
        case Det::Kind::FLOCK: a = "Flock Safety plate camera (ALPR): reads"; b = "and logs the plates of passing vehicles."; return;
        case Det::Kind::AXON: a = "Axon gear: a police body camera or Taser."; b = "Usually means officers are close by."; return;
        case Det::Kind::CAMERA: a = "A Wi-Fi camera, by its maker or network"; b = "name: dash, doorbell or hidden camera."; return;
        case Det::Kind::SKIMMER: a = "A Bluetooth or Wi-Fi module of the kind used"; b = "in card skimmers. Check the pump or ATM slot."; return;
        case Det::Kind::WIFI_ATTACK: a = "A hacking tool (Flipper Zero, Pwnagotchi) or a"; b = "Wi-Fi disconnect attack on cameras nearby."; return;
        case Det::Kind::GLASSES: a = "Smart glasses with a camera (Ray-Ban Meta,"; b = "Spectacles). Meta's ID also covers Quest."; return;
        case Det::Kind::POLICE: a = "Police video gear (WatchGuard, Digital Ally):"; b = "body or in-car cameras close by."; return;
        case Det::Kind::FLEET: a = "A cellular router used in police cars,"; b = "ambulances, buses and work trucks."; return;
        case Det::Kind::BLE_SPAM: a = "Fake pairing popups from many made-up"; b = "devices: a Flipper Zero or spam app nearby."; return;
        case Det::Kind::BEACON_FLOOD: a = "Dozens of made-up Wi-Fi networks from one"; b = "transmitter: a beacon flood attack."; return;
        case Det::Kind::ROGUE_AP: a = "A hotspot copying a real network, or one that"; b = "answers to any name. Don't join it."; return;
        case Det::Kind::QUIET: a = "Bluetooth and Wi-Fi went quiet together."; b = "Possible jamming: Trail Dash checks GPS too."; return;
        case Det::Kind::ARRIVAL: a = "Lights hit the camp at night as new devices"; b = "showed up: someone may have pulled in."; return;
        case Det::Kind::VEHICLE: a = "A car's own radio (Tesla key, GM hotspot)."; b = "The same car keeps the same name."; return;
        case Det::Kind::MESH_NODE: a = "A Meshtastic radio nearby, by its own"; b = "broadcasts: name and shared position."; return;
        case Det::Kind::LORA_TAG: a = "A LoRaWAN device (sensor or tracker)."; b = "The app flags it if it follows you."; return;
        case Det::Kind::MESHCORE: a = "A MeshCore radio nearby, by its advert:"; b = "name and shared position."; return;
        case Det::Kind::JAM_900: a = "The whole 900 MHz band is loud:"; b = "possible jamming of mesh and LoRa radios."; return;
        case Det::Kind::FPV_LINK: a = "A hopping 900 MHz control link, like an"; b = "FPV drone's. Best effort: may be other gear."; return;
        default: a = "A device heard nearby."; b = ""; return;
    }
}
/** A rounded button: filled (primary), outlined, or greyed out. */
void button(int x, int y, int w, int h, const char* label, uint8_t style) {   // 0 outlined, 1 primary, 2 disabled
    if (style == 1) { tft.fillRoundRect(x, y, w, h, 8, ACC); tft.setTextColor(BG, ACC); }
    else { tft.fillRoundRect(x, y, w, h, 8, CARD); tft.drawRoundRect(x, y, w, h, 8, style == 2 ? LINE : ACC); tft.setTextColor(style == 2 ? DIM : ACC, CARD); }
    tft.setTextDatum(MC_DATUM); tft.drawString(fit(label, w - 12, 2), x + w / 2, y + h / 2 + 1, 2); tft.setTextDatum(TL_DATUM);
}
/** "‹ Back" at the left of the header bar (tap 0-90 x 0-30), the page's title after it. */
void backHeader(const char* title) {
    tft.fillRect(0, 0, UW, HEAD_H, BAR); tft.drawFastHLine(0, HEAD_H, UW, LINE);
    tft.fillTriangle(10, HEAD_H / 2, 16, HEAD_H / 2 - 6, 16, HEAD_H / 2 + 6, ACC);
    tft.setTextDatum(ML_DATUM); tft.setTextColor(ACC, BAR); tft.drawString("Back", 21, HEAD_H / 2, 2);
    tft.setTextColor(TEXT, BAR); tft.setTextDatum(MR_DATUM); tft.drawString(fit(title, UW - 80, 2), UW - 10, HEAD_H / 2, 2); tft.setTextDatum(TL_DATUM);
}
void gear(int cx, int cy, uint16_t col, uint16_t bg) {
    for (int i = 0; i < 8; i++) {
        const float a = i * (float)M_PI / 4;
        const int tx = cx + (int)lroundf(cosf(a) * 8), ty = cy + (int)lroundf(sinf(a) * 8);
        tft.fillCircle(tx, ty, 2, col);
    }
    tft.fillCircle(cx, cy, 7, col); tft.fillCircle(cx, cy, 3, bg);
}
/** v2.1.67: the tab bar (the bottom 29 px): Detect (and Mesh), and the settings gear at the right. */
void tabBar() {
    tft.fillRect(0, TAB_Y, UW, TAB_H, BAR); tft.drawFastHLine(0, TAB_Y, UW, LINE);
    const int cur = over == Over::SETTINGS || over == Over::KNOWN || over == Over::LEARN || over == Over::QMENU || over == Over::SOSASK || over == Over::PAIR ? 3 : 0;
    const int span = UW - 48;   // the tabs; the gear has the last 44 px
#if TD_MESH_UI
    if (meshTabOn()) {   // fw 2.92: an add-on board shows Mesh only once its LoRa module answers
    // fw 2.49 (owner): Detect | Mesh, and the gear; the Mesh tab shows how many texts came in since it was last open
    const bool onMesh = cur == 0 && page == Page::MESH;
    const int half = span / 2;
    if (cur == 0) tft.fillRoundRect(onMesh ? 4 + half : 4, TAB_Y + 3, half, TAB_H - 6, 8, CARD);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(cur == 0 && !onMesh ? ACC : MUTED, cur == 0 && !onMesh ? CARD : BAR); tft.drawString("Detect", 4 + half / 2, TAB_Y + TAB_H / 2 + 1, 2);
    char mt[16]; if (meshUi.unread && !onMesh) snprintf(mt, sizeof mt, "Mesh (%d)", meshUi.unread > 99 ? 99 : meshUi.unread); else snprintf(mt, sizeof mt, "Mesh");
    tft.setTextColor(onMesh ? ACC : meshUi.unread ? TEXT : MUTED, onMesh ? CARD : BAR); tft.drawString(mt, 4 + half + half / 2, TAB_Y + TAB_H / 2 + 1, 2);
    } else {
#endif
    if (cur == 0) { tft.fillRoundRect(4, TAB_Y + 3, span, TAB_H - 6, 8, CARD); tft.setTextColor(ACC, CARD); }
    else tft.setTextColor(MUTED, BAR);
    tft.setTextDatum(MC_DATUM); tft.drawString("Detect", 4 + span / 2, TAB_Y + TAB_H / 2 + 1, 2);
#if TD_MESH_UI
    }
#endif
    if (cur == 3) tft.fillRoundRect(UW - 40, TAB_Y + 3, 36, TAB_H - 6, 8, CARD);
    gear(UW - 22, TAB_Y + TAB_H / 2, cur == 3 ? ACC : MUTED, cur == 3 ? CARD : BAR);
    tft.setTextDatum(TL_DATUM);
}
void bars(int x, int y, int rssi, uint16_t col) {
    const int n = rssi == 0 ? 0 : rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : rssi >= -85 ? 1 : 0;
    for (int i = 0; i < 4; i++) tft.fillRect(x + i * 5, y + 10 - (i + 1) * 3 + 1, 3, (i + 1) * 3, i < n ? col : DIM);
}
/** fw 1.6 (owner: tell many Apple or Google tags apart): a tracker's short nickname from its address, the same every
 *  time that address is heard. fw 2.18 (owner: easy to tell apart at a glance): a colour and an animal ("AirTag Teal
 *  Otter", 16 x 64 names) instead of an animal and a digit; the app's Detector.nickWord uses the same rule. */
const char* nameOf(uint8_t kind, const uint8_t mac[6], bool hasMac, bool brief) {
    static const char* const W[64] = {
        "Fox", "Owl", "Elk", "Bear", "Wolf", "Hawk", "Lynx", "Moose", "Bison", "Otter", "Raven", "Crow", "Deer",
        "Hare", "Mink", "Puma", "Seal", "Swan", "Toad", "Wren", "Yak", "Ibex", "Kite", "Lark", "Mole", "Newt",
        "Orca", "Pika", "Quail", "Robin", "Shrew", "Tern", "Ant", "Bat", "Carp", "Crab", "Dove", "Duck", "Eel",
        "Frog", "Goat", "Gull", "Heron", "Jay", "Koala", "Lion", "Llama", "Mule", "Moth", "Panda", "Pony", "Ram",
        "Rhino", "Shark", "Sloth", "Squid", "Tiger", "Trout", "Viper", "Whale", "Zebra", "Gecko", "Bee", "Hen" };
    static const char* const C[16] = {
        "Red", "Blue", "Green", "Gold", "Silver", "Pink", "Teal", "Purple", "Orange", "Brown", "Black", "White",
        "Copper", "Amber", "Ivory", "Olive" };
    static char buf[2][40]; static int which = 0;
    // fw 2.21 (owner: in line with the app): other kinds by the app's names; one of your own (known) tags reads
    // "My Teal Otter", as in the app. [brief]: the short names (the V4's OLED, mesh texts)
    if (!hasMac || !Det::isTracker((Det::Kind)kind)) return brief ? kindName(kind) : kindLabel(kind);
    uint32_t h = 2166136261u; for (int i = 0; i < 6; i++) { h ^= mac[i]; h *= 16777619u; }
    char* b = buf[which ^= 1];
    if (!brief && isKnown(mac)) snprintf(b, 40, "My %s %s", C[(h >> 6) & 15], W[h & 63]);
    else snprintf(b, 40, "%s %s %s", kindName(kind), C[(h >> 6) & 15], W[h & 63]);
    return b;
}
/** fw 1.1: a known tracker's mark in place of the plain dot: a ring in its colour with a small check. */
void knownMark(int x, int y, uint16_t col) {
    tft.drawCircle(x, y, 5, col);
    tft.drawLine(x - 3, y, x - 1, y + 2, GOOD); tft.drawLine(x - 1, y + 2, x + 3, y - 2, GOOD);
}
/** fw 1.2: a small line icon for each group (0 trackers, 1 drones, 2 cameras, 3 plate readers, 4 police, 5 alerts),
 *  about 14 x 12, centred on (cx, cy). */
void glyph(int g, int cx, int cy, uint16_t col, uint16_t bg) {
    switch (g) {
        case 0:   // a tag: a ring with a dot
            tft.drawCircle(cx, cy, 6, col); tft.drawCircle(cx, cy, 5, col); tft.fillCircle(cx, cy, 2, col); break;
        case 1:   // a quadcopter: an X with four rotors
            tft.drawLine(cx - 4, cy - 4, cx + 4, cy + 4, col); tft.drawLine(cx - 4, cy + 4, cx + 4, cy - 4, col);
            for (int i = 0; i < 4; i++) tft.drawCircle(cx + (i & 1 ? 5 : -5), cy + (i & 2 ? 4 : -4), 2, col);
            tft.fillRect(cx - 1, cy - 1, 3, 3, col); break;
        case 2:   // a camera: body, bump and lens
            tft.drawRoundRect(cx - 7, cy - 4, 14, 10, 2, col); tft.fillRect(cx - 3, cy - 6, 5, 2, col);
            tft.drawCircle(cx, cy + 1, 3, col); break;
        case 3:   // a number plate
            tft.drawRoundRect(cx - 7, cy - 4, 15, 9, 2, col);
            tft.drawFastHLine(cx - 4, cy - 1, 9, col); tft.drawFastHLine(cx - 4, cy + 2, 6, col); break;
        case 4:   // a shield
            tft.drawLine(cx - 6, cy - 5, cx + 6, cy - 5, col); tft.drawLine(cx - 6, cy - 5, cx - 6, cy + 1, col);
            tft.drawLine(cx + 6, cy - 5, cx + 6, cy + 1, col); tft.drawLine(cx - 6, cy + 1, cx, cy + 6, col);
            tft.drawLine(cx + 6, cy + 1, cx, cy + 6, col); tft.drawFastVLine(cx, cy - 3, 6, col); break;
        default:  // a warning triangle
            tft.drawTriangle(cx, cy - 6, cx - 7, cy + 5, cx + 7, cy + 5, col);
            tft.drawFastVLine(cx, cy - 2, 4, col); tft.drawPixel(cx, cy + 3, col); break;
    }
    (void)bg;
}
/** fw 1.2: a group tile, 100 x 36: its icon and label on top, the count large below (a dash while none), a thin
 *  accent line when any were heard, and a glowing dot while one was heard in the last minute. Tap it for the group. */
void tile(int x, int y, int g, const char* label, uint32_t n, uint16_t col, bool fresh) {
    const bool on = n > 0;
    tft.fillRoundRect(x, y, 100, 36, 6, CARD);
    if (on) tft.fillRoundRect(x, y + 6, 3, 24, 1, col);
    tft.setTextDatum(TL_DATUM); tft.setTextColor(on ? col : MUTED, CARD); tft.drawString(label, x + 10, y + 5, 1);
    glyph(g, x + 86, y + 12, on ? col : DIM, CARD);
    if (fresh) { tft.fillCircle(x + 88, y + 28, 4, blend(col, CARD)); tft.fillCircle(x + 88, y + 28, 2, col); }
    char s[12]; if (on) snprintf(s, sizeof s, "%lu", (unsigned long)n); else snprintf(s, sizeof s, "-");
    tft.setTextDatum(BL_DATUM); tft.setTextColor(on ? TEXT : DIM, CARD); tft.drawString(s, x + 9, y + 37, 4);
    tft.setTextDatum(TL_DATUM);
}
/** [in] cut to fit [maxW] pixels in [font], with ".." when cut. */
const char* fit(const char* in, int maxW, uint8_t font) {
    static char buf[48];
    snprintf(buf, sizeof buf, "%s", in);
    if (textW(buf, font) <= maxW) return buf;
    int n = (int)strlen(buf);
    while (n > 0) { buf[--n] = 0; char t[52]; snprintf(t, sizeof t, "%s..", buf); if (textW(t, font) <= maxW) { snprintf(buf + n, sizeof buf - n, ".."); break; } }
    return buf;
}
}  // namespace ui

void ago(char* out, size_t n, uint32_t ms) {
    const uint32_t s = ms / 1000;
    if (s < 60) snprintf(out, n, "%lus", (unsigned long)s); else if (s < 3600) snprintf(out, n, "%lum", (unsigned long)(s / 60));
    else snprintf(out, n, "%luh", (unsigned long)(s / 3600));
}
// fw 2.65 (owner: portrait, simpler, the app's style): the Detect page is the header, two summary cards (Heard and
// Alerts, as on the V4's screen), then the app's list rows: a green dot while heard in the last 2 minutes, the name,
// "Close - owner nearby - 4:55a" under it, and signal bars; swipe or tap the dots for more. Laid out from the screen's size.
constexpr int SUM_Y = ui::HEAD_H + 6, SUM_H = ui::TALL ? 44 : 32;
constexpr int LBL_Y = SUM_Y + SUM_H + 8;                                   // "Heard nearby" (tall screens only)
constexpr int REC_Y = ui::TALL ? LBL_Y + 16 : SUM_Y + SUM_H + 6, REC_H = ui::TALL ? 42 : 38;
constexpr int DOTS_Y = ui::TAB_Y - 8;
constexpr int REC_ROWS = (DOTS_Y - 6 - REC_Y) / REC_H;
constexpr int TILE_Y = SUM_Y, TILE_H = SUM_H;   // the Alerts card opens the alerts group (its tap area)
int recentPage = 0;
/** The clock time a row was first heard ("4:55a"), once the phone has set the clock; else how long ago ("3m ago"). */
void rowWhen(const Recent& r, uint32_t now, char* out, size_t n) {
    if (epochBase) {
        const long t = epochBase + (long)(r.first / 1000) + tzOffsetS;
        const int mins = (int)(((t % 86400) + 86400) % 86400 / 60), h = mins / 60, mm = mins % 60;
        snprintf(out, n, "%d:%02d%c", h % 12 ? h % 12 : 12, mm, h < 12 ? 'a' : 'p');
    } else { char a[10]; ago(a, sizeof a, now - r.at); snprintf(out, n, "%s ago", a); }
}
/** A row's second line (the app's words: how near, what it said, when) and its signal bars. fw 2.1: drawn over the
 *  old ones with padding, so a repeat sighting changes them without a blink. */
void rowLine2(const Recent& r, bool kn, int y) {
    using namespace ui;
    char d[64], when[12];
    rowWhen(r, millis(), when, sizeof when);
    const char* det = r.detail[0] ? detailText(r.kind, r.detail) : "";   // fw 2.21: "owner not nearby", as the app says
    if (kn) snprintf(d, sizeof d, "Known: no alerts - %s", when);
    else snprintf(d, sizeof d, "%s%s%s%s%s", r.rssi ? signalWord(r.rssi) : "", r.rssi && det[0] ? " - " : "", det, (r.rssi || det[0]) ? " - " : "", when);
    const int ly = y + REC_H - 4 - 10;
    tft.setTextDatum(ML_DATUM); tft.setTextColor(kn ? GOOD : MUTED, CARD); tft.setTextPadding(UW - 70);
    tft.drawString(fit(d, UW - 70, 1), 28, ly, 1);
    tft.setTextPadding(0);
    if (r.rssi) bars(UW - 34, y + 6, r.rssi, kn || millis() - r.at >= 120000 ? DIM : GOOD);   // green while heard in the last 2 minutes, as the dot
}
/** fw 2.65: the green "heard in the last 2 minutes" dot of each row (and the "3m ago" when there's no clock). */
/** fw 2.66 (owner chose Wi-Fi status on the screen): Bluetooth and Wi-Fi each with a green dot while it hears
 *  anything, Wi-Fi's current channel, and a chevron: tap it for Nearby Wi-Fi. Tall screens: beside "Heard nearby";
 *  wide ones: the right of the row under the list. */
constexpr int RAD_Y = ui::TALL ? LBL_Y + 6 : DOTS_Y, RAD_X = ui::UW / 2;   // its middle line and its tap area's left
void drawRadios() {
    using namespace ui;
    const uint8_t f = TALL ? 2 : 1;
    tft.fillRect(RAD_X, RAD_Y - 8, UW - RAD_X, 16, BG);
    char wl[16]; snprintf(wl, sizeof wl, "Wi-Fi %u", channel);
    int x = UW - 8;
    tft.fillTriangle(x - 4, RAD_Y - 4, x - 4, RAD_Y + 4, x, RAD_Y, ACC); x -= 12;
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(MUTED, BG); tft.drawString(wl, x, RAD_Y, f); x -= (int)textW(wl, f) + 7;
    tft.fillCircle(x, RAD_Y, 3, quiet.lastWifi ? GOOD : DIM); x -= 12;
    tft.drawString("BT", x, RAD_Y, f); x -= (int)textW("BT", f) + 7;
    tft.fillCircle(x, RAD_Y, 3, quiet.lastBle ? GOOD : DIM);
    tft.setTextDatum(TL_DATUM);
}
void drawAges(uint32_t now) {
    using namespace ui;
    drawRadios();   // fw 2.66
    for (int i = 0; i < REC_ROWS && recentPage * REC_ROWS + i < recentN; i++) {
        const Recent& r = recent[recentPage * REC_ROWS + i];
        const int y = REC_Y + i * REC_H;
        tft.fillCircle(16, y + 12, 4, now - r.at < 120000 ? GOOD : DIM);
        rowLine2(r, r.hasMac && isKnown(r.mac), y);   // the bars turn grey with the dot
    }
    tft.setTextDatum(TL_DATUM);
}

/** fw 2.0: the least time between redraws. The Dash follows the phone's numbers closely (10 a second at most; it
 *  redraws only what changed); the other pages draw in place or are static, so 4 a second keeps them lively without
 *  taking time from scanning. Was 500 ms for every page, so a phone update could wait almost half a second. */
uint32_t drawGap() { return over == Over::NONE && sos == Sos::IDLE && page == Page::DASH ? (TD_CANVAS ? 200 : 100) : 250; }   // fw 2.5: a scaled push takes ~70 ms

void drawNets(); void netsRefresh(); extern int netsPage;   // fw 2.66
/** v2.1.54: the recent list's ages tick over every 3 s (just that column). */
void ageTick(uint32_t now) {
    static uint32_t ageAt = 0;
    // fw 1.9: only while the Detect page itself is showing (it used to draw the ages over Settings, a details page,
    // Known and Learn, which cover the Detect page but leave page == DETECT)
    if (!redraw && page == Page::DETECT && over == Over::NONE && sos == Sos::IDLE && now - ageAt >= 3000) { ageAt = now; drawAges(now); }   // fw 2.66: the radios too, so also with nothing heard
    if (!redraw && over == Over::NETS && sos == Sos::IDLE && now - ageAt >= 3000) { ageAt = now; netsRefresh(); }   // fw 2.66
}

void drawDash();
void drawDetail();
void drawSettings();
void drawKnown();
void drawLearn();
void drawQMenu(); void drawSosAsk(); void drawPair();   // 0.0.17b
void drawPick();
int pickedIndex(int slot);
extern bool learnFull;
void drawCal();
const uint8_t TILE_KIND[6] = { (uint8_t)Det::Kind::AIRTAG, (uint8_t)Det::Kind::DRONE, (uint8_t)Det::Kind::CAMERA,
                               (uint8_t)Det::Kind::FLOCK, (uint8_t)Det::Kind::AXON, (uint8_t)Det::Kind::WIFI_ATTACK };
/** Which tile a kind is counted under (0-5). */
int tileOf(uint8_t k) {
    const Det::Kind d = (Det::Kind)k;
    if (Det::isTracker(d)) return 0;
    switch (d) { case Det::Kind::DRONE: return 1; case Det::Kind::CAMERA: return 2; case Det::Kind::FLOCK: return 3;
                 case Det::Kind::AXON: case Det::Kind::POLICE: case Det::Kind::FLEET: return 4;
                 case Det::Kind::GLASSES: return 2;
                 case Det::Kind::SKIMMER: case Det::Kind::WIFI_ATTACK: case Det::Kind::BLE_SPAM: case Det::Kind::BEACON_FLOOD:
                 case Det::Kind::ROGUE_AP: case Det::Kind::QUIET: case Det::Kind::ARRIVAL: case Det::Kind::JAM_900: return 5;
                 case Det::Kind::FPV_LINK: return 1;
                 default: return -1; }
}
#if TD_MESH_UI
// fw 2.49 (owner: "for lilytdeck plus, with the detector running, ... all the integrated meshtastic features ... scale
// to any device with a reasonable sized screen"; chose messages + compose, a nodes list, a map of nodes and send my
// position, only on Send): the Mesh tab. The detector keeps detecting the whole time; these pages only show what its
// LoRa radio hears and send what the owner types and sends here. Laid out from the screen's size (TD_UI_W x TD_UI_H).
bool gpsNow(double& lat, double& lon);   // the board's own GPS fix, when fresh (30 s)
void openPage(Page p);
namespace meshpg {
// fw 2.90 (owner: "v4 touch and anything with a screen ... resemble the app, take design cues from it"; picked quick
// replies, reply and DMs, all 8 channels, new message alerts): laid out like the app's Detector messages. An outlined
// segmented bar with the picked part filled, a conversation pill (a channel or a person), chat bubbles (received on the
// left with the sender's name and signal bars in front, sent on the right in the accent colour), and a compose row with
// Send with location and Send. Boards without a keyboard get a pop-up keyboard with the quick replies above it.
#if defined(TD_KB_ADDR)
constexpr bool HW_KB = true;
#else
constexpr bool HW_KB = false;
#endif
constexpr int W = TD_UI_W, H = TD_UI_H, TAB_Y = H - 29, HEAD_H = 30, CONV_H = 26, ACT_H = 36, QR_H = 26;
constexpr int KB_H = H > W ? 136 : 112;
int view = 0;              // 0 messages, 1 nodes, 2 map
int scroll = 0;            // messages: how many back from the newest; nodes: first row
MeshUi::Conv conv;         // the conversation shown and sent to
char draft[MeshUi::TEXT] = "";
char status[48] = ""; uint32_t statusAt = 0;
bool kbOpen = false; int kbLayer = 0;
uint32_t replyTo = 0;      // the message being answered (its packet id)
enum class Sheet : uint8_t { NONE, MSG, CONVS, LOC, QUICK };
Sheet sheet = Sheet::NONE; uint32_t selId = 0, selFrom = 0;
// what was drawn where, for taps (filled while drawing)
struct Hit { int16_t y0, y1; uint32_t id, from; bool mine; };
Hit hits[12]; int nHits = 0;
char quick[MeshUi::QR][MeshUi::QR_LEN];
bool quickLoaded = false;
void say(const char* s) { snprintf(status, sizeof status, "%s", s); statusAt = millis(); redraw = true; }
int measure2(const char* s) { return (int)textW(s, 2); }
/** Where I am: the board's own GPS (fresh), else the position the phone last gave (10 min). */
bool myPos(double& la, double& lo) {
    if (gpsNow(la, lo)) return true;
    if (phonePosAt && millis() - phonePosAt < 600000) { la = phoneLat; lo = phoneLon; return true; }
    return false;
}
void loadQuick() {
    if (quickLoaded) return;
    quickLoaded = true;
    Preferences pr; pr.begin("tdd", true);
    for (int i = 0; i < MeshUi::QR; i++) { char k[6]; snprintf(k, sizeof k, "qr%d", i);
        char v[MeshUi::QR_LEN] = ""; pr.getString(k, v, sizeof v); snprintf(quick[i], MeshUi::QR_LEN, "%s", v[0] ? v : MeshUi::QUICK[i]); }
    pr.end();
}
// ---- layout: the body shrinks for the reply strip and the keyboard
bool kbShown() { return kbOpen && !HW_KB && view == 0; }
int composeY() { return kbShown() ? H - KB_H - QR_H - ACT_H : TAB_Y - ACT_H; }
int replyH() { return replyTo && view == 0 ? 20 : 0; }
int bodyY() { return HEAD_H + (view == 0 ? CONV_H : 0); }
int bodyBottom() { return view == 0 ? composeY() - replyH() : TAB_Y; }
// ---- names
const char* convName(const MeshUi::Conv& c, char* b, size_t n) {
    if (c.ch == MeshUi::DM) { char nm[32]; meshUi.nameOf(c.peer, nm, sizeof nm); snprintf(b, n, "@ %s", nm); }
    else snprintf(b, n, "# %s", ltx::chanLabel(c.ch));
    return b;
}
// ---- drawing pieces in the app's style
/** The app's SegmentedTabs: one outlined bar, the picked part filled with the accent, a count on Messages. */
void segmented() {
    tft.fillRect(0, 0, W, HEAD_H, ui::BAR);
    const int x0 = 4, y0 = 3, w = W - 8, h = HEAD_H - 7, part = w / 3;
    tft.drawRoundRect(x0, y0, w, h, 8, ui::LINE);
    tft.fillRoundRect(x0 + view * part + 1, y0 + 1, part - 2, h - 2, 7, ui::ACC);
    for (int i = 1; i < 3; i++) if (i != view && i != view + 1) tft.drawFastVLine(x0 + i * part, y0 + 5, h - 10, ui::LINE);
    static const char* const V[3] = { "Messages", "Nodes", "Map" };
    tft.setTextDatum(MC_DATUM);
    for (int i = 0; i < 3; i++) {
        char t[20]; if (i == 0 && meshUi.unread && view != 0) snprintf(t, sizeof t, "%s %d", W < 300 ? "Msgs" : V[0], meshUi.unread > 99 ? 99 : meshUi.unread);
        else snprintf(t, sizeof t, "%s", V[i]);
        tft.setTextColor(view == i ? ui::BG : i == 0 && meshUi.unread ? ui::TEXT : ui::MUTED, view == i ? ui::ACC : ui::BAR);
        tft.drawString(t, x0 + i * part + part / 2, y0 + h / 2 + 1, 2);
    }
    tft.setTextDatum(TL_DATUM);
    tft.drawFastHLine(0, HEAD_H - 1, W, ui::LINE);
}
/** The conversation pill (tap to pick another) and how many unread wait elsewhere. */
void convRow() {
    const int y = HEAD_H;
    tft.fillRect(0, y, W, CONV_H, ui::BG);
    char nm[40]; convName(conv, nm, sizeof nm);
    char lb[48]; snprintf(lb, sizeof lb, "%s  v", nm);
    const int pw = W - 8 - (HW_KB ? 64 : 0);
    tft.fillRoundRect(4, y + 3, pw, CONV_H - 6, 9, ui::CARD); tft.drawRoundRect(4, y + 3, pw, CONV_H - 6, 9, ui::LINE);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(conv.ch == 0 ? ui::TEXT : ui::ACC, ui::CARD); tft.drawString(ui::fit(lb, pw - 70, 2), 12, y + CONV_H / 2, 2);
    const int other = meshUi.unread - meshUi.unreadIn(conv);
    if (other > 0) { char o[16]; snprintf(o, sizeof o, "%d new", other); tft.setTextDatum(MR_DATUM); tft.setTextColor(ui::ACC, ui::CARD);
        tft.drawString(o, 4 + pw - 10, y + CONV_H / 2, 1); }
    tft.setTextDatum(TL_DATUM);
    if (HW_KB) ui::button(W - 60, y + 3, 56, CONV_H - 6, "Quick", 0);   // the T-Deck types; its quick replies are a sheet
}
/** Signal bars in front of a name, as the app does everywhere. */
void sigBars(int x, int y, int rssi) { ui::bars(x, y, rssi, ui::GOOD); }
int bubbleH(const MeshUi::Msg& m, int bw, int& nLines, char lines[4][64]) {
    nLines = MeshUi::wrap(m.text, bw - 16, measure2, lines, 4);
    int h = 8 + nLines * 16 + (m.mine ? 0 : 16);
    if (m.replyTo) h += 13;
    return h;
}
void drawMessages() {
    nHits = 0;
    const int top = bodyY(), bottom = bodyBottom();
    tft.fillRect(0, top, W, bottom - top, ui::BG);
    const int count = meshUi.countIn(conv);
    if (!count) {
        tft.setTextDatum(MC_DATUM); tft.setTextColor(ui::MUTED, ui::BG);
        tft.drawString(conv.ch == MeshUi::DM ? "No direct messages yet" : "No messages yet", W / 2, (top + bottom) / 2 - 10, 2);
        tft.setTextColor(ui::DIM, ui::BG); tft.drawString(HW_KB ? "Type below; Enter sends" : "Tap below to type", W / 2, (top + bottom) / 2 + 10, 2);
        tft.setTextDatum(TL_DATUM); return;
    }
    if (scroll >= count) scroll = count - 1;
    const int bw = W * 4 / 5;
    int y = bottom - 2;   // filled from the bottom up, newest lowest
    for (int i = scroll; i < count && y > top; i++) {
        const MeshUi::Msg& m = *meshUi.inAt(conv, i);
        char lines[4][64]; int n; const int bh = bubbleH(m, bw, n, lines);
        const int need = bh + 14;
        if (y - need < top && i != scroll) break;
        y -= need;
        int wMax = 0; for (int k = 0; k < n; k++) { const int tw = measure2(lines[k]); if (tw > wMax) wMax = tw; }
        char who[32] = ""; if (!m.mine) meshUi.nameOf(m.from, who, sizeof who);
        if (!m.mine) { const int nw = (int)textW(who, 2) + 26; if (nw > wMax) wMax = nw; }
        char rp[48] = "";
        if (m.replyTo) { const MeshUi::Msg* o = meshUi.byId(m.replyTo); char on[24] = "them";
            if (o) { if (o->mine) snprintf(on, sizeof on, "you"); else meshUi.nameOf(o->from, on, sizeof on); }
            snprintf(rp, sizeof rp, "Reply to %s", on); const int rw = (int)textW(rp, 1); if (rw > wMax) wMax = rw; }
        int w = wMax + 16; if (w > bw) w = bw; if (w < 60) w = 60;
        const int x = m.mine ? W - 6 - w : 6;
        const uint16_t fill = m.mine ? ui::ACC : ui::CARD, ink = m.mine ? ui::BG : ui::TEXT;
        tft.fillRoundRect(x, y, w, bh, 10, fill);
        int ty = y + 4;
        if (!m.mine) {   // signal bars first, then the sender's name (the app's received bubble)
            if (m.rssi) sigBars(x + 8, ty + 2, m.rssi);
            tft.setTextColor(ui::ACC, fill); tft.drawString(ui::fit(who, w - 36, 2), x + (m.rssi ? 30 : 8), ty, 2); ty += 16;
        }
        if (m.replyTo) { tft.setTextColor(m.mine ? ui::BAR : ui::MUTED, fill); tft.drawString(rp, x + 8, ty, 1); ty += 13; }
        tft.setTextColor(ink, fill);
        for (int k = 0; k < n; k++) tft.drawString(lines[k], x + 8, ty + k * 16, 2);
        char ago[12], meta[32]; MeshUi::agoText(millis() - m.at, ago, sizeof ago);
        snprintf(meta, sizeof meta, "%s%s", ago, m.mine ? " · Sent" : "");
        tft.setTextColor(ui::DIM, ui::BG); tft.setTextDatum(m.mine ? TR_DATUM : TL_DATUM);
        tft.drawString(meta, m.mine ? W - 8 : 8, y + bh + 2, 1); tft.setTextDatum(TL_DATUM);
        if (nHits < 12) hits[nHits++] = { (int16_t)y, (int16_t)(y + bh), m.id, m.from, m.mine };
    }
}
void replyStrip() {
    if (!replyH()) return;
    const int y = composeY() - replyH();
    tft.fillRect(0, y, W, replyH(), ui::BAR);
    const MeshUi::Msg* o = meshUi.byId(replyTo); char on[28] = "a message"; if (o) meshUi.nameOf(o->from, on, sizeof on);
    char t[48]; snprintf(t, sizeof t, "Replying to %s", on);
    tft.setTextColor(ui::ACC, ui::BAR); tft.drawString(ui::fit(t, W - 40, 1), 8, y + 6, 1);
    tft.setTextColor(ui::MUTED, ui::BAR); tft.drawString("x", W - 16, y + 6, 1);
}
/** The two round buttons of the app: Send with location (a send arrow with a pin) and Send. */
void roundSend(int cx, int cy, bool on, bool pin) {
    const uint16_t c = on ? ui::ACC : ui::DIM;
    tft.fillCircle(cx, cy, 14, ui::BG); tft.drawCircle(cx, cy, 14, c); tft.drawCircle(cx, cy, 13, c);
    tft.fillTriangle(cx - 6, cy - 6, cx + 7, cy + 1, cx - 6, cy + 7, c); tft.fillTriangle(cx - 6, cy - 6, cx - 2, cy + 1, cx - 6, cy + 7, ui::BG);
    if (pin) { tft.fillCircle(cx - 7, cy - 7, 4, c); tft.fillTriangle(cx - 10, cy - 6, cx - 4, cy - 6, cx - 7, cy - 1, c); tft.fillCircle(cx - 7, cy - 7, 1, ui::BG); }
}
void compose() {
    const int y = composeY();
    tft.fillRect(0, y, W, ACT_H, ui::BG);
    const bool showStatus = status[0] && millis() - statusAt < 6000;
    const int fw = W - 4 - 2 * 34 - 6;
    tft.fillRoundRect(4, y + 4, fw, ACT_H - 8, 13, ui::CARD); tft.drawRoundRect(4, y + 4, fw, ACT_H - 8, 13, kbShown() ? ui::ACC : ui::LINE);
    tft.setTextDatum(ML_DATUM);
    if (showStatus && !draft[0]) { tft.setTextColor(ui::MUTED, ui::CARD); tft.drawString(ui::fit(status, fw - 16, 1), 14, y + ACT_H / 2, 1); }
    else if (!draft[0]) { tft.setTextColor(ui::DIM, ui::CARD); tft.drawString(conv.ch == MeshUi::DM ? "Private message" : "Message", 14, y + ACT_H / 2, 2); }
    else {   // the end of the draft, so the cursor stays in view
        const char* p = draft; while (*p && textW(p, 2) > fw - 24) p++;
        tft.setTextColor(ui::TEXT, ui::CARD); tft.drawString(p, 14, y + ACT_H / 2, 2);
        const int cx = 14 + (int)textW(p, 2) + 1; tft.drawFastVLine(cx, y + 11, ACT_H - 22, ui::ACC);
    }
    tft.setTextDatum(TL_DATUM);
    roundSend(W - 52, y + ACT_H / 2, draft[0] != 0, true);
    roundSend(W - 18, y + ACT_H / 2, draft[0] != 0, false);
}
void quickRow() {
    const int y = H - KB_H - QR_H;
    tft.fillRect(0, y, W, QR_H, ui::BAR);
    int x = 4;
    for (int i = 0; i < MeshUi::QR; i++) {
        const int w = (int)textW(quick[i], 1) + 16; if (x + w > W - 4) break;
        tft.fillRoundRect(x, y + 4, w, QR_H - 8, 8, ui::CARD); tft.drawRoundRect(x, y + 4, w, QR_H - 8, 8, ui::LINE);
        tft.setTextColor(ui::TEXT, ui::CARD); tft.setTextDatum(MC_DATUM); tft.drawString(quick[i], x + w / 2, y + QR_H / 2, 1); tft.setTextDatum(TL_DATUM);
        x += w + 4;
    }
}
int quickAt(int x) {   // which chip of the quick replies row
    int cx = 4;
    for (int i = 0; i < MeshUi::QR; i++) { const int w = (int)textW(quick[i], 1) + 16; if (cx + w > W - 4) break; if (x >= cx && x < cx + w) return i; cx += w + 4; }
    return -1;
}
void keyboard() {
    const int y0 = H - KB_H;
    tft.fillRect(0, y0, W, KB_H, ui::BAR);
    MeshUi::KeyBox k[48]; const int n = MeshUi::keyLayout(kbLayer, W, KB_H, k, 48);
    tft.setTextDatum(MC_DATUM);
    for (int i = 0; i < n; i++) {
        const bool act = k[i].code == MeshUi::K_SEND, special = k[i].code < 32;
        const uint16_t f = act ? (draft[0] ? ui::ACC : ui::LINE) : special ? ui::LINE : ui::CARD;
        tft.fillRoundRect(k[i].x, y0 + k[i].y, k[i].w, k[i].h, 5, f);
        tft.setTextColor(act ? ui::BG : ui::TEXT, f);
        tft.drawString(k[i].label, k[i].x + k[i].w / 2, y0 + k[i].y + k[i].h / 2 + 1, k[i].w > 30 || k[i].code < 32 ? 1 : 2);
    }
    tft.setTextDatum(TL_DATUM);
}
constexpr int NODE_ROW = 32;
void drawNodes() {
    nHits = 0;
    const int top = bodyY(), bottom = bodyBottom();
    tft.fillRect(0, top, W, bottom - top, ui::BG);
    int idx[MeshUi::NODES]; const int n = meshUi.byRecent(idx, MeshUi::NODES);
    if (!n) {
        tft.setTextDatum(MC_DATUM); tft.setTextColor(ui::MUTED, ui::BG);
        tft.drawString("No nodes heard yet", W / 2, (top + bottom) / 2, 2); tft.setTextDatum(TL_DATUM); return;
    }
    const int rows = (bottom - top - 4) / NODE_ROW;
    if (scroll > n - rows) scroll = n - rows;
    if (scroll < 0) scroll = 0;
    double la = 0, lo = 0; const bool me = myPos(la, lo);
    tft.fillRoundRect(4, top + 4, W - 8, (rows < n - scroll ? rows : n - scroll) * NODE_ROW, 10, ui::CARD);   // one compact card, as the app
    for (int r = 0; r < rows && scroll + r < n; r++) {
        const MeshUi::Node& d = meshUi.nodes[idx[scroll + r]];
        const int y = top + 4 + r * NODE_ROW;
        char nm[32], ago[12], line2[48], dist[16] = "";
        meshUi.nameOf(d.id, nm, sizeof nm); MeshUi::agoText(millis() - d.at, ago, sizeof ago);
        if (me && d.hasPos) MeshUi::distText(MeshUi::meters(la, lo, d.lat, d.lon), dist, sizeof dist);
        snprintf(line2, sizeof line2, "%s%s%s%s", d.shortName[0] ? d.shortName : "", d.shortName[0] && dist[0] ? " · " : "", dist,
            !d.hasPos ? (d.shortName[0] ? " · no position" : "no position") : "");
        sigBars(12, y + 9, d.rssi);   // bars in front, as the app's rows
        tft.setTextColor(ui::TEXT, ui::CARD); tft.drawString(ui::fit(nm, W - 100, 2), 38, y + 3, 2);
        tft.setTextColor(ui::MUTED, ui::CARD); tft.drawString(line2, 38, y + 20, 1);
        tft.setTextDatum(TR_DATUM); tft.setTextColor(ui::DIM, ui::CARD); tft.drawString(ago, W - 12, y + 6, 1); tft.setTextDatum(TL_DATUM);
        if (r + 1 < rows && scroll + r + 1 < n) tft.drawFastHLine(12, y + NODE_ROW - 1, W - 24, ui::LINE);
        if (nHits < 12) hits[nHits++] = { (int16_t)y, (int16_t)(y + NODE_ROW), 0, d.id, false };
    }
}
void drawMap() {
    const int mx = 4, my = bodyY() + 4, mw = W - 8, mh = bodyBottom() - bodyY() - 8;
    tft.fillRect(0, bodyY(), W, bodyBottom() - bodyY(), ui::BG);
    tft.fillRoundRect(mx, my, mw, mh, 10, ui::CARD);
    double la = 0, lo = 0; const bool me = myPos(la, lo);
    MeshUi::MapView v;
    if (!MeshUi::fitMap(meshUi, me, la, lo, mw, mh, v)) {
        tft.setTextDatum(MC_DATUM); tft.setTextColor(ui::MUTED, ui::CARD);
        tft.drawString("No positions heard yet", mx + mw / 2, my + mh / 2, 2); tft.setTextDatum(TL_DATUM); return;
    }
    tft.drawFastHLine(mx + 6, my + mh / 2, mw - 12, ui::LINE); tft.drawFastVLine(mx + mw / 2, my + 6, mh - 12, ui::LINE);
    tft.setTextColor(ui::MUTED, ui::CARD); tft.drawString("N", mx + mw / 2 + 4, my + 4, 1);
    for (int i = 0; i < meshUi.nNodes; i++) {
        const MeshUi::Node& d = meshUi.nodes[i]; if (!d.hasPos) continue;
        int x, y; MeshUi::project(v, d.lat, d.lon, mw, mh, x, y); x += mx; y += my;
        tft.fillCircle(x, y, 5, ui::CARD); tft.fillCircle(x, y, 4, millis() - d.at < 120000 ? ui::GOOD : ui::MUTED);
        char nm[32]; const char* label = d.shortName[0] ? d.shortName : meshUi.nameOf(d.id, nm, sizeof nm);
        tft.setTextColor(ui::TEXT, ui::CARD); tft.drawString(label, x + 7 > mx + mw - 40 ? x - 40 : x + 7, y - 4, 1);
    }
    if (me) { int x, y; MeshUi::project(v, la, lo, mw, mh, x, y); x += mx; y += my;
        tft.fillTriangle(x, y - 7, x - 6, y + 6, x + 6, y + 6, ui::ACC); tft.setTextColor(ui::ACC, ui::CARD); tft.drawString("You", x + 9, y - 4, 1); }
    char across[24], sc[16]; MeshUi::distText(v.mPerPx * mw, sc, sizeof sc); snprintf(across, sizeof across, "%s across", sc);
    tft.setTextColor(ui::MUTED, ui::CARD); tft.drawString(across, mx + 8, my + mh - 14, 1);
}
/** A bottom sheet, as the app's menus: a title and up to 7 rows. Returns the row height and its top. */
constexpr int SHEET_ROW = 30;
int sheetTop(int rows) { return H - 10 - (rows + 1) * SHEET_ROW; }
void sheetFrame(const char* title, int rows) {
    const int y = sheetTop(rows), h = (rows + 1) * SHEET_ROW + 6;
    tft.fillRoundRect(4, y, W - 8, h, 12, ui::CARD); tft.drawRoundRect(4, y, W - 8, h, 12, ui::LINE);
    tft.setTextColor(ui::MUTED, ui::CARD); tft.drawString(ui::fit(title, W - 30, 1), 16, y + 11, 1);
}
void sheetRow(int rows, int i, const char* label, bool accent, const char* right = nullptr) {
    const int y = sheetTop(rows) + (i + 1) * SHEET_ROW;
    tft.drawFastHLine(12, y, W - 24, ui::LINE);
    tft.setTextColor(accent ? ui::ACC : ui::TEXT, ui::CARD); tft.drawString(ui::fit(label, W - 80, 2), 16, y + 7, 2);
    if (right) { tft.setTextDatum(TR_DATUM); tft.setTextColor(ui::ACC, ui::CARD); tft.drawString(right, W - 16, y + 9, 1); tft.setTextDatum(TL_DATUM); }
}
int sheetRowAt(int rows, int y) { const int r = (y - sheetTop(rows)) / SHEET_ROW - 1; return y < sheetTop(rows) ? -2 : r; }
MeshUi::Conv convList[16]; int nConv = 0;
void listConvs() { bool set[8]; for (int i = 0; i < 8; i++) set[i] = ltx::chanSet(i); nConv = meshUi.convs(convList, 7, set); }
bool canDm(uint32_t who) { return ltx::keyKnown(who); }
void drawSheet() {
    switch (sheet) {
    case Sheet::MSG: {
        const bool dm = canDm(selFrom) && conv.ch != MeshUi::DM;
        const int rows = dm ? 3 : 2; char nm[32]; meshUi.nameOf(selFrom, nm, sizeof nm);
        sheetFrame(nm, rows); sheetRow(rows, 0, "Reply", true);
        if (dm) sheetRow(rows, 1, "Message privately", false);
        sheetRow(rows, rows - 1, "Cancel", false); break; }
    case Sheet::CONVS: {
        listConvs(); sheetFrame("Conversations", nConv);
        for (int i = 0; i < nConv; i++) { char nm[40]; char u[12] = ""; const int k = meshUi.unreadIn(convList[i]); if (k) snprintf(u, sizeof u, "%d new", k);
            sheetRow(nConv, i, convName(convList[i], nm, sizeof nm), convList[i] == conv, u[0] ? u : nullptr); }
        break; }
    case Sheet::LOC: {
        sheetFrame(ltx::locShare() ? "Send with my location" : "Send with location · sharing is off", 3);
        sheetRow(3, 0, "Exact", true); sheetRow(3, 1, "Approximate (1 mi)", false); sheetRow(3, 2, "Cancel", false); break; }
    case Sheet::QUICK: {
        sheetFrame("Quick replies", MeshUi::QR);
        for (int i = 0; i < MeshUi::QR; i++) sheetRow(MeshUi::QR, i, quick[i], false); break; }
    default: break;
    }
}
/** fw 2.50 (Detector Gemini 40): while only the draft changed (typing), only the compose row is redrawn; the rest repaints
 *  when anything it shows changed (a message, a node, the view, the channel, the scroll, the minute for "4 min"). */
uint32_t bodySig() {
    uint32_t h = 2166136261u;
    auto mix = [&](uint32_t v) { h ^= v; h *= 16777619u; };
    mix(view); mix(scroll); mix(conv.ch); mix(conv.peer); mix(meshUi.nMsgs); mix(meshUi.head); mix(meshUi.nNodes); mix(meshUi.unread);
    mix(millis() / 60000); mix(kbOpen); mix(kbLayer); mix(replyTo); mix((uint32_t)sheet); mix(selId);
    for (int i = 0; i < meshUi.nNodes; i++) { mix(meshUi.nodes[i].id); mix(meshUi.nodes[i].at); mix(meshUi.nodes[i].hasPos); }
    double la, lo; if (myPos(la, lo)) { mix((uint32_t)(int32_t)(la * 10000)); mix((uint32_t)(int32_t)(lo * 10000)); }
    return h;
}
void draw() {
    static uint32_t lastSig = 0;
    loadQuick();
    if (view == 0 && sheet == Sheet::NONE) meshUi.markSeen(conv);   // seen (before the signature, so it doesn't change after this draw)
    const uint32_t sig = bodySig();
    if (!detectFull && sig == lastSig) { if (view == 0) { compose(); if (kbShown()) keyboard(); } return; }
    lastSig = sig; detectFull = false;
    segmented();
    if (view == 0) { convRow(); drawMessages(); replyStrip(); compose(); }
    else if (view == 1) drawNodes(); else drawMap();
    if (kbShown()) { quickRow(); keyboard(); } else ui::tabBar();
    if (sheet != Sheet::NONE) drawSheet();
}
// ---- sending (the LoRa radio sends only from here, on the owner's tap)
bool locWanted = false; bool locApprox = false;
void sendDraft(bool withLoc = false, bool approx = false) {
    if (!draft[0]) return;
    double la = 0, lo = 0; const bool pos = withLoc && myPos(la, lo);
    if (withLoc && !pos) { say("No position yet: GPS or phone needed"); return; }
    if (pos && approx) { la = (floor(la * 64) + 0.5) / 64; lo = (floor(lo * 64) + 0.5) / 64; }   // about 1 mile, like the app
    const char* why = ltx::screenText(conv, draft, replyTo, pos, la, lo);
    if (why) { say(why); return; }
    draft[0] = 0; replyTo = 0; scroll = 0;
    say(pos && !ltx::locShare() ? "Location sent with this text only · sharing stays off" : "");
    redraw = true;
}
void setView(int v) { view = (v + 3) % 3; scroll = 0; sheet = Sheet::NONE; if (view != 0) kbOpen = false; redraw = true; }
void openConv(const MeshUi::Conv& c) { conv = c; scroll = 0; replyTo = 0; sheet = Sheet::NONE; setView(0); }
/** A key from the keyboard (hardware or pop-up): letters into the draft, Backspace, Enter sends. */
void key(uint8_t k) {
    const size_t n = strlen(draft);
    if (k == 0x0D || k == 0x0A || k == MeshUi::K_SEND) { sendDraft(); return; }
    if (k == 0x08) { if (n) draft[n - 1] = 0; redraw = true; return; }
    if (k == 0x1B) { if (sheet != Sheet::NONE) sheet = Sheet::NONE; else if (replyTo) replyTo = 0; redraw = true; return; }
    if (k >= 32 && k < 127 && n + 1 < sizeof draft) { draft[n] = (char)k; draft[n + 1] = 0; status[0] = 0; redraw = true; }
}
void sheetTap(int x, int y) {
    (void)x;
    switch (sheet) {
    case Sheet::MSG: {
        const bool dm = canDm(selFrom) && conv.ch != MeshUi::DM; const int rows = dm ? 3 : 2, r = sheetRowAt(rows, y);
        sheet = Sheet::NONE;
        if (r == 0) { replyTo = selId; if (!HW_KB) kbOpen = true; }
        else if (dm && r == 1) { MeshUi::Conv c; c.ch = MeshUi::DM; c.peer = selFrom; openConv(c); if (!HW_KB) kbOpen = true; }
        break; }
    case Sheet::CONVS: { const int r = sheetRowAt(nConv, y); sheet = Sheet::NONE; if (r >= 0 && r < nConv) openConv(convList[r]); break; }
    case Sheet::LOC: { const int r = sheetRowAt(3, y); sheet = Sheet::NONE; if (r == 0 || r == 1) sendDraft(true, r == 1); break; }
    case Sheet::QUICK: { const int r = sheetRowAt(MeshUi::QR, y); sheet = Sheet::NONE;
        if (r >= 0 && r < MeshUi::QR) snprintf(draft, sizeof draft, "%s", quick[r]); break; }
    default: sheet = Sheet::NONE;
    }
    redraw = true;
}
bool tap(int x, int y) {
    redraw = true;
    if (sheet != Sheet::NONE) { sheetTap(x, y); return true; }
    if (y < HEAD_H) { const int i = (x - 4) * 3 / (W - 8); if (i >= 0 && i < 3) setView(i); return true; }
    if (view == 0) {
        if (y < HEAD_H + CONV_H) { if (HW_KB && x >= W - 62) sheet = Sheet::QUICK; else sheet = Sheet::CONVS; return true; }
        if (kbShown() && y >= H - KB_H) {
            const uint8_t k = MeshUi::keyAt(kbLayer, W, KB_H, x, y - (H - KB_H));
            if (k == MeshUi::K_SHIFT) kbLayer = kbLayer == 1 ? 0 : 1;
            else if (k == MeshUi::K_SYM) kbLayer = kbLayer == 2 ? 0 : 2;
            else if (k == MeshUi::K_HIDE) kbOpen = false;
            else if (k) { key(k); if (kbLayer == 1 && k >= 'A' && k <= 'Z') kbLayer = 0; }   // one capital, like a phone
            return true;
        }
        if (kbShown() && y >= H - KB_H - QR_H) { const int q = quickAt(x); if (q >= 0) snprintf(draft, sizeof draft, "%s", quick[q]); return true; }
        const int cy = composeY();
        if (y >= cy && y < cy + ACT_H) {
            if (x >= W - 34) sendDraft();
            else if (x >= W - 68) { if (draft[0]) sheet = Sheet::LOC; }
            else if (!HW_KB) kbOpen = true;
            return true;
        }
        if (replyH() && y >= cy - replyH() && y < cy) { replyTo = 0; return true; }
        for (int i = 0; i < nHits; i++) if (y >= hits[i].y0 && y < hits[i].y1 && !hits[i].mine) { selId = hits[i].id; selFrom = hits[i].from; sheet = Sheet::MSG; return true; }
        if (kbShown()) kbOpen = false;   // a tap on the messages closes the keyboard
        return true;
    }
    if (view == 1) {   // a node: message it privately when its key is known, else on the channel
        for (int i = 0; i < nHits; i++) if (y >= hits[i].y0 && y < hits[i].y1) {
            if (canDm(hits[i].from)) { MeshUi::Conv c; c.ch = MeshUi::DM; c.peer = hits[i].from; openConv(c); if (!HW_KB) kbOpen = true; }
            else say("No key yet: they need to send their name first");
            return true;
        }
    }
    return true;
}
void nav(int dir) {   // the trackball and swipes: 1 down / older, -1 up / newer, 2 next view, -2 previous view
    if (dir == 2 || dir == -2) { if (!kbShown()) setView(view + (dir > 0 ? 1 : -1)); return; }
    if (view == 0) { scroll += dir > 0 ? -1 : 1; if (scroll < 0) scroll = 0; }
    else if (view == 1) { scroll += dir > 0 ? 1 : -1; if (scroll < 0) scroll = 0; }
    redraw = true;
}
#if defined(TD_KB_ADDR)
#if !defined(TD_HOST)
uint8_t readKey() { uint8_t b = 0; if (!lgfx::i2c::transactionRead(0, TD_KB_ADDR, &b, 1, 400000).has_value()) return 0; return b; }
#else
uint8_t readKey() { return 0; }
#endif
void keyTick(uint32_t now) {
    static uint32_t at = 0;
    if (now - at < 30) return;
    at = now;
    const uint8_t k = readKey();
    if (!k) return;
    if (screenOff) { setScreen(false); return; }
    if (page != Page::MESH && k >= 32 && k < 127) { openPage(Page::MESH); view = 0; }   // typing opens the messages
    if (page == Page::MESH) { if (view != 0) setView(0); key(k); }
}
#else
void keyTick(uint32_t) {}
#endif
}  // namespace meshpg
#endif

void draw() {
    {   // fw 1.7: whenever a different screen was drawn last time, the next one repaints fully. (The Detect page used
        // to remember only its own last draw, so going Back from a details or Settings page left that page showing
        // under the Detect page, which then redrew only what had changed.)
        static uint32_t lastScreen = 0xFFFFFFFF;
        const uint32_t scr = ((uint32_t)over << 8) | ((uint32_t)sos << 4) | (uint32_t)page;
        if (scr != lastScreen) { detectFull = true; dashFull = true; }
        lastScreen = scr;
    }
    if (over == Over::CAL) { drawCal(); return; }
    if (sos == Sos::IDLE && over == Over::DETAIL) { drawDetail(); return; }
    if (sos == Sos::IDLE && over == Over::SETTINGS) { drawSettings(); return; }
    if (sos == Sos::IDLE && over == Over::QMENU) { drawQMenu(); return; }   // 0.0.17b
    if (sos == Sos::IDLE && over == Over::SOSASK) { drawSosAsk(); return; }
    if (sos == Sos::IDLE && over == Over::PAIR) { drawPair(); return; }
    if (sos == Sos::IDLE && over == Over::KNOWN) { drawKnown(); return; }
    if (sos == Sos::IDLE && over == Over::NETS) { drawNets(); return; }   // fw 2.66
    {   // fw 1.3: the learn page repaints fully when it's opened
        static Over prevOver = Over::NONE; static Sos prevSos = Sos::IDLE;
        if (over == Over::LEARN && (prevOver != Over::LEARN || prevSos != sos)) learnFull = true;
        prevOver = over; prevSos = sos;
    }
    if (sos == Sos::IDLE && over == Over::LEARN) { drawLearn(); return; }
    if (sos == Sos::IDLE && over == Over::PICK) { drawPick(); return; }   // fw 2.2
    if (sos == Sos::IDLE && page == Page::DASH) { drawDash(); return; }
#if TD_MESH_UI
    if (sos == Sos::IDLE && page == Page::MESH) { meshpg::draw(); return; }   // fw 2.49
#endif
    using namespace ui;
    // fw 1.1: drawn in place: the whole screen is cleared only when the Detect page is (re)opened; after that only
    // what changed is redrawn (no full-screen repaint, which ran down the screen with every detection)
    static uint32_t lastKey = 0xFFFFFFFF;
    const uint32_t key = ((uint32_t)over << 8) | ((uint32_t)sos << 4) | (uint32_t)page;
    const bool full = key != lastKey || detectFull;
    lastKey = key; detectFull = false;
    static char hdrSig[48] = "";
    static uint32_t rowSig[REC_ROWS > 0 ? REC_ROWS : 1]; static uint32_t rowDyn[REC_ROWS]; static int lastPageChip = -1; static bool wasEmpty = false;
    if (full) {
        tft.fillScreen(BG); hdrSig[0] = 0; lastPageChip = -1; wasEmpty = false;
        for (auto& r : rowSig) r = 0xFFFFFFFF;
    }
    {   // the header: only when its title, link or chips changed
        char sig[48]; snprintf(sig, sizeof sig, "%s|%d|%d|%d", sos == Sos::IDLE && sosStatus[0] ? sosStatus : "Detector", connected, campOn, hubOn);
        if (strcmp(sig, hdrSig) != 0) { snprintf(hdrSig, sizeof hdrSig, "%s", sig); header(sos == Sos::IDLE && sosStatus[0] ? sosStatus : "Detector"); }
    }
    // the two summary cards: Heard (since it started) and Alerts (warnings in the recent list), as on the V4's screen
    uint32_t heard = 0; for (int k = 0; k < (int)Det::Kind::COUNT; k++) heard += counts[k];
    int alerts = 0; for (int i = 0; i < recentN; i++) if (isWarning(recent[i].kind, recent[i].detail)) alerts++;
    {
        static uint32_t sumSig = 0xFFFFFFFF;
        const uint32_t sig = heard * 131u + (uint32_t)alerts;
        if (full || sig != sumSig) {
            sumSig = sig;
            const int cw = (UW - 16) / 2;
            for (int c = 0; c < 2; c++) {
                const int x = 6 + c * (cw + 4);
                const uint32_t v = c == 0 ? heard : (uint32_t)alerts;
                const uint16_t vc = v == 0 ? DIM : c == 1 ? WARN : TEXT;
                tft.fillRoundRect(x, SUM_Y, cw, SUM_H, 8, CARD);
                if (c == 1 && v) tft.fillRoundRect(x, SUM_Y + 6, 3, SUM_H - 12, 1, WARN);
                char num[12]; snprintf(num, sizeof num, "%lu", (unsigned long)(v > 99999 ? 99999 : v));
                if (TALL) {   // label above a big number
                    tft.setTextDatum(TL_DATUM); tft.setTextColor(MUTED, CARD); tft.drawString(c == 0 ? "HEARD" : "ALERTS", x + 10, SUM_Y + 6, 1);
                    tft.setTextDatum(BL_DATUM); tft.setTextColor(vc, CARD); tft.drawString(num, x + 10, SUM_Y + SUM_H - 1, 4);
                } else {      // label left, number right
                    tft.setTextDatum(ML_DATUM); tft.setTextColor(MUTED, CARD); tft.drawString(c == 0 ? "Heard" : "Alerts", x + 10, SUM_Y + SUM_H / 2 + 1, 2);
                    tft.setTextDatum(MR_DATUM); tft.setTextColor(vc, CARD); tft.drawString(num, x + cw - 10, SUM_Y + SUM_H / 2 + 1, 4);
                }
            }
            tft.setTextDatum(TL_DATUM);
        }
    }
    if (TALL && full) { tft.setTextDatum(ML_DATUM); tft.setTextColor(ACC, BG); tft.drawString("Heard nearby", 8, LBL_Y + 6, 2); tft.setTextDatum(TL_DATUM); }
    if (full) drawRadios();   // fw 2.66
    // the list: one row per find, newest first; swipe up/down (or tap the dots) for more
    if (recentN == 0) {
        if (!wasEmpty) {
            wasEmpty = true;
            tft.fillRect(0, REC_Y - 2, UW, DOTS_Y + 5 - (REC_Y - 2), BG);
            const int ch = TALL ? 70 : 60;
            tft.fillRoundRect(6, REC_Y, UW - 12, ch, 8, CARD);
            tft.setTextDatum(MC_DATUM); tft.setTextColor(TEXT, CARD); tft.drawString("Listening...", UW / 2, REC_Y + ch / 2 - 10, 2);
            tft.setTextColor(MUTED, CARD); tft.drawString(connected ? "Nothing heard yet" : "Open Trail Dash to connect", UW / 2, REC_Y + ch / 2 + 10, 2);
            tft.setTextDatum(TL_DATUM);
        }
    } else if (wasEmpty) { wasEmpty = false; tft.fillRect(0, REC_Y - 2, UW, DOTS_Y + 5 - (REC_Y - 2), BG); for (auto& r : rowSig) r = 0xFFFFFFFF; lastPageChip = -1; }
    const uint32_t now = millis();
    for (int i = 0; i < REC_ROWS; i++) {
        const int idx = recentPage * REC_ROWS + i;
        const int y = REC_Y + i * REC_H;
        if (idx >= recentN) {
            if (rowSig[i] != 0 && recentN) tft.fillRect(0, y, UW, REC_H, BG);
            rowSig[i] = 0; continue;
        }
        const Recent& r = recent[idx];
        const bool kn = r.hasMac && isKnown(r.mac);
        const bool warn = !kn && isWarning(r.kind, r.detail);
        // fw 2.1 (owner: a flicker every 3-5 s): what the row is repaints the row; how often and how strong only
        // redraws the second line and the bars, over the old ones in one pass
        uint32_t sig = 2166136261u;
        auto mix = [&](uint32_t& h, uint32_t v) { h ^= v; h *= 16777619u; };
        mix(sig, r.kind); mix(sig, kn); mix(sig, warn);
        for (const char* c = r.detail[0] ? r.detail : r.id; *c; c++) mix(sig, (uint8_t)*c);
        for (int b = 0; b < 6; b++) mix(sig, r.mac[b]);
        uint32_t dyn = 2166136261u;
        mix(dyn, r.hits > 999 ? 999 : r.hits); mix(dyn, r.rssi >= -55 ? 4 : r.rssi >= -67 ? 3 : r.rssi >= -78 ? 2 : r.rssi >= -90 ? 1 : r.rssi ? 5 : 0);
        mix(dyn, r.first);
        const bool whole = sig != rowSig[i];
        if (!whole && dyn == rowDyn[i]) continue;
        rowSig[i] = sig; rowDyn[i] = dyn;
        if (!whole) { rowLine2(r, kn, y); continue; }
        tft.fillRect(0, y, UW, REC_H, BG);
        tft.fillRoundRect(6, y, UW - 12, REC_H - 4, 8, CARD);
        if (warn) tft.fillRoundRect(6, y + 6, 3, REC_H - 16, 1, WARN);
        tft.fillCircle(16, y + 12, 4, now - r.at < 120000 ? GOOD : DIM);
        char nm[48]; snprintf(nm, sizeof nm, "%s%s", warn ? "! " : "", nameOf(r.kind, r.mac, r.hasMac, false));
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(warn ? WARN : kn ? MUTED : TEXT, CARD); tft.drawString(fit(nm, UW - 70, 2), 28, y + 12, 2);
        rowLine2(r, kn, y);
    }
    // page dots under the list
    const int pages = (recentN + REC_ROWS - 1) / REC_ROWS;
    const int chip = pages > 1 ? recentPage * 16 + pages : 0;
    if (chip != lastPageChip) {
        lastPageChip = chip;
        tft.fillRect(0, DOTS_Y - 4, TALL ? UW : RAD_X, 9, BG);   // fw 2.66: wide screens keep the radios at the right
        if (pages > 1) for (int p2 = 0; p2 < pages && p2 < (TALL ? 12 : 10); p2++) {
            const int cx = TALL ? UW / 2 - (pages - 1) * 6 + p2 * 12 : 14 + p2 * 12;
            if (p2 == recentPage) tft.fillRoundRect(cx - 5, DOTS_Y - 2, 10, 4, 2, ACC); else tft.fillCircle(cx, DOTS_Y, 2, DIM);
        }
    }
    drawAges(now);
    if (full) tabBar();
    drawSos();
}

/** fw 2.65: [text] word-wrapped into [maxW] pixels from (x, y), [lh] apart, at most [maxLines]; returns the lines used. */
int wrapText(const char* text, int x, int y, int maxW, uint8_t font, int lh, int maxLines, uint16_t fg, uint16_t bg) {
    tft.setTextDatum(TL_DATUM); tft.setTextColor(fg, bg);
    char line[96] = ""; int n = 0; const char* p = text;
    while (*p && n < maxLines) {
        while (*p == ' ') p++;
        const char* e = p; while (*e && *e != ' ') e++;
        char word[48]; snprintf(word, sizeof word, "%.*s", (int)(e - p), p);
        char test[96]; snprintf(test, sizeof test, "%s%s%s", line, line[0] ? " " : "", word);
        if (line[0] && (int)textW(test, font) > maxW) { tft.drawString(line, x, y + n * lh, font); n++; snprintf(line, sizeof line, "%s", word); }
        else snprintf(line, sizeof line, "%s", test);
        p = e;
    }
    if (line[0] && n < maxLines) { tft.drawString(ui::fit(line, maxW, font), x, y + n * lh, font); n++; }
    return n;
}
int groupListTop = 0;   // fw 2.65: the top of a group page's list (it moves with the wrapped text above it)
/** v2.1.67 (owner): what a detection is: a Recent row (its address, signal, channel, times heard) or a group. */
void drawDetail() {
    using namespace ui;
    tft.fillScreen(BG);
    const bool row = detailIdx >= 0 && detailIdx < recentN;
    const uint8_t k = row ? recent[detailIdx].kind : detailKind;
    const uint32_t now = millis();
    const int VX = TALL ? 72 : 86;   // where a fact's value starts
    auto fact = [&](int y, const char* name, const char* v) {
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(MUTED, BG); tft.drawString(name, 8, y, 2);
        tft.setTextColor(TEXT, BG); tft.drawString(fit(v, UW - VX - 8, 2), VX, y, 2);
    };
    if (!row) {   // fw 1.0: a group: what it covers, how many, and its latest ones (tap one for its details)
        static const char* const GROUP[6] = { "Trackers", "Drones", "Cameras", "Flock / ALPR", "Police", "Alerts" };
        static const char* const COVERS[6] = {
            // fw 2.21 (owner: in line with the app): the app's "What it detects" wording
            "AirTag, Google, SmartTag, Tile and other tags; alerts if one moves with you.",
            "Remote ID drones and pilots; DJI Wi-Fi drones that send none; FPV links.",
            "Wi-Fi cameras by maker, spy-camera setup networks; camera glasses (Ray-Ban Meta).",
            "Flock plate cameras (ALPR), by their network names.",
            "Axon, WatchGuard and Digital Ally gear; fleet routers (not only police).",
            "Hacking gadgets, fake hotspots, jamming, camp arrivals and card skimmers." };
        const int t = tileOf(k) < 0 ? 0 : tileOf(k);
        backHeader(GROUP[t]);
        const int lines = wrapText(COVERS[t], 8, HEAD_H + 8, UW - 16, 2, 17, 3, MUTED, BG);
        int y = HEAD_H + 8 + lines * 17 + 10;
        char v[40]; uint32_t n = 0; for (int i = 0; i < (int)Det::Kind::COUNT; i++) if (tileOf((uint8_t)i) == t) n += counts[i];
        if (n) snprintf(v, sizeof v, "%lu since it started", (unsigned long)n); else snprintf(v, sizeof v, "None yet");
        fact(y, "Heard", v);
        y += 14; tft.drawFastHLine(8, y, UW - 16, LINE); y += 6;
        groupListTop = y;   // where onTap finds its rows
        int shown = 0;
        for (int i = 0; i < recentN && y + 30 <= TAB_Y - 4; i++) {
            if (tileOf(recent[i].kind) != t) continue;
            const Recent& r = recent[i];
            tft.fillRoundRect(6, y, UW - 12, 28, 7, CARD);
            const bool kn = r.hasMac && isKnown(r.mac);
            tft.fillCircle(16, y + 14, 4, now - r.at < 120000 ? GOOD : DIM);
            tft.setTextDatum(ML_DATUM); tft.setTextColor(kn ? MUTED : TEXT, CARD);
            tft.drawString(fit(nameOf(r.kind, r.mac, r.hasMac, false), UW - 90, 2), 28, y + 14, 2);
            char a1[8]; ago(a1, sizeof a1, now - r.at);
            tft.setTextDatum(MR_DATUM); tft.setTextColor(MUTED, CARD); tft.drawString(a1, UW - 24, y + 14, 1);
            tft.fillTriangle(UW - 19, y + 10, UW - 19, y + 18, UW - 14, y + 14, ACC);
            y += 32; shown++;
        }
        if (!shown) wrapText("When one is heard it shows here and in the list.", 8, y + 4, UW - 16, 2, 17, 2, DIM, BG);
        tft.setTextDatum(TL_DATUM);
        tabBar(); return;
    }
    backHeader("Detection");
    const Recent& r = recent[detailIdx];
    const bool knT = r.hasMac && isKnown(r.mac);
    const bool warn = !knT && isWarning(k, r.detail);
    tft.fillCircle(14, HEAD_H + 22, 5, now - r.at < 120000 ? GOOD : DIM);
    const char* nm = nameOf(k, r.mac, r.hasMac, false);
    const uint8_t tf = (int)textW(nm, 4) <= UW - 34 ? 4 : 2;   // big when it fits
    tft.setTextDatum(ML_DATUM); tft.setTextColor(warn ? WARN : TEXT, BG); tft.drawString(fit(nm, UW - 34, tf), 26, HEAD_H + 22, tf);
    int y = HEAD_H + 40;
    if (knT) {   // fw 1.1 (fw 1.3: any kind)
        tft.fillRoundRect(8, y, 112, 16, 5, GOOD); tft.setTextDatum(MC_DATUM); tft.setTextColor(BG, GOOD); tft.drawString("KNOWN: NO ALERTS", 64, y + 8, 1);
        y += 22;
    }
    const char *a, *b; kindInfo(k, a, b);
    char info[100]; snprintf(info, sizeof info, "%s %s", a, b);
    y += wrapText(info, 8, y, UW - 16, 2, 17, TALL ? 4 : 2, MUTED, BG) * 17 + 4;
    tft.drawFastHLine(8, y, UW - 16, LINE); y += 12;
    char v[48];
    if (r.hasMac) snprintf(v, sizeof v, "%02X:%02X:%02X:%02X:%02X:%02X", r.mac[0], r.mac[1], r.mac[2], r.mac[3], r.mac[4], r.mac[5]);
    else snprintf(v, sizeof v, "%s", r.id);
    const int FH = TALL ? 20 : 17;
    fact(y, r.hasMac ? "Address" : "Source", v); y += FH;
    fact(y, "Detail", r.detail[0] && detailText(r.kind, r.detail)[0] ? detailText(r.kind, r.detail) : "-"); y += FH;
    if (r.rssi) {
        char ch[12]; if (r.ch) snprintf(ch, sizeof ch, "Wi-Fi ch %u", r.ch); else snprintf(ch, sizeof ch, "Bluetooth");
        snprintf(v, sizeof v, "%s, %s", signalWord(r.rssi), ch);   // fw 2.39: the app's signal words (fw 2.65: no dBm, as the app)
        fact(y, "Signal", v);
    } else fact(y, "Signal", "-");
    y += FH;
    char a1[8], a2[8]; ago(a1, sizeof a1, now - r.first); ago(a2, sizeof a2, now - r.at);
    if (r.hits > 1) snprintf(v, sizeof v, "%u times, last %s ago", r.hits, a2); else snprintf(v, sizeof v, "once, %s ago", a2);
    fact(y, "Heard", v); y += FH;
    if (r.hits > 1 && TALL) { snprintf(v, sizeof v, "%s ago", a1); fact(y, "First", v); }
    // a device heard more than once can be marked as yours (known): no more light, count or pin for it
    if (r.hasMac) {   // fw 1.3: any device with an address can be marked known
        const int by = TAB_Y - 34;
        if (knT) button(8, by, UW - 16, 28, "Known: no alerts (tap to undo)", 0);
        else if (r.hits < 2) button(8, by, UW - 16, 28, "Mark known: once heard again", 2);
        else button(8, by, UW - 16, 28, TALL ? "Mark known (mine)" : "Mark known (mine or my group's)", 1);
    }
    tft.setTextDatum(TL_DATUM);
    tabBar();
}

/** v2.1.67 (owner): Settings: screen, the detection light, known devices, learning, touch calibration, about. */
constexpr int SET_Y = ui::HEAD_H + 4, SET_H = ui::TALL ? 36 : 30;   // fw 1.3: five rows
void drawSettings() {
    using namespace ui;
    tft.fillScreen(BG);
    backHeader("");
    // 0.0.17b (owner 10:57 AM: "offer the same menu items on the Heltec V4 touch kit"): Menu, top right
    tft.fillRoundRect(UW - 84, 4, 78, HEAD_H - 8, 8, CARD); tft.setTextDatum(MC_DATUM); tft.setTextColor(ACC, CARD);
    tft.drawString("Menu >", UW - 45, HEAD_H / 2, 2); tft.setTextDatum(TL_DATUM);
    auto row = [&](int i, const char* name, const char* value, bool arrow) {
        const int y = SET_Y + i * SET_H;
        tft.fillRoundRect(6, y, UW - 12, SET_H - 4, 7, CARD);
        const int cy = y + (SET_H - 4) / 2;
        tft.setTextDatum(ML_DATUM); tft.setTextColor(TEXT, CARD); tft.drawString(name, 16, cy, 2);
        tft.setTextDatum(MR_DATUM); tft.setTextColor(ACC, CARD); tft.drawString(value, arrow ? UW - 28 : UW - 16, cy, 2);
        if (arrow) tft.fillTriangle(UW - 22, cy - 5, UW - 22, cy + 5, UW - 16, cy, MUTED);
    };
    row(0, "Screen", dimMode == Dim::AUTO ? "Auto dim" : dimMode == Dim::ON ? "Always dim" : "Bright", false);
    row(1, "Detection light", ledFlash ? "On" : "Off", false);
    char kn[8]; snprintf(kn, sizeof kn, "%d", knownN); row(2, "Known devices", kn, true);
    char lr[16]; if (learning) snprintf(lr, sizeof lr, "Learning"); else lr[0] = 0;
    row(3, "Learn my devices", lr, true);
    row(4, "Calibrate touch", "", true);   // fw 2.81 (owner: drop dual boot): no Start Meshtastic
    // about (not a button)
    int y = SET_Y + 5 * SET_H + 6;
    char sd[32];   // fw 1.8: the history's days and size
    if (!sdOk) snprintf(sd, sizeof sd, logStore == LogStore::Off ? "no microSD" : "log in flash");   // fw 2.32
    else if (histBytes < 1024UL * 1024UL) snprintf(sd, sizeof sd, "history %d day%s %lu KB", histFiles, histFiles == 1 ? "" : "s", (unsigned long)((histBytes + 1023) / 1024));
    else snprintf(sd, sizeof sd, "history %d day%s %.1f MB", histFiles, histFiles == 1 ? "" : "s", (double)histBytes / 1048576.0);
    char ab[80];
    tft.setTextDatum(ML_DATUM);
    if (TALL) {
        snprintf(ab, sizeof ab, "%s  fw %s  start %lu", devId, FW_VERSION, (unsigned long)bootNo);
        tft.setTextColor(MUTED, BG); tft.drawString(ab, 8, y, 1); y += 13;
        tft.drawString(sd, 8, y, 1); y += 13;
        tft.setTextColor(DIM, BG); tft.drawString(fit(TD_BOARD_NAME, UW - 16, 1), 8, y, 1); y += 13;
    } else {
        snprintf(ab, sizeof ab, "%s  fw %s  %s  start %lu", devId, FW_VERSION, sd, (unsigned long)bootNo);
        tft.setTextColor(MUTED, BG); tft.drawString(fit(ab, UW - 16, 1), 8, y, 1); y += 13;
        tft.setTextDatum(MR_DATUM); tft.setTextColor(DIM, BG); tft.drawString(TD_BOARD_NAME, UW - 8, y, 1); tft.setTextDatum(ML_DATUM);   // fw 2.3: the board
    }
    tft.fillCircle(11, y, 3, connected ? GOOD : DIM);
    tft.setTextColor(MUTED, BG); tft.drawString(connected ? "Connected to Trail Dash" : "Open Trail Dash to connect", 20, y, 1);
    tft.setTextDatum(TL_DATUM);
    tabBar();
}

// 0.0.17b (owner 10:33-10:57 AM): the touch screens' menu, the same items as the one-button screens: SOS (asks first),
// Camp watch, Fleet position, Pair a phone, Turn off, Restart (each of those two a second tap within 3 s)
constexpr int QM_N = 6;
int qmH() { return SET_H < (ui::TAB_Y - 2 - SET_Y) / QM_N ? SET_H : (ui::TAB_Y - 2 - SET_Y) / QM_N; }
int qmArmed = -1; uint32_t qmArmedAt = 0;   // Turn off / Restart: the first tap
void drawQMenu() {
    using namespace ui;
    tft.fillScreen(BG);
    backHeader("Menu");
    const int h = qmH();
    const bool armed = qmArmed >= 0 && millis() - qmArmedAt < 3000;
    static const char* const NAME[QM_N] = { "SOS", "Camp watch", "Fleet position", "Pair a phone", "Turn off", "Restart" };
    for (int i = 0; i < QM_N; i++) {
        const int y = SET_Y + i * h, cy = y + (h - 4) / 2;
        const bool hot = armed && qmArmed == i;
        tft.fillRoundRect(6, y, UW - 12, h - 4, 7, hot ? WARN : CARD);
        tft.setTextDatum(ML_DATUM); tft.setTextColor(i == 0 ? WARN : TEXT, hot ? WARN : CARD);
        if (hot) tft.setTextColor(BG, WARN);
        tft.drawString(hot ? (i == 4 ? "Tap again to turn off" : "Tap again to restart") : NAME[i], 16, cy, 2);
        const char* v = i == 1 ? (campOn ? "On" : "Off") : i == 2 ? (ltx::fleetPosOn() ? "On" : "Off") : "";
        tft.setTextDatum(MR_DATUM); tft.setTextColor(ACC, CARD);
        if (v[0] && !hot) tft.drawString(v, UW - 16, cy, 2);
        if ((i == 0 || i == 3) && !hot) tft.fillTriangle(UW - 22, cy - 5, UW - 22, cy + 5, UW - 16, cy, MUTED);
    }
    tft.setTextDatum(TL_DATUM);
    tabBar();
}
void drawSosAsk() {
    using namespace ui;
    tft.fillScreen(BG);
    backHeader("SOS");
    tft.setTextDatum(MC_DATUM); tft.setTextColor(TEXT, BG);
    const int big = UW >= 300 ? 4 : 2;
    tft.drawString("Send SOS with your", UW / 2, HEAD_H + 40, big);
    tft.drawString("exact location?", UW / 2, HEAD_H + 40 + (big == 4 ? 30 : 20), big);
    const int by = TAB_Y - 110;
    tft.fillRoundRect(12, by, UW - 24, 44, 10, TD_RED); tft.setTextColor(TD_WHITE, TD_RED); tft.drawString("Send SOS", UW / 2, by + 22, 4);
    tft.fillRoundRect(12, by + 54, UW - 24, 40, 10, CARD); tft.setTextColor(TEXT, CARD); tft.drawString("Cancel", UW / 2, by + 74, 2);
    tft.setTextDatum(TL_DATUM);
    tabBar();
}
void drawPair() {
    using namespace ui;
    tft.fillScreen(BG);
    backHeader("Pair a phone");
    tft.setTextDatum(MC_DATUM); tft.setTextColor(TEXT, BG);
    if (pairwin::open) {
        // 0.0.33b (owner 2:51 PM): this detector's ID, the same one the phone shows, so the right one is picked
        char who[40]; snprintf(who, sizeof who, "Pairing Dash Detector %s", devId);
        tft.drawString(who, UW / 2, HEAD_H + 24, 2);
        tft.drawString("Type this code when your phone asks", UW / 2, HEAD_H + 42, 2);
        tft.setTextColor(ACC, BG); tft.drawString(pairwin::code, UW / 2, HEAD_H + 90, UW >= 300 ? 6 : 4);
        const int sl = pairwin::secsLeft(millis()); char t[24]; snprintf(t, sizeof t, "Open for %d:%02d", sl / 60, sl % 60);
        tft.setTextColor(MUTED, BG); tft.drawString(t, UW / 2, HEAD_H + 140, 2);
        const int by = TAB_Y - 50; tft.fillRoundRect(12, by, UW - 24, 40, 10, CARD); tft.setTextColor(TEXT, CARD); tft.drawString("Stop", UW / 2, by + 20, 2);
    } else {
        tft.drawString(pairwin::paired ? "Phone paired" : "Pairing closed", UW / 2, HEAD_H + 50, 4);
    }
    tft.setTextDatum(TL_DATUM);
    tabBar();
}

int knownPage = 0;
constexpr int KN_Y = ui::HEAD_H + 4, KN_H = 34;
constexpr int KN_ROWS = (ui::TAB_Y - 4 - KN_Y) / KN_H;
void drawKnown() {
    using namespace ui;
    tft.fillScreen(BG);
    backHeader("Known devices");
    if (knownN == 0) {
        tft.setTextDatum(MC_DATUM); tft.setTextColor(TEXT, BG);
        tft.drawString("None yet", UW / 2, HEAD_H + 40, 4);
        wrapText("Tap one in the list, then Mark known, or learn everything of yours at once.", 12, HEAD_H + 64, UW - 24, 2, 17, 3, MUTED, BG);
        button(UW / 2 - 90, HEAD_H + 124, 180, 30, "Learn my devices", 1);
        tft.setTextDatum(TL_DATUM); tabBar(); return;
    }
    if (knownPage * KN_ROWS >= knownN) knownPage = 0;
    for (int i = 0; i < KN_ROWS && knownPage * KN_ROWS + i < knownN; i++) {
        const Known& k = known[knownPage * KN_ROWS + i];
        const int y = KN_Y + i * KN_H;
        tft.fillRoundRect(6, y, UW - 12, KN_H - 4, 7, CARD);
        tft.fillCircle(16, y + (KN_H - 4) / 2, 4, GOOD);
        tft.setTextDatum(ML_DATUM); tft.setTextColor(TEXT, CARD); tft.drawString(fit(nameOf(k.kind, k.mac, true, false), UW - (TALL ? 112 : 180), 2), 28, y + (KN_H - 4) / 2, 2);
        if (!TALL) {   // fw 1.6: the end of the address, when there's room
            char m[12]; snprintf(m, sizeof m, "..%02X:%02X:%02X", k.mac[3], k.mac[4], k.mac[5]);
            tft.setTextColor(MUTED, CARD); tft.drawString(m, UW - 150, y + (KN_H - 4) / 2, 1);
        }
        button(UW - 78, y + 4, 68, KN_H - 12, "Forget", 0);
    }
    if (knownN > KN_ROWS) {
        char m[16]; snprintf(m, sizeof m, "%d/%d  >", knownPage + 1, (knownN + KN_ROWS - 1) / KN_ROWS);
        tft.setTextDatum(ML_DATUM); tft.setTextColor(ACC, BG); tft.drawString(m, 8, TAB_Y - 8, 1);
    }
    tft.setTextDatum(TL_DATUM);
    tabBar();
}
/** fw 2.66 (owner chose a Nearby networks page for the touch kit): the 2.4 GHz networks heard in the last 2 minutes,
 *  strongest first: name (or Hidden network), channel, Locked or Open, how close, and signal bars. Swipe or tap the
 *  chip at the bottom for more. Redrawn every 3 s only when what it shows changed. Memory only: never logged. */
int netsPage = 0;
constexpr int NT_Y = ui::HEAD_H + 4, NT_H = 36;
constexpr int NT_ROWS = (ui::TAB_Y - 18 - NT_Y) / NT_H;
static Det::WifiNets::Net netsShown[Det::WifiNets::N]; static int netsShownN = 0;
uint32_t netsSig() {
    uint32_t h = 2166136261u; auto mix = [&](uint32_t v) { h ^= v; h *= 16777619u; };
    mix(netsShownN); mix(netsPage);
    for (int i = 0; i < netsShownN; i++) { for (int b = 3; b < 6; b++) mix(netsShown[i].mac[b]); mix(netsShown[i].ch); mix(ui::signalBars(netsShown[i].rssi)); }
    return h;
}
void netsTake() { portENTER_CRITICAL(&netsMux); netsShownN = wifiNets.list(netsShown, Det::WifiNets::N, millis()); portEXIT_CRITICAL(&netsMux); }
static uint32_t netsDrawn = 0;
void netsRefresh() { netsTake(); if (netsSig() != netsDrawn) redraw = true; }
void drawNets() {
    using namespace ui;
    netsTake();
    const int pages = netsShownN ? (netsShownN + NT_ROWS - 1) / NT_ROWS : 1;
    if (netsPage >= pages) netsPage = 0;
    netsDrawn = netsSig();
    tft.fillScreen(BG);
    char t[32]; snprintf(t, sizeof t, "Nearby Wi-Fi (%d)", netsShownN);
    backHeader(t);
    if (!netsShownN) {
        tft.setTextDatum(MC_DATUM); tft.setTextColor(TEXT, BG); tft.drawString("Listening...", UW / 2, HEAD_H + 40, 4);
        wrapText("Networks show here as their beacons are heard (2.4 GHz).", 12, HEAD_H + 64, UW - 24, 2, 17, 3, MUTED, BG);
        tft.setTextDatum(TL_DATUM); tabBar(); return;
    }
    for (int i = 0; i < NT_ROWS && netsPage * NT_ROWS + i < netsShownN; i++) {
        const Det::WifiNets::Net& e = netsShown[netsPage * NT_ROWS + i];
        const int y = NT_Y + i * NT_H, cy = y + (NT_H - 4) / 2;
        tft.fillRoundRect(6, y, UW - 12, NT_H - 4, 7, CARD);
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(e.ssid[0] ? TEXT : MUTED, CARD); tft.drawString(fit(e.ssid[0] ? e.ssid : "Hidden network", UW - 50, 2), 14, cy - 7, 2);
        char l2[40]; snprintf(l2, sizeof l2, "Ch %u  -  %s  -  %s", e.ch, e.locked ? "Locked" : "Open", signalWord(e.rssi));
        tft.setTextColor(e.locked ? MUTED : ACC, CARD); tft.drawString(fit(l2, UW - 50, 1), 14, cy + 8, 1);
        bars(UW - 34, cy - 5, e.rssi, GOOD);
    }
    if (pages > 1) {
        char m[16]; snprintf(m, sizeof m, "%d/%d  >", netsPage + 1, pages);
        tft.setTextDatum(ML_DATUM); tft.setTextColor(ACC, BG); tft.drawString(m, 8, TAB_Y - 8, 1);
    }
    tft.setTextDatum(TL_DATUM);
    tabBar();
}
/** fw 1.3: Learn my devices. Before: what it does, how long (2, 5, 10 or 30 min) and Start. While it runs: the time
 *  left on a ring, how many it has found and the newest three, with Save now and Cancel. After: how many were added. */
const uint8_t LEARN_MINS[4] = { 2, 5, 10, 30 };
constexpr int LBTN_Y = ui::TAB_Y - 38, LBTN_H = 30;                 // the learn page's buttons
constexpr int LCHIP_Y = LBTN_Y - 40, LCHIP_H = 28;                  // and its minutes chips
bool learnFull = true;   // the learn page repaints everything (else, while running, just the timer and list)
void drawLearn() {
    using namespace ui;
    static int lastState = -1;
    const int state = learning ? 1 : learnDone ? 2 : 0;
    const bool full = learnFull || state != lastState || !learning;
    lastState = state; learnFull = false;
    if (full) { tft.fillScreen(BG); backHeader("Learn my devices"); }
    else tft.fillRect(0, HEAD_H + 2, UW, LBTN_Y - 4 - (HEAD_H + 2), BG);   // only the timer, count and list (no flicker)
    tft.setTextDatum(MC_DATUM);
    if (learning) {
        const uint32_t now = millis(), left = learnUntil > now ? (learnUntil - now + 999) / 1000 : 0, total = (uint32_t)learnMin * 60;
        const int r = 44, cx = TALL ? UW / 2 : 66, cy = TALL ? HEAD_H + 16 + r : 104;
        arcTE(cx, cy, r, r - 6, 0, 360, LINE, BG, false);
        const uint32_t done = total ? 360 - (uint32_t)(360ULL * left / total) : 360;
        if (done > 0) arcTE(cx, cy, r, r - 6, 180, (180 + done) % 360 == 180 ? 179 : (180 + done) % 360, ACC, BG, false);
        char t[8]; snprintf(t, sizeof t, "%lu:%02lu", (unsigned long)(left / 60), (unsigned long)(left % 60));
        tft.setTextColor(TEXT, BG); tft.drawString(t, cx, cy - 4, 4);
        tft.setTextColor(MUTED, BG); tft.drawString("left", cx, cy + 18, 1);
        portENTER_CRITICAL(&learnMux); const int n = learnN; Known last[3]; int ln = 0;
        for (int i = n - 1; i >= 0 && ln < 3; i--) last[ln++] = learnBuf[i];
        portEXIT_CRITICAL(&learnMux);
        const int tx = TALL ? 12 : 128, ty = TALL ? cy + r + 14 : 60;
        tft.setTextDatum(TL_DATUM);
        char c[24]; snprintf(c, sizeof c, "%d found", n);
        tft.setTextColor(TEXT, BG); tft.drawString(c, tx, ty, 4);
        tft.setTextColor(MUTED, BG); tft.drawString("Keep your gear on and close.", tx, ty + 28, 1);
        for (int i = 0; i < ln; i++) {
            const int yy = ty + 42 + i * 16;
            tft.fillCircle(tx + 4, yy + 4, 3, GOOD);
            char m[24]; snprintf(m, sizeof m, "%s %02X:%02X", last[i].kind == (uint8_t)Det::Kind::NEARBY ? "Device" : nameOf(last[i].kind, last[i].mac, true, false), last[i].mac[4], last[i].mac[5]);
            tft.setTextColor(MUTED, BG); tft.drawString(fit(m, UW - tx - 22, 1), tx + 14, yy, 1);
        }
        const int hw = (UW - 20) / 2;
        if (full) { button(8, LBTN_Y, hw, LBTN_H, "Save now", 1); button(12 + hw, LBTN_Y, hw, LBTN_H, "Cancel", 0); }
        tft.setTextDatum(TL_DATUM);
        if (full) tabBar();
        return;
    } else if (learnDone) {
        char a[32]; snprintf(a, sizeof a, "Added %d", learnAdded);
        tft.setTextColor(GOOD, BG); tft.drawString(a, UW / 2, HEAD_H + 44, 4);
        wrapText(learnAdded == 1 ? "device to Known: no pins or alerts now." : "devices to Known: no pins or alerts now.", 12, HEAD_H + 70, UW - 24, 2, 17, 3, MUTED, BG);
        if (learnSkipped) { char sk[48]; snprintf(sk, sizeof sk, "%d didn't fit (it holds %d).", learnSkipped, KNOWN_N); tft.setTextDatum(MC_DATUM); tft.setTextColor(ACC, BG); tft.drawString(sk, UW / 2, HEAD_H + 130, 2); }
        const int hw = (UW - 20) / 2;
        button(8, LBTN_Y, hw, LBTN_H, "See Known", 1);
        button(12 + hw, LBTN_Y, hw, LBTN_H, "Done", 0);
    } else {
        int y = HEAD_H + 10;
        y += wrapText("Turn on your own gear and keep it close. Everything heard nearby is added to Known, so it gets no pins or alerts.",
            10, y, UW - 20, 2, 17, 6, MUTED, BG) * 17 + 4;
        wrapText("Best away from other people and cars.", 10, y, UW - 20, 1, 11, 2, DIM, BG);
        tft.setTextDatum(ML_DATUM); tft.setTextColor(MUTED, BG); tft.drawString("LISTEN FOR", 8, LCHIP_Y - 10, 1);
        const int cw = (UW - 16 - 3 * 5) / 4;
        for (int i = 0; i < 4; i++) {
            const int x = 8 + i * (cw + 5); const bool on = LEARN_MINS[i] == learnMin;
            tft.fillRoundRect(x, LCHIP_Y, cw, LCHIP_H, 14, on ? ACC : CARD);
            char m[10]; snprintf(m, sizeof m, "%u min", LEARN_MINS[i]);
            tft.setTextDatum(MC_DATUM); tft.setTextColor(on ? BG : TEXT, on ? ACC : CARD); tft.drawString(m, x + cw / 2, LCHIP_Y + LCHIP_H / 2, 2);
        }
        button(8, LBTN_Y, UW - 16, LBTN_H, "Start listening", 1);
    }
    tft.setTextDatum(TL_DATUM);
    tabBar();
}

/** v2.1.67: touch calibration: three targets, BOOT skips. */
void drawCal() {
    using namespace ui;
    tft.fillScreen(BG);
    tft.setTextDatum(MC_DATUM); tft.setTextColor(TEXT, BG); tft.drawString("Touch setup", UW / 2, UH / 2 - 24, 4);
    char m[40]; snprintf(m, sizeof m, "Tap the target's centre (%d of 3)", calStep + 1);
    tft.setTextColor(MUTED, BG); tft.drawString(fit(m, UW - 16, 2), UW / 2, UH / 2 + 8, 2);
    tft.setTextColor(DIM, BG); tft.drawString("Press BOOT to skip", UW / 2, UH / 2 + 30, 2);
    const int x = CAL_PT[calStep][0], y = CAL_PT[calStep][1];
    tft.drawCircle(x, y, 10, ACC); tft.drawFastHLine(x - 16, y, 33, ACC); tft.drawFastVLine(x, y - 16, 33, ACC); tft.fillCircle(x, y, 2, TEXT);
    tft.setTextDatum(TL_DATUM);
}
void startCal() { over = Over::CAL; calStep = 0; redraw = true; }

void openPage(Page p) { page = p; over = Over::NONE; redraw = true; dashFull = true; wfFull = true; detectFull = true; }
/** v2.1.67: a tap at (x, y) on whatever is showing. */
/** fw 1.1: swipes. Left/right: the next or previous tab (on a details, Settings or Known page, a right swipe goes
 *  back). Up/down: the next or previous page of Recent, the Dash's next or previous preset, or the Known list's page. */
void goBack() {
    if (over == Over::KNOWN || over == Over::LEARN) over = Over::SETTINGS; else over = Over::NONE;
    redraw = true; detectFull = true; dashFull = true; wfFull = true;
}
void onSwipe(int dx, int dy) {
    if (sos != Sos::IDLE || over == Over::CAL) return;
    const bool horiz = abs(dx) > abs(dy);
    if (over == Over::PICK && !horiz) {   // fw 2.2: the picker's pages
        const int pages = (glist.n + 1 + 5) / 6;
        if (pages > 1) { pickPage = (pickPage + (dy < 0 ? 1 : -1) + pages) % pages; redraw = true; }
        return;
    }
    if (over == Over::NETS && !horiz) { netsPage += dy < 0 ? 1 : -1; if (netsPage < 0) netsPage = 0; redraw = true; return; }   // fw 2.66 (drawNets wraps)
    if (over != Over::NONE) { if (horiz && dx > 0) goBack(); return; }
    if (horiz) {
        // left: next tab; right: previous (with two tabs, either way swaps them)
#if TD_MESH_UI
        if (page == Page::MESH) { meshpg::nav(dx < 0 ? 2 : -2); return; }   // fw 2.49: the mesh views
        if (dx < 0 && meshTabOn()) { openPage(Page::MESH); return; }
#endif
        openPage(Page::DETECT);   // fw 2.17: Detect is the only page
        return;
    }
#if TD_MESH_UI
    if (page == Page::MESH) { meshpg::nav(dy < 0 ? 1 : -1); return; }
#endif
    const int step = dy < 0 ? 1 : -1;   // up: next
    if (page == Page::DASH) return;   // fw 2.2: one Dash page
    if (page == Page::DETECT && recentN > REC_ROWS) {
        const int pages = (recentN + REC_ROWS - 1) / REC_ROWS;
        recentPage = (recentPage + step + pages) % pages; redraw = true;
    }
}
void onTap(int x, int y) {
    using ui::UW; using ui::TAB_Y; using ui::HEAD_H;
    if (y >= TAB_Y && over != Over::CAL) {   // the tab bar
        if (x >= UW - 44) { over = Over::SETTINGS; redraw = true; return; }
#if TD_MESH_UI
        if (x >= 4 + (UW - 48) / 2 && meshTabOn()) { openPage(Page::MESH); return; }   // fw 2.49; fw 2.92 add-on boards
#endif
        openPage(Page::DETECT); return;   // fw 2.17: one tab
    }
    const bool back = y < HEAD_H && x < 100;
    switch (over) {
        case Over::DETAIL: {
            if (back) { over = Over::NONE; redraw = true; return; }
            const bool row = detailIdx >= 0 && detailIdx < recentN;
            if (!row) {   // fw 1.0: a row on a group page: rows of 32 under the facts (found by drawing order)
                const int t = tileOf(detailKind);
                // the first row's top: the same sums drawDetail does
                const int top = groupListTop;
                if (y < top) return;
                const int want = (y - top) / 32; int shown = 0;
                for (int i = 0; i < recentN; i++) if (tileOf(recent[i].kind) == t) { if (shown == want) { detailIdx = i; redraw = true; return; } shown++; }
                return;
            }
            if (y >= TAB_Y - 38 && y < TAB_Y && recent[detailIdx].hasMac) {
                Recent& r = recent[detailIdx];
                if (isKnown(r.mac)) { for (int i = 0; i < knownN; i++) if (memcmp(known[i].mac, r.mac, 6) == 0) { forgetKnown(i); break; } }
                else if (r.hits >= 2) addKnown(r.mac, r.kind);
                redraw = true;
            }
            return;
        }
        case Over::QMENU: {   // 0.0.17b
            if (back) { over = Over::SETTINGS; qmArmed = -1; redraw = true; return; }
            if (y < SET_Y) return;
            const int i = (y - SET_Y) / qmH(); const uint32_t now = millis();
            if (i == 0) { over = Over::SOSASK; }
            else if (i == 1) menuDo(omenu::Act::CAMP, now);
            else if (i == 2) menuDo(omenu::Act::FLEET_POS, now);
            else if (i == 3) { menuDo(omenu::Act::PAIR_OPEN, now); over = Over::PAIR; }
            else if (i == 4 || i == 5) {
                if (qmArmed == i && now - qmArmedAt < 3000) { qmArmed = -1; menuDo(i == 4 ? omenu::Act::POWER_OFF : omenu::Act::RESTART, now); }
                else { qmArmed = i; qmArmedAt = now; }
            } else return;
            redraw = true; return;
        }
        case Over::SOSASK: {
            if (back) { over = Over::QMENU; redraw = true; return; }
            const int by = TAB_Y - 110;
            if (y >= by && y < by + 44) { over = Over::NONE; menuDo(omenu::Act::SOS, millis()); redraw = true; }
            else if (y >= by + 54 && y < by + 94) { over = Over::QMENU; redraw = true; }
            return;
        }
        case Over::PAIR: {
            const int by = TAB_Y - 50;
            if (back || (pairwin::open && y >= by && y < by + 40)) { if (pairwin::open) menuDo(omenu::Act::PAIR_CLOSE, millis()); over = Over::QMENU; redraw = true; }
            return;
        }
        case Over::SETTINGS: {
            if (back) { over = Over::NONE; redraw = true; return; }
            if (y < HEAD_H && x >= UW - 90) { over = Over::QMENU; qmArmed = -1; redraw = true; return; }   // 0.0.17b: Menu
            if (y < SET_Y) return;
            const int i = (y - SET_Y) / SET_H;
            if (i == 0) { dimMode = dimMode == Dim::AUTO ? Dim::OFF : dimMode == Dim::OFF ? Dim::ON : Dim::AUTO; saveSettings(); }
            else if (i == 1) { ledFlash = !ledFlash; saveSettings(); }
            else if (i == 2) { over = Over::KNOWN; knownPage = 0; }
            else if (i == 3) { over = Over::LEARN; learnDone = false; learnFull = true; }
            else if (i == 4) { startCal(); return; }
            else return;
            redraw = true; return;
        }
        case Over::LEARN: {   // fw 1.3
            if (back) { over = Over::SETTINGS; redraw = true; return; }
            const bool onBtn = y >= LBTN_Y && y < LBTN_Y + LBTN_H + 4, left = x < UW / 2;
            if (learning) {
                if (onBtn) { learnFinish(left); redraw = true; }
            } else if (learnDone) {
                if (onBtn) { over = left ? Over::KNOWN : Over::SETTINGS; knownPage = 0; learnDone = false; redraw = true; }
            } else {
                const int cw = (UW - 16 - 3 * 5) / 4;
                if (y >= LCHIP_Y && y < LCHIP_Y + LCHIP_H) { const int i = (x - 8) / (cw + 5); if (i >= 0 && i < 4) { learnMin = LEARN_MINS[i]; redraw = true; } }
                else if (onBtn) {
                    portENTER_CRITICAL(&learnMux); learnN = 0; portEXIT_CRITICAL(&learnMux);
                    learnStart = millis(); learnUntil = learnStart + (uint32_t)learnMin * 60000UL; learning = true; redraw = true;
                }
            }
            return;
        }
        case Over::PICK: {   // fw 2.2: Back, or a row: None, then the app's gauges (no Dash page since fw 2.17)
            if (back) { over = Over::NONE; redraw = true; return; }
            if (y < 34 || y >= 34 + 6 * 28) return;
            const int idx = pickPage * 6 + (y - 34) / 28;
            if (!glist.n || idx > glist.n) return;
            if (idx == 0) picks[pickSlot][0] = 0;
            else snprintf(picks[pickSlot], sizeof picks[pickSlot], "%s", glist.items[idx - 1].id);
            if (!picksSet) {   // the first pick on the board: the other slots keep what the app was showing
                for (int i = 0; i < 4; i++) if (i != pickSlot && i < g4N) { const int k = glist.findLabel(g4[i].label); if (k >= 0) snprintf(picks[i], sizeof picks[i], "%s", glist.items[k].id); }
                picksSet = true;
            }
            savePicks(); sendPicks();
            over = Over::NONE; redraw = true; dashFull = true;
            return;
        }
        case Over::NETS: {   // fw 2.66: Back, or the page chip at the bottom for the next page
            if (back) { over = Over::NONE; redraw = true; detectFull = true; return; }
            if (y >= TAB_Y - 16) { netsPage++; redraw = true; }
            return;
        }
        case Over::KNOWN: {
            if (back) { over = Over::SETTINGS; redraw = true; return; }
            if (y >= TAB_Y - 16 && knownN > KN_ROWS) { knownPage = (knownPage + 1) % ((knownN + KN_ROWS - 1) / KN_ROWS); redraw = true; return; }
            if (knownN == 0 && y >= HEAD_H + 120 && y < HEAD_H + 160) { over = Over::LEARN; learnDone = false; redraw = true; return; }   // fw 1.3
            const int i = (y - KN_Y) / KN_H;
            if (y >= KN_Y && i < KN_ROWS && x >= UW - 84) { forgetKnown(knownPage * KN_ROWS + i); redraw = true; }
            return;
        }
        default: break;
    }
#if TD_MESH_UI
    if (page == Page::MESH) { meshpg::tap(x, y); return; }   // fw 2.49
#endif
    if (page != Page::DETECT) return;
    if (y >= SUM_Y && y < SUM_Y + SUM_H) {   // fw 2.65: the Alerts card opens the alerts group; Heard, the trackers
        detailKind = TILE_KIND[x >= UW / 2 ? 5 : 0]; detailIdx = -1;
        over = Over::DETAIL; redraw = true; return;
    }
    if (y >= RAD_Y - 10 && y < RAD_Y + 10 && x >= RAD_X) { over = Over::NETS; netsPage = 0; redraw = true; return; }   // fw 2.66: Nearby Wi-Fi
    if (y >= DOTS_Y - 8 && y < TAB_Y && recentN > REC_ROWS) { recentPage = (recentPage + 1) % ((recentN + REC_ROWS - 1) / REC_ROWS); redraw = true; return; }
    if (y >= REC_Y && y < REC_Y + REC_ROWS * REC_H) {
        const int i = recentPage * REC_ROWS + (y - REC_Y) / REC_H;
        if (i < recentN) { detailIdx = i; detailKind = recent[i].kind; over = Over::DETAIL; redraw = true; }
    }
}

// ---- v2.1.54: the phone-style Dash (owner: "as close to the Android dash as possible"): dials for speed, RPM and
// fuel, four number tiles, and the pitch and roll trucks, in the phone's olive-bordered tiles

/** The cartoon 4Runner (truck_art.h) with its pivot at (cx, cy), [scale] px per unit, turned [deg] counter-clockwise. */
void drawArt(const int8_t* d, int len, int cx, int cy, float deg, float scale, const uint16_t* body) {
    const float a = deg * (float)M_PI / 180.0f, ca = cosf(a), sa = sinf(a);
    auto pt = [&](int x, int y, int& ox, int& oy) {
        const float fx = x * scale, fy = (y - ART_PIVOT_Y) * scale;
        ox = cx + (int)lroundf(fx * ca - fy * sa); oy = cy - (int)lroundf(fx * sa + fy * ca);
    };
    auto col = [&](int c) -> uint16_t { return c < 2 ? body[c] : ART_FIXED[c]; };
    int i = 0;
    while (i < len) {
        if (d[i] == 1) { int x, y; pt(d[i + 2], d[i + 3], x, y); const int r = (int)lroundf(d[i + 4] * scale); tft.fillCircle(x, y, r < 1 ? 1 : r, col(d[i + 1])); i += 5; }
        else {
            const int n = d[i + 2]; const int8_t* q = d + i + 3;
            int x0, y0, x1, y1, x2, y2; pt(q[0], q[1], x0, y0); pt(q[2], q[3], x1, y1);
            for (int k = 2; k < n; k++) { pt(q[2 * k], q[2 * k + 1], x2, y2); tft.fillTriangle(x0, y0, x1, y1, x2, y2, col(d[i + 1])); x1 = x2; y1 = y2; }
            i += 3 + 2 * n;
        }
    }
}
/** Ground under a tilt truck, following its wheels, like the phone's. */
void drawGround(int cx, int cy, float scale, float rotCw, int bottomY) {
    const uint16_t GROUND = tft.color565(0x5A, 0x4A, 0x36), GTOP = tft.color565(0x7A, 0x64, 0x48);
    const float t = rotCw * (float)M_PI / 180.0f, ct = cosf(t), st = sinf(t);
    auto contact = [&](float x, float& ox, float& oy) { const float dx = x * scale, dy = 38.0f * scale; ox = cx + dx * ct - dy * st; oy = cy + dx * st + dy * ct; };
    float lx, ly, rx, ry; contact(-72, lx, ly); contact(72, rx, ry);
    const float w = 40.0f * scale;
    const float top[8] = { lx - w, ly, lx, ly, rx, ry, rx + w, ry };
    for (int i = 0; i < 3; i++) {
        const int x0 = lroundf(top[i * 2]), y0 = lroundf(top[i * 2 + 1]), x1 = lroundf(top[i * 2 + 2]), y1 = lroundf(top[i * 2 + 3]);
        tft.fillTriangle(x0, y0, x1, y1, x1, bottomY, GROUND); tft.fillTriangle(x0, y0, x1, bottomY, x0, bottomY, GROUND);
        tft.drawLine(x0, y0, x1, y1, GTOP);
    }
}
namespace dash {
uint16_t BORDER, LABEL, FACE, RING, NEEDLE, AMBER, RED, SKY;
void colors() {
    BORDER = tft.color565(110, 124, 58); LABEL = tft.color565(166, 200, 74); FACE = tft.color565(26, 26, 28); RING = tft.color565(64, 64, 70);
    NEEDLE = tft.color565(240, 90, 40); AMBER = tft.color565(255, 160, 0); RED = tft.color565(229, 57, 53); SKY = tft.color565(34, 46, 78);
}
uint16_t sevCol(int sev, uint16_t ok) { return sev >= 2 ? RED : sev == 1 ? AMBER : ok; }
void frame(int x, int y, int w, int h) {
    tft.fillRoundRect(x, y, w, h, 8, TD_BLACK);
    tft.drawRoundRect(x, y, w, h, 8, BORDER); tft.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 7, BORDER);
}
/** A dial tile: the phone's instrument dial, 270 degrees from bottom left to bottom right. */
void dial(int x, int y, int w, int h, const DialV& d) {
    frame(x, y, w, h);
    tft.setTextDatum(TL_DATUM); tft.setTextColor(LABEL, TD_BLACK); tft.drawString(d.label, x + 8, y + 5, 2);
    const int cx = x + w / 2, cy = y + 24 + (h - 28) / 2, R = ((w < h - 26 ? w : h - 26) / 2) - 3;
    tft.fillCircle(cx, cy, R, RING); tft.fillCircle(cx, cy, R - 3, FACE);
    const float span = d.mx - d.mn;
    auto ang = [&](float v) { float f = (v - d.mn) / span; if (f < 0) f = 0; if (f > 1) f = 1; return 45.0f + 270.0f * f; };   // drawArc: 0 = 6 o'clock, clockwise
    auto xy = [&](float a, float r, int& px, int& py) { const float t = a * (float)M_PI / 180.0f; px = cx - (int)lroundf(sinf(t) * r); py = cy + (int)lroundf(cosf(t) * r); };
    for (int i = 0; i < d.nz; i++) {
        const int a1 = (int)ang(d.zf[i]), a2 = (int)ang(d.zt[i]);
        if (a2 > a1) arcTE(cx, cy, R - 4, R - 8, a1, a2, d.zs[i] >= 2 ? RED : AMBER, FACE, false);
    }
    const int majors = d.mx >= 1000 ? 6 : 4;
    for (int i = 0; i <= majors * 2; i++) {
        const float a = 45.0f + 270.0f * i / (majors * 2);
        int x0, y0, x1, y1; xy(a, R - 4, x0, y0); xy(a, i % 2 ? R - 7 : R - 11, x1, y1);
        tft.drawLine(x0, y0, x1, y1, i % 2 ? tft.color565(150, 150, 150) : TD_WHITE);
        if (i % 2 == 0 && R >= 34 && (R >= 44 || (i > 0 && i < majors * 2))) {   // fw 1.0: ends clash with the readout on small dials
            const float v = d.mn + span * i / (majors * 2);
            char n[8]; snprintf(n, sizeof n, "%d", (int)lroundf(d.mx >= 1000 ? v / 1000 : v));
            int tx, ty; xy(a, R - 19, tx, ty);
            tft.setTextDatum(MC_DATUM); tft.setTextColor(TD_WHITE, FACE); tft.drawString(n, tx, ty, 1);
        }
    }
    const bool has = d.value[0] && strcmp(d.value, "--") != 0 && d.sev >= 0;
    if (has) {
        const float a = ang(atof(d.value));
        int tx, ty, b1x, b1y, b2x, b2y; xy(a, R - 8, tx, ty); xy(a + 90, 3, b1x, b1y); xy(a - 90, 3, b2x, b2y);
        tft.fillTriangle(tx, ty, b1x, b1y, b2x, b2y, sevCol(d.sev, NEEDLE));
    }
    tft.fillCircle(cx, cy, 4, NEEDLE); tft.fillCircle(cx, cy, 2, FACE);
    char v[16]; snprintf(v, sizeof v, "%s", has ? d.value : "--");
    tft.setTextDatum(MC_DATUM); tft.setTextColor(has ? sevCol(d.sev, TD_WHITE) : tft.color565(150, 150, 150), FACE);
    tft.drawString(v, cx, cy + R / 2 + 2, 2);
    tft.setTextDatum(TL_DATUM);
}
/** A number tile: label on top, the big value with its unit. */
void tile(int x, int y, int w, int h, const TileV& t) {
    frame(x, y, w, h);
    tft.setTextDatum(TC_DATUM); tft.setTextColor(LABEL, TD_BLACK); tft.drawString(t.label, x + w / 2, y + 5, 1);
    const char* v = t.value[0] ? t.value : "--";
    const int vw = textW(v, 4), uw = t.unit[0] ? textW(t.unit, 1) + 2 : 0;
    const int x0 = x + (w - vw - uw) / 2;
    tft.setTextDatum(TL_DATUM); tft.setTextColor(sevCol(t.sev, TD_WHITE), TD_BLACK); tft.drawString(v, x0, y + 15, 4);
    if (uw) { tft.setTextColor(tft.color565(170, 170, 170), TD_BLACK); tft.drawString(t.unit, x0 + vw + 2, y + 29, 1); }
}
/** One tilt picture: sky, ground, the truck, the angle arc (green, amber, red) with a pointer, and the angle. */
void tilt(int x, int y, int w, int h, const char* label, bool side, bool has, float deg, int sev, float limit, float margin) {
    tft.fillRect(x, y, w, h, SKY);
    const float k = h > 58 ? (h / 58.0f > 1.8f ? 1.8f : h / 58.0f) : 1.0f;   // fw 1.1: bigger on the Trail preset
    const int cx = x + w / 2, cy = y + h - (int)(20 * k);
    const float scale = 0.26f * k;
    const uint16_t* body = !has ? ART_STALE : sev >= 2 ? ART_CRIT : sev == 1 ? ART_WARN : ART_OK;
    // the angle arc: TFT_eSPI drawArc counts from 6 o'clock clockwise, so straight up is 180
    const int rMax = (int)(40 * k), r = h - 26 > rMax ? rMax : h - 26, ir = r - (int)(4 * k);
    const float g = limit - 2 * margin, rz = limit - margin, end = limit + 6;
    auto band = [&](float a1, float a2, uint16_t col) { if (a2 > a1) arcTE(cx, cy, r, ir, (uint32_t)lroundf(180 + a1), (uint32_t)lroundf(180 + a2), col, SKY, false); };
    band(-g, g, tft.color565(0x2a, 0x9e, 0x44)); band(g, rz, AMBER); band(-rz, -g, AMBER); band(rz, end, RED); band(-end, -rz, RED);
    if (has) {
        float n = side ? -deg : deg; if (n > end) n = end; if (n < -end) n = -end;
        const float a = n * (float)M_PI / 180.0f, dd = 5.0f * (float)M_PI / 180.0f;
        const int tx = cx + (int)lroundf(sinf(a) * (ir - 3)), ty = cy - (int)lroundf(cosf(a) * (ir - 3));
        tft.fillTriangle(tx, ty, cx + (int)lroundf(sinf(a - dd) * (r + 5)), cy - (int)lroundf(cosf(a - dd) * (r + 5)),
                         cx + (int)lroundf(sinf(a + dd) * (r + 5)), cy - (int)lroundf(cosf(a + dd) * (r + 5)), TD_WHITE);
    }
    drawGround(cx, cy, scale, side ? -deg : deg, y + h - 1);
    if (side) drawArt(ART_SIDE, ART_SIDE_LEN, cx, cy, has ? deg : 0, scale, body);
    else drawArt(ART_REAR, ART_REAR_LEN, cx, cy, has ? -deg : 0, scale, body);
    tft.setTextDatum(TL_DATUM); tft.setTextColor(TD_WHITE, SKY); tft.drawString(label, x + 5, y + 4, 1);
    char t[10]; if (has) snprintf(t, sizeof t, "%d", (int)lroundf(deg)); else snprintf(t, sizeof t, "--");
    tft.setTextDatum(TR_DATUM); tft.setTextColor(sevCol(sev, TD_WHITE), SKY); tft.drawString(t, x + w - 10, y + 3, 4);
    if (has) tft.drawCircle(x + w - 6, y + 6, 2, sevCol(sev, TD_WHITE));   // degree mark
    tft.setTextDatum(TL_DATUM);
}
}  // namespace dash

/** v2.1.67: one simple gauge: label, a large value with its unit, and a bar from min to max coloured by severity. */
void simpleGauge(int x, int y, int w, int h, const SimpleG& g) {
    using namespace ui;
    dash::frame(x, y, w, h);
    tft.setTextDatum(TL_DATUM); tft.setTextColor(dash::LABEL, TD_BLACK); tft.drawString(g.label, x + 10, y + 8, 2);
    const bool has = g.value[0] && strcmp(g.value, "--") != 0 && g.sev >= 0;
    const uint16_t col = has ? dash::sevCol(g.sev, TD_WHITE) : DIM;
    // the value: the big 7-segment-style numerals when it's a number and fits, else font 4
    bool numeric = has; for (const char* q = g.value; *q; q++) if (!strchr("0123456789.-:", *q)) numeric = false;
    const uint8_t f = numeric && textW(g.value, 6) + 40 < w ? 6 : 4;
    const int vw = textW(has ? g.value : "--", f), uw = g.unit[0] ? textW(g.unit, 2) + 4 : 0;
    const int cy = y + h / 2 + (h > 120 ? 0 : 4);
    tft.setTextDatum(ML_DATUM); tft.setTextColor(col, TD_BLACK);
    tft.drawString(has ? g.value : "--", x + (w - vw - uw) / 2, cy, f);
    if (uw) { tft.setTextColor(MUTED, TD_BLACK); tft.drawString(g.unit, x + (w - vw - uw) / 2 + vw + 4, cy + (f == 6 ? 12 : 6), 2); }
    // the range bar
    if (g.mx > g.mn) {
        const int bx = x + 12, bw = w - 24, by = y + h - 16;
        tft.fillRoundRect(bx, by, bw, 6, 3, LINE);
        if (has) { float fr = (atof(g.value) - g.mn) / (g.mx - g.mn); fr = fr < 0 ? 0 : fr > 1 ? 1 : fr;
            const int fw = (int)(bw * fr); if (fw > 3) tft.fillRoundRect(bx, by, fw, 6, 3, g.sev >= 1 ? col : dash::LABEL); }
    }
    tft.setTextDatum(TL_DATUM);
}
void drawFour(SimpleG* g, int n);
// fw 2.1 (owner: a flicker every 3-5 s): each Dash gauge remembers what it last showed and is repainted only when
// that changes (or the page was cleared). Every phone update (and every detection) used to repaint all of them.
uint32_t wSig[16];
void widgetsReset() { for (auto& w : wSig) w = 0xFFFFFFFF; }
static inline void hMix(uint32_t& h, const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; } }
static inline void hStr(uint32_t& h, const char* s) { hMix(h, s, strlen(s)); h ^= 0xFF; h *= 16777619u; }
uint32_t sigOf(const DialV& d) { uint32_t h = 2166136261u; hStr(h, d.label); hStr(h, d.value); hStr(h, d.unit); hMix(h, &d.mn, 4); hMix(h, &d.mx, 4); hMix(h, &d.sev, 1); hMix(h, &d.nz, 1); for (int i = 0; i < 3; i++) { hMix(h, &d.zf[i], 4); hMix(h, &d.zt[i], 4); hMix(h, &d.zs[i], 1); } return h; }
uint32_t sigOf(const TileV& t) { uint32_t h = 2166136261u; hStr(h, t.label); hStr(h, t.value); hStr(h, t.unit); hMix(h, &t.sev, 1); return h; }
uint32_t sigOf(const SimpleG& g) { uint32_t h = 2166136261u; hStr(h, g.label); hStr(h, g.value); hStr(h, g.unit); hMix(h, &g.mn, 4); hMix(h, &g.mx, 4); hMix(h, &g.sev, 1); return h; }
uint32_t sigTilt(bool has, float v, int8_t sev, float lim, float margin) { uint32_t h = 2166136261u; hMix(h, &has, 1); hMix(h, &v, 4); hMix(h, &sev, 1); hMix(h, &lim, 4); hMix(h, &margin, 4); return h; }
/** True (and remembered) when slot's content differs from what it last drew. */
bool wChanged(int slot, uint32_t sig) { if (wSig[slot] == sig) return false; wSig[slot] = sig; return true; }

/** Up to four simple gauges (1: full; 2: side by side; 3-4: a 2 x 2 grid). fw 2.1: each repaints only when its
 *  reading changed. */
void drawFour(SimpleG* g, int n) {
    static int lastN = -1;   // a different number of gauges is a different layout
    if (n != lastN) { lastN = n; dashFull = true; }
    if (dashFull) { tft.fillScreen(TD_BLACK); ui::tabBar(); dashFull = false; widgetsReset(); }
    if (n == 1) { if (wChanged(0, sigOf(g[0]))) simpleGauge(2, 2, 316, 208, g[0]); }
    else if (n == 2) { if (wChanged(0, sigOf(g[0]))) simpleGauge(2, 2, 157, 208, g[0]); if (wChanged(1, sigOf(g[1]))) simpleGauge(161, 2, 157, 208, g[1]); }
    else for (int i = 0; i < n; i++) {
        if (!wChanged(i, sigOf(g[i]))) continue;
        const bool wide = n == 3 && i == 2;
        simpleGauge(wide ? 2 : 2 + (i % 2) * 159, 2 + (i / 2) * 105, wide ? 316 : 157, 102, g[i]);
    }
}

/** fw 2.2 (owner): the Dash: four gauges, 2 x 2. Each shows the reading picked for it on the board (or, until the
 *  owner picks on the board, what the app picked), from the app's DASH4. Tap one to pick. A gauge with nothing picked
 *  says "Tap to pick"; a reading that hasn't come in 10 s shows "--". */
void drawDash() {
    const uint32_t now = millis();
    const bool live = g4At && now - g4At < 10000;
    SimpleG g[4];
    for (int i = 0; i < 4; i++) {
        SimpleG& o = g[i]; o = {};
        const bool have = live && i < g4N;
        if (picksSet) {
            const int k = glist.find(picks[i]);
            if (!picks[i][0]) { snprintf(o.label, sizeof o.label, "Tap to pick"); o.sev = -1; continue; }
            snprintf(o.label, sizeof o.label, "%s", k >= 0 ? glist.items[k].label : picks[i]);
            if (k >= 0) snprintf(o.unit, sizeof o.unit, "%s", glist.items[k].unit);
            // the app's reading for this slot, if it is for this pick (just after a change it may still be the old one)
            if (have && (k < 0 || strncmp(g4[i].label, glist.items[k].label, sizeof o.label - 1) == 0)) o = g4[i];
            else { snprintf(o.value, sizeof o.value, "--"); o.sev = -1; }
            if (k >= 0) snprintf(o.label, sizeof o.label, "%s", glist.items[k].label);
        } else if (have) o = g4[i];
        else { snprintf(o.label, sizeof o.label, i < g4N ? g4[i].label : "Tap to pick"); snprintf(o.value, sizeof o.value, "--"); o.sev = -1; }
    }
    drawFour(g, 4);
}

/** fw 2.2: what gauge `slot` shows now, as an index in the list (-1: none or not in the list). Before the owner has
 *  picked on the board, that's the app's pick, found by its label. */
int pickedIndex(int slot) {
    if (picksSet) return glist.find(picks[slot]);
    return slot < g4N ? glist.findLabel(g4[slot].label) : -1;
}

/** fw 2.2: a gauge's picker: None, then the app's gauges, six to a page (swipe up/down); the current one marked. */
void drawPick() {
    using namespace ui;
    tft.fillScreen(BG);
    char t[24]; snprintf(t, sizeof t, "Gauge %d", pickSlot + 1);
    backHeader(t);
    if (!glist.n) {
        tft.setTextDatum(MC_DATUM); tft.setTextColor(MUTED, BG); tft.drawString("No gauge list yet", 160, 92, 4);
        tft.setTextColor(DIM, BG);
        tft.drawString(connected ? "Open Trail Dash on the phone" : "Not connected: open Trail Dash", 160, 124, 2);
        tft.drawString("to load the gauge list.", 160, 144, 2);
        tft.setTextDatum(TL_DATUM); tabBar();
        return;
    }
    const int total = glist.n + 1, pages = (total + 5) / 6;
    if (pickPage >= pages) pickPage = 0;
    const int cur = pickedIndex(pickSlot) + 1;   // 0 = None
    for (int r = 0; r < 6; r++) {
        const int idx = pickPage * 6 + r; if (idx >= total) break;
        const int y = 34 + r * 28;
        const bool on = idx == cur;
        const uint16_t acc = ACC;   // the accent (tabs, header)
        const uint16_t bg = on ? blend(blend(acc, CARD), CARD) : CARD;
        tft.fillRoundRect(4, y, 312, 26, 6, bg);
        tft.setTextDatum(ML_DATUM); tft.setTextColor(idx == 0 ? MUTED : TEXT, bg);
        tft.drawString(idx == 0 ? "None (leave empty)" : glist.items[idx - 1].label, 14, y + 13, 2);
        if (idx > 0 && glist.items[idx - 1].unit[0]) { tft.setTextDatum(MR_DATUM); tft.setTextColor(MUTED, bg); tft.drawString(glist.items[idx - 1].unit, on ? 284 : 306, y + 13, 2); }
        if (on) knownMark(298, y + 13, acc);
    }
    if (pages > 1) for (int p2 = 0; p2 < pages; p2++) {
        const int cx = 160 - (pages - 1) * 6 + p2 * 12;
        if (p2 == pickPage) tft.fillRoundRect(cx - 5, 204, 10, 4, 2, TEXT); else tft.fillCircle(cx, 206, 2, DIM);
    }
    tft.setTextDatum(TL_DATUM);
    tabBar();
}

/** Auto-dim: the light sensor, smoothed, with a gap between dimming and brightening so it doesn't flicker. */
bool arrived = false;   // fw 1.0: set by the light or a new device; reported from loop()
void dimTick(uint32_t now) {
    static uint32_t at = 0, sentAt = 0;
    if (now - at < 500) return;
    at = now;
    if (LDR_PIN < 0) {   // fw 2.4: no light sensor: no auto-dim or headlight arrivals; the Dim setting still works
        const bool want = dimMode == Dim::ON;
        if (want != dimmed) { dimmed = want; if (!screenOff) blWrite(dimmed ? 18 : 255); }
        return;
    }
    const int raw = analogRead(LDR_PIN);
    if (campOn && !campQuiet && arrival.light(raw, darkAt, now, 300000)) arrived = true;   // fw 1.0: headlights at night
    ldr = ldr == 0 ? raw : ldr * 0.85f + raw * 0.15f;
    bool want = dimMode == Dim::ON || (dimMode == Dim::AUTO && (dimmed ? ldr > darkAt * 0.7f : ldr > darkAt));
    if (want != dimmed) { dimmed = want; if (!screenOff) blWrite(dimmed ? 18 : 255); }
    if (connected && now - sentAt > 30000) { sentAt = now; char l[32]; snprintf(l, sizeof l, "TDD1,light,%d", (int)ldr); sendToPhone(l); }
}

/**
 * A detection heard with no phone connected goes to the catch-up log (time if known, else the age from boot): the
 * microSD card, or the board's own flash (fw 2.32). Camp watch's nearby reports stop at 80 % so alerts keep room.
 *
 * fw 2.32 (owner: "I don't want the logs to interfere with the operating system at all"): the log lives only in its own
 * data area (the card, or the flash area set aside for files: never the firmware's two slots, its settings or the
 * update area); it never takes more than 70 % of that area; lines wait in memory and go out together at most every
 * 30 s (or 3 KB), so writes are rare and short; and nothing is written while a firmware update is running.
 */
char logBuf[4096]; size_t logBufLen = 0; uint32_t logBufAt = 0; uint32_t logSize = 0; bool logSized = false;
void logFlush() {
    if (!logBufLen || logStore == LogStore::Off || ota.running()) return;
    File f = logOpen(FILE_APPEND);
    if (f) {
        if (!logSized) { logSize = (uint32_t)f.size(); logSized = true; }
        if (logSize + logBufLen <= logCap) { const size_t w = f.write((const uint8_t*)logBuf, logBufLen); logSize += (uint32_t)w; }
        f.close();
    }
    logBufLen = 0;   // full: the newest lines are dropped, never the system's room
}
void logFlushTick(uint32_t now) { if (logBufLen && (now - logBufAt >= 30000 || logBufLen >= 3072)) logFlush(); }
void logToSd(const char* line) {
    if (logStore == LogStore::Off) return;
    const bool nearby = strstr(line, ",NEARBY,") != nullptr;   // TDD1,new/seen,NEARBY,...
    if (logSized && logSize + logBufLen >= (nearby ? logCap / 10 * 8 : logCap)) return;
    char rec[240];
    const int n = snprintf(rec, sizeof rec, "%ld,%lu,%lu,%s\n", epochBase ? epochBase + (long)(millis() / 1000) : 0L, (unsigned long)bootNo, (unsigned long)(millis() / 1000), line);
    if (n <= 0) return;
    const size_t len = (size_t)n < sizeof rec ? (size_t)n : sizeof rec - 1;
    if (logBufLen + len > sizeof logBuf) logFlush();
    if (!logBufLen) logBufAt = millis();
    memcpy(logBuf + logBufLen, rec, len); logBufLen += len;
}

#ifdef TD_XL9555_ADDR
/** fw 2.61: the T-Lora Pager's XL9555 expander: the power and reset lines in TD_XL9555_HIGH become outputs, driven
 *  high (output registers first, so no line glitches low); the rest stay inputs. */
void xlUp() {
    Wire.begin(TD_XL9555_SDA, TD_XL9555_SCL);
    const uint16_t hi = TD_XL9555_HIGH;
    auto put = [](uint8_t reg, uint8_t v) { Wire.beginTransmission(TD_XL9555_ADDR); Wire.write(reg); Wire.write(v); Wire.endTransmission(); };
    put(0x02, (uint8_t)hi); put(0x03, (uint8_t)(hi >> 8));           // outputs
    put(0x06, (uint8_t)~hi); put(0x07, (uint8_t)(~hi >> 8));         // direction: 0 = output
    delay(50);                                                       // the radio, GPS and card come up
}
/** fw 2.78 (blind review, owner picked "Truly off: T-Beam, Pager"): turning off drives the same lines low (keyboard,
 *  radio, GPS, NFC and card power off); the expander keeps them while the ESP32 sleeps; xlUp() turns them on again. */
void xlDown() {
    Wire.begin(TD_XL9555_SDA, TD_XL9555_SCL);
    const uint16_t hi = TD_XL9555_HIGH;
    auto put = [](uint8_t reg, uint8_t v) { Wire.beginTransmission(TD_XL9555_ADDR); Wire.write(reg); Wire.write(v); Wire.endTransmission(); };
    put(0x02, 0); put(0x03, 0);                                      // every output line low
    put(0x06, (uint8_t)~hi); put(0x07, (uint8_t)(~hi >> 8));         // still outputs, so they stay low
}
#endif
#ifdef TD_PMU_RAILS
/** fw 2.28: switches on the T-Beam rails the board needs (LoRa, GPS, screen, microSD); see core/pmu.h. */
void pmuUp() {
    TwoWire& w = TD_PMU_WIRE1_SEL;
    w.begin(TD_PMU_SDA, TD_PMU_SCL); w.setTimeOut(20);
    auto rd = [&](uint8_t reg, uint8_t& v) { w.beginTransmission(PMU_ADDR); w.write(reg);
        if (w.endTransmission(false) != 0 || w.requestFrom((int)PMU_ADDR, 1) != 1) return false; v = (uint8_t)w.read(); return true; };
    uint8_t id = 0;
    if (!rd(PMU_ID_REG, id)) { Serial.println("TDD1,pmu,none"); return; }
    PmuWrite plan[8]; const int n = pmuPlan(id, TD_PMU_RAILS, plan, 8);
    for (int i = 0; i < n; i++) {
        uint8_t v = plan[i].value, old = 0;
        if (plan[i].orIn && rd(plan[i].reg, old)) v |= old;
        w.beginTransmission(PMU_ADDR); w.write(plan[i].reg); w.write(v); w.endTransmission();
    }
    Serial.printf("TDD1,pmu,%02x,%d\n", id, n);
    delay(50);   // the rails settle before the radio, GPS and card start
}
/** fw 2.78 (blind review, owner picked "Truly off: T-Beam, Pager"): turning off switches off the rails pmuUp() turned
 *  on (radio, GPS, screen, card); the ESP32's own rail is never touched, so the button still wakes it. */
void pmuDown() {
    TwoWire& w = TD_PMU_WIRE1_SEL;
    w.begin(TD_PMU_SDA, TD_PMU_SCL); w.setTimeOut(20);
    auto rd = [&](uint8_t reg, uint8_t& v) { w.beginTransmission(PMU_ADDR); w.write(reg);
        if (w.endTransmission(false) != 0 || w.requestFrom((int)PMU_ADDR, 1) != 1) return false; v = (uint8_t)w.read(); return true; };
    uint8_t id = 0;
    if (!rd(PMU_ID_REG, id)) return;
    PmuWrite plan[4]; const int n = pmuOffPlan(id, TD_PMU_RAILS, plan, 4);
    for (int i = 0; i < n; i++) {
        uint8_t old = 0;
        if (!rd(plan[i].reg, old)) continue;
        w.beginTransmission(PMU_ADDR); w.write(plan[i].reg); w.write((uint8_t)(old & plan[i].value)); w.endTransmission();
    }
}
#endif

#if TD_HAS_GPS
// fw 2.28 (owner): the board's own GPS. While the phone is linked its position goes to the app every 10 s
// (TDD1,gps,<lat>,<lon>,<sats>); with no phone it's written into the microSD log every minute, or after 100 m, so finds
// logged while away can be placed later.
HardwareSerial gpsSer(2);
Nmea nmea;
uint32_t gpsFixAt = 0, gpsSentAt = 0, gpsLogAt = 0;
uint32_t gpsSeenAt = 0; bool gpsResting = false;   // fw 2.78: the module answering (any sentence), or switched off to rest
uint8_t gpsState() {
    const uint32_t now = millis();
    if (gpsFixAt && now - gpsFixAt < 5000 && nmea.fix().valid) return 2;
    if (gpsResting || (gpsSeenAt && now - gpsSeenAt < 10000)) return 1;   // a module that never answers (none in the socket): 0
    return 0;
}
double gpsLogLat = 0, gpsLogLon = 0; bool gpsLogged = false;
void gpsSetup() {
#if !TD_HAS_OLED
    if (TD_VEXT_PIN >= 0) { pinMode(TD_VEXT_PIN, OUTPUT); digitalWrite(TD_VEXT_PIN, TD_VEXT_ON); delay(50); }   // the Tracker: GPS power
#endif
#ifdef TD_GPS_EN
    pinMode(TD_GPS_EN, OUTPUT); digitalWrite(TD_GPS_EN, TD_GPS_EN_ON); delay(20);   // fw 2.29: the V4's GPS socket power (active low; fw 2.58: the level per board)
#endif
#ifdef TD_GPS_RESET
    pinMode(TD_GPS_RESET, OUTPUT); digitalWrite(TD_GPS_RESET, HIGH);
#endif
#ifdef TD_GPS_WAKE
    pinMode(TD_GPS_WAKE, OUTPUT); digitalWrite(TD_GPS_WAKE, HIGH);
#endif
    gpsSer.begin(TD_GPS_BAUD, SERIAL_8N1, TD_GPS_RX, TD_GPS_TX);
}
bool gpsNow(double& lat, double& lon) {
    if (!nmea.fix().valid || millis() - gpsFixAt > 30000) return false;
    lat = nmea.fix().lat; lon = nmea.fix().lon; return true;
}
/** fw 2.78 (owner: GPS on the app's detector rows): TDD1,gpsst,<0|1|2> when it changes, when a phone links, and every
 *  minute while one is linked. */
static void gpsStateTick(uint32_t now) {
    static int last = -1; static uint32_t at = 0; static bool wasLinked = false;
    const bool linked = phoneLinked(); const int st = gpsState();
    if (linked && (st != last || !wasLinked || now - at >= 60000)) {
        char l[24]; snprintf(l, sizeof l, "TDD1,gpsst,%d", st); sendToPhone(l); last = st; at = now;
    }
    wasLinked = linked;
}
void gpsTick(uint32_t now) {
#ifdef TD_GPS_EN
    {   // fw 2.59 (owner chose, Gemini detector row 50): the GPS module rests (power off) while the paired phone has its own
        // fix; back on within 2 minutes of the phone going away or losing its fix
        bool& resting = gpsResting;   // fw 2.78: shared, so the status bar shows a resting GPS as searching
        const bool rest = phoneLinked() && phoneGpsAt && now - phoneGpsAt < 120000;
        if (rest != resting) {
            resting = rest;
            digitalWrite(TD_GPS_EN, rest ? (TD_GPS_EN_ON == HIGH ? LOW : HIGH) : TD_GPS_EN_ON);
            if (!rest) gpsFixAt = 0;
        }
        if (resting) { while (gpsSer.available() > 0) gpsSer.read(); gpsStateTick(now); return; }
    }
#endif
    // fw 0.0.34b (owner 4:40 PM: Detector 1381 "has a GPS module" but showed none): any good sentence means the module is
    // there, not only a fix change; indoors with no fix it used to read as no module at all
    for (int k = 0; k < 256 && gpsSer.available() > 0; k++) {
        const uint32_t h = nmea.heard();
        if (nmea.feed((char)gpsSer.read()) && nmea.fix().valid) gpsFixAt = now;
        if (nmea.heard() != h) gpsSeenAt = now;
    }
    gpsStateTick(now);
    const GpsFix& f = nmea.fix();
    if (!f.valid || now - gpsFixAt > 5000) return;
    char l[64]; snprintf(l, sizeof l, "TDD1,gps,%.5f,%.5f,%d", f.lat, f.lon, f.sats);
    if (phoneLinked()) { if (now - gpsSentAt >= 10000) { gpsSentAt = now; sendToPhone(l); } return; }
    if (gpsLogged && now - gpsLogAt < 10000) return;
    if (!gpsLogged || now - gpsLogAt >= 60000 || gpsMeters(gpsLogLat, gpsLogLon, f.lat, f.lon) >= 100) {
        logToSd(l); gpsLogged = true; gpsLogAt = now; gpsLogLat = f.lat; gpsLogLon = f.lon;
    }
}
#else
uint8_t gpsState() { return 0; }   // fw 2.78: no GPS on this board
#endif

#if !TD_HAS_GPS
bool gpsNow(double&, double&) { return false; }
#endif
/** fw 1.8: deletes the oldest history file (boot files first) while the card is under 5 % free. */
void histPrune(const char* keepName) {
    for (int k = 0; k < 4; k++) {
        const uint64_t total = SDFS.totalBytes(), used = SDFS.usedBytes();
        if (!total || (total - used) * 100 >= total * (uint64_t)History::MIN_FREE_PCT) return;
        File dir = SDFS.open("/history"); if (!dir) return;
        char victim[64] = ""; long long best = -1; uint64_t vsize = 0;
        for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
            const char* n = f.name(); const long long r = History::pruneRank(n);
            char full[64]; snprintf(full, sizeof full, "/history/%s", strrchr(n, '/') ? strrchr(n, '/') + 1 : n);
            if (r >= 0 && strcmp(full, keepName) != 0 && (best < 0 || r < best)) { best = r; vsize = f.size(); snprintf(victim, sizeof victim, "%s", full); }
            f.close();
        }
        dir.close();
        if (best < 0 || !SDFS.remove(victim)) return;
        histFiles = histFiles > 0 ? histFiles - 1 : 0; histBytes = histBytes > vsize ? histBytes - vsize : 0;
    }
}
/** fw 1.8: writes the buffered history lines to their day's file. */
void histFlush() {
    if (!histLen) return;
    if (sdOk && histFile[0]) {
        histPrune(histFile);
        const bool existed = SDFS.exists(histFile);
        File f = SDFS.open(histFile, FILE_APPEND);
        if (f) { const size_t w = f.write((const uint8_t*)histBuf, histLen); f.close(); histBytes += w; if (!existed && w) histFiles++; }
    }
    histLen = 0; histLines = 0; histAt = millis();
}
/** fw 1.8: a line for the permanent history (detections and detection events; repeats once a minute a device). */
void histAdd(const char* line) {
#if TD_HAS_MESH
    meshOnLine(line);   // fw 2.7: automatic mesh alerts see every detection, phone or not
#endif
    if (!sdOk || !History::keep(line) || !histThr.allow(line, millis())) return;
    const long unixNow = epochBase ? epochBase + (long)(millis() / 1000) : 0L;
    char target[40]; History::fileName(target, sizeof target, unixNow, bootNo);
    if (strcmp(target, histFile) != 0) { histFlush(); snprintf(histFile, sizeof histFile, "%s", target); }   // a new day (or the clock arrived)
    char rec[200];
    const int n = snprintf(rec, sizeof rec, "%ld,%lu,%lu,%s\n", unixNow, (unsigned long)bootNo, (unsigned long)(millis() / 1000), line);
    if (n <= 0) return;
    const size_t len = (size_t)n < sizeof rec ? (size_t)n : sizeof rec - 1;
    if (histLen + len > sizeof histBuf) histFlush();   // a burst: write early, never drop
    memcpy(histBuf + histLen, rec, len); histLen += len;
    if (histLen && histLines == 0) histAt = millis();
    if (++histLines >= History::FLUSH_LINES) histFlush();
}
void histTick(uint32_t now) { if (histLen && now - histAt >= History::FLUSH_MS) histFlush(); }
/** fw 1.8: counts the history files and their size once at start (for Settings). */
void histScan() {
    histFiles = 0; histBytes = 0;
    if (!sdOk) return;
    if (!SDFS.exists("/history")) { SDFS.mkdir("/history"); return; }
    File dir = SDFS.open("/history"); if (!dir) return;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) { if (History::pruneRank(f.name()) >= 0) { histFiles++; histBytes += f.size(); } f.close(); }
    dir.close();
}

/** Sends the log a few lines per loop (so the screen and scans keep going), then clears it. */
void logTick() {
    if (!logSending) return;
    // fw 2.25: the phone left part way: keep the log for next time (it was cleared with nothing received)
    if (logToBle && !connected) { logRead.close(); logSending = false; return; }
    char line[200]; char out[240];
    for (int k = 0; k < 6; k++) {
        if (!logRead.available()) {
            logRead.close(); logSending = false; logRemove(); logSize = 0; logSized = true;
            snprintf(out, sizeof out, "TDD1,logend,%d", logSent); sendToPhone(out); Serial.println(out); return;   // (both links)
        }
        const size_t n = logRead.readBytesUntil('\n', line, sizeof line - 1); line[n] = 0;
        // <unix>,<boot>,<uptime s>,<line> -> TDD1,log,<unix or 0>,<age s or -1>,<line>
        long t = 0; unsigned long b = 0, up = 0; int off = 0;
        if (sscanf(line, "%ld,%lu,%lu,%n", &t, &b, &up, &off) < 3 || off <= 0) continue;
        const long age = (b == bootNo) ? (long)(millis() / 1000) - (long)up : -1;
        snprintf(out, sizeof out, "TDD1,log,%ld,%ld,%s", t, age, line + off);
        sendToPhone(out); Serial.println(out); logSent++;
    }
}

// fw 2.47: pins an add-on (screen, touch, button) may use, on every board: never one the board already uses (radio, card,
// screen, touch, GPS, power, buttons, LEDs), USB, flash or PSRAM, and never one another add-on has. Owner's phone only.
namespace pins {
const int8_t USED[] = {
    TD_BOOT_PIN, 19, 20, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37,
#ifdef TD_LORA_NSS
    TD_LORA_NSS, TD_LORA_SCK, TD_LORA_MOSI, TD_LORA_MISO, TD_LORA_RST, TD_LORA_BUSY, TD_LORA_DIO1,
#endif
#ifdef TD_SD_CS
    TD_SD_CS,
#endif
#ifdef TD_SD_SCK
    TD_SD_SCK, TD_SD_MISO, TD_SD_MOSI,
#endif
#ifdef TD_SD_D0
    TD_SD_D0, TD_SD_CMD, TD_SD_CLK,
#endif
#ifdef TD_LCD_SCLK
    TD_LCD_SCLK, TD_LCD_MOSI, TD_LCD_MISO, TD_LCD_DC, TD_LCD_CS, TD_LCD_RST,
#endif
#ifdef TD_BL_PIN
    TD_BL_PIN,
#endif
#ifdef TD_LDR_PIN
    TD_LDR_PIN,
#endif
#ifdef TD_T_CS
    TD_T_CS,
#endif
#ifdef TD_T_CLK
    TD_T_CLK, TD_T_MOSI, TD_T_MISO,
#endif
#ifdef TD_TP_SDA
    TD_TP_SDA, TD_TP_SCL, TD_TP_INT, TD_TP_RST,
#endif
#if TD_STATUS_TFT
    TD_STFT_SCK, TD_STFT_MOSI, TD_STFT_CS, TD_STFT_DC, TD_STFT_RST, TD_STFT_BL,
#endif
    TD_STFT_PWR,                   // fw 2.58
#ifdef TD_LORA_RXEN
    TD_LORA_RXEN,
#endif
#ifdef TD_LORA_PA_POWER
    TD_LORA_PA_POWER,              // fw 2.58: the radio front end's pins were missing here
#endif
#ifdef TD_LORA_PA_EN
    TD_LORA_PA_EN,
#endif
#ifdef TD_LORA_PA_MODE
    TD_LORA_PA_MODE,
#endif
#ifdef TD_LORA_PA_CTX
    TD_LORA_PA_CTX,
#endif
#ifdef TD_FAN_PIN
    TD_FAN_PIN,
#endif
#ifdef TD_XL9555_SDA
    TD_XL9555_SDA, TD_XL9555_SCL,   // fw 2.61
#endif
#ifdef TD_OLED_SDA
    TD_OLED_SDA, TD_OLED_SCL, TD_OLED_RST,
#endif
#ifdef TD_VEXT_PIN
    TD_VEXT_PIN,
#endif
#ifdef TD_POWER_PIN
    TD_POWER_PIN,
#endif
#ifdef TD_PMU_SDA
    TD_PMU_SDA, TD_PMU_SCL,
#endif
#ifdef TD_IMU_SDA
    TD_IMU_SDA, TD_IMU_SCL,
#endif
    TD_LED_R, TD_LED_G, TD_LED_B,
#if TD_HAS_GPS
    TD_GPS_RX, TD_GPS_TX,
#endif
#ifdef TD_GPS_EN
    TD_GPS_EN,
#endif
#ifdef TD_GPS_RESET
    TD_GPS_RESET,
#endif
#ifdef TD_GPS_WAKE
    TD_GPS_WAKE,
#endif
#if TD_HAS_MESH
    TD_MESH_TX, TD_MESH_RX,
#endif
#if TD_HAS_CC1101
    TD_CC1101_CS, TD_CC1101_GDO0, TD_CC1101_SCK, TD_CC1101_MISO, TD_CC1101_MOSI,
#endif
#ifdef TD_CC1101_SW0
    TD_CC1101_SW0, TD_CC1101_SW1,
#endif
#if TD_HAS_PN532
    TD_PN532_SDA, TD_PN532_SCL,
#endif
#ifdef TD_PN532_RST
    TD_PN532_RST,
#endif
#ifdef TD_IR_RX
    TD_IR_RX,
#endif
#ifdef TD_HOLD_HIGH_1
    TD_HOLD_HIGH_1,
#endif
#ifdef TD_HOLD_HIGH_2
    TD_HOLD_HIGH_2,
#endif
#ifdef TD_HOLD_LOW_1
    TD_HOLD_LOW_1,
#endif
#ifdef TD_RESERVED_1
    TD_RESERVED_1,                 // fw 2.63 (Detector Gemini 54): board parts the firmware doesn't drive (left alone)
#endif
#ifdef TD_RESERVED_2
    TD_RESERVED_2,
#endif
#ifdef TD_RESERVED_3
    TD_RESERVED_3,   // 0.0.43b
#endif
#ifdef TD_KNOB_A
    TD_KNOB_A, TD_KNOB_B,
#endif
#ifdef TD_SIDE_KEY
    TD_SIDE_KEY,
#endif
#ifdef TD_TBALL_UP
    TD_TBALL_UP, TD_TBALL_DOWN, TD_TBALL_LEFT, TD_TBALL_RIGHT,
#endif
#ifdef TD_BAT_ADC
    TD_BAT_ADC,   // fw 2.51
#endif
#ifdef TD_BAT_CTRL
    TD_BAT_CTRL,
#endif
};
int8_t screen[12], keys[4];   // what the add-on screen (and its touch) and the add-on buttons hold now
int nScreen = 0, nKeys = 0;
bool in(const int8_t* a, int n, long p) { for (int i = 0; i < n; i++) if (a[i] == p) return true; return false; }
/** p is free for an add-on: owner = 0 the screen, 1 the buttons (each may reuse its own pins when it's set again). */
bool usable(long p, int owner) {
    if (p < 0 || p > 48) return false;
    for (int8_t u : USED) if (u >= 0 && u == p) return false;
    if (owner != 0 && in(screen, nScreen, p)) return false;
    if (owner != 1 && in(keys, nKeys, p)) return false;
    return true;
}
}  // namespace pins

#if defined(TD_BAT_ADC)
#endif
#if TD_HAS_OLED
/** fw 2.6: the V4's OLED status page. Seen = every detection counted (all of counts[]); Alerts = the tracker kinds
 *  (something that may be following); Last = the newest Recent row that isn't one of the owner's known devices or
 *  camp watch's "nearby". */
StatusIn statusInput(uint32_t now) {
    StatusIn in{};
    in.phone = phoneLinked(); in.fw = FW_VERSION;
#if TD_MESH_STORE
    {   // fw 2.91 (owner: read-only messages on the OLED boards): the three newest texts heard or sent
        static char who[8][24], ago[8][12];   // 0.0.17b: 8, to pick and open on the screen
        in.msgs = true; in.msgUnread = (uint16_t)meshUi.unread;
        for (int i = 0; i < 8 && i < meshUi.nMsgs; i++) {
            const MeshUi::Msg* m = meshUi.msgAt(i);
            if (m->mine) snprintf(who[i], sizeof who[i], "You"); else meshUi.nameOf(m->from, who[i], sizeof who[i]);
            if (m->ch == MeshUi::DM && !m->mine) { const size_t l = strlen(who[i]); snprintf(who[i] + l, sizeof who[i] - l, " (DM)"); }
            MeshUi::agoText(now - m->at, ago[i], sizeof ago[i]);
            in.msgWho[i] = who[i]; in.msgText[i] = m->text; in.msgAgo[i] = ago[i]; in.msgNew[i] = !m->mine && !m->seen; in.msgN++;
        }
    }
#endif
#if TD_MESH_STORE && defined(TD_KB_TCA8418)
    if (pcomp::on) { static char to[40]; in.composing = true; in.draft = pcomp::draft; in.toLabel = pcomp::label(to, sizeof to);
        in.note = pcomp::noteAt && now - pcomp::noteAt < 5000 ? pcomp::note : nullptr; }
#endif
    {   // fw 2.66 (owner chose a scan page with card types): the PN532's and IR receiver's newest finds
        in.scan = (Addons::hasNfc() ? 1 : 0) | (Addons::hasIr() ? 2 : 0);
        const Addons::Last& l = Addons::last();
        if (l.nfcAt) { in.nfcType = l.nfcType; in.nfcUid = l.nfcUid; in.nfcAgoS = (int32_t)((now - l.nfcAt) / 1000); if (in.nfcAgoS < 0) in.nfcAgoS = 0; }
        if (l.irAt) { in.ir = l.ir; in.irAgoS = (int32_t)((now - l.irAt) / 1000); if (in.irAgoS < 0) in.irAgoS = 0; }
    }
#if TD_HAS_MESH
    in.mesh = meshLink.linked() ? 1 : 0; in.meshNodes = (uint16_t)meshLink.nodeCount(); in.meshUnread = meshUnread;
    in.meshHint = (uint8_t)meshLink.diag(now);   // fw 2.9: LINKED 0 (unused while linked), CONNECTING 1, NO_DATA 2, BAD_DATA 3, NO_CONFIG 4
#endif
    for (int k = 1; k < (int)Det::Kind::COUNT; k++) in.total += counts[k];
    // fw 2.60 (owner: "exclamation only if there is an alert for that detection"): Alerts counts the recent finds that
    // are warnings (a tag away from its owner, an attack, jamming, a card skimmer), not every tracker
    for (int i = 0; i < recentN; i++) {
        const Recent& r = recent[i];
        if (r.kind == (uint8_t)Det::Kind::NEARBY || (r.hasMac && isKnown(r.mac))) continue;
        if (ui::isWarning(r.kind, r.detail)) in.alerts++;
    }
    for (int i = 0; i < recentN; i++) {
        const Recent& r = recent[i];
        if (r.kind == (uint8_t)Det::Kind::NEARBY || (r.hasMac && isKnown(r.mac))) continue;
        // fw 2.39 (owner: "the verbiage displayed on the dash detector the same as the app"): the app's names and notes
        static char lastName[40];   // fw 2.55: nameOf's two rotating buffers are reused by the rows below: keep a copy
        snprintf(lastName, sizeof lastName, "%s", ui::nameOf(r.kind, r.mac, r.hasMac, false)); in.lastKind = lastName; in.lastDetail = ui::detailText(r.kind, r.detail); in.lastSignal = r.rssi ? ui::signalWord(r.rssi) : nullptr;
        in.lastAgoS = (int32_t)(now - r.at) > 0 ? (now - r.at) / 1000 : 0;   // stamped after this loop pass began: 0
        in.lastAlert = ui::isWarning(r.kind, r.detail);   // fw 2.60: only a real warning
        break;
    }
    // fw 2.17: the other pages
    static char rec[5][22], recName[5][40];   // fw 2.55: each row's own copy of its name
    for (int i = 0, k = 0; i < recentN && k < 5; i++) {
        const Recent& r = recent[i];
        if (r.kind == (uint8_t)Det::Kind::NEARBY || (r.hasMac && isKnown(r.mac))) continue;
        // fw 2.39: the app's name, then its signal word when both fit on the line (no dBm, as in the app's list)
        const char* nm = ui::nameOf(r.kind, r.mac, r.hasMac, false);
        const char* sw = r.rssi ? ui::signalWord(r.rssi) : "";
        if (sw[0] && strlen(nm) + 1 + strlen(sw) <= 21) snprintf(rec[k], sizeof rec[k], "%s %s", nm, sw);
        else snprintf(rec[k], sizeof rec[k], "%s", nm);
        in.recent[k] = rec[k];
        snprintf(recName[k], sizeof recName[k], "%s", nm); in.recentName[k] = recName[k]; in.recentSig[k] = sw[0] ? sw : nullptr; in.recentAlert[k] = ui::isWarning(r.kind, r.detail);   // fw 2.55 (fw 2.60: only a real warning)
        in.brief[k] = ui::briefKind(r.kind); in.briefNear[k] = r.rssi ? ui::nearWord(r.rssi) : nullptr;   // fw 2.60
        in.briefBars[k] = r.rssi ? (int8_t)ui::signalBars(r.rssi) : -1;
        // fw 2.60 (owner: "Google tag 22s (how long it has been detected) 425pm (time of detection) signal bars"):
        // how long it's been heard (first to last) and the clock time it was first heard (once the phone set the clock)
        static char dur[5][6], clk[5][7];
        const uint32_t span = (int32_t)(r.at - r.first) > 0 ? (r.at - r.first) / 1000 : 0;
        ui::shortSpan(dur[k], sizeof dur[k], span); in.briefDur[k] = dur[k];
        if (epochBase) {
            const long t = epochBase + (long)(r.first / 1000) + tzOffsetS;
            const int mins = (int)(((t % 86400) + 86400) % 86400 / 60), h = mins / 60, mm = mins % 60;
            snprintf(clk[k], sizeof clk[k], "%d%02d%c", h % 12 ? h % 12 : 12, mm, h < 12 ? 'a' : 'p');
            in.briefAt[k] = clk[k];
        } else in.briefAt[k] = nullptr;
        k++;
    }
    {   // 0.0.17b (owner 10:39-10:54 AM): Nearby's rows, up to 10, to pick and open on the screen
        static char nDur[10][6], nAt[10][7], nName[10][40];
        for (int i = 0, k = 0; i < recentN && k < 10; i++) {
            const Recent& r = recent[i];
            if (r.kind == (uint8_t)Det::Kind::NEARBY || (r.hasMac && isKnown(r.mac))) continue;
            snprintf(nName[k], sizeof nName[k], "%s", ui::nameOf(r.kind, r.mac, r.hasMac, false));
            in.nearName[k] = nName[k]; in.nearKind[k] = ui::glanceKind(r.kind);
            in.nearBars[k] = r.rssi ? (int8_t)ui::signalBars(r.rssi) : 0; in.nearSig[k] = r.rssi ? ui::signalWord(r.rssi) : "";
            const uint32_t span = (int32_t)(r.at - r.first) > 0 ? (r.at - r.first) / 1000 : 0;
            ui::shortSpan(nDur[k], sizeof nDur[k], span); in.nearDur[k] = nDur[k];
            if (epochBase) {
                const long t = epochBase + (long)(r.first / 1000) + tzOffsetS;
                const int mins = (int)(((t % 86400) + 86400) % 86400 / 60), h = mins / 60, mm = mins % 60;
                snprintf(nAt[k], sizeof nAt[k], "%d:%02d%c", h % 12 ? h % 12 : 12, mm, h < 12 ? 'a' : 'p');
                in.nearAt[k] = nAt[k];
            } else in.nearAt[k] = nullptr;
            in.nearHits[k] = r.hits; in.nearWarn[k] = ui::isWarning(r.kind, r.detail);
            k++; in.nearN = (uint8_t)k;
        }
    }
    in.id = devId; in.upS = millis() / 1000; in.dual = (uint8_t)dualCached(); in.name = userName[0] ? userName : nullptr;   // fw 2.60, fw 2.62: dual boot
#if defined(TD_BAT_ADC) || defined(TD_BAT_BQ27220)
    in.battPct = (int16_t)uiBattPct(batMv);   // fw 2.55: the battery icon and row; fw 2.78: the T-Embed's fuel gauge too
#endif
    in.gps = gpsState();   // fw 2.78 (owner): the GPS mark in the title bar
#if TD_HAS_LORA_RX
    in.lora = loraOn ? 1 : 0;
    in.loraMesh = LoraRx::heardMesh(); in.loraCore = LoraRx::heardMeshCore(); in.loraWan = LoraRx::heardWan();
    in.jam = loraJam; in.fpv = loraFpv;
#endif
    return in;
}
// fw 2.45 (owner: "I want all of the devices to support some sort of screen output"; chose built-in screens, an add-on
// OLED and an add-on color panel): DISP OLED <sda> <scl> <addr hex> <ssd|sh> / DISP TFT <st7735|st7789|ili9341> <sck>
// <mosi> <cs> <dc> <rst> <bl> <w> <h> sets an add-on screen (saved; shown at once), DISP OFF removes it, DISP? asks.
// Pins the board already uses (radio, card, buttons, built-in screen, flash and PSRAM) are refused. Owner's phone only.
namespace disp {
bool pinOk(long p) { return pins::usable(p, 0); }   // fw 2.47: one list for every add-on (see pins)
/** A free SPI bus for an add-on color panel: the LoRa radio has HSPI, so FSPI must not already carry a card. */
bool spiFree() {
#if defined(TD_SD_SCK) || TD_STATUS_TFT
    return false;
#else
    return true;
#endif
}
char saved[96] = "";
void reply() {
    static const char* const CHIP[] = { "none", "xpt2046", "cst816", "ft6336", "gt911" };   // fw 2.47: the touch chip found
    const TouchChip tc = touchChip();
    char l[160]; snprintf(l, sizeof l, "TDD1,disp,%s,%s,%s", saved[0] ? saved : "off", oledPresent() ? "on" : "none",
        strstr(saved, "TOUCH") ? CHIP[tc <= TC_GT ? tc : 0] : "-"); sendToPhone(l);
}
bool apply(const char* a) {   // a = "OLED ..." or "TFT ..." (the saved form)
    touchEnd(); oledRemoveAddons(); pins::nScreen = 0;
    long v[10] = {0}; char kind[12] = "", w2[8] = "";
    if (strncmp(a, "OLED ", 5) == 0) {
        unsigned long addr = 0x3C;
        if (sscanf(a + 5, "%ld %ld %lx %7s", &v[0], &v[1], &addr, w2) < 2 || !pinOk(v[0]) || !pinOk(v[1]) || v[0] == v[1]) return false;
        pins::screen[0] = (int8_t)v[0]; pins::screen[1] = (int8_t)v[1]; pins::nScreen = 2;
        return oledAddOled((int)v[0], (int)v[1], (uint8_t)(addr ? addr : 0x3C), strcmp(w2, "sh") == 0);
    }
    if (strncmp(a, "TFT ", 4) == 0) {
        if (!spiFree()) return false;
        int used = 0;
        if (sscanf(a + 4, "%11s %ld %ld %ld %ld %ld %ld %ld %ld%n", kind, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &used) < 9 || !used) return false;
        for (int i = 0; i < 4; i++) if (!pinOk(v[i])) return false;
        if ((v[4] >= 0 && !pinOk(v[4])) || (v[5] >= 0 && !pinOk(v[5]))) return false;
        TouchCfg tch;   // fw 2.47: the screen's touch layer, if it has one
        if (!touchParse(a + 4 + used, tch)) return false;
        if (tch.kind) {
            const int8_t tp[4] = { tch.a, tch.b, tch.c, tch.d };
            for (int i = 0; i < 4; i++) {
                if (tp[i] < 0) continue;
                if (!pinOk(tp[i])) return false;
                for (int j = 0; j < 6; j++) if (tp[i] == v[j]) return false;          // not one of the screen's own pins
                for (int k = 0; k < i; k++) if (tp[i] == tp[k]) return false;
            }
        }
        TftCfg t; t.kind = strcmp(kind, "st7735") == 0 ? 1 : strcmp(kind, "st7789") == 0 ? 2 : strcmp(kind, "ili9341") == 0 ? 3 : 0;
        t.sck = (int8_t)v[0]; t.mosi = (int8_t)v[1]; t.cs = (int8_t)v[2]; t.dc = (int8_t)v[3]; t.rst = (int8_t)v[4]; t.bl = (int8_t)v[5];
        const long pw = v[6], ph = v[7];   // the panel as built (portrait); shown landscape
        t.w = (uint16_t)(pw > ph ? pw : ph); t.h = (uint16_t)(pw > ph ? ph : pw);
        t.madctl = t.kind == 3 ? 0x28 : 0x60;   // landscape (ILI9341: BGR)
        t.invert = t.kind == 2;                 // ST7789 IPS panels are inverted
        if (t.kind == 1 && t.h == 80) { t.xoff = 1; t.yoff = 26; t.madctl = 0xA8; t.invert = true; }   // the common 0.96" 160x80
        if (t.kind == 2 && t.h == 135) { t.xoff = 40; t.yoff = 53; }                                     // 1.14" 240x135
        if (t.kind == 2 && t.h == 170) { t.yoff = 35; }                                                  // 1.9" 320x170
        if (tch.kind == 1) t.miso = tch.a;   // the resistive chip answers on the screen's bus
        pins::nScreen = 0;
        for (int i = 0; i < 6; i++) if (v[i] >= 0) pins::screen[pins::nScreen++] = (int8_t)v[i];
        if (tch.kind) { const int8_t tp[4] = { tch.a, tch.b, tch.c, tch.d }; for (int8_t x : tp) if (x >= 0) pins::screen[pins::nScreen++] = x; }
        if (!oledAddTft(t)) return false;
        if (tch.kind && !touchBegin(tch, 1)) { oledRemoveAddons(); return false; }
        return true;
    }
    return false;
}
void load() {
    Preferences pr; pr.begin("tdd", true); pr.getString("disp", saved, sizeof saved); pr.end();
    if (saved[0] && !apply(saved) && (pins::nScreen = 0) == 0) Serial.println("TDD1,disp,saved screen not found");
}
void command(const char* c) {
    if (strcmp(c, "DISP?") == 0) { reply(); return; }
    if (strcmp(c, "DISP OFF") == 0) {
        oledRemoveAddons(); saved[0] = 0; Preferences pr; pr.begin("tdd", false); pr.remove("disp"); pr.end(); reply(); return; }
    if (strncmp(c, "DISP ", 5) != 0 || strlen(c + 5) >= sizeof saved) { sendToPhone("TDD1,disp,error,form"); return; }
    if (!apply(c + 5)) {
        pins::nScreen = 0;
        sendToPhone(strncmp(c + 5, "TFT", 3) == 0 && !spiFree() ? "TDD1,disp,error,nobus" : "TDD1,disp,error,pins");
        if (saved[0]) apply(saved);   // the one that was there before
        return;
    }
    snprintf(saved, sizeof saved, "%s", c + 5);
    Preferences pr; pr.begin("tdd", false); pr.putString("disp", saved); pr.end();
    oledWake(millis()); reply();
}
}  // namespace disp
/** At most once a second; a panel that stopped answering is looked for again every 30 s. */
OledSaver oledSaver;   // fw 2.10
void oledWake(uint32_t now) { oledSaver.wake(now); }
/** fw 2.79 (owner: "I'm not seeing the shut down"): a message that must be seen now. oledWake only marks the saver
 *  awake; the panel itself was still off (the 1 s hold on the way to 3 s or 5 s turns it off, and it's dark while the
 *  phone is connected), so "Turning off" and "Pairing cleared" were drawn on a dark panel. Panel on, full contrast. */
void oledShowNow() { oledSaver.wake(millis()); if (!oledIsOn()) oledPower(true); oledDim(false); }
void oledOffNow() { oledSaver.off(); }
bool oledBlankNow(uint32_t now) { return oledSaver.blank(now); }
/** fw 2.17: PRG pressed: a blank OLED wakes on the page it was on; a lit one goes to the next page. */
void pressOled(uint32_t now) {
    if (!oledSaver.blank(now)) oledPage = (oledPage + 1) % statusPages(Addons::hasNfc() || Addons::hasIr(), TD_MESH_STORE);   // fw 2.66; fw 2.91 Messages
    oledPageAt = now; oledSaver.wake(now);
}
/** fw 2.47 (owner): an add-on color screen's touch works like the button: a tap is a press (next page, or wake), a
 *  1 s hold turns the screen off or back on. Read every 25 ms. A long hold does nothing (forgetting the phone stays on
 *  the physical button). */
void touchTick(uint32_t now) {
    static PressHold tp; static uint32_t at = 0;
    if (touchChip() == TC_NONE && !strstr(disp::saved, "TOUCH cap")) return;   // a CST816 may be asleep until touched
    if (now - at < 25) return;
    at = now;
    if (scr::active()) {   // 0.0.17b: the glass works like the button: tap, tap x2, hold 1 s, hold 3 s (never forgets)
        static TapKey tk; scr::button(tk.feed(touchDown(), now), false, now); return;
    }
    const BtnDo d = btnGesture(tp.feed(touchDown(), now), false);
    if (d == BtnDo::NEXT_SCREEN || d == BtnDo::SCREEN_OFF) btnDo(d, now);   // never restart or forget from the glass
}
// 0.0.17b (owner, Dec 4 10:19-10:57 AM: the V4 screen redesign, "build that, transfer that menu style to the LilyGO
// T-Embed"): where the one-button screen is (core/oledmenu.h) and what its menu does
namespace scr {
omenu::Nav nav;
bool dirty = true;       // draw now, not on the next second
int lastPage = 0;        // oledPage as this last set it (something else moving it, e.g. a text being typed, is followed)
bool active() { return !TD_HAS_DISPLAY && oledPresent(); }
omenu::Ctx ctxOf(const StatusIn& in) {
    omenu::Ctx c; c.pages = statusPages(in.scan != 0, in.msgs); c.msgs = in.msgs; c.nearN = in.nearN; c.msgN = in.msgN > omenu::MSG_MAX ? omenu::MSG_MAX : in.msgN;
    for (int i = 0; i < c.msgN; i++) c.msgLines[i] = omenu::wrapLines(in.msgText[i], omenu::MSG_PER);
    c.claimed = owner.claimed();
    return c;
}
void key(omenu::Key k, uint32_t now) {
    const StatusIn in = statusInput(now);
    menuDo(nav.key(k, ctxOf(in), now), now);
    oledPageAt = now; oledWake(now); dirty = true;
}
void button(TapKey::Ev e, bool early, uint32_t now) {
    if (e == TapKey::NONE) return;
    if (e == TapKey::FORGET) { if (early) btnDo(BtnDo::FORGET_PHONE, now); return; }   // 5 s in the first minute, as before
    if (oledBlankNow(now)) { oledWake(now); dirty = true; return; }   // owner 10:43 AM: "Tap to wake when off"
    key(e == TapKey::NEXT ? omenu::Key::NEXT : e == TapKey::SELECT ? omenu::Key::SELECT : omenu::Key::BACK, now);
}
void draw(uint32_t now) {
    if (!pairwin::open && nav.scr == omenu::Scr::PAIRING) nav.pairEnded(pairwin::paired, ctxOf(statusInput(now)));   // ended by pairTick
    const StatusIn in = statusInput(now);
    const omenu::Ctx c = ctxOf(in);
    if (oledPage != lastPage && nav.scr == omenu::Scr::PAGES && oledPage >= 0 && oledPage < c.pages) nav.toPage(omenu::Nav::stopOf(oledPage));
    nav.idle(now); nav.clamp(c);
    const int pg = omenu::Nav::pageOf(nav.stop, c);
    oledPage = pg >= 0 ? pg : 0; lastPage = oledPage;
    using omenu::Scr;
    switch (nav.scr) {
        case Scr::CONTROLS: uiControlsToast(); break;
        case Scr::NOPHONE: uiNoPhone(nav.sel); break;
        case Scr::MENU: uiMenu(nav.sel, campOn, ltx::fleetPosOn()); break;
        case Scr::FORGET_ASK: uiForgetAsk(); break;   // 0.0.31b
        case Scr::SOS_ASK: uiSosAsk(); break;
        case Scr::PAIRING: uiPairing(pairwin::secsLeft(now), pairwin::code, devId); break;
        case Scr::NEAR_LIST: uiNearList(in, nav.sel); break;
        case Scr::NEAR_DETAIL: uiNearDetail(in, nav.item); break;
        case Scr::MSG_LIST: uiMsgList(in, nav.sel); break;
        case Scr::MSG_OPEN: uiMsgOpen(in, nav.item, nav.skip); break;
        default:
            if (nav.stop == omenu::Nav::menuStop(c)) uiMenuStop(in, nav.sel, campOn, ltx::fleetPosOn(), c.claimed);
            else if (nav.stop == omenu::Nav::powerStop(c)) uiPowerPage(in, nav.sel);
            else uiStatus(in, pg);
            break;
    }
    oledPush();
}
}  // namespace scr
void oledTick(uint32_t now) {
    static uint32_t at = 0, retryAt = 0;
    if (!oledPresent()) {
        if (now - retryAt >= 30000) { retryAt = now; oledRetry(); }
        if (!oledPresent()) return;
    }
    if (sos != Sos::IDLE) oledSaver.wake(now);   // fw 2.10: the screen saver never hides an SOS
    if (oledSaver.blank(now)) { oledPower(false); return; }
    if (!oledIsOn()) { oledPower(true); at = 0; }
    {   // fw 2.48: dim after 45 s, full again on a wake (re-init or power-on sets the normal contrast)
        static bool dimNow = false; const bool d = oledSaver.dim(now) && sos == Sos::IDLE;
        if (d != dimNow || at == 0) { oledDim(d); dimNow = d; }
    }
    // fw 2.7 (Gemini row 9): the SOS question and state take over the OLED, drawn as soon as they change
    static Sos lastSos = Sos::IDLE; static char lastStat[40] = "";
    const bool sosChanged = sos != lastSos || (sos != Sos::IDLE && strcmp(lastStat, sosStatus) != 0);
    if (sosChanged) { lastSos = sos; snprintf(lastStat, sizeof lastStat, "%s", sosStatus); at = 0; }
    if (scr::dirty) { scr::dirty = false; at = 0; }   // 0.0.17b: a key draws at once
    if (at && now - at < 1000) return;
    at = now;
    if (sos != Sos::IDLE) {
        uiSos(sos == Sos::ASK_SEND ? UiSos::ASK_SEND : sos == Sos::ASK_CANCEL ? UiSos::ASK_CANCEL : UiSos::ACTIVE, sosStatus);   // fw 2.55
        oledPush();
        return;
    }
    if (scr::active()) scr::draw(now);   // 0.0.17b: the strip, the menu and its screens
    else {
    if (oledPage && now - oledPageAt > 120000) oledPage = 0;   // fw 2.17: back to the summary after 2 min
    StatusIn in = statusInput(now);
    uiStatus(in, oledPage); oledPush();   // fw 2.55 (owner: "more presentable"): the designed pages
    }
#if TD_MESH_STORE
    if (statusKind(oledPage, true) == 5 && meshUi.unread) { meshUi.unread = 0; for (int i = 0; i < meshUi.nMsgs; i++) const_cast<MeshUi::Msg*>(meshUi.msgAt(i))->seen = true; }   // fw 2.91: read
#endif
}
#endif
#if !TD_HAS_OLED
namespace disp {   // fw 2.45: boards with a main screen take no add-on status screen
void command(const char*) { sendToPhone("TDD1,disp,builtin"); }
void load() {}
}
#endif
// fw 2.47 (owner: "for chips that have additional push buttons attached ... have the reset, screen on/off"; chose screen +
// pages and forget phone / restart, on add-on buttons on any board and the boards' own extra buttons): up to 4 add-on
// buttons, each from a free pin to ground, with a job (see KeyJob): KEYS <pin>:<page|screen|reset> ... / KEYS OFF /
// KEYS?; the detector answers TDD1,keys,<saved or off>,<built-in extras> or TDD1,keys,error,<why>. Owner's phone only.
// The boards' own: the T-Embed's knob turns the pages (its press stays the button) and its side key turns the screen
// off or on; the T-Deck Plus trackball wakes the screen (its press stays the button).
#if TD_MESH_STORE && defined(TD_KB_TCA8418)
namespace pcomp {
char quick[MeshUi::QR][MeshUi::QR_LEN]; bool quickLoaded = false;
void loadQuick() {
    if (quickLoaded) return;
    quickLoaded = true;
    Preferences pr; pr.begin("tdd", true);
    for (int i = 0; i < MeshUi::QR; i++) { char k[6]; snprintf(k, sizeof k, "qr%d", i); char v[MeshUi::QR_LEN] = ""; pr.getString(k, v, sizeof v);
        snprintf(quick[i], MeshUi::QR_LEN, "%s", v[0] ? v : MeshUi::QUICK[i]); }
    pr.end();
}
MeshUi::Conv convNow() { bool set[8]; for (int i = 0; i < 8; i++) set[i] = ltx::chanSet(i); MeshUi::Conv c[12]; const int n = meshUi.convs(c, 12, set);
    return n ? c[convI % n] : MeshUi::Conv(); }
const char* label(char* b, size_t n) {
    const MeshUi::Conv c = convNow();
    if (c.ch == MeshUi::DM) { char nm[28]; meshUi.nameOf(c.peer, nm, sizeof nm); snprintf(b, n, "@%s", nm); } else snprintf(b, n, "#%s", ltx::chanLabel(c.ch));
    return b;
}
void say(const char* s) { snprintf(note, sizeof note, "%s", s); noteAt = millis(); }
void show(uint32_t now) { oledPage = statusMsgPage(Addons::hasNfc() || Addons::hasIr()); oledPageAt = now; oledWake(now); }
void stop() { on = false; draft[0] = 0; qr = -1; }
void send() {
    if (!draft[0]) return;
    const char* why = ltx::screenText(convNow(), draft, 0, false, 0, 0);
    if (why) { say(why); return; }
    stop();
}
/** A key from the keyboard: typing opens the Messages page with a draft; Enter sends; Sym+Enter picks the next
 *  conversation (each channel that's set, then people with direct messages); Sym+Backspace cancels. */
void key(uint8_t k, uint32_t now) {
    if (!k) return;
    at = now; show(now);
    if (!on) { if (k == PagerKb::K_ESC || k == PagerKb::K_BACK) return; on = true; draft[0] = 0; loadQuick(); }
    const size_t n = strlen(draft);
    if (k == PagerKb::K_ENTER) send();
    else if (k == PagerKb::K_ESC) stop();
    else if (k == PagerKb::K_TAB) convI++;
    else if (k == PagerKb::K_BACK) { if (n) draft[n - 1] = 0; else stop(); }
    else if (k >= 32 && k < 127 && n + 1 < sizeof draft) { draft[n] = (char)k; draft[n + 1] = 0; qr = -1; }
}
/** The scroll wheel while typing with an empty draft (or one picked from the list): the quick replies, one per step. */
bool knob(int turn, uint32_t now) {
    if (!on || (draft[0] && qr < 0)) return false;
    loadQuick(); qr = ((qr < 0 ? (turn > 0 ? -1 : 0) : qr) + (turn > 0 ? 1 : -1) + MeshUi::QR) % MeshUi::QR;
    snprintf(draft, sizeof draft, "%s", quick[qr]); at = now; show(now);
    return true;
}
#if !defined(TD_HOST)
bool reg(uint8_t r, uint8_t v) { Wire.beginTransmission(PagerKb::ADDR); Wire.write(r); Wire.write(v); return Wire.endTransmission() == 0; }
int rd(uint8_t r) { Wire.beginTransmission(PagerKb::ADDR); Wire.write(r); if (Wire.endTransmission(false) != 0) return -1;
    if (Wire.requestFrom((int)PagerKb::ADDR, 1) != 1) return -1; return Wire.read(); }
#else
bool reg(uint8_t, uint8_t) { return false; }
int rd(uint8_t) { return -1; }
#endif
bool kbOk = false; uint8_t mods = 0;
/** The TCA8418: rows R0-R3 and columns C0-C9 in the key matrix, key events into its list (no interrupt line used). */
void begin() {
    Wire.begin(TD_XL9555_SDA, TD_XL9555_SCL);
    kbOk = reg(0x1D, 0x0F) && reg(0x1E, 0xFF) && reg(0x1F, 0x03) && reg(0x01, 0x01);
    for (int i = 0; i < 10 && rd(0x04) > 0; i++) {}   // drop anything queued at start
    reg(0x02, 0x1F);
}
void tick(uint32_t now) {
    static uint32_t pollAt = 0;
    if (on && now - at > 120000) stop();   // forgotten for 2 min: the draft goes
    if (!kbOk || now - pollAt < 30) return;
    pollAt = now;
    const int cnt = rd(0x03); if (cnt <= 0) return;
    for (int i = 0; i < (cnt & 0x0F); i++) {
        const int e = rd(0x04); if (e <= 0) break;
        if (e & 0x80) key(PagerKb::press((uint8_t)(e & 0x7F), mods), now);   // presses only
    }
    reg(0x02, 0x01);   // the key event flag
}
}  // namespace pcomp
#endif
namespace keys {
struct Key { int8_t pin = -1; KeyJob job = KeyJob::NONE; PressHold ph; };
Key k[4]; int n = 0; char saved[64] = "";
const char* extras() {
#if defined(TD_KNOB_A)
    return "knob";
#elif defined(TD_TBALL_UP)
    return "trackball";
#else
    return "none";
#endif
}
void reply() { char l[112]; snprintf(l, sizeof l, "TDD1,keys,%s,%s", saved[0] ? saved : "off", extras()); sendToPhone(l); }

// fw 2.52 (owner: "i want the firmware to automatically select a function for unprogrammed buttons"): a button wired
// from a free pin to ground is learned by itself. Every free pin (not the board's, the add-on screen's or a learned
// button's; not a boot-strapping, USB, LED or radio front-end pin) is watched with its pull-up on. A clean press
// (40 ms to 2 s) followed by 5 s with the pin left alone makes it a button, with the first job not taken yet: next
// page, then screen on/off, then hold to restart. A pin that keeps changing on its own (a signal, not a button), or
// reads low from the start, is passed over. Learned buttons are saved like KEYS and announced as
// TDD1,keys,learned,<pin>:<job>. ESP32-S3 boards only (GPIO 1-21, 38-48).
#if CONFIG_IDF_TARGET_ESP32S3
bool learnable(int p) {
    if (p < 1 || (p > 21 && p < 38) || p > 48) return false;
#if TD_LORA_ADDON
    if (loraAddonPin(p)) return false;   // fw 2.92: the LoRa add-on's wires are never watched as buttons
#endif
    if (p == 3 || p == 45 || p == 46 || p == 48) return false;   // boot straps; 48: the RGB LED on many S3 boards
#if !defined(ARDUINO_USB_CDC_ON_BOOT) || !ARDUINO_USB_CDC_ON_BOOT
    if (p == 43 || p == 44) return false;   // Serial is the UART here
#endif
    const int no[] = { TD_LED_R, TD_LED_G, TD_LED_B,
#ifdef TD_LORA_PA_POWER
        TD_LORA_PA_POWER,
#endif
#ifdef TD_LORA_PA_EN
        TD_LORA_PA_EN,   // fw 2.66 (builds chat: the T-Beam 1W build failed): optional on its own, like PA_MODE
#endif
#ifdef TD_LORA_PA_MODE
        TD_LORA_PA_MODE,
#endif
#ifdef TD_LORA_PA_CTX
        TD_LORA_PA_CTX,
#endif
#ifdef TD_OLED_RST
        TD_OLED_RST,
#endif
        -1 };
    for (int q : no) if (q >= 0 && q == p) return false;
    return pins::usable(p, 1);
}
struct Watch { uint8_t phase = 0, presses = 0; bool bad = false; uint32_t at = 0; };
Watch w[49]; uint32_t learnFrom = 0;
void learnBegin() {
#ifdef TD_NO_KEY_LEARN
    learnFrom = 0; return;   // 0.0.43b: this board's own knob and keys are its buttons
#endif
    for (int p = 0; p < 49; p++) { w[p] = Watch(); if (learnable(p)) pinMode(p, INPUT_PULLUP); }
    learnFrom = millis() + 300;   // the pull-ups settle; a pin still low then is something else
}
KeyJob nextJob() {
    // fw 2.53 (Detector Gemini 44): only page and screen are given on their own; a restart / forget-phone button (a pin
    // stuck low later would restart the detector) is set on purpose with KEYS
    const KeyJob order[] = { KeyJob::PAGE, KeyJob::SCREEN };
    for (KeyJob j : order) { bool taken = false; for (int i = 0; i < n; i++) if (k[i].job == j) taken = true; if (!taken) return j; }
    return KeyJob::NONE;
}
const char* jobWord(KeyJob j) { return j == KeyJob::PAGE ? "page" : j == KeyJob::SCREEN ? "screen" : "reset"; }
void learn(int p, uint32_t now) {
    const KeyJob j = nextJob(); if (j == KeyJob::NONE || n >= 4) return;
    k[n].pin = (int8_t)p; k[n].job = j; k[n].ph = PressHold(); pins::keys[n] = (int8_t)p; n++; pins::nKeys = n;
    char add[12]; snprintf(add, sizeof add, "%s%d:%s", saved[0] ? " " : "", p, jobWord(j));
    if (strlen(saved) + strlen(add) < sizeof saved) strcat(saved, add);
    Preferences pr; pr.begin("tdd", false); pr.putString("keys", saved); pr.end();
    char l[48]; snprintf(l, sizeof l, "TDD1,keys,learned,%d:%s", p, jobWord(j)); Serial.println(l); sendToPhone(l);
    heardNew(); (void)now;
}
void learnTick(uint32_t now) {
    if (!learnFrom || (int32_t)(now - learnFrom) < 0 || nextJob() == KeyJob::NONE) return;
    for (int p = 0; p < 49; p++) {
        Watch& x = w[p];
        if (x.bad || !learnable(p) || pins::in(pins::keys, pins::nKeys, p)) continue;   // a learned button is a button now
        const bool low = digitalRead(p) == LOW;
        if (x.phase == 0 && x.at == 0) { x.at = now; if (low) { x.bad = true; continue; } }   // low from the start: not a button
        switch (x.phase) {
            case 0: if (low) { x.phase = 1; x.at = now; } break;
            case 1: if (!low) { const uint32_t d = now - x.at;
                        if (d >= 40 && d <= 2000) { x.phase = 2; x.at = now; x.presses++; } else { x.phase = 0; x.presses = 0; } }
                    break;
            case 2: if (low) { if (x.presses >= 4) { x.bad = true; break; } x.phase = 1; x.at = now; }   // keeps changing: a signal
                    else if (now - x.at >= 5000) { x.phase = 0; x.presses = 0; learn(p, now); }
                    break;
        }
    }
}
#else
void learnBegin() {}
void learnTick(uint32_t) {}
#endif
void clear() { for (int i = 0; i < n; i++) if (k[i].pin >= 0) pinMode(k[i].pin, INPUT); n = 0; pins::nKeys = 0; }
bool apply(const char* a) {   // "<pin>:<job> ..."
    clear();
    Key nk[4]; int m = 0;
    const char* p = a;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (m == 4) return false;
        char job[8] = ""; long pin = -1; int used = 0;
        if (sscanf(p, "%ld:%7[a-z]%n", &pin, job, &used) < 2 || !used) return false;
        const KeyJob j = keyJobOf(job);
        if (j == KeyJob::NONE || !pins::usable(pin, 1)) return false;
        for (int i = 0; i < m; i++) if (nk[i].pin == pin) return false;
        nk[m].pin = (int8_t)pin; nk[m].job = j; m++;
        p += used;
    }
    for (int i = 0; i < m; i++) { k[i] = nk[i]; pinMode(k[i].pin, INPUT_PULLUP); pins::keys[i] = k[i].pin; }
    n = m; pins::nKeys = m;
    return true;
}
void load() {
    Preferences pr; pr.begin("tdd", true); pr.getString("keys", saved, sizeof saved); pr.end();
    // 0.0.43b: saved buttons on a pin that's now off limits (the T-Embed's GPIO 17) are dropped for good, not just this boot
    if (saved[0] && !apply(saved)) { clear(); saved[0] = 0; { Preferences pr; pr.begin("tdd", false); pr.remove("keys"); pr.end(); }
        Serial.println("TDD1,keys,saved buttons not usable: cleared"); }
    learnBegin();   // fw 2.52
#if defined(TD_KNOB_A)
    pinMode(TD_KNOB_A, INPUT_PULLUP); pinMode(TD_KNOB_B, INPUT_PULLUP);
#endif
#if defined(TD_SIDE_KEY)
    pinMode(TD_SIDE_KEY, INPUT_PULLUP);
#endif
#if defined(TD_TBALL_UP)
    pinMode(TD_TBALL_UP, INPUT_PULLUP); pinMode(TD_TBALL_DOWN, INPUT_PULLUP); pinMode(TD_TBALL_LEFT, INPUT_PULLUP); pinMode(TD_TBALL_RIGHT, INPUT_PULLUP);
#endif
}
void command(const char* c) {
    if (strcmp(c, "KEYS?") == 0) { reply(); return; }
    if (strcmp(c, "KEYS OFF") == 0) { clear(); saved[0] = 0; Preferences pr; pr.begin("tdd", false); pr.remove("keys"); pr.end(); learnBegin(); reply(); return; }
    if (strncmp(c, "KEYS ", 5) != 0 || strlen(c + 5) >= sizeof saved) { sendToPhone("TDD1,keys,error,form"); return; }
    if (!apply(c + 5)) { clear(); sendToPhone("TDD1,keys,error,pins"); if (saved[0] && !apply(saved)) clear(); return; }
    snprintf(saved, sizeof saved, "%s", c + 5);
    Preferences pr; pr.begin("tdd", false); pr.putString("keys", saved); pr.end();
    reply();
}
void tick(uint32_t now) {
    static uint32_t at = 0;
#if defined(TD_KNOB_A)
    static Knob knob;   // read every pass of the loop: a quick turn is a few ms per step
    const int turn = knob.feed(digitalRead(TD_KNOB_A) == HIGH, digitalRead(TD_KNOB_B) == HIGH);
#if TD_MESH_STORE && defined(TD_KB_TCA8418)
    if (turn && pcomp::knob(turn, now)) {}   // fw 2.91: while typing, the wheel picks a quick reply
    else
#endif
    if (turn) btnDo(turn > 0 ? BtnDo::NEXT_SCREEN : BtnDo::PREV_SCREEN, now);
#endif
    if (now - at < 10) return;
    at = now;
    const bool early = earlyOn(now);
    for (int i = 0; i < n; i++) btnDo(keyGesture(k[i].job, k[i].ph.feed(digitalRead(k[i].pin) == LOW, now), early), now);
    learnTick(now);   // fw 2.52
#if defined(TD_SIDE_KEY)
    static PressHold side;
    if (side.feed(digitalRead(TD_SIDE_KEY) == LOW, now) == PressHold::PRESS) {
#if TD_MESH_STORE && defined(TD_KB_TCA8418)
        if (pcomp::on) pcomp::send(); else   // fw 2.91: pressing the wheel sends the draft
#endif
        btnDo(BtnDo::SCREEN_OFF, now);
    }
#if TD_MESH_STORE && defined(TD_KB_TCA8418)
    pcomp::tick(now);
#endif
#endif
#if defined(TD_TBALL_UP)
    static uint8_t last = 0xFF;   // the trackball pulses its pins as it rolls
    const uint8_t cur = (uint8_t)(digitalRead(TD_TBALL_UP) | digitalRead(TD_TBALL_DOWN) << 1 | digitalRead(TD_TBALL_LEFT) << 2 | digitalRead(TD_TBALL_RIGHT) << 3);
    if (last != 0xFF && cur != last) {
        static uint32_t navAt = 0;
        if (screenOff) setScreen(false);
#if TD_MESH_UI
        else if (page == Page::MESH && now - navAt >= 120) {   // fw 2.49: roll up/down to scroll, left/right for the views
            navAt = now; const uint8_t ch = cur ^ last;
            meshpg::nav(ch & 1 ? -1 : ch & 2 ? 1 : ch & 4 ? -2 : 2);
        }
#endif
    }
    last = cur;
#endif
}
}  // namespace keys

void flash(uint8_t k) {
    if (k == (uint8_t)Det::Kind::VEHICLE) return;   // fw 2.8: vehicles are logged quietly (the app decides "following")
    const bool tracker = Det::isTracker((Det::Kind)k) && LED_B >= 0;   // fw 2.6: one-LED boards light it for everything
    pinW(LED_R, tracker ? TD_LED_OFF : TD_LED_ON);   // red for cameras and gear, blue for trackers and drones
    pinW(LED_B, tracker ? TD_LED_ON : TD_LED_OFF);
}
uint32_t ledOffAt = 0;
/** fw 1.0: an event with no single device (a flood, jamming, an arrival): its line to USB, the phone (or microSD),
 *  a Recent row, its group's count and the light. */
void event(Det::Kind k, const char* line, const char* tag, const char* detail) {
    Serial.println(line); sendToPhone(line); if (!linesReachPhone()) logToSd(line); histAdd(line);
    pushRecent((uint8_t)k, tag, detail, 0); counts[(int)k]++;
    heardNew();   // fw 2.27: an alert wakes a screen that went off for quiet
    if (over == Over::NONE || over == Over::DETAIL) redraw = true;
    if (ledFlash) { flash((uint8_t)k); ledOffAt = millis() + 300; }
}

}  // namespace

// fw 2.35 (owner: texting through the detector; "only send when a message has been typed and Send pressed from the
// app"): LTX <to 8 hex> <text> sends a text on Meshtastic LongFast, with the detector's name tag (node info) first, as
// the owner picked ("name tag on each Send"); LHELLO sends the name tag alone ("Say hello"); LNAME <long>|<short>
// sets it (saved). Texts heard on LongFast go to the phone as TDD1,ltext,<from>,<to>,<id>,<rssi>,<text> (or into the
// catch-up log), and name tags as TDD1,lnode,<from>,<long>|<short>,<public key hex or ->. Only from the paired phone
// (command() runs for the proven owner only). The radio sends nothing on its own.
// fw 2.42 (owner chose: a private channel with a key, positions and names on it, a GPS pin in a text; Meshtastic-
// compatible): LCHAN <name>|<key hex> sets the private channel (the same name and key as a secondary channel on the
// owner's Meshtastic radios; it shares LongFast's frequency), LCHAN - removes it, LCHAN? asks; saved. LTXC <0|1> <to>
// <text> sends on the public (0) or private (1) channel; LPIN <0|1> <to> <lat> <lon> [alt] sends a Position with it.
// Heard on the private channel: TDD1,ltextp,... (same fields as ltext); any position heard: TDD1,lpos,<from>,<0|1>,
// <lat>,<lon>. Still only from the paired phone, only when its user presses Send.
namespace ltx {
uint32_t node = 0; uint32_t nextId = 0;
char longName[40] = "", shortName[5] = "";
#if TD_HAS_LORA_RX
// fw 2.81 (owner picked "up to 8 channels"): Meshtastic's channel list. 0 is the primary (empty name and key 1: the
// preset's public channel, e.g. LongFast), 1-7 secondary; each a name and key as set on the owner's Meshtastic radios.
constexpr int NCH = 8;
Lora::MeshKey ch[NCH]; char chName[NCH][12] = {""}; uint8_t chPsk[NCH][32]; uint8_t chPskN[NCH] = {0};
// fw 2.81 (owner picked "region and preset"): where the radio listens and sends; receipts opt-in; the hour's airtime
char regCode[8] = "US", preCode[16] = "LONG_FAST"; bool acksOn = false;
MeshRadio::Airtime air;
const MeshRadio::Region& region() { const MeshRadio::Region* r = MeshRadio::region(regCode); return r ? *r : MeshRadio::REGIONS[0]; }
const MeshRadio::Preset& preset() { const MeshRadio::Preset* p = MeshRadio::preset(preCode); return p ? *p : MeshRadio::PRESETS[0]; }
// fw 2.81 (owner picked the node list): every radio heard, for the app (sent at most every 30 s per radio)
struct Node { uint32_t id; uint32_t at, sentAt; int16_t rssi; int8_t snr, hops; uint8_t ch; };
TD_PSRAM Node nodes[80]; int nodeN = 0;
// fw 2.82 (owner: "an option to turn the mesh node on ... for full functionality, warning that it can give location
// info"; picked all four): one switch, off by default. When on, each part it allows transmits by itself:
// relay others' messages, announce (name and key every 3 h) and answer name / traceroute requests, position every
// [posMin] min (exact or about 1 mile), battery every 30 min. Off: the radio still sends only on a user action.
bool fullOn = false, relayOn = true, announceOn = true, telOn = false, posApprox = true; uint16_t posMin = 0;
// fw 2.89 (owner picked privacy switches): neighbor info, holding messages, and holding only private-channel texts
bool nbrOn = true, sfOn = true, sfPriv = true;
bool locShareOn = true;   // fw 2.90: the app's "Share my location" switch (LOCSHARE), shown on the screen's location sheet
uint32_t announceAt = 0, posAt = 0, telAt = 0, relayed = 0;
struct Seen { uint32_t from, id; };
Seen seen[64]; int seenAt = 0;
struct Pend { uint8_t f[256]; uint8_t n; uint32_t from, id, due; bool live; };
Pend pend[3];
// fw 2.43 (owner chose direct messages, Meshtastic-compatible): the detector's own X25519 key pair (made once, kept in
// NVS), its public half in every name tag; the public keys heard in others' name tags, to open their direct messages
uint8_t xpriv[32], xpub[32]; bool hasX = false;
struct PeerKey { uint32_t node; uint8_t pub[32]; };
PeerKey peers[24]; int peerNext = 0;
void rememberKey(uint32_t n, const uint8_t pub[32]) {
    for (auto& p : peers) if (p.node == n) { memcpy(p.pub, pub, 32); return; }
    peers[peerNext].node = n; memcpy(peers[peerNext].pub, pub, 32); peerNext = (peerNext + 1) % 24;
}
const uint8_t* keyOf(uint32_t n) { for (auto& p : peers) if (p.node == n && n) return p.pub; return nullptr; }
/** A channel's key; nullptr when that slot is empty (slot 0 is always set). */
const Lora::MeshKey* chanKey(int i) { return i >= 0 && i < NCH && ch[i].len ? &ch[i] : nullptr; }
const Lora::MeshKey* privKey() { return chanKey(1); }   // fw 2.42's private channel is channel 1
/** Builds slot [i]'s key from its saved name and key (slot 0 empty: the preset's public channel). */
void makeKey(int i) {
    ch[i] = Lora::MeshKey();
    if (i == 0 && (!chName[0][0] || !chPskN[0])) { Lora::meshDefaultKey(chName[0][0] ? chName[0] : preset().name, ch[0]); return; }
    if (chName[i][0] && chPskN[i]) Lora::meshKey(chName[i], chPsk[i], chPskN[i], ch[i]);
}
void chanLine() { char l[48]; if (ch[1].len) snprintf(l, sizeof l, "TDD1,lchan,%s,%02x,%d", chName[1], ch[1].hash, ch[1].len * 8); else snprintf(l, sizeof l, "TDD1,lchan,-"); sendToPhone(l); }
/** fw 2.81: TDD1,lch,<i>,<name or ->,<hash>,<bits> for each slot, then TDD1,lch,end. Keys never leave the detector. */
void chanList() {
    for (int i = 0; i < NCH; i++) { char l[64];
        if (ch[i].len) snprintf(l, sizeof l, "TDD1,lch,%d,%s,%02x,%d", i, i == 0 && !chName[0][0] ? preset().name : chName[i], ch[i].hash, ch[i].len * 8);
        else snprintf(l, sizeof l, "TDD1,lch,%d,-", i);
        sendToPhone(l); }
    sendToPhone("TDD1,lch,end");
}
/** fw 2.81: tunes the radio for the region and preset (frequency from the primary channel's name, power within the
 *  region's limit) and tells the phone: TDD1,lradio,<region>,<preset>,<Hz>,<duty %>,<dBm>,<acks 0|1>. */
#ifndef TD_LORA_TX_DBM
#define TD_LORA_TX_DBM 20   // the SX1262's own output (as in v4/lorarx.cpp)
#endif
#ifndef TD_LORA_PA_GAIN   // an external power amplifier's gain, counted generously so the region's limit is never passed
#if defined(TD_FAN_PIN)
#define TD_LORA_PA_GAIN 20   // T-Beam 1W
#elif defined(TD_LORA_PA_MODE) || defined(TD_LORA_PA_CTX)
#define TD_LORA_PA_GAIN 10   // Heltec V4 (GC1109), KCT8103L front ends
#else
#define TD_LORA_PA_GAIN 0
#endif
#endif
void radioLine() {
    char l[96]; snprintf(l, sizeof l, "TDD1,lradio,%s,%s,%lu,%d,%d,%d", regCode, preCode, (unsigned long)LoraRx::meshHz(), region().dutyPct,
        MeshRadio::chipDbm(region(), TD_LORA_TX_DBM, TD_LORA_PA_GAIN) + TD_LORA_PA_GAIN, acksOn ? 1 : 0);
    sendToPhone(l);
}
void applyRadio() {
    makeKey(0);
    const MeshRadio::Region& r = region(); const MeshRadio::Preset& p = preset();
    uint32_t hz = MeshRadio::freqHz(r, p, chName[0][0] ? chName[0] : p.name);
    if (!hz) { snprintf(preCode, sizeof preCode, "LONG_FAST"); makeKey(0); hz = MeshRadio::freqHz(r, preset(), chName[0][0] ? chName[0] : preset().name); }   // the preset's width doesn't fit: LongFast, as Meshtastic does
    uint8_t f1, f2; MeshRadio::imageCal(r, f1, f2);
    const MeshRadio::Preset& q = preset();
    LoraRx::configure(hz, q.sf, q.bwKHz, q.cr, MeshRadio::ldro(q), MeshRadio::usBand(r), (int8_t)MeshRadio::chipDbm(r, TD_LORA_TX_DBM, TD_LORA_PA_GAIN), f1, f2);
}
#endif
#if TD_HAS_LORA_RX
namespace flora { void load(); }   // fw 2.94 (below)
namespace gw { void load(); }      // fw 2.95 (below)
void floraRekey();
#endif
void load() {
    Preferences pr; pr.begin("tdd", true);
    pr.getString("lname", longName, sizeof longName); pr.getString("sname", shortName, sizeof shortName);
#if TD_HAS_LORA_RX
    for (int i = 0; i < NCH; i++) {   // fw 2.81: c<i>n name, c<i>k key
        char kn[4], kk[4]; snprintf(kn, sizeof kn, "c%dn", i); snprintf(kk, sizeof kk, "c%dk", i);
        pr.getString(kn, chName[i], sizeof chName[i]);
        const size_t n = pr.getBytesLength(kk); if ((n == 1 || n == 16 || n == 32) && pr.getBytes(kk, chPsk[i], n) == n) chPskN[i] = (uint8_t)n;
    }
    if (!chPskN[1]) {   // fw 2.42's single private channel becomes channel 1
        const size_t kn = pr.getBytesLength("lpsk"); pr.getString("lchan", chName[1], sizeof chName[1]);
        if ((kn == 1 || kn == 16 || kn == 32) && pr.getBytes("lpsk", chPsk[1], kn) == kn) chPskN[1] = (uint8_t)kn; else chName[1][0] = 0;
    }
    pr.getString("lreg", regCode, sizeof regCode); pr.getString("lpre", preCode, sizeof preCode); acksOn = pr.getBool("lacks", false);
    if (!MeshRadio::region(regCode)) snprintf(regCode, sizeof regCode, "US");
    if (!MeshRadio::preset(preCode)) snprintf(preCode, sizeof preCode, "LONG_FAST");
    for (int i = 1; i < NCH; i++) makeKey(i);
    fullOn = pr.getBool("lfull", false); relayOn = pr.getBool("lrel", true); announceOn = pr.getBool("lann", true);   // fw 2.82
    telOn = pr.getBool("ltel", false); posApprox = pr.getBool("lpapx", true); posMin = pr.getUShort("lpmin", 0);
    nbrOn = pr.getBool("lnbr", true); sfOn = pr.getBool("lsf", true); sfPriv = pr.getBool("lsfp", true);   // fw 2.89
    locShareOn = pr.getBool("lshr", true);   // fw 2.90
    LoraRx::focus((uint8_t)pr.getUChar("lfocus", 1));
    hasX = pr.getBytes("xpriv", xpriv, 32) == 32;
#endif
    pr.end();
    // fw 2.87 (owner: "Dashtastic **** will be the mesh node and Detector **** the Dash Detector's name"): the built-in
    // Meshtastic node is "Dashtastic 1381" by default (was "Dash Detector TD-1381"); a name you set yourself stays
    { char old[40]; snprintf(old, sizeof old, "Dash Detector %s", devId); if (strcmp(longName, old) == 0) longName[0] = 0;
      snprintf(old, sizeof old, "Dashtastic %s", devId + 3); if (strcmp(longName, old) == 0) longName[0] = 0; }   // fw 3.03: the old default too
    // fw 3.03 (owner picked "Dash Detector ####": no play on the Meshtastic(R) mark)
    if (!longName[0]) snprintf(longName, sizeof longName, "Dash Detector %s", devId + 3);
    if (!shortName[0]) snprintf(shortName, sizeof shortName, "%.4s", devId + 3);
    const uint8_t* a = NimBLEDevice::getAddress().getVal();
    node = (uint32_t)a[3] << 24 | (uint32_t)a[2] << 16 | (uint32_t)a[1] << 8 | a[0];
    if (node == 0 || node == 0xFFFFFFFF) node = 0x7D000001;
    nextId = (uint32_t)esp_random() | 1;
#if TD_HAS_LORA_RX
    if (!hasX) {   // fw 2.43: first start: a key pair from the hardware random source
        esp_fill_random(xpriv, 32); Pki::clampPrivate(xpriv); hasX = true;
        Preferences pw; pw.begin("tdd", false); pw.putBytes("xpriv", xpriv, 32); pw.end();
    }
    Pki::publicKey(xpub, xpriv);
    makeKey(0);
    flora::load(); floraRekey();   // fw 2.94 (after ownerLoad: the fleet key)
    gw::load();   // fw 2.95
#endif
}
void reply(uint32_t id, const char* how) { char l[48]; snprintf(l, sizeof l, "TDD1,ltx,%08lx,%s", (unsigned long)id, how); sendToPhone(l); }
#if TD_HAS_LORA_RX
// fw 2.44 (Detector Gemini 32): frames wait in a small queue and go out one every 2.1 s from loop(), so a send never
// blocks loop() (scans, Wi-Fi, auth deadlines keep running). Each queued frame says what to tell the phone once it's out.
struct Out { uint8_t f[256]; uint8_t n; uint32_t id; const char* how; uint32_t since; };
TD_PSRAM Out outq[8]; int outN = 0; uint32_t outNext = 0;   // fw 2.46 (Detector Gemini 33): 8, so pin + tag + text twice in a row fit
bool queue(const uint8_t* f, size_t n, uint32_t id, const char* how) {
    if (!n || n > 255) return false;
    if (outN >= 8) { if (how) reply(id, "busy"); return false; }
    Out& o = outq[outN++]; memcpy(o.f, f, n); o.n = (uint8_t)n; o.id = id; o.how = how; o.since = millis(); return true;
}
void pump() {
    if (!outN || (int32_t)(millis() - outNext) < 0) return;
    Out& o = outq[0];
    // fw 2.81 (owner picked "region and preset"): the region's airtime limit (EU 868: 10% an hour) refuses a send
    const uint32_t ms = MeshRadio::airtimeMs(preset(), o.n); uint32_t wait = 0;
    if (!air.allows(millis(), ms, region().dutyPct, &wait)) {
        if (o.how) { char w[24]; snprintf(w, sizeof w, "airtime,%lu", (unsigned long)wait); reply(o.id, w); }
        for (int i = 1; i < outN; i++) outq[i - 1] = outq[i];
        outN--; return;
    }
    const bool ok = LoraRx::send(o.f, o.n);
    if (ok) air.add(millis(), ms);
    // 0.0.14b (Gemini Feature Suggestions 229): someone on the air (listen-before-talk): back off 250-750 ms
    if (!ok && LoraRx::airBusy() && millis() - o.since < 10000) { outNext = millis() + 250 + esp_random() % 500; return; }
    if (!ok && millis() - o.since < 10000) { outNext = millis() + 300; return; }   // radio busy: try again shortly, up to 10 s
    if (o.how) reply(o.id, ok ? o.how : "busy");
    for (int i = 1; i < outN; i++) outq[i - 1] = outq[i];
    // 0.0.14b (Gemini 229): 2.1-2.5 s, a random part so detectors that woke together drift apart
    outN--; outNext = millis() + 2100 + esp_random() % 400;
}
bool tag(const Lora::MeshKey* k = nullptr, const char* how = nullptr);
#if TD_MESH_STORE
/** fw 2.49: sent from the board's own Mesh tab (the owner typed it and pressed Send): to everyone, on the public or the
 *  private channel; the name tag goes first, as from the app. */
bool locShare() { return locShareOn; }
const char* chanLabel(int i) { if (i <= 0 || i >= NCH) return chName[0][0] ? chName[0] : preset().name; return chName[i][0] ? chName[i] : "(not set)"; }
bool chanSet(int i) { return i == 0 || (i > 0 && i < NCH && chName[i][0] && chPskN[i]); }
const uint8_t* keyOf(uint32_t n);
bool keyKnown(uint32_t who) { return keyOf(who) && hasX; }
/** fw 2.90 (owner picked reply and DMs, all 8 channels; "only on Send"): sent from the board's own Mesh tab. A channel
 *  text goes on that channel (replying to a message when [replyTo]); a direct message goes encrypted to the person (PKI),
 *  never on a channel. With [withPos] the place goes too: a position on a channel, or "(at lat,lon)" in a direct message.
 *  Null when sent, else why not (shown on the screen). The app hears about it (lsent), so its conversation has it too. */
const char* screenText(const MeshUi::Conv& c, const char* text, uint32_t replyTo, bool withPos, double lat, double lon) {
    if (outN > 5) return "Radio busy: try again";
    const uint32_t id = nextId++;
    Lora::TxOpt o; o.wantAck = true; o.replyId = replyTo;
    uint8_t f[256]; size_t n = 0;
    char t[MeshUi::TEXT + 32]; snprintf(t, sizeof t, "%s", text);
    if (c.ch == MeshUi::DM) {
        const uint8_t* pk = keyOf(c.peer);
        if (!pk || !hasX || !c.peer || c.peer == 0xFFFFFFFF) return "No key for them yet: they need to send their name";
        if (withPos) { const size_t l = strlen(t); snprintf(t + l, sizeof t - l, " (at %.5f,%.5f)", lat, lon); }
        uint8_t d[240]; const size_t dn = Lora::encodeData(d, sizeof d, 1, (const uint8_t*)t, strnlen(t, 200), o);
        n = dn ? Pki::buildDmData(f, sizeof f, node, c.peer, id, (uint32_t)esp_random() | 1, d, dn, xpriv, pk, true) : 0;
        if (!n) return "Radio busy: try again";
        tag(); queue(f, n, id, nullptr);
    } else {
        const Lora::MeshKey* k = chanKey(c.ch);
        if (!k) return "That channel isn't set: set it in Trail Dash";
        n = Lora::meshBuildTextOpt(f, sizeof f, node, 0xFFFFFFFF, id, t, k, o);
        if (!n) return "Radio busy: try again";
        tag(k); queue(f, n, id, nullptr);
        if (withPos) { const uint32_t pid = nextId++; uint8_t g[256]; const size_t gn = Lora::meshBuildPosition(g, sizeof g, node, 0xFFFFFFFF, pid, lat, lon, 0, 0, k);
            if (gn) queue(g, gn, pid, nullptr); }
    }
    meshUi.addMsg(node, c.ch == MeshUi::DM ? c.peer : 0xFFFFFFFF, c.ch, 0, millis(), true, t, id, replyTo);
    char l[300]; snprintf(l, sizeof l, "TDD1,lsent,%d,%08lx,%08lx,%08lx,%s", (int)c.ch, (unsigned long)(c.ch == MeshUi::DM ? c.peer : 0xFFFFFFFF),
        (unsigned long)id, (unsigned long)replyTo, t);
    sendToOwner(l);
    return nullptr;
}
#endif
bool tag(const Lora::MeshKey* k, const char* how) { if (!k) k = &ch[0]; uint8_t f[256]; const size_t n = Lora::meshBuildNodeInfo(f, sizeof f, node, nextId++, longName, shortName, k, hasX ? xpub : nullptr); return queue(f, n, 0, how); }
/** "0 ".."7 " at [c]: the channel; false when that slot isn't set. fw 2.81: 0 is the primary channel's own key. */
bool pickChan(const char* c, const Lora::MeshKey*& k) { k = nullptr; if (c[0] < '0' || c[0] > '7') return false; k = chanKey(c[0] - '0'); return k != nullptr; }
/** "<8 hex>" at [c] */
uint32_t hex8(const char* c) { char h[9]; memcpy(h, c, 8); h[8] = 0; return (uint32_t)strtoul(h, nullptr, 16); }
/** fw 2.81 (owner picked receipts, opt-in, marked "transmits"): a receipt for a packet to us that asked for one. */
void ackIf(const Lora::MeshHeard& h, const Lora::MeshKey* k) {
    if (!acksOn || !h.wantAck || h.to != node || h.port == 5 || !h.id) return;
    uint8_t f[256]; const size_t n = Lora::meshBuildAck(f, sizeof f, node, h.from, nextId++, h.id, k ? k : &ch[0]);
    queue(f, n, 0, nullptr);
}
void ackDm(uint32_t from, uint32_t pid, bool wantAck, const uint8_t* pk) {
    if (!acksOn || !wantAck || !pk || !hasX) return;
    uint8_t d[64]; Lora::TxOpt o; o.requestId = pid; const size_t dl = Lora::encodeData(d, sizeof d, 5, nullptr, 0, o);
    uint8_t f[256]; const size_t n = Pki::buildDmData(f, sizeof f, node, from, nextId++, (uint32_t)esp_random() | 1, d, dl, xpriv, pk, false);
    queue(f, n, 0, nullptr);
}
/** fw 2.81: the node list: TDD1,mnode,<id>,<rssi>,<snr>,<hops or ->,<channel> at most every 30 s per radio. */
void heardNode(uint32_t id, int16_t rssi, int8_t snr, int hops, uint8_t chan) {
    const uint32_t now = millis(); int at = -1, oldest = 0;
    for (int i = 0; i < nodeN; i++) { if (nodes[i].id == id) { at = i; break; } if (nodes[i].at < nodes[oldest].at) oldest = i; }
    if (at < 0) { at = nodeN < 80 ? nodeN++ : oldest; nodes[at] = Node{id, 0, 0, 0, 0, -1, 0}; }
    Node& n = nodes[at]; n.at = now | 1; n.rssi = rssi; n.snr = snr; n.hops = (int8_t)hops; n.ch = chan;
    if (n.sentAt && now - n.sentAt < 30000) return;
    n.sentAt = now | 1;
    char l[64]; if (hops >= 0) snprintf(l, sizeof l, "TDD1,mnode,%08lx,%d,%d,%d,%d", (unsigned long)id, rssi, snr, hops, chan);
    else snprintf(l, sizeof l, "TDD1,mnode,%08lx,%d,%d,-,%d", (unsigned long)id, rssi, snr, chan);
    sendToPhone(l); if (!ownerHere()) logToSd(l);
}
/** fw 2.82: TDD1,lfull,<on>,<relay>,<announce>,<pos min>,<approx>,<telemetry>,<relayed count>,<focus 0-2> */
void fullLine() {
    char l[88]; snprintf(l, sizeof l, "TDD1,lfull,%d,%d,%d,%u,%d,%d,%lu,%d,%d,%d,%d", fullOn, relayOn, announceOn, posMin, posApprox, telOn,
        (unsigned long)relayed, LoraRx::focusOf(), nbrOn, sfOn, sfPriv);   // fw 2.89: + neighbor info, holding, private only
    sendToPhone(l);
}
void fullSave() {
    Preferences pr; pr.begin("tdd", false);
    pr.putBool("lfull", fullOn); pr.putBool("lrel", relayOn); pr.putBool("lann", announceOn); pr.putBool("ltel", telOn);
    pr.putBool("lpapx", posApprox); pr.putUShort("lpmin", posMin);
    pr.putBool("lnbr", nbrOn); pr.putBool("lsf", sfOn); pr.putBool("lsfp", sfPriv); pr.end();
}
/** Where the detector is: its own GPS, else the phone's last position (10 min). */
bool where(double& la, double& lo) {
    if (gpsNow(la, lo)) return true;
    if (phonePosAt && millis() - phonePosAt < 600000) { la = ::phoneLat; lo = ::phoneLon; return true; }
    return false;
}
inline uint32_t rd32le(const uint8_t* b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
/** True once per packet: remembered so a relay or repeat is spotted. */
bool firstSight(uint32_t from, uint32_t id) {
    for (int i = 0; i < 64; i++) if (seen[i].from == from && seen[i].id == id) return false;
    seen[seenAt] = Seen{from, id}; seenAt = (seenAt + 1) % 64; return true;
}
/** fw 2.82 (relay on): Meshtastic's managed flooding. A packet heard for the first time, not ours, not to us, with hops
 *  left, is passed on after a short random wait; if another radio passes it on first, ours is dropped. Every frame,
 *  read or not (others' private channels too: we pass them on without reading them). */
void relayHeard(const uint8_t* f, size_t n) {
    if (n < 16 || n > 255) return;
    const uint32_t to = rd32le(f), from = rd32le(f + 4), id = rd32le(f + 8);
    if (from == node || from == 0) return;
    if (!firstSight(from, id)) {   // someone passed it on before us: ours isn't needed
        for (auto& p : pend) if (p.live && p.from == from && p.id == id) p.live = false;
        return;
    }
    if (!fullOn || !relayOn || to == node || (f[12] & 7) == 0) return;
    for (auto& p : pend) if (!p.live) {
        memcpy(p.f, f, n); p.n = (uint8_t)n; p.from = from; p.id = id;
        p.f[12] = (uint8_t)((f[12] & 0xF8) | ((f[12] & 7) - 1));   // one hop used
        p.f[15] = (uint8_t)(node & 0xFF);                          // relay node: the last byte of ours
        p.due = millis() + 300 + (esp_random() % 1200); p.live = true; return;
    }
}
// fw 2.88 (owner picked "More Meshtastic"): with the full node on, store and forward (the last 30 texts heard on your
// channels, sent again to a radio that asks for history; a heartbeat every 30 min so radios know it's here) and neighbor
// info (the radios heard directly, every 3 h with the announcements). Fields per meshtastic/storeforward.proto and
// mesh.proto (NeighborInfo / Neighbor).
namespace sf {
struct Msg { uint32_t from, to, id, at; uint8_t chan; char text[200]; };
TD_PSRAM Msg box[30]; int boxN = 0, boxAt = 0; uint32_t beatAt = 0, nbrAt = 0;
size_t pv(uint8_t* b, uint64_t v) { size_t n = 0; while (v >= 0x80) { b[n++] = (uint8_t)(v | 0x80); v >>= 7; } b[n++] = (uint8_t)v; return n; }
/** fw 2.89: a channel anyone can read (the default key, or a one-byte key that stands for it). */
bool publicCh(int i) {
    static const uint8_t def[16] = {0xd4,0xf1,0xbb,0x3a,0x20,0x29,0x07,0x59,0xf0,0xbc,0xff,0xab,0xcf,0x4e,0x69,0x01};
    if (i < 0 || i >= NCH) return true;
    if (!chPskN[i]) return i == 0;
    return chPskN[i] == 1 || (chPskN[i] == 16 && memcmp(chPsk[i], def, 16) == 0);
}
void store(const Lora::MeshHeard& h) {
    if (!fullOn || !sfOn || h.port != 1 || !h.text[0] || h.channel > 7) return;
    if (sfPriv && publicCh(h.channel)) return;   // fw 2.89: private channels only
    Msg& m = box[boxAt]; m.from = h.from; m.to = h.to; m.id = h.id; m.at = millis(); m.chan = h.channel;
    strncpy(m.text, h.text, sizeof m.text - 1); m.text[sizeof m.text - 1] = 0;
    boxAt = (boxAt + 1) % 30; if (boxN < 30) boxN++;
}
/** A radio asked for history (CLIENT_HISTORY 65) or pinged (CLIENT_PING 67): what's newer than its window, 5 at most. */
void answer(const Lora::MeshHeard& h) {
    if (!fullOn || !sfOn || h.port != 65 || h.to != node || h.from == node) return;
    uint8_t p[240], f[256]; size_t m, n;
    if (h.sfRR == 67) { m = 0; p[m++] = 0x08; m += pv(p + m, 4); n = Lora::meshFrame(f, sizeof f, node, h.from, nextId++, 65, p, m, &ch[0], Lora::TxOpt()); if (n && outN < 4) queue(f, n, 0, nullptr); return; }   // ROUTER_PONG
    if (h.sfRR != 65) return;
    const uint32_t now = millis(), win = (h.sfWindow ? h.sfWindow : 120) * 60000UL;
    // fw 2.92 (Detector Gemini 58): signed age, so a text stored this same millisecond is never "49 days old"
    auto fresh = [&](const Msg& x) { const int32_t age = (int32_t)(now - x.at); return age < 0 || (uint32_t)age <= win; };
    // fw 2.92 (Detector Gemini 57): promise only what the send queue can take after the history answer (automatic sends
    // use at most 4 of its 8 places)
    const int room = outN < 3 ? 3 - outN : 0;
    if (room <= 0) return;
    int sent = 0, cnt = 0;
    for (int i = 0; i < boxN; i++) { const Msg& x = box[(boxAt - 1 - i + 30) % 30]; if (fresh(x) && (x.to == 0xFFFFFFFF || x.to == h.from)) cnt++; }
    if (cnt > room) cnt = room;
    // ROUTER_HISTORY 6 with History { history_messages 1, window 2 }
    uint8_t hi[16]; size_t hn = 0; hi[hn++] = 0x08; hn += pv(hi + hn, (uint64_t)cnt); hi[hn++] = 0x10; hn += pv(hi + hn, win / 60000UL);
    m = 0; p[m++] = 0x08; m += pv(p + m, 6); p[m++] = 0x1A; p[m++] = (uint8_t)hn; memcpy(p + m, hi, hn); m += hn;
    n = Lora::meshFrame(f, sizeof f, node, h.from, nextId++, 65, p, m, &ch[0], Lora::TxOpt()); if (n && outN < 4) queue(f, n, 0, nullptr);
    int skip = 0; for (int i = 0; i < boxN; i++) { const Msg& x = box[(boxAt - 1 - i + 30) % 30]; if (fresh(x) && (x.to == 0xFFFFFFFF || x.to == h.from)) skip++; }
    skip -= cnt;   // the newest [cnt] of them, sent oldest first
    for (int i = boxN - 1; i >= 0 && sent < cnt; i--) {
        const Msg& x = box[(boxAt - 1 - i + 30) % 30];
        if (!fresh(x) || !(x.to == 0xFFFFFFFF || x.to == h.from)) continue;
        if (skip > 0) { skip--; continue; }
        const size_t tl = strlen(x.text) > 200 ? 200 : strlen(x.text);
        m = 0; p[m++] = 0x08; m += pv(p + m, x.to == 0xFFFFFFFF ? 9 : 8);   // ROUTER_TEXT_BROADCAST / _DIRECT
        p[m++] = 0x2A; m += pv(p + m, tl); memcpy(p + m, x.text, tl); m += tl;   // text 5
        p[m++] = 0x30; m += pv(p + m, x.id);                                      // original_id 6
        // like Meshtastic's router: from the original sender, to the radio that asked
        n = Lora::meshFrame(f, sizeof f, x.from, h.from, nextId++, 65, p, m, &ch[x.chan < NCH ? x.chan : 0], Lora::TxOpt());
        if (n && outN < 4 && queue(f, n, 0, nullptr)) sent++;
    }
}
void tick(uint32_t now) {
    if (!fullOn) return;
    if (sfOn && (!beatAt || now - beatAt > 30UL * 60 * 1000)) {   // ROUTER_HEARTBEAT 2, Heartbeat { period 1 = 1800 s }
        beatAt = now | 1;
        uint8_t p[16], f[256]; size_t m = 0; p[m++] = 0x08; m += pv(p + m, 2); uint8_t hb[8]; size_t k = 0; hb[k++] = 0x08; k += pv(hb + k, 1800);
        p[m++] = 0x22; p[m++] = (uint8_t)k; memcpy(p + m, hb, k); m += k;
        const size_t n = Lora::meshFrame(f, sizeof f, node, 0xFFFFFFFF, nextId++, 65, p, m, &ch[0], Lora::TxOpt()); if (n && outN < 4) queue(f, n, 0, nullptr);
    }
    if (announceOn && nbrOn && (!nbrAt || now - nbrAt > 3UL * 3600 * 1000)) {   // NEIGHBORINFO_APP 71
        nbrAt = now | 1;
        uint8_t p[230], f[256]; size_t m = 0; p[m++] = 0x08; m += pv(p + m, node); p[m++] = 0x10; m += pv(p + m, node); p[m++] = 0x18; m += pv(p + m, 10800);
        int k = 0;
        for (int i = 0; i < nodeN && k < 10; i++) {
            const Node& x = nodes[i]; if (x.hops != 0 || now - x.at > 3UL * 3600 * 1000) continue;   // heard directly, last 3 h
            uint8_t nb[24]; size_t q = 0; nb[q++] = 0x08; q += pv(nb + q, x.id);
            float snr = (float)x.snr; uint32_t u; memcpy(&u, &snr, 4); nb[q++] = 0x15; for (int j = 0; j < 4; j++) nb[q++] = (uint8_t)(u >> (8 * j));
            const uint32_t rx = epochBase ? (uint32_t)(epochBase + (long)(x.at / 1000)) : 0;   // when it was last heard (unix)
            if (rx) { nb[q++] = 0x1D; for (int j = 0; j < 4; j++) nb[q++] = (uint8_t)(rx >> (8 * j)); }
            if (m + 2 + q > sizeof p) break;
            p[m++] = 0x22; p[m++] = (uint8_t)q; memcpy(p + m, nb, q); m += q; k++;
        }
        const size_t n = Lora::meshFrame(f, sizeof f, node, 0xFFFFFFFF, nextId++, 71, p, m, &ch[0], Lora::TxOpt()); if (n && outN < 4) queue(f, n, 0, nullptr);
    }
}
} // namespace sf
void fullTick(uint32_t now) {
    sf::tick(now);
    for (auto& p : pend) if (p.live && (int32_t)(now - p.due) >= 0) { p.live = false; if (outN < 4 && queue(p.f, p.n, 0, nullptr)) relayed++; }   // automatic sends keep half the queue for yours
    if (!fullOn) return;
    if (announceOn && (!announceAt || now - announceAt > 3UL * 3600 * 1000)) { announceAt = now | 1; if (outN < 4) tag(nullptr, nullptr); }
    if (posMin && (!posAt || now - posAt > (uint32_t)posMin * 60000UL)) {
        double la, lo; posAt = now | 1;
        if (where(la, lo)) {
            if (posApprox) { la = (floor(la * 64) + 0.5) / 64; lo = (floor(lo * 64) + 0.5) / 64; }   // about 1 mile, like the app's Approximate
            uint8_t f[256]; const size_t n = Lora::meshBuildPosition(f, sizeof f, node, 0xFFFFFFFF, nextId++, la, lo, 0, 0, &ch[0]);
            if (outN < 4) queue(f, n, 0, nullptr);
        }
    }
    if (telOn && (!telAt || now - telAt > 30UL * 60 * 1000)) {
        telAt = now | 1;
        uint8_t f[256]; const size_t n = Lora::meshBuildTelemetry(f, sizeof f, node, nextId++, batMv ? battPctOf(batMv) : -1, batMv / 1000.0f, &ch[0]);
        if (n && outN < 4) queue(f, n, 0, nullptr);
    }
}
/** fw 2.82 (announce and answer on): name requests and traceroutes that reach us get their answer. */
void answer(const Lora::MeshHeard& h, const Lora::MeshKey* k) {
    if (!fullOn || !announceOn || !h.decoded || !h.wantResponse || h.from == node) return;
    uint8_t f[256]; size_t n = 0;
    if (h.port == 4 && (h.to == node || h.to == 0xFFFFFFFF))
        n = Lora::meshBuildNodeInfo(f, sizeof f, node, nextId++, longName, shortName, k ? k : &ch[0], hasX ? xpub : nullptr, h.from, h.id);
    else if (h.port == 70 && h.to == node)
        n = Lora::meshBuildRouteReply(f, sizeof f, node, h.from, nextId++, h.id, h.route, h.routeN, k ? k : &ch[0]);
    if (n && outN < 4) queue(f, n, 0, nullptr);
}
#endif
#if TD_HAS_LORA_RX
// ---------------------------------------------------------------- fw 2.94: detectors of one fleet over LoRa
// (owner picked camp watch / perimeter, trackers and attacks, remote commands). Off until the owner turns it on
// (FLON). A "sentry" detector (SENTRY 1, its own switch) sends its camp watch, tracker and attack events by itself:
// the owner-approved exception to "LoRa sends only on a user action"; every other detector only listens (and sends
// the commands the owner taps). A command can turn a quiet detector into a sentry from miles away. Positions only
// when the owner chose (none / about 1 mile / exact), and always inside the fleet's encryption.
namespace flora {
void toCloud(const uint8_t* m, size_t n);   // fw 2.95 (the gateway, below)
void sosToMesh(const FleetLora::Sos& so);   // fw 2.96 (below)
bool on = false, sentry = false, ready = false; uint8_t pos = 0;   // pos: 0 none, 1 about 1 mile, 2 exact
// fw 2.96 (owner picked relay hop, tripwire chain, follow-me, SOS relay, known-device sync, roll-call, remote settings)
bool relay = true, trip = false;           // relay: repeat the fleet's messages once; trip: report every device that passes
bool relaySet = false, tripSet = false;    // fw 2.97: the owner chose them (else automatic)
uint32_t beatAt = 0;                       // fw 2.97: the next automatic roll-call answer (every ~30 min)
uint32_t heardNode[8] = {0}, heardAt[8] = {0}; int heardNext = 0;   // fw 2.99: fleet detectors heard lately
uint32_t statusAt = 0;                     // a roll-call answer, sent after a random wait so detectors don't talk at once
FleetLora::Pass passes[FleetLora::PASS_MAX]; int passN = 0; uint32_t passFirst = 0; uint32_t passAt[FleetLora::PASS_MAX] = {0};
uint32_t syncAt = 0; uint16_t syncSum = 0;  // when to send the known list, and what was last sent
uint8_t syncId = 0, syncTotal = 0, resendMask = 0;   // 0.0.4b: this detector's sync (id, chunks) and chunks asked for again
FleetLora::SyncRx syncRx;                            // 0.0.4b: others' syncs coming in
// fw 2.98 (Gemini detector 64): the replay table survives a restart, so a recorded message can't be played back to a
// detector that just rebooted. Saved at once after a command or SOS, else at most every 10 min (flash wear)
FleetLora::Keys keys; Lora::MeshKey chKey; FleetLora::Replay replay;
bool replayDirty = false; uint32_t replaySavedAt = 0;
void saveReplay() { Preferences pr; pr.begin("tdd", false); pr.putBytes("flrp", &replay, sizeof replay); pr.end(); replayDirty = false; replaySavedAt = millis() | 1; }
uint32_t ctr = 0, ctrSaved = 0; uint32_t lastAt[4] = {0}; uint32_t anyAt = 0;
void save() { Preferences pr; pr.begin("tdd", false); pr.putBool("flon", on); pr.putBool("flsen", sentry); pr.putUChar("flpos", pos); pr.putULong("flctr", ctr);
    pr.putBool("flrel", relay); pr.putBool("fltrip", trip); pr.putBool("flrels", relaySet); pr.putBool("fltrips", tripSet); pr.end(); ctrSaved = ctr; }
/** fw 2.97: tripwire follows sentry until the owner sets it. */
void setSentry(bool on) { sentry = on; if (!tripSet) { trip = on; if (!on) passN = 0; } save(); }
void load() {
    Preferences pr; pr.begin("tdd", true); on = pr.getBool("flon", true); sentry = pr.getBool("flsen", true); pos = pr.getUChar("flpos", 0);   // 0.0.16b: no position until the owner turns on "Share position between my Dash Detectors"
    // 0.0.7b (owner 5:27 PM: "if there isn't a huge battery drain implication can we just have this as a feature and not
    // selectable at all"): Detector Fleet is always on. The LoRa radio already listens for texts, so listening costs
    // nothing more; it sends only an alert, a roll-call answer (~every 30 min) or a relay of your other detectors' messages.
    on = true; sentry = true; relay = true;
    // 0.0.7b (owner 5:24-5:26 PM: "when fleet is on, detectors should monitor and pass along info"; "for fleet, it should
    // just be on, since encrypted and it's not sending out to others, gps should be on by default"): Fleet, Sentry and
    // Relay on, and the exact position, from the start (still only inside the fleet's AES encryption, only to this
    // owner's detectors with the shared fleet key; nothing goes out without that key). Once per detector, after which
    // the owner's own choices stand.
    const bool fresh7 = !pr.isKey("fldef7");
    // 0.0.16b (owner Dec 4 8:50 AM picked an own switch, off by default; project rule: no location sent unless a checkbox
    // is on or the user presses a button that says it sends a location): the position is opt-in. Once per detector, the
    // exact place that the 0.0.7b defaults turned on goes back to none, until the app's switch sends LFLPOS 1 or 2.
    const bool fresh16 = !pr.isKey("flpos16");
    // fw 2.97 (owner: "as much ... behind the scenes as possible", privacy rules kept): relay on, and tripwire following
    // sentry, until the owner sets them himself (relay and tripwire never carry a location)
    relaySet = pr.getBool("flrels", false); tripSet = pr.getBool("fltrips", false);
    relay = pr.getBool("flrel", true); trip = pr.getBool("fltrip", false);
    if (pr.getBytesLength("flrp") == sizeof replay) { pr.getBytes("flrp", &replay, sizeof replay); if (replay.used > FleetLora::Replay::N) replay = FleetLora::Replay(); }
    // fw 3.02 (blind review H1): after an erase or reflash there's no saved count; starting again at 64 would reuse
    // AES-CTR nonces under the same key and node, so a fresh detector starts at a random point high in the range
    if (pr.isKey("flctr")) ctr = pr.getULong("flctr", 0) + 64;   // skip ahead: counts sent since the last save are never reused
    else { ctr = 0x80000000u + (esp_random() & 0x3FFFFFFFu); pr.putULong("flctr", ctr); }
    pr.end();
    if (fresh16) { pos = 0; Preferences w; w.begin("tdd", false); w.putBool("flpos16", true); w.end(); }
    if (fresh7) { on = true; pos = 0; relay = true; relaySet = true;
        { Preferences w; w.begin("tdd", false); w.putBool("fldef7", true); w.end(); } setSentry(true); return; }
    
    save();
}
bool place(int32_t& la5, int32_t& lo5) {
    double la, lo; if (!pos || !where(la, lo)) return false;
    if (pos == 1) { la = (floor(la * 64) + 0.5) / 64; lo = (floor(lo * 64) + 0.5) / 64; }
    la5 = (int32_t)lround(la * 1e5); lo5 = (int32_t)lround(lo * 1e5); return true;
}
// 0.0.3b (Gemini ideas 3 + 4): commands for one detector, waiting for its receipt; and the receipt this one owes
FleetLora::CmdRetry retry;
bool ackOwed = false; uint32_t ackFrom = 0, ackCtr = 0;
/** Seals [body] and queues it on the fleet's channel; [mine] a command the owner tapped (may use the whole queue).
 *  0.0.3b: [to] one detector (default: everyone) and [hops] (default: 3, an SOS 7). */
bool send(uint8_t type, const uint8_t* body, size_t bn, bool mine, uint32_t to = 0xFFFFFFFF, int hops = -1) {
    if (!ready || (!mine && outN >= 4)) return false;
    uint8_t m[208]; const size_t mn = FleetLora::seal(keys, type, node, ++ctr, body, bn, m, sizeof m);
    if (ctr - ctrSaved >= 64) save();
    if (!mn) return false;
    if (type == FleetLora::EVENT || type == FleetLora::STATUS || type == FleetLora::SOS || type == FleetLora::PASS) toCloud(m, mn);   // fw 2.95: and to the phone over the internet
    if (type != FleetLora::SYNC && type != FleetLora::SYNC2) mc::fleetOut(m, mn);   // 0.0.4b (Gemini 6): also over MeshCore where its repeaters are
    uint8_t f[256]; Lora::TxOpt o; o.hops = hops >= 0 ? (uint8_t)hops : type == FleetLora::SOS ? 7 : 3;   // fw 2.96: an SOS goes as far as the mesh allows
    const size_t n = Lora::meshFrame(f, sizeof f, node, to, nextId++, FleetLora::PORT, m, mn, &chKey, o);
    return n && queue(f, n, 0, nullptr);
}
void status() {
    FleetLora::Status st; st.batt = (int8_t)(batMv ? battPctOf(batMv) : -1); st.sentry = sentry; st.camp = campOn;
    st.relay = relay; st.trip = trip; st.campRssi = (int8_t)campRssi;   // fw 2.96: the roll-call's health and settings
#ifndef TD_HOST
    { const float t = temperatureRead(); if (t > -40 && t < 125) { st.hasTemp = true; st.tempC = (int8_t)lroundf(t); } }   // the chip's own temperature
#endif
    if (ackOwed) { st.hasAck = true; st.ackFrom = ackFrom; st.ackCtr = ackCtr; ackOwed = false; }   // 0.0.3b: the receipt
    st.hasPos = place(st.lat5, st.lon5); st.upMin = (uint16_t)(millis() / 60000UL > 65535 ? 65535 : millis() / 60000UL);
    // 0.0.12b (owner 8:26 PM: "Didn't get a roll call response"; 1381 got the roll-call at 20:26:11, A435 never heard an
    // answer): a status was sent as "not mine", so it was dropped without a word whenever 4 frames (relays, passes) were
    // already waiting. The answer goes in the queue like the owner's own sends; one per detector, never more.
    uint8_t b[16]; const size_t bn = FleetLora::putStatus(st, b, sizeof b); send(FleetLora::STATUS, b, bn, true);
}
/** fw 2.96: a command for this detector, from the fleet over LoRa or from the phone through the gateway. True: it
 *  wants a status answer (sent after a random wait). */
bool applyCmd(const FleetLora::Command& cm) {
    switch (cm.cmd) {
        case FleetLora::SENTRY_ON: setSentry(true); break;
        case FleetLora::SENTRY_OFF: setSentry(false); break;
        case FleetLora::CAMP_ON: ::command("CAMP 1"); break;
        case FleetLora::CAMP_OFF: ::command("CAMP 0"); break;
        case FleetLora::SET:   // only the settings FleetLora::setOk allows, in range (getCmd checked)
            if (cm.key == FleetLora::K_CAMP_RSSI) { campRssi = cm.val; saveSettings(); }
            else if (cm.key == FleetLora::K_POS) pos = (uint8_t)cm.val;
            else if (cm.key == FleetLora::K_RELAY) { relay = cm.val != 0; relaySet = true; }
            else if (cm.key == FleetLora::K_TRIP) { trip = cm.val != 0; tripSet = true; if (!trip) passN = 0; }
            save(); break;
        case FleetLora::SYNC_ASK:   // 0.0.4b: just the chunks someone missed (this sync's id), else the whole list
            if (cm.val > 0 && cm.key == syncId && syncTotal) { resendMask |= (uint8_t)(cm.val & ((1 << syncTotal) - 1)); return false; }
            syncAt = millis() + 1000 + esp_random() % 8000; return false;
        default: break;
    }
    return true;
}
void cfg() { char l[80]; snprintf(l, sizeof l, "TDD1,flora,cfg,%d,%d,%d,%08lx,%d,%d,%d", on, sentry, pos, (unsigned long)node, owner.hasFleet(), relay, trip); sendToPhone(l); }
/** The known list's fingerprint, so a change is sent to the fleet (adds only: forgetting stays on each detector). */
uint16_t knownSum() { uint16_t a = (uint16_t)knownN; for (int i = 0; i < knownN; i++) for (int j = 0; j < 6; j++) a = (uint16_t)(a * 31 + known[i].mac[j]); return a; }
// fw 2.98 (Gemini detector 66): the known list goes one chunk at a time from floraTick, each only when the queue has
// room, and counts as sent only after its last chunk (was: chunks dropped on a busy queue, yet marked done)
int syncFrom = -1;   // the next device to send; -1 when no sync is running
// 0.0.4b (Gemini idea 4): each sync has an id and numbered chunks (SYNC2); a detector that missed some asks for just
// those (SYNC_ASK with the id and a bitmap), and only they go again
void sendSync() { if (knownN) { syncFrom = 0; syncId++; syncTotal = (uint8_t)((knownN + FleetLora::SYNC_MAX - 1) / FleetLora::SYNC_MAX); resendMask = 0; } }
bool sendChunk(int idx) {
    FleetLora::KnownDev d[FleetLora::SYNC_MAX]; int n = 0;
    for (int i = idx * FleetLora::SYNC_MAX; i < knownN && n < FleetLora::SYNC_MAX; i++) { memcpy(d[n].mac, known[i].mac, 6); d[n].kind = known[i].kind; n++; }
    if (!n) return true;   // the list got shorter since: nothing left in that chunk
    uint8_t b[180]; const size_t bn = FleetLora::putSync2(syncId, (uint8_t)idx, syncTotal, d, n, b, sizeof b);
    return bn && send(FleetLora::SYNC2, b, bn, false);
}
void syncStep() {
    if (outN >= 3) return;   // room for this chunk, leaving the rest of the queue to alerts
    if (syncFrom < 0) {   // 0.0.4b: chunks asked for again
        for (int i = 0; i < syncTotal && resendMask; i++) if (resendMask & (1 << i)) { if (sendChunk(i)) resendMask &= (uint8_t)~(1 << i); return; }
        return;
    }
    if (syncFrom >= knownN) { syncFrom = -1; syncSum = knownSum(); return; }
    if (sendChunk(syncFrom / FleetLora::SYNC_MAX)) syncFrom += FleetLora::SYNC_MAX;
}
// fw 2.98 (Gemini detector 65): a relayed message waits a random 0.3-1.5 s, so two detectors that heard it don't send
// at the same instant (Meshtastic's own relays do the same)
struct Relay { uint8_t f[256]; uint16_t n; uint32_t at; bool sos; }; Relay relays[4]; int relayN = 0;
void relayLater(const uint8_t* f, size_t n, bool sos) {
    if (n > sizeof relays[0].f || relayN >= 4) return;
    Relay& r = relays[relayN++]; memcpy(r.f, f, n); r.n = (uint16_t)n; r.sos = sos; r.at = millis() + 300 + esp_random() % 1200;
}
void relayStep(uint32_t now) {
    for (int i = 0; i < relayN; ) {
        Relay& r = relays[i];
        if ((int32_t)(now - r.at) < 0) { i++; continue; }
        if (r.sos || outN < 4) queue(r.f, r.n, 0, nullptr);
        relays[i] = relays[--relayN];
    }
}
void flushPasses() {
    if (!passN) return;
    const uint32_t now = millis();
    for (int i = 0; i < passN; i++) { const uint32_t a = (now - passAt[i]) / 1000; passes[i].ago = (uint8_t)(a > 255 ? 255 : a); }
    uint8_t b[96]; const size_t bn = FleetLora::putPass(passes, passN, b, sizeof b);
    if (bn && send(FleetLora::PASS, b, bn, false)) passN = 0;   // a full queue: kept for the next try
}
}  // namespace flora
/** 0.0.3b (Gemini 3 + 4): a command for one detector goes straight to it (no hops) and waits for its receipt;
 *  "all" (target 0) goes to everyone as before. */
bool sendCmd(uint32_t target, const uint8_t* b, size_t bn) {
    if (target == 0) return flora::send(FleetLora::CMD, b, bn, true);
    if (!flora::send(FleetLora::CMD, b, bn, true, target, 0)) return false;
    flora::retry.add(b, bn, target, flora::ctr, millis()); return true;
}
void floraRekey() {
    flora::ready = false;
    if (!owner.hasFleet() || !flora::on) return;
    FleetLora::derive(owner.fleet(), flora::keys);
    flora::ready = Lora::meshKey("TDFleet", flora::keys.chan, 16, flora::chKey);
}
/** A sentry's camp watch, tracker or attack find (each kind group at most once a minute, all at most every 15 s).
 *  fw 2.96: with tripwire on, every new device close by also goes into a batch (sent every 30 s, or at 12). */
void floraHit(uint8_t kind, int rssi, const char* detail, const uint8_t mac[6], bool isNew) {
    if (!flora::ready) return;
    // 0.0.9b (owner 6:23 PM, sitting next to both detectors: "not sure why lora is being used"): while your phone is
    // connected to this detector it already gets every find over Bluetooth, so nothing goes out over LoRa for it; the
    // fleet hears this detector again once the phone has gone (relay, roll-call and SOS are unchanged)
    if (ownerHere()) return;
    const uint32_t dh = FleetLora::devHash(flora::keys, mac);
    if (flora::trip && isNew && rssi >= campRssi - 10) {
        bool have = false; for (int i = 0; i < flora::passN; i++) if (flora::passes[i].dev == dh) { have = true; break; }
        if (!have) {
            if (flora::passN == FleetLora::PASS_MAX) flora::flushPasses();
            if (flora::passN < FleetLora::PASS_MAX) { FleetLora::Pass& p = flora::passes[flora::passN]; p.dev = dh; p.rssi = (int8_t)(rssi < -127 ? -127 : rssi > 0 ? 0 : rssi); p.kind = kind;
                flora::passAt[flora::passN] = millis(); if (!flora::passN) flora::passFirst = millis() | 1; flora::passN++; }
        }
    }
    if (!flora::sentry) return;
    const Det::Kind k = (Det::Kind)kind;
    int g = -1;
    if (k == Det::Kind::NEARBY || k == Det::Kind::ARRIVAL) g = 0;
    else if (Det::isTracker(k)) { if (rssi < campRssi) return; g = 1; }   // a tracker close to the sentry, not across the lot
    else if (k == Det::Kind::WIFI_ATTACK || k == Det::Kind::BLE_SPAM || k == Det::Kind::BEACON_FLOOD || k == Det::Kind::ROGUE_AP) g = 2;
    else if (k == Det::Kind::QUIET || k == Det::Kind::JAM_900) g = 3;
    if (g < 0) return;
    const uint32_t now = millis();
    if ((flora::lastAt[g] && now - flora::lastAt[g] < 60000) || (flora::anyAt && now - flora::anyAt < 15000)) return;
    FleetLora::Event e; e.kind = kind; e.rssi = (int8_t)(rssi < -127 ? -127 : rssi > 0 ? 0 : rssi);
    e.hasPos = flora::place(e.lat5, e.lon5); snprintf(e.detail, sizeof e.detail, "%s", detail ? detail : "");
    e.hasDev = true; e.dev = dh;   // fw 2.96: so the phone can tell the same device heard by two detectors (follow-me)
    uint8_t b[64]; const size_t bn = FleetLora::putEvent(e, b, sizeof b);
    // 0.0.9b (owner 6:30 PM: "shouldn't the same rule we used for camp texting apply, bluetooth first, wifi second, lora
    // last?"): Bluetooth is the phone here (above: nothing sent); then the direct Wi-Fi hop to a detector close by, which
    // gives it to its phone; LoRa only when no detector answers on Wi-Fi (wlink::fallback)
    if (bn && (wlink::sendFleetEvent(b, bn) || flora::send(FleetLora::EVENT, b, bn, false))) { flora::lastAt[g] = now | 1; flora::anyAt = now | 1; }
}
/** A frame on the fleet's channel: true when it was one (handled or refused), so the caller stops there. */
bool floraRx(const uint8_t* f, size_t n, int rssi, int snr) {
    if (!flora::ready) return false;
    Lora::MeshHeard h;
    if (!Lora::meshParse(f, n, h, &flora::chKey) || !h.decoded || h.port16 != FleetLora::PORT || h.from == node) return h.decoded && h.port16 == FleetLora::PORT;
    uint8_t type; uint32_t from, c; uint8_t body[192]; size_t bn = 0;
    bool newcomer = true; for (int i = 0; i < flora::replay.used; i++) if (flora::replay.node[i] == h.from) { newcomer = false; break; }
    if (!FleetLora::open(flora::keys, h.priv, h.privLen, type, from, c, body, bn, flora::replay, h.from ? h.from : 1)) return true;   // not ours, forged or replayed (fw 3.02: sealer must be the sender)
    flora::replayDirty = true; if (type == FleetLora::CMD || type == FleetLora::SOS) flora::saveReplay();   // fw 2.98
    { int k = -1; for (int i = 0; i < 8; i++) if (flora::heardNode[i] == from) k = i;   // fw 2.99: for the Bluetooth relay's back-off
      if (k < 0) { k = flora::heardNext; flora::heardNext = (flora::heardNext + 1) % 8; flora::heardNode[k] = from; } flora::heardAt[k] = millis() | 1; }
    // fw 2.97 (behind the scenes): a detector of the fleet heard for the first time since start gets this one's status
    // and known devices a little later, so a new arrival is up to date without a tap (no location unless shared)
    if (newcomer && (from & 0xFFF00000u) != (FleetLora::PHONE_ID & 0xFFF00000u)) {
        if (!flora::statusAt) flora::statusAt = (millis() + 2000 + esp_random() % 10000) | 1;
        if (knownN && !flora::syncAt) flora::syncAt = millis() + 15000 + esp_random() % 30000;
    }
    if (type == FleetLora::EVENT || type == FleetLora::STATUS || type == FleetLora::SOS || type == FleetLora::PASS) flora::toCloud(h.priv, h.privLen);   // fw 2.95: passed on as it came (still sealed)
    // fw 2.96 relay hop: a fresh message (the replay table stops a second copy) goes out once more, one hop less, same
    // packet id; a relay is automatic (half the queue). An SOS is always relayed.
    if ((flora::relay || type == FleetLora::SOS) && h.hopLimit > 0 && n <= 256) {
        uint8_t r[256]; memcpy(r, f, n); r[12] = (uint8_t)((r[12] & ~7) | (h.hopLimit - 1)); flora::relayLater(r, n, type == FleetLora::SOS);
    }
    if ((type == FleetLora::CAMP || type == FleetLora::EVENT) && !wlink::fresh(type, from, body, bn)) return true;   // 0.0.2b: already came over Wi-Fi
    char l[200];
    if (type == FleetLora::EVENT) {
        FleetLora::Event e; if (!FleetLora::getEvent(body, bn, e)) return true;
        if (e.hasDev) snprintf(l, sizeof l, "TDD1,flora,ev2,%08lx,%u,%d,%ld,%ld,%d,%d,%08lx,%s", (unsigned long)from, e.kind, e.rssi, e.hasPos ? (long)e.lat5 : 0L, e.hasPos ? (long)e.lon5 : 0L, rssi, snr, (unsigned long)e.dev, e.detail);   // fw 2.96
        else snprintf(l, sizeof l, "TDD1,flora,ev,%08lx,%u,%d,%ld,%ld,%d,%d,%s", (unsigned long)from, e.kind, e.rssi, e.hasPos ? (long)e.lat5 : 0L, e.hasPos ? (long)e.lon5 : 0L, rssi, snr, e.detail);
        sendToPhone(l); if (!ownerHere()) logToSd(l);
        heardNew();   // wakes the screen like the detector's own alert
    } else if (type == FleetLora::STATUS) {
        FleetLora::Status st; if (!FleetLora::getStatus(body, bn, st)) return true;
        if (st.hasAck) flora::retry.acked(from, st.ackFrom, st.ackCtr, node);   // 0.0.3b: our command got there
        snprintf(l, sizeof l, "TDD1,flora,st,%08lx,%d,%d,%d,%ld,%ld,%u,%d,%d,%d,%d,%d,%d", (unsigned long)from, st.batt, st.sentry, st.camp,
            st.hasPos ? (long)st.lat5 : 0L, st.hasPos ? (long)st.lon5 : 0L, st.upMin, rssi, snr,
            st.hasTemp ? st.tempC : -128, st.relay, st.trip, st.campRssi);   // fw 2.96: temperature (-128 none), relay, tripwire, camp range
        sendToPhone(l); if (!ownerHere()) logToSd(l);
    } else if (type == FleetLora::CMD) {
        FleetLora::Command cm; if (!FleetLora::getCmd(body, bn, cm) || (cm.target != 0 && cm.target != node)) return true;
        const bool answer = flora::applyCmd(cm);
        if (cm.cmd == FleetLora::SET) flora::cfg();
        snprintf(l, sizeof l, "TDD1,flora,cmd,%08lx,%u,%u,%d", (unsigned long)from, cm.cmd, cm.key, cm.val); sendToPhone(l); if (!ownerHere()) logToSd(l);
        // the answer: what it's doing now, after a random 0.5-8 s so a whole fleet's roll-call doesn't collide
        // 0.0.3b (Gemini 4): a command meant for this detector alone is answered with a receipt, always
        if (cm.target == node) { flora::ackOwed = true; flora::ackFrom = from; flora::ackCtr = c; }
        if (answer || cm.target == node) flora::statusAt = (millis() + 500 + esp_random() % 7500) | 1;
    } else if (type == FleetLora::CAMP && bn >= 2) {   // fw 3.04: a camp text from a phone on another of your detectors
        const size_t nl = body[0]; if (nl == 0 || nl > 15 || 1 + nl >= bn) return true;
        char nm[16]; memcpy(nm, body + 1, nl); nm[nl] = 0;
        char tx[CampLog::TEXT]; size_t tl = bn - 1 - nl; if (tl > sizeof tx - 1) tl = sizeof tx - 1; memcpy(tx, body + 1 + nl, tl); tx[tl] = 0;
        for (char* q = nm; *q; q++) if ((unsigned char)*q < 32 || *q == ',' || *q == '|') *q = ' ';
        for (char* q = tx; *q; q++) if ((unsigned char)*q < 32) *q = ' ';
        campSend(nm, tx, 0xFFFF, false);   // to the owner's phone and the guest on this detector, never sent on again from here
    } else if (type == FleetLora::PASS) {   // fw 2.96 tripwire: one line per device, the phone puts them in order
        FleetLora::Pass p[FleetLora::PASS_MAX]; const int k = FleetLora::getPass(body, bn, p, FleetLora::PASS_MAX); if (k < 1) return true;
        for (int i = 0; i < k; i++) { snprintf(l, sizeof l, "TDD1,flora,pass,%08lx,%08lx,%d,%u,%u,%d,%d", (unsigned long)from, (unsigned long)p[i].dev, p[i].rssi, p[i].kind, p[i].ago, rssi, snr);
            sendToPhone(l); if (!ownerHere()) logToSd(l); }
    } else if (type == FleetLora::SYNC || type == FleetLora::SYNC2) {   // fw 2.96: the fleet's known devices become known here too (adds only)
        FleetLora::KnownDev d[FleetLora::SYNC_MAX]; int k;
        if (type == FleetLora::SYNC2) { uint8_t id, idx, tot; k = FleetLora::getSync2(body, bn, id, idx, tot, d, FleetLora::SYNC_MAX); if (k >= 1) flora::syncRx.note(from, id, idx, tot, millis()); }   // 0.0.4b
        else k = FleetLora::getSync(body, bn, d, FleetLora::SYNC_MAX);
        if (k < 1) return true;
        int added = 0;
        for (int i = 0; i < k && knownN < KNOWN_N; i++) if (!isKnown(d[i].mac)) {
            portENTER_CRITICAL(&knownMux); memcpy(known[knownN].mac, d[i].mac, 6); known[knownN].kind = d[i].kind; known[knownN].pad = 0; knownN++; portEXIT_CRITICAL(&knownMux); added++; }
        if (added) { saveKnown(); flora::syncSum = flora::knownSum(); }   // what came from the fleet isn't sent back
        snprintf(l, sizeof l, "TDD1,flora,sync,%08lx,%d,%d", (unsigned long)from, k, added); sendToPhone(l);
    } else if (type == FleetLora::SOS) {   // fw 2.96: the owner's SOS, relayed above; shown, logged, and up to the internet
        FleetLora::Sos so; if (!FleetLora::getSos(body, bn, so)) return true;
        snprintf(l, sizeof l, "TDD1,flora,sos,%08lx,%ld,%ld,%d,%d,%s", (unsigned long)from, (long)so.lat5, (long)so.lon5, rssi, snr, so.text);
        sendToPhone(l); logToSd(l); heardNew();
        flora::sosToMesh(so);   // the gateway also puts it on the owner's private channel through Meshtastic's broker
    }
    return true;
}
// ---------------------------------------------------------------- fw 2.95: the Starlink (Wi-Fi) gateway
// (owner: "a detector ... linked by wifi to starlink ... so that a phone at the vehicle wasn't necessary"; picked
// encrypted alerts, remote commands, Meshtastic texts both ways, a check-in every 90 s). Off until set up from the app.
// Every 90 s (and within 20 s of a new alert) it leaves Wi-Fi scanning for a few seconds: joins the Wi-Fi, posts the
// fleet's alerts still sealed (only the owner's Trail Dash can open them) to his ntfy topic, reads commands and texts he
// sent from the phone (sealed too, checked, never replayed), and swaps texts with Meshtastic's MQTT broker; then back to
// scanning. TLS checked against ISRG roots. The Wi-Fi password is kept on the detector (NVS).
namespace gw {
bool on = false, up = false, down = false;
char ssid[33] = "", pass[65] = "", topic[48] = "", host[40] = "ntfy.sh", mqHost[48] = "mqtt.meshtastic.org", mqUser[24] = "meshdev", mqPass[24] = "large4cats";
char lastId[24] = "", err[24] = "";
bool lastIdDirty = false;   // fw 2.98 (Gemini detector 64): the last command read is kept across restarts
uint32_t nextAt = 15000, okAt = 0, downAt = 0;
constexpr uint32_t EVERY = 90000;
TD_PSRAM char cloud[6][288]; int cloudN = 0;
struct Up { uint8_t f[256]; uint16_t n; uint8_t ch; }; TD_PSRAM Up ups[6]; int upN = 0;
TD_PSRAM char sendBuf[6][288]; int sendN = 0, sentN = 0; TD_PSRAM Up upBuf[6]; int upBufN = 0;   // fw 2.98: the copies the check-in task works from
void save() { Preferences pr; pr.begin("tdd", false); pr.putBool("gwon", on); pr.putBool("gwup", up); pr.putBool("gwdn", down);
    pr.putString("gwssid", ssid); pr.putString("gwpass", pass); pr.putString("gwtop", topic); pr.putString("gwlid", lastId); pr.end(); }
void load() { Preferences pr; pr.begin("tdd", true); on = pr.getBool("gwon", false); up = pr.getBool("gwup", false); down = pr.getBool("gwdn", false);
    pr.getString("gwssid", ssid, sizeof ssid); pr.getString("gwpass", pass, sizeof pass); pr.getString("gwtop", topic, sizeof topic);
    pr.getString("gwlid", lastId, sizeof lastId); pr.end(); }
void cfg() { char l[140]; snprintf(l, sizeof l, "TDD1,gw,cfg,%d,%d,%s,%d,%d,%s,%ld", on, ssid[0] != 0, topic, up, down, err[0] ? err : "-",
    okAt ? (long)((millis() - okAt) / 1000) : -1L); sendToPhone(l); }
bool hexStr(const char* h, char* out, size_t cap) { size_t n = strlen(h); if (n % 2 || n / 2 >= cap) return false;
    for (size_t i = 0; i < n / 2; i++) { char b[3] = { h[2 * i], h[2 * i + 1], 0 }; char* e; const long v = strtol(b, &e, 16); if (*e || v < 32 || v > 126) return false; out[i] = (char)v; }
    out[n / 2] = 0; return true; }
}  // namespace gw
void flora::toCloud(const uint8_t* m, size_t n) {
    if (!gw::on || !gw::topic[0] || gw::cloudN >= 6) return;
    if (!Gw::b64enc(m, n, gw::cloud[gw::cloudN], sizeof gw::cloud[0])) return;
    gw::cloudN++;
    const uint32_t soon = millis() + 3000; if ((int32_t)(gw::nextAt - soon) > 0) gw::nextAt = soon;   // an alert goes out within seconds
}
/** fw 2.96: an SOS reaching the gateway also goes up as a text on the owner's private channel 1 (Meshtastic's broker),
 *  so his group sees it on the internet; exact place always (an SOS). Nothing when this isn't a gateway with up on. */
void flora::sosToMesh(const FleetLora::Sos& so) {
    if (!gw::on || !gw::up || !ch[1].len || gw::upN >= 6) return;
    char t[200]; snprintf(t, sizeof t, "SOS %s https://maps.google.com/?q=%.5f,%.5f", so.text, so.lat5 / 1e5, so.lon5 / 1e5);
    gw::Up& u = gw::ups[gw::upN];
    const size_t n = Lora::meshBuildTextOpt(u.f, sizeof u.f, node, 0xFFFFFFFF, nextId++, t, &ch[1], Lora::TxOpt());
    if (n) { u.n = (uint16_t)n; u.ch = 1; gw::upN++; const uint32_t soon = millis() + 3000; if ((int32_t)(gw::nextAt - soon) > 0) gw::nextAt = soon; }
}
/** fw 2.96: a guest's SOS (its phone's exact place): its name goes in front of its words. */
void guestSos(const char* c, const char* name) {
    char* e1; char* e2; const long la = strtol(c + 7, &e1, 10); const long lo = strtol(e1, &e2, 10);
    if (e1 == c + 7 || e2 == e1) return;
    while (*e2 == ' ') e2++;
    char tx[121] = ""; if (*e2 && !gw::hexStr(e2, tx, sizeof tx)) return;
    char full[121]; snprintf(full, sizeof full, "%s: %s", name, tx);
    char cmd[16 + 24 + 2 * 121]; int k = snprintf(cmd, sizeof cmd, "LFLSOS %ld %ld ", la, lo);
    for (const char* q = full; *q && k < (int)sizeof cmd - 3; q++) k += snprintf(cmd + k, sizeof cmd - k, "%02x", (unsigned char)*q);
    command(cmd);
}
/** fw 2.99 (owner picked Gemini detector 67): a sibling whose Detector Fleet messages reached this one over LoRa in the
 *  last 10 min needn't be relayed over Bluetooth too (its alerts arrive anyway; the scan isn't paused for connects). */
bool floraHears(uint32_t n) {
    if (!flora::ready) return false;
    for (int i = 0; i < 8; i++) if (flora::heardNode[i] == n && flora::heardAt[i] && millis() - flora::heardAt[i] < 600000) return true;
    return false;
}
/** fw 2.96: tripwire batches every 30 s, the roll-call answer when its wait is over, the known list when it changed. */
void floraTick(uint32_t now) {
    if (!flora::ready) return;
    if (flora::replayDirty && (!flora::replaySavedAt || now - flora::replaySavedAt > 600000)) flora::saveReplay();
    // fw 2.97: every detector answers a roll-call by itself about every 30 min, so the phone always knows who's up
    if (!flora::beatAt) flora::beatAt = now + 60000 + esp_random() % 120000;
    if ((int32_t)(now - flora::beatAt) >= 0) { flora::beatAt = now + 1500000 + esp_random() % 600000; if (!flora::statusAt) flora::statusAt = now | 1; }
    if (flora::passN && now - flora::passFirst >= 30000) flora::flushPasses();
    {   // 0.0.3b (Gemini 3): no receipt: the command again, now with 3 hops (at most twice)
        const int i = flora::retry.due(now);
        if (i >= 0) { FleetLora::CmdRetry::Slot& x = flora::retry.s[i]; if (flora::send(FleetLora::CMD, x.body, x.bn, true, x.target, 3)) x.ctr = flora::ctr; }
    }
    if (flora::statusAt && (int32_t)(now - flora::statusAt) >= 0) { flora::statusAt = 0; flora::status(); }
    static uint32_t checkAt = 0;
    if (now - checkAt >= 60000) { checkAt = now; if (knownN && flora::knownSum() != flora::syncSum && !flora::syncAt && flora::syncFrom < 0) flora::syncAt = now + 5000 + esp_random() % 20000; }
    if (flora::syncAt && (int32_t)(now - flora::syncAt) >= 0) { flora::syncAt = 0; if (knownN) flora::sendSync(); }
    {   // 0.0.4b (Gemini 4): a sync that came in with chunks missing: ask that detector for just those
        const int i = flora::syncRx.missing(now);
        if (i >= 0) { FleetLora::Command ask; ask.cmd = FleetLora::SYNC_ASK; ask.target = flora::syncRx.s[i].from; ask.key = flora::syncRx.s[i].id; ask.val = flora::syncRx.want(i);
            uint8_t b[8]; const size_t bn = FleetLora::putCmd(ask, b, sizeof b); if (bn) sendCmd(ask.target, b, bn); }
    }
    flora::relayStep(now);
    static uint32_t syncStepAt = 0; if (now - syncStepAt >= 3000) { syncStepAt = now; flora::syncStep(); }
}
/** A frame heard on a private channel (1-7): sent up to the broker at the next check-in. */
void gwHeard(const uint8_t* f, size_t n, uint8_t channel) {
    if (!gw::on || !gw::up || channel < 1 || channel >= NCH || !chName[channel][0] || n > 256 || gw::upN >= 6) return;
    gw::Up& u = gw::ups[gw::upN++]; memcpy(u.f, f, n); u.n = (uint16_t)n; u.ch = channel;
}
#ifndef TD_HOST
namespace gw {
int httpStatus(WiFiClientSecure& c) {
    char line[64]; size_t k = 0; const uint32_t t = millis();
    while (millis() - t < 6000) { while (c.available()) { const char ch = (char)c.read(); if (ch == '\n') { line[k] = 0; return strncmp(line, "HTTP/1.", 7) == 0 ? atoi(line + 9) : -1; } if (k < sizeof line - 1) line[k++] = ch; } if (!c.connected()) break; delay(5); }
    return -1;
}
bool post(const char* body) {
    WiFiClientSecure c; c.setCACert(GW_CA); c.setTimeout(6);
    if (!c.connect(host, 443)) { snprintf(err, sizeof err, "tls"); return false; }
    c.printf("POST /%s HTTP/1.0\r\nHost: %s\r\nContent-Type: text/plain\r\nContent-Length: %u\r\n\r\n%s", topic, host, (unsigned)strlen(body), body);
    const int st = httpStatus(c); c.stop(); if (st != 200) snprintf(err, sizeof err, "post %d", st); return st == 200;
}
void handleCmd(const uint8_t* m, size_t n) {
    uint8_t type; uint32_t from, c; uint8_t body[192]; size_t bn = 0;
    if (!FleetLora::open(flora::keys, m, n, type, from, c, body, bn, flora::replay)) return;   // not the owner's, or replayed
    flora::saveReplay();   // fw 2.98: a command from the internet is never accepted twice, even after a restart
    // fw 3.02 (blind review M1): the phone counts in unix seconds: with the time known, a command more than 2 days off
    // is an old one played back
    if (type == FleetLora::CMD && epochBase) {   // fw 3.03: every cloud command comes from a phone (any id)
        const long d = (long)c - (long)(epochBase + (long)(millis() / 1000)); if (d < -172800L || d > 172800L) return; }
    if (type == FleetLora::CMD) {
        FleetLora::Command cm; if (!FleetLora::getCmd(body, bn, cm)) return;
        if (cm.target == 0 || cm.target == node) { if (flora::applyCmd(cm)) flora::statusAt = (millis() + 500 + esp_random() % 3000) | 1; }   // fw 2.96: every command, SET too
        if (cm.target != node) flora::send(FleetLora::CMD, body, bn, true);   // on to the others over LoRa (the owner's tap)
    } else if (type == FleetLora::TEXT && bn >= 2) {   // the owner's text from his phone, out on his channel
        const uint8_t chn = body[0] < NCH ? body[0] : 1;
        if (ch[chn].len == 0) return;   // fw 3.02 (blind review L4): never with an empty (all-zero) key
        char t[200]; const size_t tl = bn - 1 < sizeof t - 1 ? bn - 1 : sizeof t - 1; memcpy(t, body + 1, tl); t[tl] = 0;
        uint8_t f[256]; const size_t fn = Lora::meshBuildTextOpt(f, sizeof f, node, 0xFFFFFFFF, nextId++, t, &ch[chn], Lora::TxOpt());
        if (fn) queue(f, fn, 0, nullptr);
    }
}
// fw 2.98: what the check-in brought back, for loop() (commands are opened and frames sent there, never in the task)
struct In { uint8_t d[256]; uint16_t n; bool frame; uint32_t from, id; };
In inbox[8]; volatile int inN = 0; portMUX_TYPE inMux = portMUX_INITIALIZER_UNLOCKED;
void inPut(const uint8_t* d, size_t n, bool frame, uint32_t from, uint32_t id) {
    if (n > sizeof inbox[0].d) return;
    portENTER_CRITICAL(&inMux);
    if (inN < 8) { In& x = inbox[inN]; memcpy(x.d, d, n); x.n = (uint16_t)n; x.frame = frame; x.from = from; x.id = id; inN++; }
    portEXIT_CRITICAL(&inMux);
}
void poll() {
    WiFiClientSecure c; c.setCACert(GW_CA); c.setTimeout(6);
    if (!c.connect(host, 443)) { snprintf(err, sizeof err, "tls"); return; }
    c.printf("GET /%s-cmd/json?poll=1&since=%s HTTP/1.0\r\nHost: %s\r\n\r\n", topic, lastId[0] ? lastId : "10m", host);
    if (httpStatus(c) != 200) { c.stop(); snprintf(err, sizeof err, "poll"); return; }
    static char line[600]; size_t k = 0; bool body = false; const uint32_t t = millis();
    while (millis() - t < 6000 && (c.connected() || c.available())) {
        while (c.available()) {
            const char ch = (char)c.read();
            if (ch != '\n') { if (ch != '\r' && k < sizeof line - 1) line[k++] = ch; continue; }
            line[k] = 0; k = 0;
            if (!body) { if (!line[0]) body = true; continue; }
            char id[24], msg[280]; uint8_t m[208];
            if (!Gw::ntfyLine(line, id, sizeof id, msg, sizeof msg)) continue;
            snprintf(lastId, sizeof lastId, "%s", id); lastIdDirty = true;
            const size_t mn = Gw::b64dec(msg, strlen(msg), m, sizeof m); if (mn) inPut(m, mn, false, 0, 0);   // handled in loop()
        }
        delay(5);
    }
    c.stop();
}
bool mqtt() {   // fw 3.02 (blind review M3): false when nothing could be published, so the texts are kept for next time
    WiFiClientSecure c; c.setCACert(GW_CA); c.setTimeout(6);
    if (!c.connect(mqHost, 8883)) { snprintf(err, sizeof err, "mqtt tls"); return false; }
    static uint8_t b[700]; char cid[24]; snprintf(cid, sizeof cid, "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());   // fw 3.02 (blind review L8): not guessable, so no one can knock it off the broker
    size_t n = Gw::mqttConnect(b, sizeof b, cid, mqUser, mqPass, 30); c.write(b, n);
    char tp[96]; uint16_t sid = 1;
    for (int i = 0; i < upBufN; i++) {   // fw 2.98: the task's own copy
        snprintf(tp, sizeof tp, "msh/%s/2/e/%s/!%08lx", regCode, chName[upBuf[i].ch], (unsigned long)node);
        static uint8_t env[400]; const size_t en = Gw::envelopeFromFrame(upBuf[i].f, upBuf[i].n, chName[upBuf[i].ch], node, env, sizeof env);
        if (en && (n = Gw::mqttPublish(b, sizeof b, tp, env, en)) && c.write(b, n) != n) { c.stop(); snprintf(err, sizeof err, "mqtt write"); return false; }
    }
    if (down) for (int i = 1; i < NCH; i++) if (chName[i][0]) { snprintf(tp, sizeof tp, "msh/%s/2/e/%s/+", regCode, chName[i]); if ((n = Gw::mqttSubscribe(b, sizeof b, sid++, tp))) c.write(b, n); }
    size_t have = 0; const uint32_t t = millis();
    while (down && millis() - t < 3000 && c.connected()) {   // replies published while it's online
        while (c.available() && have < sizeof b) b[have++] = (uint8_t)c.read();
        uint8_t type; size_t pk;
        while ((pk = Gw::mqttPacket(b, have, type)) > 0) {
            const char* topicP; size_t tn; const uint8_t* pay; size_t pn;
            if (type == 3 && Gw::mqttReadPublish(b, pk, topicP, tn, pay, pn)) {
                uint8_t f[256]; size_t fn; uint32_t from, id;
                if (Gw::frameFromEnvelope(pay, pn, node, 3, f, sizeof f, fn, from, id)) inPut(f, fn, true, from, id);   // checked and sent in loop()
            }
            memmove(b, b + pk, have - pk); have -= pk;
        }
        if (have == sizeof b) break;   // fw 3.02 (blind review L6): something too big: leave rather than lose step
        delay(10);
    }
    c.stop(); return true;
}
}  // namespace gw
#endif
#ifndef TD_HOST
namespace gw {
// fw 2.98 (owner picked Gemini detector 62): the check-in runs in its own task, so Bluetooth, LoRa and the button keep
// working while it talks to the internet. loop() hands it a copy of what to send and takes back what came in.
TaskHandle_t task = nullptr; volatile bool done = false, mqDid = false; bool bleWas = false;
void run(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        err[0] = 0; sentN = 0; mqDid = false;
        esp_wifi_set_promiscuous(false);
        WiFi.begin(ssid, pass);
        const uint32_t t = millis(); while (WiFi.status() != WL_CONNECTED && millis() - t < 8000) vTaskDelay(pdMS_TO_TICKS(50));
        if (WiFi.status() == WL_CONNECTED) {
            for (; sentN < sendN && millis() - t < 14000; sentN++) if (!post(sendBuf[sentN])) break;
            if (flora::ready && millis() - t < 16000) poll();
            if ((up || down) && millis() - t < 18000) mqDid = mqtt();
            if (!err[0]) okAt = millis() | 1;
        } else snprintf(err, sizeof err, "no wifi");
        WiFi.disconnect();
        done = true;
    }
}
}  // namespace gw
#endif
void gwTick(uint32_t now) {
#ifndef TD_HOST
    if (gwBusy && gw::done) {   // the check-in finished: back to scanning, then what it brought back
        gw::done = false;
        startWifi();
        if (gw::bleWas) NimBLEDevice::getScan()->start(0, false, false);
        if (gw::sentN < gw::sendN) {   // not sent: in front of anything new, for the next check-in (soon)
            const int left = gw::sendN - gw::sentN, room = 6 - left < gw::cloudN ? 6 - left : gw::cloudN;
            memmove(gw::cloud + left, gw::cloud, sizeof gw::cloud[0] * (size_t)(room > 0 ? room : 0));
            memcpy(gw::cloud, gw::sendBuf + gw::sentN, sizeof gw::cloud[0] * (size_t)left); gw::cloudN = left + (room > 0 ? room : 0);
            gw::nextAt = now + 5000;
        }
        if (!gw::mqDid) for (int i = 0; i < gw::upBufN && gw::upN < 6; i++) gw::ups[gw::upN++] = gw::upBuf[i];   // texts not sent up: next time
        static gw::In got[8]; int n;
        portENTER_CRITICAL(&gw::inMux); n = gw::inN; memcpy(got, gw::inbox, sizeof(gw::In) * (size_t)n); gw::inN = 0; portEXIT_CRITICAL(&gw::inMux);
        for (int i = 0; i < n; i++) {
            if (!got[i].frame) gw::handleCmd(got[i].d, got[i].n);
            else {
                // fw 3.02 (blind review M2): anyone on the public broker can publish: only frames on a channel this
                // gateway subscribed to (named, with a key) go on air, never the fleet's own channel
                bool okCh = false; const uint8_t hb = got[i].n > 13 ? got[i].d[13] : 0;
                for (int k = 1; k < NCH; k++) if (chName[k][0] && ch[k].len && ch[k].hash == hb) okCh = true;
                if (flora::ready && hb == flora::chKey.hash) okCh = false;
                if (okCh && firstSight(got[i].from, got[i].id) && millis() - gw::downAt > 20000 && outN < 4) { queue(got[i].d, got[i].n, 0, nullptr); gw::downAt = millis(); }
            }
        }
        if (gw::lastIdDirty) { gw::lastIdDirty = false; Preferences pr; pr.begin("tdd", false); pr.putString("gwlid", gw::lastId); pr.end(); }
        gwBusy = false;
        gw::cfg();
        return;
    }
    if (gwBusy || !gw::on || !gw::ssid[0] || (int32_t)(now - gw::nextAt) < 0 || ota.running()) return;
    gw::nextAt = now + gw::EVERY;
    if (!gw::task && xTaskCreatePinnedToCore(gw::run, "gw", 16384, nullptr, 1, &gw::task, 0) != pdPASS) { gw::task = nullptr; snprintf(gw::err, sizeof gw::err, "task"); return; }
    // hand over a copy: what to post and what to publish; new alerts keep queuing meanwhile
    gw::sendN = gw::cloudN; memcpy(gw::sendBuf, gw::cloud, sizeof gw::cloud[0] * (size_t)gw::cloudN); gw::cloudN = 0;
    gw::upBufN = gw::upN; memcpy(gw::upBuf, gw::ups, sizeof(gw::Up) * (size_t)gw::upN); gw::upN = 0;
    gw::bleWas = NimBLEDevice::getScan()->isScanning(); if (gw::bleWas) NimBLEDevice::getScan()->stop();   // one 2.4 GHz radio
    gwBusy = true;
    xTaskNotifyGive(gw::task);
#else
    (void)now;
#endif
}
#endif
void command(const char* c) {
#if TD_HAS_LORA_RX
    // fw 2.95: the gateway: GWON 0|1, GWWIFI <ssid hex>|<password hex>, GWTOPIC <topic>, GWMQ <up 0|1> <down 0|1>, GW?
    if (strncmp(c, "GW", 2) == 0) {
        // fw 3.02 (blind review M4): not while a check-in is using these settings; the app asks again after
        if (gwBusy && strcmp(c, "GW?") != 0) { sendToPhone("TDD1,gw,err,busy"); return; }
        if (strncmp(c, "GWON ", 5) == 0) { gw::on = c[5] == '1'; gw::nextAt = millis() + 2000; gw::save(); }
        else if (strncmp(c, "GWWIFI ", 7) == 0) { const char* bar = strchr(c + 7, '|'); char sh[70] = ""; if (bar && (size_t)(bar - c - 7) < sizeof sh) { memcpy(sh, c + 7, bar - c - 7); sh[bar - c - 7] = 0;
            char s2[33], p2[65]; if (gw::hexStr(sh, s2, sizeof s2) && (bar[1] == 0 ? (p2[0] = 0, true) : gw::hexStr(bar + 1, p2, sizeof p2))) { snprintf(gw::ssid, sizeof gw::ssid, "%s", s2); snprintf(gw::pass, sizeof gw::pass, "%s", p2); gw::save(); } } }
        else if (strncmp(c, "GWTOPIC ", 8) == 0) { const char* t = c + 8; size_t n = 0; for (; t[n] && n < sizeof gw::topic - 1; n++) if (!isalnum((unsigned char)t[n]) && t[n] != '-' && t[n] != '_') break;
            if (n >= 16 && !t[n]) { snprintf(gw::topic, sizeof gw::topic, "%s", t); gw::lastId[0] = 0; gw::save(); } }
        else if (strncmp(c, "GWMQ ", 5) == 0) { gw::up = c[5] == '1'; gw::down = c[6] == ' ' && c[7] == '1'; gw::save(); }
        gw::cfg(); return;
    }
    // fw 2.94: fleet LoRa: LFLON 0|1, LFLSEN 0|1 (this one a sentry), LFLPOS 0|1|2, LFLCMD <node hex|all> <1-5>, LFL?
    if (strncmp(c, "LFL", 3) == 0) {
        // 0.0.7b (owner 5:23 PM: sentry and relay "just turn them on"): Fleet on turns Sentry and Relay on too
        if (strncmp(c, "LFLON ", 6) == 0) { const bool was = flora::on; flora::on = true;   // 0.0.7b: always on (owner 5:27 PM)
            if (flora::on && !was) { flora::relay = true; flora::relaySet = true; flora::setSentry(true); }
            flora::save(); floraRekey(); }
        else if (strncmp(c, "LFLSEN ", 7) == 0) flora::setSentry(true);   // 0.0.7b: always on
        else if (strncmp(c, "LFLPOS ", 7) == 0) { const int v = atoi(c + 7); if (v >= 0 && v <= 2) { flora::pos = (uint8_t)v; flora::save(); } }
        // fw 2.96: LFLREL 0|1 (relay hop), LFLTRIP 0|1 (tripwire), LFLSYNC (send my known list now),
        // LFLSET <node hex|all> <key> <value> (push a setting), LFLSOS <lat5> <lon5> <text hex> (the owner's SOS, exact place)
        else if (strncmp(c, "LFLREL ", 7) == 0) { flora::relay = true; flora::relaySet = true; flora::save(); }   // 0.0.7b: always on
        else if (strncmp(c, "LFLTRIP ", 8) == 0) { flora::trip = c[8] == '1'; flora::tripSet = true; if (!flora::trip) flora::passN = 0; flora::save(); }
        else if (strcmp(c, "LFLSYNC") == 0) { if (!flora::ready) { sendToPhone("TDD1,flora,err,off"); return; } flora::sendSync(); sendToPhone("TDD1,flora,sent"); return; }
        else if (strncmp(c, "LFLSET ", 7) == 0) {
            FleetLora::Command cm; cm.cmd = FleetLora::SET; cm.target = strncmp(c + 7, "all", 3) == 0 ? 0 : (uint32_t)strtoul(c + 7, nullptr, 16);
            const char* a = strchr(c + 7, ' '); const char* b2 = a ? strchr(a + 1, ' ') : nullptr;
            if (!a || !b2) { sendToPhone("TDD1,flora,err,bad"); return; }
            cm.key = (uint8_t)atoi(a + 1); cm.val = (int16_t)atoi(b2 + 1);
            if (!FleetLora::setOk(cm.key, cm.val)) { sendToPhone("TDD1,flora,err,bad"); return; }
            if (!flora::ready) { sendToPhone(owner.hasFleet() ? "TDD1,flora,err,off" : "TDD1,flora,err,nofleet"); return; }
            uint8_t b[8]; const size_t bn = FleetLora::putCmd(cm, b, sizeof b);
            sendToPhone(bn && sendCmd(cm.target, b, bn) ? "TDD1,flora,sent" : "TDD1,flora,err,busy"); return;
        }
        else if (strncmp(c, "LFLSOS ", 7) == 0) {
            FleetLora::Sos so; char* e1; char* e2; so.lat5 = (int32_t)strtol(c + 7, &e1, 10); so.lon5 = (int32_t)strtol(e1, &e2, 10);
            if (e1 == c + 7 || e2 == e1) { sendToPhone("TDD1,flora,err,bad"); return; }
            while (*e2 == ' ') e2++;
            if (*e2) { char tx[121]; if (!gw::hexStr(e2, tx, sizeof tx)) { sendToPhone("TDD1,flora,err,bad"); return; } snprintf(so.text, sizeof so.text, "%s", tx); }
            if (!flora::ready) { sendToPhone(owner.hasFleet() ? "TDD1,flora,err,off" : "TDD1,flora,err,nofleet"); return; }
            uint8_t b[176]; const size_t bn = FleetLora::putSos(so, b, sizeof b);
            if (!bn) { sendToPhone("TDD1,flora,err,bad"); return; }
            const bool ok = flora::send(FleetLora::SOS, b, bn, true);
            if (ok) flora::sosToMesh(so);   // this detector may be the gateway itself
            sendToPhone(ok ? "TDD1,flora,sossent" : "TDD1,flora,err,busy"); return;
        }
        else if (strncmp(c, "LFLCMD ", 7) == 0) {
            FleetLora::Command cm; const char* sp = strchr(c + 7, ' ');
            cm.target = strncmp(c + 7, "all", 3) == 0 ? 0 : (uint32_t)strtoul(c + 7, nullptr, 16); cm.cmd = sp ? (uint8_t)atoi(sp + 1) : 0;
            uint8_t b[8]; const size_t bn = FleetLora::putCmd(cm, b, sizeof b);
            FleetLora::Command chk;
            if (!FleetLora::getCmd(b, bn, chk)) { sendToPhone("TDD1,flora,err,bad"); return; }
            if (!flora::ready) { sendToPhone(owner.hasFleet() ? "TDD1,flora,err,off" : "TDD1,flora,err,nofleet"); return; }
            sendToPhone(sendCmd(cm.target, b, bn) ? "TDD1,flora,sent" : "TDD1,flora,err,busy"); return;
        }
        flora::cfg(); return;
    }
    if (strncmp(c, "LNAME ", 6) == 0) {
        const char* bar = strchr(c + 6, '|');
        if (bar) { snprintf(longName, sizeof longName, "%.*s", (int)(bar - c - 6), c + 6); snprintf(shortName, sizeof shortName, "%.4s", bar + 1); }
        else snprintf(longName, sizeof longName, "%s", c + 6);
        Preferences pr; pr.begin("tdd", false); pr.putString("lname", longName); pr.putString("sname", shortName); pr.end();
        sendToPhone("TDD1,ltx,0,named"); return;
    }
    if (strcmp(c, "LHELLO") == 0) { if (!tag(nullptr, "hello")) reply(0, "busy"); return; }
    if (strcmp(c, "LCHAN?") == 0) { chanLine(); return; }
    if (strcmp(c, "LCH?") == 0) { chanList(); return; }   // fw 2.81
    if (strcmp(c, "LRADIO?") == 0) { radioLine(); return; }
    if (strcmp(c, "LFULL?") == 0) { fullLine(); return; }   // fw 2.82
    // fw 2.90 (owner picked quick replies; the master "Share my location" switch): set from the app, kept on the board
    if (strncmp(c, "LOCSHARE ", 9) == 0) { locShareOn = c[9] != '0'; Preferences pr; pr.begin("tdd", false); pr.putBool("lshr", locShareOn); pr.end(); return; }
    if (strncmp(c, "LQR ", 4) == 0 && c[4] >= '0' && c[4] < '0' + MeshUi::QR && (c[5] == ' ' || !c[5])) {   // LQR <i> <text> (empty: the default)
        char k[6]; snprintf(k, sizeof k, "qr%c", c[4]); char t[MeshUi::QR_LEN]; snprintf(t, sizeof t, "%s", c[5] ? c + 6 : "");
        for (char* q = t; *q; q++) if ((unsigned char)*q < 32) *q = ' ';
        Preferences pr; pr.begin("tdd", false); if (t[0]) pr.putString(k, t); else pr.remove(k); pr.end();
#if TD_MESH_UI
        meshpg::quickLoaded = false; redraw = true;
#endif
        return;
    }
    if (strncmp(c, "LFULL ", 6) == 0) {   // LFULL <on> <relay> <announce> <pos min> <approx> <telemetry> [<nbr> <hold> <hold private only>]
        int a = 0, b = 1, d = 1, pm = 0, ap = 1, t = 0, nb = 1, sf = 1, sp = 1;
        if (sscanf(c + 6, "%d %d %d %d %d %d %d %d %d", &a, &b, &d, &pm, &ap, &t, &nb, &sf, &sp) < 1) { sendToPhone("TDD1,lfull,error"); return; }
        nbrOn = nb != 0; sfOn = sf != 0; sfPriv = sp != 0;   // fw 2.89 (an older app sends 6 numbers: the private defaults)
        fullOn = a == 1; relayOn = b == 1; announceOn = d == 1; posMin = (uint16_t)(pm <= 0 ? 0 : pm < 15 ? 15 : pm > 720 ? 720 : pm);
        posApprox = ap != 0; telOn = t == 1; announceAt = posAt = telAt = 0;
        if (!fullOn) for (auto& p : pend) p.live = false;
        fullSave(); fullLine(); return;
    }
    if (strncmp(c, "LFOCUS ", 7) == 0 && c[7] >= '0' && c[7] <= '4') {   // fw 2.82: 0 messages, 1 balanced, 2 detection; fw 3.02: 3 MeshCore first, 4 shared
        LoraRx::focus((uint8_t)(c[7] - '0')); Preferences pr; pr.begin("tdd", false); pr.putUChar("lfocus", (uint8_t)(c[7] - '0')); pr.end(); fullLine(); return; }
    if (strncmp(c, "LRADIO ", 7) == 0) {   // fw 2.81: LRADIO <region> <preset>
        char rg[8] = "", pc[16] = ""; if (sscanf(c + 7, "%7s %15s", rg, pc) != 2 || !MeshRadio::region(rg) || !MeshRadio::preset(pc)) { sendToPhone("TDD1,lradio,error"); return; }
        snprintf(regCode, sizeof regCode, "%s", rg); snprintf(preCode, sizeof preCode, "%s", pc);
        Preferences pr; pr.begin("tdd", false); pr.putString("lreg", regCode); pr.putString("lpre", preCode); pr.end();
        applyRadio(); radioLine(); chanList(); return;
    }
    if (strncmp(c, "LACKS ", 6) == 0) {   // fw 2.81 (owner: receipts opt-in; they transmit)
        acksOn = c[6] == '1'; Preferences pr; pr.begin("tdd", false); pr.putBool("lacks", acksOn); pr.end(); radioLine(); return; }
    if (strncmp(c, "LCH ", 4) == 0 && c[4] >= '0' && c[4] <= '7' && c[5] == ' ') {   // fw 2.81: LCH <i> <name>|<key hex>, LCH <i> -
        const int i = c[4] - '0'; char kn[4], kk[4]; snprintf(kn, sizeof kn, "c%dn", i); snprintf(kk, sizeof kk, "c%dk", i);
        Preferences pr; pr.begin("tdd", false);
        if (strcmp(c + 6, "-") == 0) {
            chName[i][0] = 0; chPskN[i] = 0; pr.remove(kn); pr.remove(kk); if (i == 1) { pr.remove("lchan"); pr.remove("lpsk"); }
            pr.end(); makeKey(i); if (i == 0) applyRadio(); chanList(); return; }
        const char* bar = strchr(c + 6, '|'); uint8_t k[32]; size_t kl = 0; char nm[12] = "";
        if (bar && bar - c - 6 >= 0 && bar - c - 6 < 12) {
            snprintf(nm, sizeof nm, "%.*s", (int)(bar - c - 6), c + 6);
            const char* h = bar + 1; const size_t hl = strlen(h);
            if (hl % 2 == 0 && hl / 2 <= 32) for (size_t j = 0; j < hl / 2; j++) { char b[3] = {h[2 * j], h[2 * j + 1], 0}; k[kl++] = (uint8_t)strtoul(b, nullptr, 16); }
        }
        Lora::MeshKey nk;
        if (!Lora::meshKey(nm[0] ? nm : (i == 0 ? preset().name : ""), k, kl, nk)) { pr.end(); sendToPhone("TDD1,lch,error"); return; }
        snprintf(chName[i], sizeof chName[i], "%s", nm); memcpy(chPsk[i], k, kl); chPskN[i] = (uint8_t)kl;
        pr.putString(kn, chName[i]); pr.putBytes(kk, k, kl); pr.end(); memset(k, 0, sizeof k);
        makeKey(i); if (i == 0) applyRadio();   // the primary's name sets the frequency
        chanList(); return;
    }
    if (strncmp(c, "LTRACE ", 7) == 0 && strlen(c) >= 17 && c[8] == ' ') {   // fw 2.81: LTRACE <ch> <to>: transmits once, on tap
        const Lora::MeshKey* k; if (!pickChan(c + 7, k)) { reply(0, "nochan"); return; }
        const uint32_t to = hex8(c + 9), id = nextId++;
        uint8_t f[256]; const size_t n = Lora::meshBuildTraceroute(f, sizeof f, node, to, id, k);
        if (!n) { reply(id, "busy"); return; }
        queue(f, n, id, "traced"); return;
    }
    if (strncmp(c, "LWPT ", 5) == 0 && strlen(c) > 17 && c[6] == ' ' && c[15] == ' ') {   // fw 2.81: LWPT <ch> <to> <id> <lat> <lon> <expire> <name>|<desc>
        const Lora::MeshKey* k; if (!pickChan(c + 5, k)) { reply(0, "nochan"); return; }
        const uint32_t to = hex8(c + 7), id = nextId++;
        char* e = nullptr; const unsigned long wid = strtoul(c + 16, &e, 10);
        const double la = e ? strtod(e, &e) : 0; const double lo = e ? strtod(e, &e) : 0; const unsigned long ex = e ? strtoul(e, &e, 10) : 0;
        while (e && *e == ' ') e++;
        char nm[31] = "", ds[101] = ""; if (e) { const char* bar = strchr(e, '|'); if (bar) { snprintf(nm, sizeof nm, "%.*s", (int)(bar - e), e); snprintf(ds, sizeof ds, "%s", bar + 1); } else snprintf(nm, sizeof nm, "%s", e); }
        uint8_t f[256]; const size_t n = Lora::meshBuildWaypoint(f, sizeof f, node, to, id, (uint32_t)wid, la, lo, (uint32_t)ex, nm, ds, k);
        if (!n) { reply(id, "nopos"); return; }
        queue(f, n, id, "pinned"); return;
    }
    if (strncmp(c, "LTXR ", 5) == 0 && strlen(c) > 35 && c[6] == ' ' && c[15] == ' ' && c[24] == ' ' && c[26] == ' ') {   // fw 2.81: LTXR <ch> <to> <reply id> <0|1 emoji> <text>
        const uint32_t to = hex8(c + 7), rid = hex8(c + 16), id = nextId++;
        Lora::TxOpt o; o.wantAck = true; o.replyId = rid; o.emoji = c[25] == '1' ? 1 : 0;
        if (c[5] == '8') {   // fw 2.84 (Gemini 632): a reply or reaction to a direct message goes back encrypted to that
            // person (PKI), never on a channel; without their key it isn't sent at all
            const uint8_t* pk = keyOf(to);
            if (!pk || !hasX || to == 0 || to == 0xFFFFFFFF) { reply(0, "nokey"); return; }
            uint8_t d[240]; const size_t dn = Lora::encodeData(d, sizeof d, 1, (const uint8_t*)(c + 27), strnlen(c + 27, 200), o);
            uint8_t f[256]; const size_t n = dn ? Pki::buildDmData(f, sizeof f, node, to, id, (uint32_t)esp_random() | 1, d, dn, xpriv, pk, true) : 0;
            if (!n) { reply(id, "busy"); return; }
            tag(); queue(f, n, id, "sent");
#if TD_MESH_STORE
            if (!o.emoji) meshUi.addMsg(node, to, MeshUi::DM, 0, millis(), true, c + 27, id, rid);   // fw 2.90: the screen shows the app's replies too
#endif
            return;
        }
        const Lora::MeshKey* k; if (!pickChan(c + 5, k)) { reply(0, "nochan"); return; }
        uint8_t f[256]; const size_t n = Lora::meshBuildTextOpt(f, sizeof f, node, to, id, c + 27, k, o);
        if (!n) { reply(id, "busy"); return; }
        tag(k); queue(f, n, id, "sent");
#if TD_MESH_STORE
        if (!o.emoji) meshUi.addMsg(node, to, (uint8_t)(c[5] - '0'), 0, millis(), true, c + 27, id, rid);
#endif
        return;
    }
    if (strcmp(c, "LKEY?") == 0) {   // fw 2.43: the detector's public key, for the app to show
        char l[90] = "TDD1,lkey,"; for (int i = 0; i < 32; i++) snprintf(l + 10 + 2 * i, 3, "%02x", xpub[i]); sendToPhone(l); return; }
    if (strncmp(c, "LDM ", 4) == 0 && strlen(c) > 79 && c[12] == ' ' && c[77] == ' ') {   // fw 2.43: LDM <to> <their key hex> <text>
        char h[9]; memcpy(h, c + 4, 8); h[8] = 0;
        const uint32_t to = (uint32_t)strtoul(h, nullptr, 16), id = nextId++;
        uint8_t pk[32]; for (int i = 0; i < 32; i++) { char b[3] = {c[13 + 2 * i], c[14 + 2 * i], 0}; pk[i] = (uint8_t)strtoul(b, nullptr, 16); }
        if (to == 0 || to == 0xFFFFFFFF || !hasX) { reply(0, "nokey"); return; }
        uint8_t f[256]; const size_t n = Pki::buildDm(f, sizeof f, node, to, id, (uint32_t)esp_random() | 1, c + 78, xpriv, pk);
        if (!n) { reply(0, "nokey"); return; }
        rememberKey(to, pk);
        tag(); queue(f, n, id, "sent");   // the name tag (with our key) first, so they can answer privately
#if TD_MESH_STORE
        meshUi.addMsg(node, to, MeshUi::DM, 0, millis(), true, c + 78, id);   // fw 2.90
#endif
        return;
    }
    if (strncmp(c, "LCHAN ", 6) == 0) {   // fw 2.42 (fw 2.81: channel 1 of 8)
        char t[80]; snprintf(t, sizeof t, "LCH 1 %s", c + 6); command(t); chanLine(); return;
    }
    if (strncmp(c, "LTXC ", 5) == 0 && strlen(c) > 17 && c[6] == ' ' && c[15] == ' ') {   // fw 2.42: LTXC <ch> <to> <text>
        const Lora::MeshKey* k; if (!pickChan(c + 5, k)) { reply(0, "nochan"); return; }
        char h[9]; memcpy(h, c + 7, 8); h[8] = 0;
        const uint32_t to = (uint32_t)strtoul(h, nullptr, 16), id = nextId++;
        Lora::TxOpt o; o.wantAck = true;   // fw 2.81: delivered / relayed marks
        uint8_t f[256]; const size_t n = Lora::meshBuildTextOpt(f, sizeof f, node, to, id, c + 16, k, o);
        if (!n) { reply(id, "busy"); return; }
        tag(k); queue(f, n, id, "sent");
#if TD_MESH_STORE
        meshUi.addMsg(node, to, (uint8_t)(c[5] - '0'), 0, millis(), true, c + 16, id);   // fw 2.49 (fw 2.90: its channel and id): the board's Mesh tab shows the app's texts too
#endif
        return;
    }
    if (strncmp(c, "LPIN ", 5) == 0 && strlen(c) > 17 && c[6] == ' ' && c[15] == ' ') {   // fw 2.42: LPIN <ch> <to> <lat> <lon> [alt]
        const Lora::MeshKey* k; if (!pickChan(c + 5, k)) { reply(0, "nochan"); return; }
        char h[9]; memcpy(h, c + 7, 8); h[8] = 0;
        const uint32_t to = (uint32_t)strtoul(h, nullptr, 16), id = nextId++;
        char* e = nullptr; const double la = strtod(c + 16, &e); const double lo = e ? strtod(e, &e) : 0; const long alt = e ? strtol(e, nullptr, 10) : 0;
        uint8_t f[256]; const size_t n = Lora::meshBuildPosition(f, sizeof f, node, to, id, la, lo, (int32_t)alt, 0, k);
        if (!n) { reply(id, "nopos"); return; }
        queue(f, n, id, "pinned"); return;
    }
    if (strncmp(c, "LTX ", 4) == 0 && strlen(c) > 14 && c[12] == ' ') {
        char h[9]; memcpy(h, c + 4, 8); h[8] = 0;
        const uint32_t to = (uint32_t)strtoul(h, nullptr, 16), id = nextId++;
        Lora::TxOpt o; o.wantAck = true;
        uint8_t f[256]; const size_t n = Lora::meshBuildTextOpt(f, sizeof f, node, to, id, c + 13, &ch[0], o);
        if (!n) { reply(id, "busy"); return; }
        tag(); queue(f, n, id, "sent"); return;   // the name tag first (owner), then the text 2.1 s later
    }
#else
    if (strncmp(c, "LTX", 3) == 0 || strcmp(c, "LHELLO") == 0 || strncmp(c, "LPIN ", 5) == 0 || strncmp(c, "LDM ", 4) == 0) { reply(0, "noradio"); return; }
    if (strncmp(c, "LCHAN", 5) == 0) { sendToPhone("TDD1,lchan,noradio"); return; }
    if (strncmp(c, "LFULL", 5) == 0 || strncmp(c, "LFOCUS", 6) == 0) { reply(0, "noradio"); return; }
    if (strncmp(c, "LFL", 3) == 0) { sendToPhone("TDD1,flora,noradio"); return; }
    if (strncmp(c, "GW", 2) == 0) { sendToPhone("TDD1,gw,noradio"); return; }   // fw 2.95   // fw 2.94: hears the fleet through a LoRa sibling instead
    if (strncmp(c, "LCH", 3) == 0 || strncmp(c, "LRADIO", 6) == 0 || strncmp(c, "LTRACE", 6) == 0 || strncmp(c, "LWPT", 4) == 0 || strncmp(c, "LTXR", 4) == 0) { reply(0, "noradio"); return; }
#endif
}
// 0.0.17b (owner 10:33 AM: the detector's own screen menu): Fleet position (the app's "Share position between my Dash
// Detectors": 0 none, 2 exact, always inside the fleet's encryption) and a device SOS to the fleet
bool fleetPosOn() {
#if TD_HAS_LORA_RX
    return flora::pos != 0;
#else
    return false;
#endif
}
void fleetPosSet(bool on) {
#if TD_HAS_LORA_RX
    flora::pos = on ? 2 : 0; flora::save();
#endif
    sendToPhone(on ? "TDD1,flora,btn,pos,1" : "TDD1,flora,btn,pos,0");   // the app's switch follows (and tells the others)
}
/** Menu > SOS (owner 10:33 AM: "Send SOS with your exact location?", answered on the detector): this detector's exact
 *  place to the fleet over LoRa when it has one (its GPS, or the phone's last place); the phone gets TDD1,sos,on. */
void fleetSos() {
#if TD_HAS_LORA_RX
    double la, lo; if (!where(la, lo) || !flora::ready) return;
    char full[48]; snprintf(full, sizeof full, "SOS from %s", userName[0] ? userName : devId);
    char cmd[16 + 24 + 2 * 48]; int k = snprintf(cmd, sizeof cmd, "LFLSOS %ld %ld ", (long)lround(la * 1e5), (long)lround(lo * 1e5));
    for (const char* q = full; *q && k < (int)sizeof cmd - 3; q++) k += snprintf(cmd + k, sizeof cmd - k, "%02x", (unsigned char)*q);
    command(cmd);
#endif
}
}  // namespace ltx

// fw 2.36 (owner): the add-on receivers' findings, and camp tripwires: your own fixed-code 433 MHz sensors (PIR, door)
// learned with TRIP LEARN (the next code heard in 60 s), up to 8, saved. A learned one heard again is
// TDD1,trip,<code>,<band>,<dBm>. TRIP LIST / TRIP FORGET <code> / TRIP CLEAR. Everything else is passed on as is;
// all of it goes into the catch-up log while the phone is away (but the 30 s sweeps).
namespace trips {
uint32_t codes[8]; int n = 0; uint32_t learnUntil = 0;
void save() { Preferences pr; pr.begin("tdd", false); pr.putBytes("trips", codes, sizeof(uint32_t) * n); pr.putUChar("tripN", (uint8_t)n); pr.end(); }
void load() { Preferences pr; pr.begin("tdd", true); n = pr.getUChar("tripN", 0); if (n > 8) n = 8; if (n) pr.getBytes("trips", codes, sizeof(uint32_t) * n); pr.end(); }
void list() { char l[120]; int at = snprintf(l, sizeof l, "TDD1,trip,list,"); for (int i = 0; i < n; i++) at += snprintf(l + at, sizeof l - at, "%s%06lX", i ? ";" : "", (unsigned long)codes[i]); sendToPhone(l); }
void command(const char* c) {
    if (strcmp(c, "TRIP LEARN") == 0) { learnUntil = (millis() + 60000) | 1; sendToPhone("TDD1,trip,learning"); return; }
    if (strcmp(c, "TRIP CLEAR") == 0) { n = 0; save(); list(); return; }
    if (strncmp(c, "TRIP FORGET ", 12) == 0) { const uint32_t v = strtoul(c + 12, nullptr, 16);
        for (int i = 0; i < n; i++) if (codes[i] == v) { codes[i] = codes[--n]; break; } save(); list(); return; }
    list();
}
}  // namespace trips
void addonsLoop() {
    char l[300];
    for (int k = 0; k < 4 && Addons::poll(l, sizeof l); k++) {
        if (strncmp(l, "TDD1,rf,code,", 13) == 0) {
            const char* band = l + 13; const char* hx = strchr(band, ','); if (!hx) continue; hx++;
            const uint32_t v = strtoul(hx, nullptr, 16); const char* rs = strchr(hx, ',');
            if (trips::learnUntil && (int32_t)(millis() - trips::learnUntil) < 0) {
                bool have = false; for (int i = 0; i < trips::n; i++) have |= trips::codes[i] == v;
                if (!have && trips::n < 8) { trips::codes[trips::n++] = v; trips::save(); }
                trips::learnUntil = 0; char m[48]; snprintf(m, sizeof m, "TDD1,trip,learned,%06lX", (unsigned long)v); sendToPhone(m); trips::list(); continue;
            }
            for (int i = 0; i < trips::n; i++) if (trips::codes[i] == v) {
                snprintf(l, sizeof l, "TDD1,trip,%06lX,%.*s,%s", (unsigned long)v, (int)(hx - band - 1), band, rs ? rs + 1 : "0"); break; }
        }
        Serial.println(l);
        sendToPhone(l);   // fw 2.40: a guest hears it even while the owner is away
        if (!ownerHere() && strncmp(l, "TDD1,rf,sweep,", 14) != 0 && strncmp(l, "TDD1,tpms,", 10) != 0) logToSd(l);   // fw 2.38: no tire readings in the log
    }
}

#if TD_MESH_UI
/** fw 2.49: a text came in: the tab shows the count, a dark screen comes back on, and the Mesh tab redraws. */
void meshSeen() { if ((quietOff || screenOff) && autoWake()) setScreen(false); redraw = true; }   // fw 2.76
#elif TD_MESH_STORE
/** fw 2.91 (owner: read-only messages on the OLED boards; "i dont want the screen to wake if connected to bluetooth. If
 *  the device is operating independently then wake the screen"): away from the paired phone, a new text wakes the screen
 *  on the Messages page; with the phone connected the screen stays as it is (the app shows the text). */
void meshSeen() {
#if TD_HAS_OLED
    if (autoWake()) { const uint32_t now = millis(); oledPage = statusMsgPage(Addons::hasNfc() || Addons::hasIr()); oledPageAt = now; oledWake(now); }
#endif
}
#endif
#if TD_HAS_LORA_RX
// fw 3.02 (owner: the Dash Detector as "a detector, a meshtastic radio, and a meshcore radio at the same time"; picked
// channel texts, direct messages, adverts and contacts, repeating for others; "keep the same rules for not sending
// location unless confirmed by user"). A MeshCore chat node on the same radio (core/meshcore: frames, crypto, host
// tested against published MeshCore packets). What it sends by itself: ACKs for direct texts to it, repeats (while
// MeshCore is this detector's role or shared) and an advert with its name only, never a place, every 3 h in those
// roles. A place goes out only in an advert the app sends after the owner confirmed it (MCADV 1 <lat> <lon>).
// Commands (owner; MCTX also for a guest with the texts permission, carrying its name):
//   MC?                       identity, channels, contacts
//   MCNAME <name>             the name in adverts and channel texts
//   MCTX <ch 0-4> <id8> <text>   a channel text (0 is MeshCore's Public channel)
//   MCDM <pub12> <id8> <text>    a direct text to a contact (3 tries, waits for the ACK)
//   MCADV 0 | MCADV 1 <lat6> <lon6>   an advert now: no place, or the place the owner confirmed
//   MCCH <1-4> #name | MCCH <1-4> <32 hex> <name> | MCCH <1-4> -   hashtag, private, remove
//   MCREP <0|1>               repeat for others (default on; only while listening mostly on MeshCore)
// Lines: TDD1,mcid / mcch / mccon / mcmsg / mcdm / mcsent / mcadv (see each below).
namespace mc {
uint8_t seed[32], pub[32]; bool ready = false, repeatOn = true; char name[33] = "";
struct Ch { bool used = false; char name[17] = ""; MeshCore::Channel c; };
constexpr int NCH = 5; Ch ch[NCH];
struct Contact { uint8_t pub[32]; char name[25]; uint8_t kind; uint32_t heard; bool hasLoc; int32_t lat6, lon6; bool sec; uint8_t secret[32]; };
constexpr int NCON = 24; TD_PSRAM Contact con[NCON]; int conN = 0; bool conDirty = false; uint32_t conSavedAt = 0;
uint8_t seen[48][8]; int seenNext = 0;
struct Q { uint8_t f[255]; uint8_t n; uint32_t due, since; uint32_t id; bool tell; };
constexpr int NQ = 6; Q q[NQ]; int qN = 0;
struct Pend { bool live = false; int c = -1; uint32_t id = 0, ts = 0, next = 0; uint8_t tries = 0; uint32_t acks[3] = {0, 0, 0}; char text[150] = ""; };
Pend pend[3];
uint32_t advAt = 0, verifyAt = 0;
bool mcRole() { const uint8_t f = LoraRx::focusOf(); return f == 3 || f == 4; }
uint32_t nowTs() { return epochBase ? (uint32_t)(epochBase + (long)(millis() / 1000)) : 1700000000u + millis() / 1000; }
void hex(const uint8_t* b, size_t n, char* out) { for (size_t i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02x", b[i]); }
bool unhex(const char* s, uint8_t* out, size_t n) {
    for (size_t i = 0; i < n; i++) { unsigned v; if (!isxdigit((unsigned char)s[2 * i]) || !isxdigit((unsigned char)s[2 * i + 1]) || sscanf(s + 2 * i, "%2x", &v) != 1) return false; out[i] = (uint8_t)v; }
    return true;
}
void markSeen(const uint8_t* f, size_t n) { MeshCore::Packet p; if (MeshCore::parse(f, n, p)) { MeshCore::packetHash(p, seen[seenNext]); seenNext = (seenNext + 1) % 48; } }
bool wasSeen(const MeshCore::Packet& p) {
    uint8_t h[8]; MeshCore::packetHash(p, h);
    for (auto& s : seen) if (memcmp(s, h, 8) == 0) return true;
    memcpy(seen[seenNext], h, 8); seenNext = (seenNext + 1) % 48; return false;
}
bool enqueue(const uint8_t* f, size_t n, uint32_t delayMs, uint32_t id, bool tell) {
    if (!n || n > 255 || qN >= NQ) return false;
    Q& o = q[qN++]; memcpy(o.f, f, n); o.n = (uint8_t)n; o.due = millis() + delayMs; o.since = millis(); o.id = id; o.tell = tell;
    markSeen(f, n); return true;
}
void sent(uint32_t id, const char* how) { char l[48]; snprintf(l, sizeof l, "TDD1,mcsent,%08lx,%s", (unsigned long)id, how); sendToOwner(l); }
// 0.0.4b (Gemini idea 6): Detector Fleet over MeshCore. Where MeshCore repeaters are about (one heard in the last 30 min)
// and this detector listens to MeshCore (its role), each sealed fleet message also goes out as MeshCore GRP_DATA on a
// private channel made from the fleet's channel key. Repeaters pass it on without reading it; a detector that hears it
// hands the sealed message to the same handler as LoRa (replay and duplicate checks included), so either path is fine.
bool repeaterNear() { for (int i = 0; i < conN; i++) if (con[i].kind == MeshCore::K_REPEATER && con[i].heard && millis() - con[i].heard < 1800000UL) return true; return false; }
bool fleetCh(MeshCore::Channel& c) { if (!ltx::flora::ready) return false; MeshCore::channelFromKey(c, ltx::flora::keys.chan, 16); return true; }
void fleetOut(const uint8_t* m, size_t mn) {
    if (!ready || !mcRole() || !repeaterNear() || mn > MeshCore::GROUP_DATA_MAX) return;
    MeshCore::Channel c; if (!fleetCh(c)) return;
    uint8_t f[255]; const size_t fn = MeshCore::groupData(f, sizeof f, c, m, mn);
    if (fn) enqueue(f, fn, 200 + esp_random() % 800, 0, false);
}
void pumpQ() {
    for (int i = 0; i < qN; i++) {
        Q& o = q[i]; if ((int32_t)(millis() - o.due) < 0) continue;
        const bool ok = LoraRx::sendCore(o.f, o.n);
        if (!ok && millis() - o.since < 10000) { o.due = millis() + 400; return; }   // radio busy: again shortly, up to 10 s
        if (o.tell) sent(o.id, ok ? "sent" : "busy");
        for (int k = i + 1; k < qN; k++) q[k - 1] = q[k];
        qN--; return;   // one frame per pass
    }
}
// ---------------------------------------------------------------- saved state
void saveCh() {
    uint8_t b[(NCH - 1) * (1 + 16 + 32)] = {0}; size_t at = 0;
    for (int i = 1; i < NCH; i++) { b[at] = ch[i].used ? ch[i].c.keyLen : 0; memcpy(b + at + 1, ch[i].name, 16); memcpy(b + at + 17, ch[i].c.secret, 32); at += 49; }
    Preferences pr; pr.begin("tdd", false); pr.putBytes("mcch", b, sizeof b); pr.end();
}
void saveCon() {
    static uint8_t b[NCON * 58]; size_t at = 0;
    for (int i = 0; i < conN; i++) { memcpy(b + at, con[i].pub, 32); memcpy(b + at + 32, con[i].name, 25); b[at + 57] = con[i].kind; at += 58; }
    Preferences pr; pr.begin("tdd", false); pr.putBytes("mccon", b, at); pr.end(); conDirty = false; conSavedAt = millis();
}
void load() {
    Preferences pr; pr.begin("tdd", false);
    if (pr.getBytes("mcseed", seed, 32) != 32) { for (int i = 0; i < 32; i += 4) { const uint32_t r = esp_random(); memcpy(seed + i, &r, 4); } pr.putBytes("mcseed", seed, 32); }
    Ed25519::publicKey(pub, seed);
    pr.getString("mcname", name, sizeof name);
    repeatOn = pr.getBool("mcrep", true);
    uint8_t b[(NCH - 1) * 49];
    if (pr.getBytes("mcch", b, sizeof b) == sizeof b)
        for (int i = 1; i < NCH; i++) { const uint8_t* e = b + (i - 1) * 49; if (e[0] == 16 || e[0] == 32) { ch[i].used = true; memcpy(ch[i].name, e + 1, 16); ch[i].name[16] = 0; MeshCore::channelFromKey(ch[i].c, e + 17, e[0]); } }
    static uint8_t cb[NCON * 58]; const size_t cn = pr.getBytes("mccon", cb, sizeof cb);
    for (size_t at = 0; at + 58 <= cn && conN < NCON; at += 58) {
        Contact& c = con[conN++]; memset(&c, 0, sizeof c); memcpy(c.pub, cb + at, 32); memcpy(c.name, cb + at + 32, 25); c.name[24] = 0; c.kind = cb[at + 57]; }
    pr.end();
    ch[0].used = true; snprintf(ch[0].name, sizeof ch[0].name, "Public"); MeshCore::channelPublic(ch[0].c);
    ready = true;
}
const char* myName() {
    static char d[33];
    if (name[0]) return name;
    if (ltx::longName[0]) { snprintf(d, sizeof d, "%s", ltx::longName); return d; }
    snprintf(d, sizeof d, "Dash %02X%02X", pub[30], pub[31]); return d;
}
// ---------------------------------------------------------------- lines to the phone
void idLine() {
    char h[65]; hex(pub, 32, h); char l[160];
    snprintf(l, sizeof l, "TDD1,mcid,%s,%d,%d,%d,%s", h, repeatOn ? 1 : 0, LoraRx::focusOf(), mcRole() ? 1 : 0, myName()); sendToOwner(l);
}
void chLine(int i) {
    char l[80]; if (!ch[i].used) snprintf(l, sizeof l, "TDD1,mcch,%d,-", i);
    else snprintf(l, sizeof l, "TDD1,mcch,%d,%02x,%s", i, ch[i].c.hash, ch[i].name);
    sendToOwner(l);
}
void conLine(const Contact& c) {
    char h[13]; hex(c.pub, 6, h); char l[140];
    const uint32_t ago = c.heard ? (millis() - c.heard) / 1000 : 0xFFFFFFFF;
    if (c.hasLoc) snprintf(l, sizeof l, "TDD1,mccon,%s,%u,%ld,%.5f,%.5f,%s", h, c.kind, (long)(ago == 0xFFFFFFFF ? -1 : (long)ago), c.lat6 / 1e6, c.lon6 / 1e6, c.name);
    else snprintf(l, sizeof l, "TDD1,mccon,%s,%u,%ld,,,%s", h, c.kind, (long)(ago == 0xFFFFFFFF ? -1 : (long)ago), c.name);
    sendToOwner(l);
}
int byPrefix(const uint8_t* p6) { for (int i = 0; i < conN; i++) if (memcmp(con[i].pub, p6, 6) == 0) return i; return -1; }
const uint8_t* secretOf(Contact& c) {
    if (!c.sec) { if (!Ed25519::shared(c.secret, seed, c.pub)) return nullptr; c.sec = true; }
    return c.secret;
}
// ---------------------------------------------------------------- sending
void advertNow(bool loc, int32_t lat6, int32_t lon6) {
    uint8_t f[255]; const size_t n = MeshCore::advert(f, sizeof f, seed, pub, nowTs(), MeshCore::K_CHAT, myName(), loc, lat6, lon6);
    enqueue(f, n, 0, 0, false); advAt = millis();
}
void sendDmTry(Pend& p) {
    Contact& c = con[p.c]; const uint8_t* s = secretOf(c); if (!s) { sent(p.id, "failed"); p.live = false; return; }
    uint8_t f[255]; uint32_t a = 0;
    const size_t n = MeshCore::directText(f, sizeof f, s, c.pub[0], pub, p.ts, p.tries, p.text, nullptr, 0, &a);
    if (!n) { sent(p.id, "failed"); p.live = false; return; }
    p.acks[p.tries] = a; p.tries++; p.next = millis() + 12000;
    enqueue(f, n, 0, p.id, p.tries == 1);
}
// ---------------------------------------------------------------- hearing
void rx(const uint8_t* f, size_t n, int rssi, int snr) {
    if (!ready) return;
    MeshCore::Packet p; if (!MeshCore::parse(f, n, p) || wasSeen(p)) return;
    const char* tdd = nullptr; (void)tdd;
    if (p.type == MeshCore::T_ADVERT) {
        if (millis() - verifyAt < 800) return;   // a signature check takes a while: at most about one a second
        verifyAt = millis(); MeshCore::Advert a;
        if (!MeshCore::openAdvert(p, a) || memcmp(a.pub, pub, 32) == 0) return;
        int i = -1; for (int k = 0; k < conN; k++) if (memcmp(con[k].pub, a.pub, 32) == 0) { i = k; break; }
        if (i < 0) {   // new: the oldest heard makes room when full
            if (conN < NCON) i = conN++;
            else { i = 0; for (int k = 1; k < conN; k++) if (con[k].heard < con[i].heard) i = k; }
            memset(&con[i], 0, sizeof con[i]); memcpy(con[i].pub, a.pub, 32); conDirty = true;
        }
        Contact& c = con[i];
        if (strncmp(c.name, a.name, 24) != 0) { snprintf(c.name, sizeof c.name, "%s", a.name); conDirty = true; }
        if (c.kind != a.kind) { c.kind = a.kind; conDirty = true; }
        c.heard = millis() | 1; c.hasLoc = a.hasLoc; c.lat6 = a.lat6; c.lon6 = a.lon6;
        char h[13]; hex(a.pub, 6, h); char l[100];
        snprintf(l, sizeof l, "TDD1,mcadv,%s,%u,%d,%d,%s", h, a.kind, rssi, snr, c.name); sendToOwner(l);
        conLine(c);
    } else if (p.type == MeshCore::T_GRP_DATA) {   // 0.0.4b: a Detector Fleet message that came over MeshCore
        MeshCore::Channel c; uint8_t m[MeshCore::GROUP_DATA_MAX]; size_t mn = 0;
        uint8_t ty; uint32_t from, ctr;
        if (!fleetCh(c) || !MeshCore::openGroupData(p, c, m, sizeof m, mn) || !WifiLink::idOf(m, mn, ty, from, ctr)) return;
        uint8_t fr[256]; Lora::TxOpt o; o.hops = 0;   // wrapped as if heard over Meshtastic: the same checks, never relayed from there
        const size_t fn = Lora::meshFrame(fr, sizeof fr, from, 0xFFFFFFFF, esp_random(), FleetLora::PORT, m, mn, &ltx::flora::chKey, o);
        if (fn) ltx::floraRx(fr, fn, rssi, snr);
    } else if (p.type == MeshCore::T_GRP_TXT) {
        for (int i = 0; i < NCH; i++) {
            if (!ch[i].used) continue; uint32_t ts = 0; char t[180];
            if (!MeshCore::openGroup(p, ch[i].c, ts, t, sizeof t)) continue;
            char l[260]; snprintf(l, sizeof l, "TDD1,mcmsg,%d,%lu,%d,%d,%u,%s", i, (unsigned long)ts, rssi, snr, p.count, t);
            sendToOwner(l); if (!ownerHere()) logToSd(l);
            break;
        }
    } else if (p.type == MeshCore::T_TXT && p.payloadLen >= 2 && p.payload[0] == pub[0]) {
        for (int i = 0; i < conN; i++) {
            if (con[i].pub[0] != p.payload[1]) continue;
            const uint8_t* s = secretOf(con[i]); if (!s) continue;
            uint32_t ts = 0; uint8_t att = 0; char t[180]; uint8_t plain[200]; size_t pl = 0;
            if (!MeshCore::openDirect(p, pub[0], s, ts, att, t, sizeof t, plain, &pl)) continue;
            uint8_t af[32]; const size_t an = MeshCore::ack(af, sizeof af, MeshCore::ackOf(plain, pl, con[i].pub));
            enqueue(af, an, 200 + esp_random() % 400, 0, false);   // the ACK the sender waits for
            static uint32_t lastTs = 0; static int lastC = -1;
            if (ts == lastTs && i == lastC) return;   // a retry of the text already shown
            lastTs = ts; lastC = i;
            char h[13]; hex(con[i].pub, 6, h); char l[260];
            snprintf(l, sizeof l, "TDD1,mcdm,%s,%lu,%d,%d,%s", h, (unsigned long)ts, rssi, snr, t);
            sendToOwner(l); if (!ownerHere()) logToSd(l);
            con[i].heard = millis() | 1;
            return;
        }
    } else if (p.type == MeshCore::T_ACK) {
        uint32_t crc = 0;
        if (MeshCore::openAck(p, crc)) for (auto& d : pend) if (d.live) for (int k = 0; k < d.tries; k++) if (d.acks[k] == crc) { sent(d.id, "ack"); d.live = false; return; }
    }
    // repeating for others: only while this detector listens mostly on MeshCore (else it hears too little to help)
    if (repeatOn && mcRole()) {
        uint8_t o[255]; const size_t m = MeshCore::forward(f, n, pub[0], o, sizeof o);
        if (m && (!p.flood() || p.count < 8)) enqueue(o, m, 300 + esp_random() % 1500, 0, false);
    }
}
void tick(uint32_t now) {
    if (!ready) return;
    pumpQ();
    for (auto& d : pend) if (d.live && (int32_t)(now - d.next) >= 0) { if (d.tries >= 3) { sent(d.id, "failed"); d.live = false; } else sendDmTry(d); }
    if (mcRole() && (!advAt || now - advAt > 3UL * 3600 * 1000)) advertNow(false, 0, 0);   // name only, never a place
    if (conDirty && now - conSavedAt > 60000) saveCon();
}
// ---------------------------------------------------------------- commands
void command(const char* c) {
    if (!ready) return;
    if (strcmp(c, "MC?") == 0) { idLine(); for (int i = 0; i < NCH; i++) chLine(i); for (int i = 0; i < conN; i++) conLine(con[i]); return; }
    if (strncmp(c, "MCNAME ", 7) == 0) {
        size_t j = 0; for (const char* s = c + 7; *s && j < 32; s++) name[j++] = (*s == ',' || (unsigned char)*s < 32) ? ' ' : *s;
        name[j] = 0; Preferences pr; pr.begin("tdd", false); pr.putString("mcname", name); pr.end(); idLine(); return; }
    if (strncmp(c, "MCREP ", 6) == 0) { repeatOn = c[6] == '1'; Preferences pr; pr.begin("tdd", false); pr.putBool("mcrep", repeatOn); pr.end(); idLine(); return; }
    if (strncmp(c, "MCTX ", 5) == 0 && c[5] >= '0' && c[5] <= '4' && c[6] == ' ' && strlen(c) > 16 && c[15] == ' ') {
        const int i = c[5] - '0'; const uint32_t id = strtoul(c + 7, nullptr, 16);
        if (!ch[i].used) { sent(id, "nochannel"); return; }
        uint8_t f[255]; const size_t n = MeshCore::groupText(f, sizeof f, ch[i].c, nowTs(), myName(), c + 16);
        if (!n) { sent(id, "toolong"); return; }
        if (!enqueue(f, n, 0, id, true)) sent(id, "busy");
        return;
    }
    if (strncmp(c, "MCDM ", 5) == 0 && strlen(c) > 28 && c[17] == ' ' && c[26] == ' ') {
        uint8_t p6[6]; const uint32_t id = strtoul(c + 18, nullptr, 16);
        const int k = unhex(c + 5, p6, 6) ? byPrefix(p6) : -1;
        if (k < 0) { sent(id, "nocontact"); return; }
        Pend* d = nullptr; for (auto& x : pend) if (!x.live) { d = &x; break; }
        if (!d) { sent(id, "busy"); return; }
        d->live = true; d->c = k; d->id = id; d->ts = nowTs(); d->tries = 0; snprintf(d->text, sizeof d->text, "%s", c + 27);
        sendDmTry(*d); return;
    }
    if (strncmp(c, "MCADV ", 6) == 0) {
        long la = 0, lo = 0;
        if (c[6] == '1' && sscanf(c + 8, "%ld %ld", &la, &lo) == 2 && la >= -90000000 && la <= 90000000 && lo >= -180000000 && lo <= 180000000)
            advertNow(true, (int32_t)la, (int32_t)lo);   // the app asked the owner first
        else advertNow(false, 0, 0);
        sendToOwner("TDD1,mcadvsent"); return;
    }
    if (strncmp(c, "MCCH ", 5) == 0 && c[5] >= '1' && c[5] <= '4' && c[6] == ' ') {
        const int i = c[5] - '0'; const char* a = c + 7;
        if (strcmp(a, "-") == 0) ch[i].used = false;
        else if (a[0] == '#' && strlen(a) > 1 && strlen(a) <= 16) { ch[i].used = true; snprintf(ch[i].name, sizeof ch[i].name, "%s", a); MeshCore::channelHashtag(ch[i].c, a); }
        else { uint8_t k[16]; if (strlen(a) < 34 || a[32] != ' ' || !unhex(a, k, 16)) { sendToOwner("TDD1,mcch,error"); return; }
            ch[i].used = true; snprintf(ch[i].name, sizeof ch[i].name, "%.16s", a + 33); MeshCore::channelFromKey(ch[i].c, k, 16); }
        saveCh(); chLine(i); return;
    }
}
}  // namespace mc
#endif

// fw 2.16 (owner): what the LoRa radio hears goes to the phone like any detection (report() limits repeats)
struct MeshName { uint32_t node; char name[17]; };
MeshName meshNames[32]; int meshNameNext = 0;
const char* meshNameOf(uint32_t node) { for (auto& m : meshNames) if (m.node == node && node) return m.name; return nullptr; }
void loraLoop() {
#if TD_HAS_LORA_RX
    static LoraRx::Frame f;
    for (int k = 0; k < 4 && LoraRx::poll(f); k++) {
        Det::Result r; uint8_t mac[6];
        if (f.src == LoraRx::Src::MESHCORE) {
            mc::rx(f.data, f.len, f.rssi, f.snr);   // fw 3.02: texts, contacts, ACKs, repeating
            Lora::McAdvert a;
            if (!Lora::meshcoreAdvert(f.data, f.len, a)) continue;
            r.kind = Det::Kind::MESHCORE;
            Lora::meshcoreDetail(r.detail, sizeof r.detail, a);
            Lora::meshcoreMac(a.id, mac);
        } else if (f.src == LoraRx::Src::MESH) {
            ltx::relayHeard(f.data, f.len);   // fw 2.82: only with the full node switch and relaying on
            if (Pki::isDmTo(f.data, f.len, ltx::node)) {   // fw 2.43: a direct message to the detector
                const uint32_t from = (uint32_t)f.data[4] | (uint32_t)f.data[5] << 8 | (uint32_t)f.data[6] << 16 | (uint32_t)f.data[7] << 24;
                const uint32_t pid = (uint32_t)f.data[8] | (uint32_t)f.data[9] << 8 | (uint32_t)f.data[10] << 16 | (uint32_t)f.data[11] << 24;
                const uint8_t* pk = ltx::keyOf(from); uint8_t dd[256]; size_t dl = 0; Lora::MeshHeard dh;
                // fw 2.81: the whole Data message (texts, replies, reactions, receipts)
                const bool opened = pk && ltx::hasX && Pki::openDmData(f.data, f.len, ltx::xpriv, pk, dd, &dl) && Lora::parseData(dd, dl, dh);
                const char* t = dh.text;
                if (opened) {
                    const int hops = (f.data[12] >> 5) >= (f.data[12] & 7) && (f.data[12] >> 5) ? (f.data[12] >> 5) - (f.data[12] & 7) : -1;
                    ltx::heardNode(from, f.rssi, f.snr, hops, 8);
                    ltx::ackDm(from, pid, (f.data[12] >> 3) & 1, pk);   // only with receipts turned on
                    if (dh.routing && dh.requestId) {   // a receipt for our direct message
                        char l[48]; snprintf(l, sizeof l, "TDD1,ltx,%08lx,%s", (unsigned long)dh.requestId, dh.routeError == 0 ? "delivered" : "failed");
                        sendToOwner(l);
                    } else if (dh.port == 1 && t[0]) {
                        char l[340]; snprintf(l, sizeof l, "TDD1,lmsg,8,%08lx,%08lx,%08lx,%d,%d,%d,%08lx,%lu,%s", (unsigned long)from, (unsigned long)ltx::node,
                            (unsigned long)pid, (int)f.rssi, (int)f.snr, hops, (unsigned long)dh.replyId, (unsigned long)dh.emoji, t);
                        sendToOwner(l); if (!ownerHere()) logToSd(l);
                    }
                }
                if (opened && dh.port == 1 && t[0] && !dh.emoji) {
                    char l[320]; snprintf(l, sizeof l, "TDD1,ldm,%08lx,%08lx,%08lx,%d,%02x%02x%02x%02x,%s", (unsigned long)from, (unsigned long)ltx::node,
                        (unsigned long)pid, (int)f.rssi, pk[0], pk[1], pk[2], pk[3], t);
                    sendToOwner(l); if (!ownerHere()) logToSd(l);
#if TD_MESH_STORE
                    meshUi.heard(from, f.rssi, millis()); if (meshUi.addMsg(from, ltx::node, MeshUi::DM, f.rssi, millis(), false, t, pid, dh.replyId)) meshSeen();
#endif
                } else if (!pk) { char l[48]; snprintf(l, sizeof l, "TDD1,ldm?,%08lx", (unsigned long)from); sendToOwner(l); }
                continue;
            }
            if (ltx::floraRx(f.data, f.len, f.rssi, f.snr)) continue;   // fw 2.94: the fleet's own channel
            Lora::MeshHeard h;
            if (!Lora::meshParseKeys(f.data, f.len, h, ltx::ch, ltx::NCH)) continue;   // fw 2.81: eight channels
            // fw 2.95: texts only (never positions) up to the internet; fw 3.01: only when the sender allowed it (ok_to_mqtt)
            if (h.decoded && h.port == 1 && h.text[0] && h.channel >= 1 && h.okMqtt) ltx::gwHeard(f.data, f.len, h.channel);
#if TD_HAS_MESH
            if (h.from == meshLink.myNode()) continue;   // our own Meshtastic board
#endif
            if (h.from == ltx::node) {   // fw 2.35: our own (heard back from a relaying radio)
                // fw 2.81: our text to everyone, passed on by another radio: Meshtastic counts that as delivered
                if (h.decoded && h.port == 1 && h.to == 0xFFFFFFFF) { char l[40]; snprintf(l, sizeof l, "TDD1,ltx,%08lx,relayed", (unsigned long)h.id); sendToOwner(l); }
                continue;
            }
            // fw 2.81 (owner: built-in Meshtastic): the node list, receipts, telemetry, waypoints and traceroute answers.
            // Nothing here transmits except a receipt, and only with receipts turned on.
            ltx::heardNode(h.from, f.rssi, f.snr, h.hops(), h.decoded ? h.channel : 9);
            if (h.decoded) ltx::ackIf(h, ltx::chanKey(h.channel));
            if (h.decoded) ltx::answer(h, ltx::chanKey(h.channel));   // fw 2.82: full node only
            if (h.decoded) { ltx::sf::store(h); ltx::sf::answer(h); }   // fw 2.88: store and forward (full node only)
            if (h.decoded && h.routing && h.to == ltx::node && h.requestId) {
                char l[48]; snprintf(l, sizeof l, "TDD1,ltx,%08lx,%s", (unsigned long)h.requestId, h.routeError == 0 ? "delivered" : "failed");
                sendToOwner(l);
            }
            if (h.decoded && (h.hasDev || h.hasEnv)) {
                char l[120], b[8] = "-", v[10] = "-", t[10] = "-", hu[10] = "-", pr[10] = "-";
                if (h.hasDev && h.battery >= 0) snprintf(b, sizeof b, "%d", h.battery);
                if (h.hasDev && h.voltage > 0) snprintf(v, sizeof v, "%.2f", h.voltage);
                if (h.hasTemp) snprintf(t, sizeof t, "%.1f", h.tempC);
                if (h.hasHum) snprintf(hu, sizeof hu, "%.0f", h.humidity);
                if (h.hasPress) snprintf(pr, sizeof pr, "%.0f", h.pressure);
                snprintf(l, sizeof l, "TDD1,mtel,%08lx,%s,%s,%s,%s,%s", (unsigned long)h.from, b, v, t, hu, pr);
                sendToPhone(l); if (!ownerHere()) logToSd(l);
            }
            if (h.decoded && h.hasWpt) {
                char l[220]; snprintf(l, sizeof l, "TDD1,mwpt,%d,%08lx,%lu,%.6f,%.6f,%lu,%s|%s", (int)h.channel, (unsigned long)h.from, (unsigned long)h.wptId,
                    h.wptLat, h.wptLon, (unsigned long)h.wptExpire, h.wptName, h.wptDesc);
                sendToPhone(l); if (!ownerHere()) logToSd(l);
            }
            if (h.decoded && h.port == 70 && h.to == ltx::node && h.requestId) {   // the answer to our traceroute
                char l[200]; int at = snprintf(l, sizeof l, "TDD1,mroute,%08lx,%08lx,", (unsigned long)h.from, (unsigned long)h.requestId);
                for (int i = 0; i < h.routeN && at < (int)sizeof l - 12; i++) at += snprintf(l + at, sizeof l - at, "%s%08lx", i ? ";" : "", (unsigned long)h.route[i]);
                at += snprintf(l + at, sizeof l - at, ",");
                for (int i = 0; i < h.backN && at < (int)sizeof l - 12; i++) at += snprintf(l + at, sizeof l - at, "%s%08lx", i ? ";" : "", (unsigned long)h.back[i]);
                sendToOwner(l);
            }
#if TD_MESH_STORE
            {   // fw 2.49: the Mesh tab's nodes, texts and positions
                const uint32_t t = millis(); meshUi.heard(h.from, f.rssi, t);
                // fw 2.90: its channel (0-7), id and what it replies to; reactions (emoji) aren't shown as texts
                if (h.decoded && h.port == 1 && h.text[0] && !h.emoji && h.from != ltx::node && (h.to == 0xFFFFFFFF || h.to == ltx::node)
                    && meshUi.addMsg(h.from, h.to, h.to == ltx::node ? MeshUi::DM : (uint8_t)(h.channel > 7 ? 0 : h.channel), f.rssi, t, false, h.text, h.id, h.replyId)) meshSeen();
                if (h.decoded && h.port == 4 && (h.shortName[0] || h.longName[0])) meshUi.name(h.from, h.longName, h.shortName, t);
                if (h.decoded && h.port == 3 && h.hasPos) meshUi.pos(h.from, h.lat, h.lon, t);
                if (page == Page::MESH) redraw = true;
            }
#endif
            if (h.decoded && h.port == 1 && h.text[0]) {   // fw 2.81: every channel, with hops, reply and reaction
                // fw 3.01: the sender allowed the internet (ok_to_mqtt): said first, so the phone may pass it on (MeshMqtt)
                if (h.okMqtt) { char q[48]; snprintf(q, sizeof q, "TDD1,lmqok,%08lx,%08lx", (unsigned long)h.from, (unsigned long)h.id); sendToPhone(q); }
                char l[340]; snprintf(l, sizeof l, "TDD1,lmsg,%d,%08lx,%08lx,%08lx,%d,%d,%d,%08lx,%lu,%s", (int)h.channel, (unsigned long)h.from, (unsigned long)h.to,
                    (unsigned long)h.id, (int)f.rssi, (int)f.snr, h.hops(), (unsigned long)h.replyId, (unsigned long)h.emoji, h.text);
                sendToPhone(l); if (!ownerHere()) logToSd(l);
            }
            if (h.decoded && h.port == 1 && h.text[0] && h.channel <= 1 && !h.emoji) {   // fw 2.35: a text, for older apps' messages
                char l[300]; snprintf(l, sizeof l, h.channel ? "TDD1,ltextp,%08lx,%08lx,%08lx,%d,%s" : "TDD1,ltext,%08lx,%08lx,%08lx,%d,%s", (unsigned long)h.from, (unsigned long)h.to,
                    (unsigned long)h.id, (int)f.rssi, h.text);
                sendToPhone(l); if (!ownerHere()) logToSd(l);   // fw 2.40: the guest too
            }
            if (h.decoded && h.port == 4 && h.hasKey) ltx::rememberKey(h.from, h.pubKey);   // fw 2.43: to open their DMs
            if (h.decoded && h.port == 4 && (h.shortName[0] || h.longName[0])) {   // fw 2.35: a name tag (and its key)
                char k[65] = "-"; if (h.hasKey) for (int i = 0; i < 32; i++) snprintf(k + 2 * i, 3, "%02x", h.pubKey[i]);
                char l[180]; snprintf(l, sizeof l, "TDD1,lnode,%08lx,%s|%s,%s", (unsigned long)h.from, h.longName, h.shortName, k);
                sendToPhone(l); if (!ownerHere()) logToSd(l);   // fw 2.40: the guest too
            }
            if (h.decoded && h.port == 3 && h.hasPos) {   // fw 2.42: where it is, for the phone's map
                char l[96]; snprintf(l, sizeof l, "TDD1,lpos,%08lx,%d,%.5f,%.5f", (unsigned long)h.from, (int)h.channel, h.lat, h.lon);
                sendToPhone(l); if (!ownerHere()) logToSd(l);
            }
            if (h.shortName[0] || h.longName[0]) {   // remember its name for its later packets
                MeshName& m = meshNames[meshNameNext]; meshNameNext = (meshNameNext + 1) % 32;
                m.node = h.from; snprintf(m.name, sizeof m.name, "%s", h.longName[0] ? h.longName : h.shortName);
            }
            r.kind = Det::Kind::MESH_NODE;
            Lora::meshDetail(r.detail, sizeof r.detail, h, meshNameOf(h.from));
            Lora::meshMac(h.from, mac);
        } else {
            uint32_t addr; uint16_t fc;
            if (!Lora::lorawanUplink(f.data, f.len, addr, fc)) continue;
            r.kind = Det::Kind::LORA_TAG;
            snprintf(r.detail, sizeof r.detail, "LoRaWAN %08lX", (unsigned long)addr);
            Lora::lorawanMac(addr, mac);
        }
        report(r, mac, f.rssi, 0);
    }
    // the band sweeps: 900 MHz jamming and FPV drone links, as event lines like "quiet"
    static LoraRx::Sweep s;
    static Lora::JamWatch jam; static Lora::FpvWatch fpv;
    static int quietSweeps = 0;
    bool& jamOn = loraJam; bool& fpvOn = loraFpv;
    if (LoraRx::sweep(s)) {
        const int16_t med = Lora::median(s.avg, LoraRx::SWEEP_CH);
        // fw 2.71 (owner): the slots' strongest levels for the app's "how busy" band graph (owner's phone only)
        { char sl[200]; if (Lora::sweepLine(sl, sizeof sl, 902, s.peak, LoraRx::SWEEP_CH) > 0) {
            if (ownerHere()) sendToOwner(sl); else if (!connected) Serial.println(sl); } }   // fw 2.74: also to a phone on USB-C
        int busy = 0; int16_t top = -127;
        for (int c = 0; c < LoraRx::SWEEP_CH; c++) { if (s.peak[c] > Lora::FPV_DBM) busy++; if (s.peak[c] > top) top = s.peak[c]; }
        if (jam.feed(med)) {
            jamOn = true;
            char l[48]; snprintf(l, sizeof l, "TDD1,jam900,1,%d", (int)med);
            char d[24]; snprintf(d, sizeof d, "900 MHz at %d dBm", (int)med);
            event(Det::Kind::JAM_900, l, "jam900", d);
        } else if (jam.cleared()) { jamOn = false; Serial.println("TDD1,jam900,0"); sendToPhone("TDD1,jam900,0"); }   // fw 2.67: quiet for 3 sweeps
        // a jammed band lights every channel: that's jamming, not a drone
        // 0.0.10b: every channel busy at once is a loud band (or the spot's noise), not a hopping drone link
        if (!jamOn && fpv.feed(busy >= LoraRx::SWEEP_CH - 2 ? 0 : busy)) {
            fpvOn = true; quietSweeps = 0;
            char l[48]; snprintf(l, sizeof l, "TDD1,fpv,1,%d,%d", busy, (int)top);
            char d[24]; snprintf(d, sizeof d, "%d channels, %d dBm", busy, (int)top);
            event(Det::Kind::FPV_LINK, l, "fpv", d);
        } else if (fpvOn && fpv.streak == 0 && ++quietSweeps >= 3) { fpvOn = false; Serial.println("TDD1,fpv,0"); sendToPhone("TDD1,fpv,0"); }
    }
#endif
}

// ---------------------------------------------------------------- fw 2.18: one phone per detector
void ownerSave() {
    Preferences pr; pr.begin("tdd", false);
    if (owner.claimed()) pr.putBytes("owner", owner.key(), 16); else pr.remove("owner");
    if (owner.hasFleet()) pr.putBytes("fleet", owner.fleet(), 16); else pr.remove("fleet");   // fw 2.34
    pr.putBool("relay", relay::on);
    pr.end();
}
void ownerLoad() {
    uint8_t k[16]; Preferences pr; pr.begin("tdd", true);
    const bool got = pr.getBytes("owner", k, 16) == 16;
    uint8_t f[16]; const bool gotF = pr.getBytes("fleet", f, 16) == 16;   // fw 2.34
    relay::on = pr.getBool("relay", false); pr.end();
    owner.begin(got ? k : nullptr);
    owner.setFleet(gotF ? f : nullptr);
}
// ---------------------------------------------------------------- fw 2.40: the guest phone and camp texts
void guestSave() {
    Preferences pr; pr.begin("tdd", false);
    for (int i = 0; i < Guests::MAX; i++) {
        char k[8]; snprintf(k, sizeof k, "guest%d", i);
        const Guests::G& g = guests.at(i);
        if (!g.used) { pr.remove(k); continue; }
        uint8_t b[16 + Guests::NAME + 5]; memcpy(b, g.key, 16); memcpy(b + 16, g.name, Guests::NAME); memcpy(b + 16 + Guests::NAME, &g.id, 4);
        b[16 + Guests::NAME + 4] = g.perms;   // fw 2.96
        pr.putBytes(k, b, sizeof b);
    }
    pr.end();
}
void guestLoad() {
    Preferences pr; pr.begin("tdd", true);
    for (int i = 0; i < Guests::MAX; i++) {
        char k[8]; snprintf(k, sizeof k, "guest%d", i);
        uint8_t b[16 + Guests::NAME + 5];
        Guests::G& g = guests.slot(i); g = Guests::G();
        const size_t got = pr.getBytesLength(k);   // fw 2.96: 45 bytes with permissions; 44 from older firmware (none)
        if ((got != sizeof b && got != sizeof b - 1) || pr.getBytes(k, b, got) != got) continue;
        g.used = true; memcpy(g.key, b, 16); memcpy(g.name, b + 16, Guests::NAME); g.name[Guests::NAME - 1] = 0; memcpy(&g.id, b + 16 + Guests::NAME, 4);
        g.perms = got == sizeof b ? (uint8_t)(b[16 + Guests::NAME + 4] & Guests::P_ALL) : 0;
    }
    pr.end();
}
void guestDrop(const char* why) { if (gslot::h == 0xFFFF) return; if (why) notifyTo(gslot::h, why); gslot::drop = true; }
void guestAsk() {   // the owner's phone gets Allow / Deny for a guest waiting to join
    if (gslot::h == 0xFFFF || !gslot::s.pending) return;
    char l[64]; snprintf(l, sizeof l, "TDD1,guest,ask,%08lx,%s", (unsigned long)gslot::s.pendId, gslot::s.pendName); sendToOwner(l);
}
void guestUp() {
    char l[64]; snprintf(l, sizeof l, "TDD1,auth,guest,%s,%x", guests.nameOf(gslot::s), guests.permsOf(gslot::s)); notifyTo(gslot::h, l);   // fw 2.96: and what it may do
    snprintf(l, sizeof l, "TDD1,guest,here,%08lx,%s", (unsigned long)guests.at(gslot::s.slot).id, guests.nameOf(gslot::s)); sendToOwner(l);
    histAdd("TDD1,guest,joined");
}
// ---------------------------------------------------------------- 0.0.2b: the direct Wi-Fi hop (core/wifilink.h)
// Owner (Dec 3): camp texts "#1 bluetooth #2 direct wifi #3 lora radio", retried "automatically in the background";
// the T-Embed (no LoRa) "pass off its detections to a near fleet detector for that detector to send over lora".
// ESP-NOW frames carry sealed Detector Fleet messages (the fleet's keys; this hop's own counter, "wlctr", and its own
// replay table, so it never trips the LoRa counters). Frames go out on channel 1 (WifiLink::HOME_CH): the hop parks
// there while something waits for a receipt; every detector passes channel 1 every ~1.25 s. Off without a fleet key.
namespace wlink {
bool ready = false;
FleetLora::Keys keys; FleetLora::Replay replay;
uint32_t ctr = 0, ctrSaved = 0;
WifiLink::Out out; WifiLink::Seen seen;
enum Tag : uint8_t { T_CAMP = 1, T_EVENT = 2, T_FLEET = 3 };   // 0.0.9b: T_FLEET, a LoRa sentry's find tried on Wi-Fi first
struct CampMeta { uint32_t seq = 0; uint16_t fromH = 0xFFFF; } campMeta[WifiLink::Out::N];
struct In { uint8_t f[WifiLink::HEAD + WifiLink::MAX_MSG]; uint16_t n; int8_t rssi; };
QueueHandle_t inq = nullptr;
uint32_t lastAt[4] = {0}, anyAt = 0;
uint32_t beatAt = 0;   // 0.0.4b: the next Wi-Fi hello
struct Peer { uint32_t node = 0, toldAt = 0; } peers[8];
/** 0.0.14b (Gemini Feature Suggestions 227): a receipt waits 15-75 ms (seeded by this node and the message) before it
 *  goes, so 3+ detectors hearing one frame don't answer on top of each other. */
struct AckWait { uint8_t m[48]; uint8_t n = 0; uint32_t at = 0; } ackq[3];
/** 0.0.14b (Gemini 228): what this detector can do with a find it takes: a phone here, LoRa, the Starlink gateway. */
uint8_t caps() {
    uint8_t c = 0;
    if (ownerHere()) c |= WifiLink::CAP_PHONE;
#if TD_HAS_LORA_RX
    if (ltx::flora::ready && ltx::flora::on) c |= WifiLink::CAP_LORA;
#endif
    if (gwBusy) c |= WifiLink::CAP_GW;
    return c;
}
bool scanPaused = false;   // 0.0.14b (Gemini 230): this hop paused the Bluetooth scan for a Wi-Fi burst   // 0.0.4b: detectors heard over Wi-Fi lately (told to the phone every 30 s at most)

/** 0.0.4b (owner: show whether a detector is reached by Bluetooth, Wi-Fi direct or LoRa): tells the phone a fleet detector
 *  was just heard over the direct Wi-Fi hop. */
void heardPeer(uint32_t from, int rssi) {
    const uint32_t now = millis(); int k = -1;
    for (int i = 0; i < 8; i++) if (peers[i].node == from) { k = i; break; }
    if (k < 0) { k = 0; for (int i = 1; i < 8; i++) if ((int32_t)(peers[i].toldAt - peers[k].toldAt) < 0) k = i; peers[k].node = from; peers[k].toldAt = 0; }
    if (peers[k].toldAt && now - peers[k].toldAt < 30000) return;
    peers[k].toldAt = now | 1;
    char l[48]; snprintf(l, sizeof l, "TDD1,wlpeer,%08lx,%d", (unsigned long)from, rssi); sendToPhone(l);
}

void saveCtr() { Preferences pr; pr.begin("tdd", false); pr.putULong("wlctr", ctr); pr.end(); ctrSaved = ctr; }
bool wantHome() { return ready && out.busy(); }

#ifndef TD_HOST
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
void onRecv(const esp_now_recv_info_t* info, const uint8_t* d, int n) {
    const int rssi = info && info->rx_ctrl ? info->rx_ctrl->rssi : 0;
#else
void onRecv(const uint8_t*, const uint8_t* d, int n) {
    const int rssi = 0;
#endif
    if (!inq || n <= (int)WifiLink::HEAD || n > (int)sizeof(In::f) || d[0] != 'T' || d[1] != 'D' || d[2] != 'W') return;   // others' ESP-NOW: not ours
    In x; memcpy(x.f, d, (size_t)n); x.n = (uint16_t)n; x.rssi = (int8_t)(rssi < -127 ? -127 : rssi > 0 ? 0 : rssi);
    xQueueSend(inq, &x, 0);
}
#endif

/** After the fleet key changes (and at start). */
void rekey() {
    ready = false;
    if (!owner.hasFleet()) return;
    FleetLora::derive(owner.fleet(), keys);
    if (!ctr) {   // a random high start after an erase, as Detector Fleet (blind review H1): no counter reused under one key
        Preferences pr; pr.begin("tdd", false);
        if (pr.isKey("wlctr")) ctr = pr.getULong("wlctr", 0) + 64; else ctr = 0x80000000u + (esp_random() & 0x3FFFFFFFu);
        pr.putULong("wlctr", ctr); pr.end(); ctrSaved = ctr;
    }
#ifndef TD_HOST
    static bool up = false;
    if (!up) {
        if (esp_now_init() != ESP_OK) return;
        esp_now_peer_info_t p = {}; memset(p.peer_addr, 0xFF, 6); p.channel = 0; p.ifidx = WIFI_IF_STA; p.encrypt = false;   // sealed inside instead
        if (!esp_now_is_peer_exist(p.peer_addr)) esp_now_add_peer(&p);
        esp_now_register_recv_cb(onRecv);
        up = true;
    }
#endif
    if (!inq) inq = xQueueCreate(6, sizeof(In));
    ready = true;
}

bool sendFrame(uint8_t kind, const uint8_t* m, size_t mn) {
    uint8_t f[WifiLink::HEAD + WifiLink::MAX_MSG]; const size_t fn = WifiLink::frame(kind, m, mn, f, sizeof f);
    if (!fn || channel != WifiLink::HOME_CH || gwBusy) return false;
#ifndef TD_HOST
    static const uint8_t bc[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    return esp_now_send(bc, f, fn) == ESP_OK;
#else
    return true;
#endif
}

/** Seals [body] as [type] and keeps it for retries; the slot index, or -1. */
int post(uint8_t type, const uint8_t* body, size_t bn, uint8_t tag) {
    if (!ready) return -1;
    uint8_t m[WifiLink::MAX_MSG]; const size_t mn = FleetLora::seal(keys, type, ltx::node, ++ctr, body, bn, m, sizeof m);
    if (ctr - ctrSaved >= 64) saveCtr();
    if (!mn || !out.add(m, mn, tag, millis())) return -1;
    uint8_t ty; uint32_t fr, c; WifiLink::idOf(m, mn, ty, fr, c);
    for (int i = 0; i < WifiLink::Out::N; i++) if (out.s[i].used && out.s[i].from == fr && out.s[i].ctr == c) return i;
    return -1;
}

/** A camp text for the other phone, which isn't on Bluetooth here. False: no Wi-Fi hop (the caller goes to LoRa). */
bool sendCamp(const uint8_t* body, size_t bn, uint32_t seq, uint16_t fromH) {
    const int i = post(FleetLora::CAMP, body, bn, T_CAMP); if (i < 0) return false;
    campMeta[i].seq = seq; campMeta[i].fromH = fromH; return true;
}

/** Boards without LoRa (T-Embed CC1101, CYD...): a find goes to a fleet detector close by, which sends it on over LoRa.
 *  The same groups and limits as a sentry's (ltx::floraHit): close trackers, attacks, quiet/jamming, and camp watch's
 *  nearby devices while camp watch is on. No place (these boards have none to share). */
void hit(uint8_t kind, int rssi, const char* detail, const uint8_t mac[6]) {
    if (!ready) return;
    const Det::Kind k = (Det::Kind)kind; int g = -1;
    if ((k == Det::Kind::NEARBY || k == Det::Kind::ARRIVAL) && campOn) g = 0;
    else if (Det::isTracker(k)) { if (rssi < campRssi) return; g = 1; }
    else if (k == Det::Kind::WIFI_ATTACK || k == Det::Kind::BLE_SPAM || k == Det::Kind::BEACON_FLOOD || k == Det::Kind::ROGUE_AP || k == Det::Kind::SKIMMER) g = 2;
    else if (k == Det::Kind::QUIET || k == Det::Kind::JAM_900) g = 3;
    if (g < 0) return;
    const uint32_t now = millis();
    if ((lastAt[g] && now - lastAt[g] < 60000) || (anyAt && now - anyAt < 15000)) return;
    FleetLora::Event e; e.kind = kind; e.rssi = (int8_t)(rssi < -127 ? -127 : rssi > 0 ? 0 : rssi);
    snprintf(e.detail, sizeof e.detail, "%s", detail ? detail : "");
    e.hasDev = true; e.dev = FleetLora::devHash(keys, mac);
    uint8_t b[64]; const size_t bn = FleetLora::putEvent(e, b, sizeof b);
    if (bn && post(FleetLora::EVENT, b, bn, T_EVENT) >= 0) { lastAt[g] = now | 1; anyAt = now | 1; }
}

/** 0.0.9b: a LoRa sentry's find, on the direct Wi-Fi hop first; false: no Wi-Fi hop (the caller sends it over LoRa). If no
 *  detector takes it in time, fallback() sends it over LoRa. */
bool sendFleetEvent(const uint8_t* body, size_t bn) { return post(FleetLora::EVENT, body, bn, T_FLEET) >= 0; }

/** Delivered once, whichever way it came (Wi-Fi or LoRa). */
bool fresh(uint8_t type, uint32_t from, const uint8_t* body, size_t bn) { return seen.fresh(WifiLink::contentHash(type, from, body, bn), millis()); }

void campDeliver(const uint8_t* body, size_t bn) {
    const size_t nl = body[0]; if (nl == 0 || nl > 15 || 1 + nl >= bn) return;
    char nm[16]; memcpy(nm, body + 1, nl); nm[nl] = 0;
    char tx[CampLog::TEXT]; size_t tl = bn - 1 - nl; if (tl > sizeof tx - 1) tl = sizeof tx - 1; memcpy(tx, body + 1 + nl, tl); tx[tl] = 0;
    for (char* q = nm; *q; q++) if ((unsigned char)*q < 32 || *q == ',' || *q == '|') *q = ' ';
    for (char* q = tx; *q; q++) if ((unsigned char)*q < 32) *q = ' ';
    campSend(nm, tx, 0xFFFF, false);   // to the phones here, never sent on again
}

/** A camp text whose Wi-Fi time ran out: LoRa where this board has it, else the sender hears it wasn't delivered. */
void fallback(int i) {
    WifiLink::Out::Slot& s = out.s[i];
    if (s.tag == T_CAMP) {
        char a[40];
#if TD_HAS_LORA_RX
        FleetLora::Replay tmp; uint8_t ty; uint32_t fr, c; uint8_t body[192]; size_t bn = 0;
        if (ltx::flora::ready && ltx::flora::on && FleetLora::open(keys, s.m, s.n, ty, fr, c, body, bn, tmp) && ltx::flora::send(FleetLora::CAMP, body, bn, true)) {
            snprintf(a, sizeof a, "TDD1,campfleet,%lu", (unsigned long)campMeta[i].seq); notifyTo(campMeta[i].fromH, a); return; }
#endif
        snprintf(a, sizeof a, "TDD1,campfail,%lu", (unsigned long)campMeta[i].seq); notifyTo(campMeta[i].fromH, a);
    }
    // T_EVENT: a find nobody close by took; it stays in the T-Embed's own log and on the phone when it's back
#if TD_HAS_LORA_RX
    else if (s.tag == T_FLEET) {   // 0.0.9b: no detector took it on Wi-Fi: LoRa last
        FleetLora::Replay tmp; uint8_t ty; uint32_t fr, c; uint8_t body[192]; size_t bn = 0;
        if (ltx::flora::ready && ltx::flora::on && FleetLora::open(keys, s.m, s.n, ty, fr, c, body, bn, tmp)) ltx::flora::send(FleetLora::EVENT, body, bn, false);
    }
#endif
}

void tick(uint32_t now) {
    if (!ready) return;
    // what came in
    In x;
    for (int k = 0; k < 4 && inq && xQueueReceive(inq, &x, 0) == pdTRUE; k++) {
        uint8_t kind; const uint8_t* m; size_t mn;
        if (!WifiLink::parse(x.f, x.n, kind, m, mn)) continue;
        uint8_t type; uint32_t from, c; uint8_t body[192]; size_t bn = 0;
        if (kind == WifiLink::ACK) {   // a receipt, sealed by whoever got it
            FleetLora::Replay tmp;
            if (!FleetLora::open(keys, m, mn, type, from, c, body, bn, tmp) || type != FleetLora::WACK) continue;
            uint32_t af, ac; uint8_t cp = WifiLink::CAP_ALL; if (!WifiLink::getAck(body, bn, af, ac, cp) || af != ltx::node) continue;
            heardPeer(from, x.rssi);
            for (int i = 0; i < WifiLink::Out::N; i++) if (out.s[i].used && out.s[i].from == af && out.s[i].ctr == ac) {
                // 0.0.14b (Gemini 228): a find stays out until a detector that can pass it on (phone, LoRa or gateway) has it
                if ((out.s[i].tag == T_EVENT || out.s[i].tag == T_FLEET) && !(cp & (WifiLink::CAP_PHONE | WifiLink::CAP_LORA | WifiLink::CAP_GW))) continue;
                if (out.s[i].tag == T_CAMP) { char a[40]; snprintf(a, sizeof a, "TDD1,campwifi,%lu", (unsigned long)campMeta[i].seq); notifyTo(campMeta[i].fromH, a); }
                out.drop(i);
            }
            continue;
        }
        uint8_t ty0; uint32_t f0, c0; if (!WifiLink::idOf(m, mn, ty0, f0, c0) || f0 == ltx::node) continue;
        if (!FleetLora::open(keys, m, mn, type, from, c, body, bn, replay, f0)) continue;   // not our fleet, forged or replayed
        heardPeer(from, x.rssi);   // 0.0.4b
        if (type == FleetLora::STATUS) continue;   // 0.0.4b: a hello: nothing to answer or show
        {   // the receipt (0.0.14b: with what this detector can do, sent 15-75 ms later)
            uint8_t ab[12]; const size_t an = WifiLink::putAck(from, c, caps(), ab, sizeof ab);
            uint8_t am[48]; const size_t amn = FleetLora::seal(keys, FleetLora::WACK, ltx::node, ++ctr, ab, an, am, sizeof am);
            if (amn) {
                int k = -1; for (int j = 0; j < 3; j++) if (!ackq[j].n) { k = j; break; }
                if (k < 0) sendFrame(WifiLink::ACK, am, amn);
                else { memcpy(ackq[k].m, am, amn); ackq[k].n = (uint8_t)amn; ackq[k].at = millis() + WifiLink::ackDelay(ltx::node, c); }
            }
        }
        if (!fresh(type, from, body, bn)) continue;
        if (type == FleetLora::CAMP && bn >= 2) campDeliver(body, bn);
        else if (type == FleetLora::EVENT) {
            FleetLora::Event e; if (!FleetLora::getEvent(body, bn, e)) continue;
            char l[200];
            snprintf(l, sizeof l, "TDD1,flora,ev2,%08lx,%u,%d,0,0,%d,0,%08lx,%s", (unsigned long)from, e.kind, e.rssi, x.rssi, (unsigned long)e.dev, e.detail);
            sendToPhone(l); if (!ownerHere()) logToSd(l);
#if TD_HAS_LORA_RX
            // the bridge: sent on over Detector Fleet LoRa as it came (still sealed by the board that heard it). 0.0.9b
            // (Bluetooth first, Wi-Fi second, LoRa last): not while this detector's phone is here, which just got it
            if (!ownerHere() && ltx::flora::ready && ltx::flora::on && ltx::outN < 4) {
                uint8_t f[256]; Lora::TxOpt o; o.hops = 3;
                const size_t n = Lora::meshFrame(f, sizeof f, from, 0xFFFFFFFF, ltx::nextId++, FleetLora::PORT, m, mn, &ltx::flora::chKey, o);
                if (n) ltx::queue(f, n, 0, nullptr);
            }
            if (ltx::flora::ready) ltx::flora::toCloud(m, mn);   // 0.0.5b (Gemini detector 0.0.2b): and up through the Starlink gateway
#endif
        }
    }
    // 0.0.14b (Gemini 227): receipts whose wait is over
    for (int j = 0; j < 3; j++) if (ackq[j].n && (int32_t)(now - ackq[j].at) >= 0) {
        if (sendFrame(WifiLink::ACK, ackq[j].m, ackq[j].n) || (int32_t)(now - ackq[j].at) > 500) ackq[j].n = 0; }
    // 0.0.14b (Gemini 230): the Bluetooth scan steps aside while a camp text or a find is being sent over Wi-Fi (the two
    // share one 2.4 GHz radio), and comes back when it's taken or the time is up
#ifndef TD_HOST
    {
        bool burst = false; for (int j = 0; j < WifiLink::Out::N; j++) if (out.s[j].used && (out.s[j].tag == T_CAMP || out.s[j].tag == T_FLEET)) burst = true;
        if (burst && !scanPaused && NimBLEDevice::getScan()->isScanning() && !ota.running()) { NimBLEDevice::getScan()->stop(); scanPaused = true; }
        else if (!burst && scanPaused) { scanPaused = false; if (!ota.running() && !gwBusy) NimBLEDevice::getScan()->start(0, false, false); }
    }
#endif
    // 0.0.4b: a hello about once a minute (sealed; battery only, never a place), sent while the hop is on channel 1
    if (!beatAt) beatAt = now + 20000 + esp_random() % 20000;
    if ((int32_t)(now - beatAt) >= 0 && channel == WifiLink::HOME_CH && !out.busy()) {
        beatAt = now + 50000 + esp_random() % 20000;
        FleetLora::Status st; st.batt = (int8_t)(batMv ? battPctOf(batMv) : -1);
        uint8_t b[16]; const size_t bn = FleetLora::putStatus(st, b, sizeof b);
        uint8_t m[48]; const size_t mn = bn ? FleetLora::seal(keys, FleetLora::STATUS, ltx::node, ++ctr, b, bn, m, sizeof m) : 0;
        if (mn) sendFrame(WifiLink::DATA, m, mn);
        if (ctr - ctrSaved >= 64) saveCtr();
    }
    // what goes out: a try every 100 ms on channel 1; the time up: fall back
    // 0.0.5b (Gemini detector 0.0.2b): straight to channel 1 when something waits (not at the next hop), and a missed
    // send waits 20 ms instead of being tried again on every loop pass
    if (out.busy() && channel != WifiLink::HOME_CH && !gwBusy) { channel = WifiLink::HOME_CH; esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE); }
    int i; while ((i = out.expired(now)) >= 0) { fallback(i); out.drop(i); }
    while ((i = out.due(now)) >= 0) if (!sendFrame(WifiLink::DATA, out.s[i].m, out.s[i].n)) { out.s[i].tries--; out.s[i].next = now + 20; break; }
}
}  // namespace wlink

/** A camp text: to every other phone, its number back to the sender, kept for phones that step away. */
void campSend(const char* from, const char* text, uint16_t fromH, bool fleet) {
    if (!text || !*text) return;
    const uint32_t seq = campLog.add(from, text);
    char l[16 + Guests::NAME + CampLog::TEXT];
    campLog.since(seq - 1, [&](const char* x) { snprintf(l, sizeof l, "%s", x); });
    const bool ownerHereNow = connected && linkSecure && owner.allows();
    if (fromH != connHandle && ownerHereNow) notifyTo(connHandle, l);
    if (fromH != gslot::h && guestOn()) notifyTo(gslot::h, l);
    char a[32]; snprintf(a, sizeof a, "TDD1,campsent,%lu", (unsigned long)seq); notifyTo(fromH, a);
    // fw 3.04 (owner picked "Fall back to fleet LoRa"); 0.0.2b (owner: "#1 bluetooth #2 direct wifi #3 lora radio"): the
    // other phone isn't on Bluetooth here: the text goes sealed to the owner's detectors over the direct Wi-Fi hop
    // first (retried in the background for 2 s), then Detector Fleet LoRa (wlink::fallback); no place, ever
    const bool otherHere = fromH == gslot::h ? ownerHereNow : guestOn();
    if (fleet && !otherHere) {
        uint8_t b[1 + 15 + CampLog::TEXT]; const size_t nl = strnlen(from, 15), tl = strnlen(text, CampLog::TEXT - 1);
        size_t bl = 1 + nl + tl; if (bl > 180) bl = 180;
        b[0] = (uint8_t)nl; memcpy(b + 1, from, nl); memcpy(b + 1 + nl, text, bl - 1 - nl);
        if (!wlink::sendCamp(b, bl, seq, fromH)) {
#if TD_HAS_LORA_RX
            if (ltx::flora::ready && ltx::flora::on && ltx::flora::send(FleetLora::CAMP, b, bl, true)) { snprintf(a, sizeof a, "TDD1,campfleet,%lu", (unsigned long)seq); notifyTo(fromH, a); }
#endif
        }
    }
}
void campSince(uint16_t h, const char* arg) {
    const uint32_t after = (uint32_t)strtoul(arg, nullptr, 10);
    campLog.since(after > campLog.last() ? 0 : after, [&](const char* x) { notifyTo(h, x); });   // a restarted detector starts again at 1
    char l[32]; snprintf(l, sizeof l, "TDD1,campend,%lu", (unsigned long)campLog.last()); notifyTo(h, l);
}
/** The owner's guest commands: GUESTOK / GUESTNO <id>, GUESTS?, GUESTDEL <id|all>. True if it was one. */
bool ownerGuestCommand(const char* c) {
    if (strncmp(c, "GUESTOK ", 8) == 0 || strncmp(c, "GUESTNO ", 8) == 0) {
        const uint32_t id = (uint32_t)strtoul(c + 8, nullptr, 16);
        if (gslot::h == 0xFFFF || !gslot::s.pending || gslot::s.pendId != id) { sendToOwner("TDD1,guest,gone"); return true; }
        if (c[5] == 'N') { guestDrop("TDD1,auth,denied"); sendToOwner("TDD1,guest,denied"); return true; }
        // fw 2.96: GUESTOK <id> [perms hex]: what this guest may do beyond detections, camp watch and camp texts
        const char* sp = strchr(c + 8, ' '); const uint8_t pm = sp ? (uint8_t)strtoul(sp + 1, nullptr, 16) : 0;
        if (guests.approve(gslot::s, id, pm)) { guestSave(); gslot::deadline = 0; guestUp(); }
        return true;
    }
    if (strcmp(c, "GUESTS?") == 0) {
        for (int i = 0; i < Guests::MAX; i++) if (guests.at(i).used) {
            char l[72]; snprintf(l, sizeof l, "TDD1,guest,list,%08lx,%s,%x", (unsigned long)guests.at(i).id, guests.at(i).name, guests.at(i).perms); sendToOwner(l); }
        sendToOwner("TDD1,guest,end");
        return true;
    }
    if (strncmp(c, "GUESTPERM ", 10) == 0) {   // fw 2.96: GUESTPERM <id> <perms hex>
        const char* sp = strchr(c + 10, ' '); if (!sp) return true;
        const uint32_t id = (uint32_t)strtoul(c + 10, nullptr, 16);
        if (guests.setPerms(id, (uint8_t)strtoul(sp + 1, nullptr, 16))) { guestSave(); if (guestOn() && guests.at(gslot::s.slot).id == id) guestUp(); }
        return ownerGuestCommand("GUESTS?");
    }
    if (strncmp(c, "GUESTDEL ", 9) == 0) {
        const bool all = strcmp(c + 9, "all") == 0;
        const uint32_t id = all ? 0 : (uint32_t)strtoul(c + 9, nullptr, 16);
        const bool hisNow = guestOn() && (all || guests.at(gslot::s.slot).id == id);
        if (all) guests.clear(); else guests.remove(id);
        guestSave(); guestPhoneForget(id, all);
        if (hisNow) guestDrop("TDD1,guest,bye");
        return ownerGuestCommand("GUESTS?");
    }
    return false;
}
/** A command from the guest slot: proving or asking to join, then camp texts only. */
void guestCommand(const char* c) {
    Guests::Session& s = gslot::s; const uint16_t h = gslot::h;
    if (!s.authed) {
        if (strncmp(c, "AUTH ", 5) == 0 || strncmp(c, "CLAIMX ", 7) == 0) { guestDrop("TDD1,auth,busy"); return; }   // the owner, while a join holds the slot: try again
        // 0.0.32b (blind review Dec 5): join requests are limited across all addresses (3 per 10 minutes), so a stranger
        // changing addresses can't keep sending the owner Allow prompts
        if (strncmp(c, "GJOINX ", 7) == 0) {
            static uint32_t joins[3] = {0, 0, 0}; const uint32_t now = millis(); int k = -1;
            for (int i = 0; i < 3; i++) if (!joins[i] || now - joins[i] >= 600000UL) { k = i; break; }
            if (k < 0) { guestDrop("TDD1,auth,busy"); strikes::add(now, gslot::addr); return; }
            joins[k] = now | 1;
        }
        char ax[160];
        switch (guests.command(s, c, rnd32() | 1, millis(), ax, sizeof ax)) {
            case Guests::Do::OK: gslot::deadline = 0; guestUp(); guestPhoneRemember(); return;
            case Guests::Do::WAIT: notifyTo(h, ax); notifyTo(h, "TDD1,auth,guestwait"); gslot::deadline = 0; guestAsk(); return;
            case Guests::Do::DENIED: guestDrop("TDD1,auth,denied"); strikes::add(millis(), gslot::addr); return;
            case Guests::Do::NOT_MINE: return;   // nothing before it's proven
        }
        return;
    }
    if (strncmp(c, "CAMPMSG ", 8) == 0) { const char* t = strchr(c + 8, '|'); campSend(guests.nameOf(s), t ? t + 1 : c + 8, h); return; }
    if (strncmp(c, "CAMPSINCE ", 10) == 0) { campSince(h, c + 10); return; }
#if TD_HAS_LORA_RX
    // fw 2.96: what the owner allowed. Texts carry the guest's name; a guest never sends a location (no LWPT, no
    // position), except its own SOS, which always carries its phone's exact place.
    const uint8_t pm = guests.permsOf(s);
    char g[300];
    if ((pm & Guests::P_TEXTS) && strncmp(c, "LTX ", 4) == 0 && strlen(c) > 14 && c[12] == ' ') {
        snprintf(g, sizeof g, "%.13s%s: %s", c, guests.nameOf(s), c + 13); ltx::command(g); return; }
    if ((pm & Guests::P_TEXTS) && strncmp(c, "LTXC ", 5) == 0 && strlen(c) > 17 && c[6] == ' ' && c[15] == ' ') {
        snprintf(g, sizeof g, "%.16s%s: %s", c, guests.nameOf(s), c + 16); ltx::command(g); return; }
    if ((pm & Guests::P_TEXTS) && strncmp(c, "LDM ", 4) == 0 && strlen(c) > 79 && c[12] == ' ' && c[77] == ' ') {
        snprintf(g, sizeof g, "%.78s%s: %s", c, guests.nameOf(s), c + 78); ltx::command(g); return; }
    if ((pm & Guests::P_TEXTS) && strncmp(c, "MCTX ", 5) == 0 && strlen(c) > 16 && c[15] == ' ') {   // fw 3.02: MeshCore channel texts
        snprintf(g, sizeof g, "%.16s%s: %s", c, guests.nameOf(s), c + 16); mc::command(g); return; }
    if ((pm & Guests::P_CMDS) && strncmp(c, "LFLCMD ", 7) == 0) {   // sentry / camp watch / roll-call; never a settings push
        const char* sp = strchr(c + 7, ' '); const int k = sp ? atoi(sp + 1) : 0;
        if (k >= FleetLora::SENTRY_ON && k <= FleetLora::STATUS_ASK) ltx::command(c); return; }
    if ((pm & Guests::P_SOS) && strncmp(c, "LFLSOS ", 7) == 0) { ltx::guestSos(c, guests.nameOf(s)); return; }
#endif
    // nothing else from a guest
}
/** fw 2.40: a guest that connected first (into the owner's slot) moves to the guest slot. */
bool moveToGuest(const char* c) {
    if (!TD_TWO_PHONES || !owner.claimed() || owner.allows() || gslot::h != 0xFFFF) return false;
    if (strncmp(c, "GAUTH ", 6) != 0 && strncmp(c, "GJOINX ", 7) != 0) return false;
    gslot::s.reset(owner.nonce()); gslot::addr = strikes::cur; gslot::gen++; gslot::secure = linkSecure; gslot::drop = false;
    gslot::secureDeadline = 0; gslot::helloAt = 0; gslot::deadline = authDeadline; gslot::h = connHandle;
    connected = false; phoneIdle::on = false; connHandle = 0xFFFF; connGen++; linkSecure = false; secureDeadline = 0;
    owner.onDisconnect(); authHelloAt = 0; authDeadline = 0; dropLink = false; redraw = true; advKick = true;
    guestCommand(c);
    return true;
}

/** A command that came over Bluetooth: the pairing commands first; anything else only from our own phone. */
void phoneCommand(const char* c) {
    // fw 2.86 (owner: "re-ask for pairing on demand"): HELLO asks for the challenge again on an encrypted link that hasn't
    // proven itself yet (the phone missed it), at most once every 2 s; a proven phone gets its board line again
    if (strcmp(c, "HELLO") == 0) {
        static uint32_t lastHello = 0; const uint32_t t = millis();
        if (lastHello && t - lastHello < 2000) return;
        lastHello = t | 1;
        if (owner.linesOk()) boardLine(true);
        else if (linkSecure) { authHelloAt = (t + 50) | 1; authDeadline = (t + 6000) | 1; }
        return;
    }
    if (moveToGuest(c)) return;   // fw 2.40
    // 0.0.27b: the first claim needs the on-screen code (Menu > Pair a phone) on boards with a screen; a board with no
    // screen can't show one, so it claims as before
    if (strncmp(c, "CLAIMX ", 7) == 0 && !owner.claimed()) {
        // 0.0.35b: why a first claim was let through or not, for the phone's debug log (no secrets in it)
        char g[48]; snprintf(g, sizeof g, "TDD1,auth,gate,%d,%d,%d,%d", needsCode() ? 1 : 0, linkMitm ? 1 : 0, linkFresh ? 1 : 0, pairwin::open ? 1 : 0);
        sendToPhone(g); histAdd(g);
        if (!linkFresh && needsCode()) {
            sendToPhone("TDD1,auth,needpair"); histAdd("TDD1,auth,needpair");
            // 0.0.36b (owner log 6:43 PM: 1381 sat on "Checking its pairing" after a USB install): the phone came back on an
            // old Bluetooth pairing, so no code was ever shown. With the pairing window open, this board's old pairings are
            // dropped and the link closed; the phone's next connect pairs fresh and the code shows. Unclaimed boards only.
            // 0.0.37b (owner 7:33 PM log: on 0.0.36b the phone reconnected about a second later every time, so the bonds,
            // cleared only once nothing was connected, never went): they're cleared right away, before the link drops
            if (linkMitm && pairwin::open) { NimBLEDevice::deleteAllBonds(); dropLink = true; }
            return;
        }
    }
    char ax[160];   // fw 2.26: CLAIMX's answer (the detector's public key)
    switch (owner.command(c, ax, sizeof ax)) {
        case OwnerLock::Do::NOT_MINE:
            if (strncmp(c, "OTA ", 4) == 0) {   // fw 2.20: only from the paired, proven phone
                char r[80];
                if (!owner.claimed() || !owner.allows()) { sendToPhone("TDD1,ota,error,pair this phone first"); return; }
                const bool was = ota.running();
                ota.command(c, millis(), r, sizeof r);
                if (!was && ota.running()) NimBLEDevice::getScan()->stop();               // the radio and CPU to the update
                if (was && !ota.running() && !ota.finished()) NimBLEDevice::getScan()->start(0, false, false);
                if (ota.finished()) otaRestartAt = (millis() + 1500) | 1;
                if (r[0]) sendToPhone(r);
                return;
            }
            if (strncmp(c, "GJOINX ", 7) == 0 || strncmp(c, "GAUTH ", 6) == 0) {   // fw 2.40: a guest, but the guest slot is taken
                if (!owner.allows()) { sendToPhone("TDD1,auth,busy"); dropLink = true; authDeadline = 0; }
                return;
            }
            if (!owner.allows()) return;
            if (strncmp(c, "CAMPMSG ", 8) == 0) {   // fw 2.40: the owner's phone names itself: CAMPMSG <name>|<text>
                const char* t = strchr(c + 8, '|'); char nm[Guests::NAME] = "Owner";
                if (t) { char raw[Guests::NAME]; const size_t k = (size_t)(t - (c + 8)) < sizeof raw - 1 ? (size_t)(t - (c + 8)) : sizeof raw - 1; memcpy(raw, c + 8, k); raw[k] = 0; guestName(raw, nm); }
                campSend(nm, t ? t + 1 : c + 8, connHandle); return;
            }
            if (strncmp(c, "CAMPSINCE ", 10) == 0) { campSince(connHandle, c + 10); return; }
            if (owner.claimed() && ownerGuestCommand(c)) return;   // fw 2.40
            if (strcmp(c, "MESHBOOT") == 0) { sendToPhone("TDD1,meshboot,error,removed"); return; }   // fw 2.81 (owner: drop dual boot; Meshtastic is built in)
            command(c);
            return;
        case OwnerLock::Do::OK: {
            // 0.0.32b (blind review Dec 5): a phone that sends its own nonce gets the detector's proof back, so a look-alike
            // that only says "ok" is caught by the app
            uint8_t pn[16]; char ok[64] = "TDD1,auth,ok";
            if (strncmp(c, "AUTH ", 5) == 0 && strlen(c) >= 5 + 32 + 1 + 32 && c[5 + 32] == ' ' && hexBytes(c + 5 + 33, pn, 16)) owner.detProof(pn, ok, sizeof ok);
            sendToPhone(ok); authDeadline = 0; picksDueAt = 0; boardLine(true); ownPhoneRemember(); }   // fw 2.20; 0.0.41b
            guestAsk();   // fw 2.40: a guest waiting to join
#if TD_HAS_MESH
            meshHelloAt = (millis() + 300) | 1;   // what it missed while unproven
#endif
            return;
        case OwnerLock::Do::CLAIMED: ownerSave(); if (ax[0]) sendToPhone(ax); sendToPhone("TDD1,auth,ok"); authDeadline = 0; boardLine(true); ownPhoneRemember();
            Serial.println("TDD1,auth,claimed"); histAdd("TDD1,pair,claimed");
#if TD_HAS_MESH
            meshHelloAt = (millis() + 300) | 1;
#endif
            return;
        case OwnerLock::Do::UNCLAIMED: guests.clear(); guestSave(); guestDrop("TDD1,guest,bye"); ownerSave(); bondsClearAt = (millis() + 2000) | 1;   // fw 2.26: bonds cleared after the link drops
            sendToPhone("TDD1,auth,unclaimed"); Serial.println("TDD1,auth,unclaimed"); histAdd("TDD1,pair,cleared"); return;
        case OwnerLock::Do::FLEET: ownerSave(); sendToPhone(owner.hasFleet() ? "TDD1,fleet,set" : "TDD1,fleet,cleared");
#if TD_HAS_LORA_RX
            ltx::floraRekey();   // fw 2.94
#endif
            wlink::rekey();   // 0.0.2b
            return;   // fw 2.34
        case OwnerLock::Do::RELAY: sendToPhone("TDD1,auth,relay"); authDeadline = 0; histAdd("TDD1,relay,sibling"); return;   // fw 2.34: lines only
        case OwnerLock::Do::DENIED: sendToPhone("TDD1,auth,denied"); Serial.println("TDD1,auth,denied"); dropLink = true; strikes::add(millis()); return;
    }
}
/**
 * fw 2.34: the relay's work, from the loop: connect to a sibling heard in the last minute (at most every 30 s, never
 * during an update), answer its challenge with the fleet proof, and pass its lines on.
 */
/** fw 2.80 (owner: "highly unlikely this hasn't heard Bluetooth anywhere nearby"): NimBLE's client connect stops a
 *  running scan to make the connection (NimBLEClient startConnectionAttempt, BLE_HS_EBUSY: getScan()->stop()) and never
 *  starts it again. Relaying is always on (fw 2.68), so the first try at a sibling detector nearby left this one deaf to
 *  Bluetooth (Wi-Fi kept working). The scan is started again right after, and checked every 5 s, except during an update. */
// 0.0.2b (owner: "optimize the detecting and poll less frequently ... unless wardriving is activated", picked Bluetooth
// half duty, slower Wi-Fi hops, on battery only): on its own battery (a reading under 4.15 V: not charging, not on truck
// power) the Bluetooth scan listens a quarter of the time (50 of 200 ms; it was already half, 50 of 100) and each Wi-Fi
// channel gets 500 ms (was 250; 1, 6 and 11 still come round most often). Trackers beacon every ~2 s, so they're still
// heard within seconds. Full speed again while the app records the Wardrive map ("SCAN FULL <minutes>"), on power, or
// with no battery reading at all.
namespace saver {
bool on = false; uint32_t fullUntil = 0;
bool want(uint32_t now) {
    if (fullUntil && (int32_t)(fullUntil - now) > 0) return false;
    return batMv >= 3000 && batMv < 4150;
}
void tick(uint32_t now) {
    static uint32_t at = 0;
    if (at && now - at < 10000) return;
    at = now | 1;
    const bool w = want(now);
    if (w == on) return;
    on = w;
#ifndef TD_HOST
    if (!ota.running() && !ota.finished() && !gwBusy) {   // 0.0.5b (Gemini detector 0.0.2b): not after an update either
        NimBLEScan* sc = NimBLEDevice::getScan(); sc->stop();
        sc->setInterval(on ? 200 : 100); sc->setWindow(50); sc->start(0, false, false);
    }
#endif
    char l[32]; snprintf(l, sizeof l, "TDD1,saver,%s", on ? "on" : "off"); Serial.println(l); sendToPhone(l); histAdd(l);
}
/** 0.0.4b (owner picked LoRa CAD for sentries): a sentry on its battery listens to Meshtastic in duty-cycled windows. */
void loraTick() {
#if TD_HAS_LORA_RX
    static bool was = false; const bool want = on && ltx::flora::sentry;
    if (want != was) { was = want; LoraRx::dutyCycle(want); char l[32]; snprintf(l, sizeof l, "TDD1,loraduty,%d", want ? 1 : 0); sendToPhone(l); }
#endif
}
}  // namespace saver
uint32_t hopMs() { return saver::on ? 500 : HOP_MS; }

void scanKeepAlive(uint32_t now, bool force = false) {
    static uint32_t at = 0;
    if (!force && now - at < 5000) return;
    at = now;
    if (ota.running() || ota.finished() || gwBusy) return;   // fw 3.00 (Gemini detector 68): not during the Starlink check-in
    NimBLEScan* sc = NimBLEDevice::getScan();
    if (!sc->isScanning()) { sc->start(0, false, false); histAdd("TDD1,scan,restarted"); }
}
void relayTick(uint32_t now) {
    using namespace relay;
    if (!q) q = xQueueCreate(16, sizeof(Line));
    bool viaLora = false;   // fw 2.99: the sibling already reaches this detector over Detector Fleet (LoRa)
#if TD_HAS_LORA_RX
    if (heard) { const uint8_t* pa = peer.getVal(); viaLora = ltx::floraHears((uint32_t)pa[3] << 24 | (uint32_t)pa[2] << 16 | (uint32_t)pa[1] << 8 | pa[0]); }
#endif
    const bool want = on && owner.hasFleet() && !ota.running() && !viaLora;
    if (work == 1) {   // 0.0.15b: an attempt under way in its own task
        CRUMB("relay.wait");
        if (now - workAt > WORK_MS) { CRUMB("relay.stuck"); cmdc = nullptr; if (cl) cl->disconnect(); workAt = now; histAdd("TDD1,relay,stuck"); }   // 0.0.23b (Gemini detector 90): no stale handle   // ends the stack's wait
        return;
    }
    if (work == 2 || work == 3) {
        const bool ok = work == 2; work = 0; workTask = nullptr;
        scanKeepAlive(now, true);   // fw 2.80: connect() stopped the scan
        if (ok) { accN = 0; upAt = now; } else { cmdc = nullptr; if (cl && cl->isConnected()) cl->disconnect(); }   // 0.0.23b (Gemini detector 90)
    }
    if (cl && cl->isConnected()) {
        if (!want) { cmdc = nullptr; cl->disconnect(); return; }
        Line l;
        for (int k = 0; k < 8 && q && xQueueReceive(q, &l, 0) == pdTRUE; k++) {
            if (strncmp(l.s, "TDD1,auth,", 10) == 0) {
                const char* a = l.s + 10;
                if (strncmp(a, "relay", 5) == 0) { proven = true; histAdd("TDD1,relay,up"); continue; }
                if (strncmp(a, "denied", 6) == 0) { cl->disconnect(); holdUntil = now + 300000; continue; }   // not our fleet: leave it 5 min
                char nb[33]; uint8_t nonce[16]; char fa[48];
                if (strlen(a) < 34 || a[32] != ',' || a[33] != '1') continue;   // only a claimed sibling (one with a fleet)
                memcpy(nb, a, 32); nb[32] = 0;
                if (!proven && hexBytes(nb, nonce, 16) && owner.fleetProof(nonce, fa, sizeof fa) && cmdc)
                    cmdc->writeValue((const uint8_t*)fa, strlen(fa), true);
                continue;
            }
            if (!proven) continue;
            char w[300]; snprintf(w, sizeof w, "TDD1,via,%s,%s", peerId, l.s);
            sendToPhone(w); if (!ownerHere()) logToSd(w);   // fw 2.40: the guest too
        }
        if (!proven && now - upAt > 10000) { cl->disconnect(); holdUntil = now + 300000; }   // not ours (or unclaimed): leave it 5 min
        return;
    }
    proven = false; cmdc = nullptr;   // 0.0.23b (Gemini detector 90): not connected, so no command handle
    if (!want || !heard || now - seenAt > 60000 || now - tryAt < 30000 || (int32_t)(now - holdUntil) < 0) return;
    tryAt = now;
    if (!cl) { cl = NimBLEDevice::createClient(); cl->setConnectTimeout(3000); }
    bondTidy(now, true);   // 0.0.44b: room for the relay's pairing before it's made, so the phone's is never pushed out
    CRUMB("relay.start");
    cmdc = nullptr; work = 1; workAt = now;
    if (xTaskCreatePinnedToCore(workRun, "relay", 6144, nullptr, 1, &workTask, 1) != pdPASS) { work = 0; workTask = nullptr; }
}
/** 0.0.15b: the attempt itself, off loop()'s task (see [relay::work]). */
void relay::workRun(void*) {
    using namespace relay;
    bool ok = false;
    if (cl->connect(peer)) {
        crumbs::put(crumbRtc.cb, "relay.secure"); cl->secureConnection();
        crumbs::put(crumbRtc.cb, "relay.find");
        NimBLERemoteService* sv = cl->isConnected() ? cl->getService(SVC_UUID) : nullptr;
        NimBLERemoteCharacteristic* lc = sv ? sv->getCharacteristic(LINE_UUID) : nullptr;
        cmdc = sv ? sv->getCharacteristic(CMD_UUID) : nullptr;
        crumbs::put(crumbRtc.cb, "relay.sub");
        ok = lc && cmdc && lc->subscribe(true, onNotify);
    }
    crumbs::put(crumbRtc.cb, "relay.done");
    work = ok ? 2 : 3;
    vTaskDelete(nullptr);
}

/** The challenge a moment after connecting (once the phone has subscribed), and dropping a phone that can't answer. */
void authTick(uint32_t now) {
    CRUMB("auth.ota");   // 0.0.15b (owner picked "Finer crash breadcrumbs"): each part of the pairing check
    {   // fw 2.20: the update's progress and end
        char r[80] = "";
        portENTER_CRITICAL(&otaMux); if (otaReply[0]) { strncpy(r, otaReply, sizeof r - 1); otaReply[0] = 0; } portEXIT_CRITICAL(&otaMux);
        if (r[0]) { sendToPhone(r); if (!ota.running() && !ota.finished()) NimBLEDevice::getScan()->start(0, false, false); }
        if (ota.idleTimeout(now, r, sizeof r)) { sendToPhone(r); NimBLEDevice::getScan()->start(0, false, false); }
        if (powerAsk) {   // fw 2.85: from the app; not during an update or an emergency
            const uint8_t a = powerAsk; powerAsk = 0;
            if (ota.running()) sendToPhone("TDD1,power,busy,update");
            else if (sos != Sos::IDLE) sendToPhone("TDD1,power,busy,sos");
            else if (a == 1) powerOff();
            else { const char* l = "TDD1,power,restart"; Serial.println(l); sendToPhone(l); histAdd(l); histFlush(); logFlush(); delay(300); ESP.restart(); }
        }
        if (otaRestartAt && (int32_t)(now - otaRestartAt) >= 0) { otaRestartAt = 0; histAdd("TDD1,fwupdate,bluetooth"); histFlush(); delay(200); ESP.restart(); }   // fw 2.25: written before the restart
    }
    CRUMB("auth.bonds");
    if (bondsClearAt && (int32_t)(now - bondsClearAt) >= 0 && !connected) { bondsClearAt = 0; if (!owner.claimed()) NimBLEDevice::deleteAllBonds(); }
    CRUMB("auth.guest");
    if (gslot::h != 0xFFFF) {   // fw 2.40: the guest slot: encrypt in 30 s, answer in 6 s, a join answered in 60 s
        if (gslot::secureDeadline && !gslot::secure && (int32_t)(now - gslot::secureDeadline) >= 0) { gslot::secureDeadline = 0; gslot::drop = true; strikes::add(now, gslot::addr); }
        if (gslot::helloAt && (int32_t)(now - gslot::helloAt) >= 0) {
            gslot::helloAt = 0; char hx[33]; for (int i = 0; i < 16; i++) snprintf(hx + 2 * i, 3, "%02x", gslot::s.nonce[i]);
            char l[64]; snprintf(l, sizeof l, "TDD1,auth,%s,1", hx); notifyTo(gslot::h, l);
        }
        if (gslot::deadline && !gslot::s.authed && !gslot::s.pending && (int32_t)(now - gslot::deadline) >= 0) { gslot::deadline = 0; gslot::drop = true; strikes::add(now, gslot::addr); }
        if (guests.expired(gslot::s, now)) { gslot::s.pending = false; notifyTo(gslot::h, "TDD1,auth,denied"); gslot::drop = true; sendToOwner("TDD1,guest,gone"); }
        if (gslot::drop) { gslot::drop = false; if (server) server->disconnect(gslot::h); }
    }
    if (!connected) return;
    CRUMB("auth.main");
    if (secureDeadline && !linkSecure && (int32_t)(now - secureDeadline) >= 0) { secureDeadline = 0; dropLink = true; strikes::add(now); }   // fw 2.26
    if (authHelloAt && (int32_t)(now - authHelloAt) >= 0) { CRUMB("auth.hello"); authHelloAt = 0; char l[64]; owner.hello(l, sizeof l); sendToPhone(l); }
    CRUMB("auth.drop");
    if (authDeadline && owner.claimed() && !owner.linesOk() && (int32_t)(now - authDeadline) >= 0) { authDeadline = 0; dropLink = true; strikes::add(now); }
    if (dropLink) { dropLink = false; if (server && connHandle != 0xFFFF) server->disconnect(connHandle); }
}
/** 0.0.41b (owner 11:28-11:32 PM logs: 090D at 23:27:21 and 1381 at 23:28:18 closed the phone's link and had lost its
 *  pairing a second later, while running, without Forget phone): with three detectors relaying each other, every
 *  detector-to-detector link pairs too, and once the board's small Bluetooth pairing store is full NimBLE drops the oldest
 *  pairing (and its connection) to make room, which can be the owner's phone. The owner's phone's identity is kept, and
 *  every 10 s the other pairings (not connected right now) are dropped until two are left, so the store never fills. */
uint8_t ownPhone[6] = {0};
static bool ownPhoneLoaded = false;
/** 0.0.41b (owner 11:40 PM picked "Keep guests too"): approved guest phones' identities (up to 4) are kept as well. */
uint8_t guestPh[4][6] = {{0}};
uint32_t guestPhId[4] = {0};   // 0.0.42b: which guest each kept phone belongs to (NVS "gstid")
static bool idSet(const uint8_t* v) { for (int i = 0; i < 6; i++) if (v[i]) return true; return false; }
void ownPhoneRemember() {
#ifndef TD_HOST
    if (!idSet(mainId) || memcmp(ownPhone, mainId, 6) == 0) return;
    memcpy(ownPhone, mainId, 6); ownPhoneLoaded = true;
    Preferences pr; pr.begin("tdd", false); pr.putBytes("ownph", ownPhone, 6); pr.end();
#endif
}
void guestPhoneRemember() {
#ifndef TD_HOST
    if (!server || gslot::h == 0xFFFF) return;
    const uint8_t* v = server->getPeerInfoByHandle(gslot::h).getIdAddress().getVal();
    if (!idSet(v)) return;
    const uint32_t gid = guests.at(gslot::s.slot).id;
    for (int i = 0; i < 4; i++) if (memcmp(guestPh[i], v, 6) == 0) { if (guestPhId[i] == gid) return; guestPhId[i] = gid; goto save; }
    memmove(guestPh[1], guestPh[0], 3 * 6); memcpy(guestPh[0], v, 6);   // newest first; the oldest of 4 makes room
    memmove(&guestPhId[1], &guestPhId[0], 3 * sizeof(uint32_t)); guestPhId[0] = gid;
save:
    { Preferences pr; pr.begin("tdd", false); pr.putBytes("gstph", guestPh, sizeof guestPh); pr.putBytes("gstid", guestPhId, sizeof guestPhId); pr.end(); }
#endif
}
/** 0.0.42b (Gemini detector 101): GUESTDEL drops the removed guest's (or every guest's) phone from the kept list, so
 *  bondTidy can let its pairing go. Phones kept by 0.0.41b (no guest id saved) go on GUESTDEL all. */
void guestPhoneForget(uint32_t id, bool all) {
#ifndef TD_HOST
    if (!ownPhoneLoaded) { Preferences pr; pr.begin("tdd", true); pr.getBytes("ownph", ownPhone, 6); pr.getBytes("gstph", guestPh, sizeof guestPh); pr.getBytes("gstid", guestPhId, sizeof guestPhId); pr.end(); ownPhoneLoaded = true; }
    bool changed = false;
    for (int i = 0; i < 4; i++) if (idSet(guestPh[i]) && (all || guestPhId[i] == id)) { memset(guestPh[i], 0, 6); guestPhId[i] = 0; changed = true; }
    if (changed) { Preferences pr; pr.begin("tdd", false); pr.putBytes("gstph", guestPh, sizeof guestPh); pr.putBytes("gstid", guestPhId, sizeof guestPhId); pr.end(); }
#else
    (void)id; (void)all;
#endif
}
// 0.0.44b (owner's 7:57 log: A435 and 090D each lost the phone's pairing ~11 min after pairing, "status 5", while the
// detectors paired with each other for the Bluetooth relay): NimBLE keeps 3 pairings by default and, when full, drops
// the OLDEST, which was the phone's. The store now holds 8 (build flag), and a relay attempt tidies first ([force]).
void bondTidy(uint32_t now, bool force) {
#ifndef TD_HOST
    static uint32_t at = 0;
    if (!force && at && now - at < 10000) return;
    at = now | 1;
    if (!ownPhoneLoaded) { Preferences pr; pr.begin("tdd", true); pr.getBytes("ownph", ownPhone, 6); pr.getBytes("gstph", guestPh, sizeof guestPh); pr.getBytes("gstid", guestPhId, sizeof guestPhId); pr.end(); ownPhoneLoaded = true; }
    if (!owner.claimed() || !idSet(ownPhone)) return;
    for (int guard = 0; guard < 16 && NimBLEDevice::getNumBonds() > 2; guard++) {
        bool dropped = false;
        for (int i = 0; i < NimBLEDevice::getNumBonds(); i++) {
            NimBLEAddress a = NimBLEDevice::getBondedAddress(i);
            const uint8_t* v = a.getVal();
            if (memcmp(v, ownPhone, 6) == 0) continue;   // the owner's phone: never
            bool guest = false; for (int g = 0; g < 4; g++) if (idSet(guestPh[g]) && memcmp(v, guestPh[g], 6) == 0) guest = true;
            if (guest) continue;   // an approved guest's phone: never either
            bool linked = false;
            if (server) for (int k = 0; k < server->getConnectedCount(); k++)
                if (memcmp(server->getPeerInfo(k).getIdAddress().getVal(), v, 6) == 0) { linked = true; break; }
            if (relay::cl && relay::cl->isConnected() && memcmp(relay::cl->getPeerAddress().getVal(), v, 6) == 0) linked = true;
            if (linked) continue;
            NimBLEDevice::deleteBond(a); histAdd("TDD1,pair,tidy"); dropped = true; break;
        }
        if (!dropped) break;
    }
#else
    (void)now; (void)force;
#endif
}

/** The button held 5 s within 1 minute of power-up (fw 2.69, owner; was 10 s): forget the paired phone (for a lost or replaced phone). */
void ownerReset() {
    memset(ownPhone, 0, 6); memset(guestPh, 0, sizeof guestPh); memset(guestPhId, 0, sizeof guestPhId); { Preferences pr; pr.begin("tdd", false); pr.remove("ownph"); pr.remove("gstph"); pr.remove("gstid"); pr.end(); }   // 0.0.41b
    owner.clear(); ownerSave(); dropLink = connected; guests.clear(); guestSave(); guestDrop(nullptr); NimBLEDevice::deleteAllBonds();   // fw 2.40: guests go too   // fw 2.26: the old phone's link keys go too
    bondsClearAt = (millis() + 2000) | 1;   // 0.0.35b: and again once the phone's link has dropped (a pairing made while it was still up is gone too)
    Serial.println("TDD1,auth,cleared"); histAdd("TDD1,pair,cleared,button");
#if TD_HAS_OLED
    if (!TD_HAS_DISPLAY) { oledShowNow(); uiNotice("Pairing cleared", "Phone pairing cleared", "Connect Trail Dash"); oledPush(); delay(2500); return; }
#endif
#if TD_HAS_DISPLAY
    setScreen(false);   // fw 2.25: the 1 s hold on the way to 5 s turned the screen off
    tft.fillRect(0, TD_UI_H / 2, TD_UI_W, 70, ui::CARD); tft.setTextColor(ui::TEXT, ui::CARD); tft.setTextDatum(TL_DATUM);   // fw 2.65: any screen size
    tft.drawString("Phone pairing cleared", 8, TD_UI_H / 2 + 8, TD_UI_W >= 300 ? 4 : 2); tft.drawString("Connect Trail Dash to pair again.", 8, TD_UI_H / 2 + 42, 2);
    delay(2500); redraw = true;
#endif
}

/** fw 2.69 (owner: "lets make it a power button"; picked the 'Turning off' screen as the sign): a 3 s hold on PRG / BOOT
 *  (after the first 2 minutes) turns the detector off: "Turning off" for 2 s, then the radios, GPS, screen and
 *  peripherals off and the chip in deep sleep (microamps). A press of the same button starts it again from scratch.
 *  USB-C still charges a battery while it's off; plugging it in doesn't turn it on. */
#ifndef TD_HOST
/** fw 2.78 (blind review, owner picked "Hold radio power off"): every pin that powers something and must stay off while
 *  the detector is off: GPS, Vext, the peripherals' power, the LED and backlight, the radio front end (V4, V4-R8,
 *  Tracker V2, T-Beam 1W), the T-Beam 1W fan and the T190's panel switch. powerOff() drives them off and holds them;
 *  setup() lets go. Pins a board doesn't have are skipped. */
static int offPins(int* out, int cap) {
    const int all[] = {
#ifdef TD_GPS_EN
        TD_GPS_EN,
#endif
#ifdef TD_POWER_PIN
        TD_POWER_PIN,
#endif
#ifdef TD_LORA_PA_POWER
        TD_LORA_PA_POWER,
#endif
#ifdef TD_LORA_PA_EN
        TD_LORA_PA_EN,
#endif
#ifdef TD_LORA_PA_CTX
        TD_LORA_PA_CTX,
#endif
#ifdef TD_LORA_RXEN
        TD_LORA_RXEN,
#endif
#ifdef TD_FAN_PIN
        TD_FAN_PIN,
#endif
        TD_STFT_PWR, TD_VEXT_PIN, LED_R, BL_PIN };
    int n = 0;
    for (int k : all) if (k >= 0 && n < cap) out[n++] = k;
    return n;
}
// fw 2.78 (blind review): turned off with the button still held: it sleeps until the button is let go, then once more
// until a fresh press, so a held or stuck button can't turn it straight back on
RTC_DATA_ATTR static bool offAfterRelease = false;
static void sleepUntilPress() {
    rtc_gpio_pullup_en((gpio_num_t)BOOT_BTN); rtc_gpio_pulldown_dis((gpio_num_t)BOOT_BTN);
    gpio_deep_sleep_hold_en();
    if (offAfterRelease) esp_sleep_enable_ext0_wakeup((gpio_num_t)BOOT_BTN, 1);   // wakes when let go...
    else esp_sleep_enable_ext0_wakeup((gpio_num_t)BOOT_BTN, 0);                   // ...or on the next press
    esp_deep_sleep_start();
}
#endif

/** fw 2.69 (owner: "lets make it a power button"; picked the 'Turning off' screen as the sign): a 3 s hold on PRG / BOOT
 *  (after the first minute) turns the detector off: "Turning off" for 2 s, then the radios, GPS, screen and
 *  peripherals off and the chip in deep sleep (microamps). A press of the same button starts it again from scratch.
 *  USB-C still charges a battery while it's off; plugging it in doesn't turn it on. */
void powerOff(bool lowBatt) {
    // fw 2.77 (owner chose "Low-battery auto off"): the same shutdown when the battery runs flat; the phone is told why
    const char* l = lowBatt ? "TDD1,power,off,lowbatt" : "TDD1,power,off";
    Serial.println(l); sendToPhone(l); histAdd(l); histFlush(); logFlush();
#ifndef TD_HOST
    const bool canWake = rtc_gpio_is_valid_gpio((gpio_num_t)BOOT_BTN);
#else
    const bool canWake = true;
#endif
    // fw 2.78 (blind review): the button's real name (the T-Deck's is the trackball), and "Restarting" on a board whose
    // button can't wake it from sleep (it restarts instead of turning off)
    const char* title = !canWake ? "Restarting" : lowBatt ? "Battery low" : "Turning off";
#if TD_HAS_OLED
    if (!TD_HAS_DISPLAY) { oledShowNow(); uiNotice(title, !canWake ? "" : lowBatt ? "Charge, then" : "Press " TD_BOOT_NAME, !canWake ? "" : lowBatt ? "press " TD_BOOT_NAME : "to turn on"); oledPush(); }
#endif
#if TD_HAS_DISPLAY
    setScreen(false);
    tft.fillScreen(ui::BG); tft.setTextDatum(MC_DATUM);
    tft.setTextColor(ui::TEXT, ui::BG); tft.drawString(title, TD_UI_W / 2, TD_UI_H / 2 - 14, 4);
    if (canWake) { tft.setTextColor(ui::MUTED, ui::BG); tft.drawString("Press " TD_BOOT_NAME " to turn on", TD_UI_W / 2, TD_UI_H / 2 + 18, 2); }
    tft.setTextDatum(TL_DATUM);
#endif
    delay(2000);
#ifndef TD_HOST
    const uint32_t t = millis(); while (digitalRead(BOOT_BTN) == LOW && millis() - t < 15000) delay(10);   // let go first, or it wakes at once
    offAfterRelease = digitalRead(BOOT_BTN) == LOW;   // fw 2.78: still held after 15 s: sleep until it's let go
    delay(50);
    LoraRx::sleep();
    NimBLEDevice::getScan()->stop(); NimBLEDevice::getAdvertising()->stop();
    esp_wifi_set_promiscuous(false); esp_wifi_stop();
#ifdef TD_GPS_EN
    digitalWrite(TD_GPS_EN, TD_GPS_EN_ON == HIGH ? LOW : HIGH);
#endif
#if defined(TD_VEXT_PIN)
    if (TD_VEXT_PIN >= 0) digitalWrite(TD_VEXT_PIN, TD_VEXT_ON == HIGH ? LOW : HIGH);
#endif
#if TD_HAS_OLED
    oledPower(false);
#endif
#if TD_HAS_DISPLAY
    setScreen(true);
#endif
#ifdef TD_POWER_PIN
    digitalWrite(TD_POWER_PIN, TD_POWER_ON == HIGH ? LOW : HIGH);   // the screen / peripherals' own power
#endif
    // fw 2.78 (blind review, owner picked "Hold radio power off"): the radio front end, the fan and the T190 panel off
#ifdef TD_LORA_PA_POWER
    digitalWrite(TD_LORA_PA_POWER, LOW);
#endif
#ifdef TD_LORA_PA_EN
    digitalWrite(TD_LORA_PA_EN, LOW);
#endif
#ifdef TD_LORA_PA_CTX
    digitalWrite(TD_LORA_PA_CTX, LOW);
#endif
#ifdef TD_LORA_RXEN
    digitalWrite(TD_LORA_RXEN, LOW);
#endif
#ifdef TD_FAN_PIN
    pinMode(TD_FAN_PIN, OUTPUT); digitalWrite(TD_FAN_PIN, LOW);
#endif
    if (TD_STFT_PWR >= 0) { pinMode(TD_STFT_PWR, OUTPUT); digitalWrite(TD_STFT_PWR, TD_STFT_PWR_ON == HIGH ? LOW : HIGH); }
    // fw 2.78 (blind review, owner picked "Truly off: T-Beam, Pager"): the rails this firmware switched on go off
#ifdef TD_PMU_RAILS
    pmuDown();
#endif
#ifdef TD_XL9555_ADDR
    xlDown();
#endif
    if (LED_R >= 0) digitalWrite(LED_R, TD_LED_OFF);
    if (BL_PIN >= 0) {   // fw 2.70 (Detector Gemini 56): the backlight as a plain low output, held below (LEDC stops in deep sleep)
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
        if (!TD_BL_ONOFF) ledcDetach(BL_PIN);
#else
        if (!TD_BL_ONOFF) ledcDetachPin(BL_PIN);
#endif
        pinMode(BL_PIN, OUTPUT); digitalWrite(BL_PIN, LOW);
    }
    {   // keep these pins off through deep sleep (they'd float otherwise); setup() lets go
        int keep[16]; const int n = offPins(keep, 16);
        for (int i = 0; i < n; i++) gpio_hold_en((gpio_num_t)keep[i]);
        gpio_deep_sleep_hold_en();
    }
    if (!canWake) { ESP.restart(); return; }   // no wake-capable button: a restart instead
    sleepUntilPress();
#endif
}

void setup() {
#ifndef TD_HOST
    // fw 2.78 (blind review): turned off while the button was still held: it woke because the button was let go; go
    // back to sleep until a real press (the pins are still held off)
    if (offAfterRelease && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) { offAfterRelease = false; sleepUntilPress(); }
    offAfterRelease = false;
    {   // fw 2.69: turned on again after the power button: let go of the pins held off while it slept
        int held[16]; const int n = offPins(held, 16);   // fw 2.78: the same list powerOff() holds
        for (int i = 0; i < n; i++) gpio_hold_dis((gpio_num_t)held[i]);
        if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) rtc_gpio_deinit((gpio_num_t)BOOT_BTN);   // PRG back to a normal pin
    }
#endif
    Serial.begin(115200);
    // fw 2.27 (owner chose 160 MHz): Wi-Fi and Bluetooth need only an 80 MHz bus clock; 160 MHz (was the default 240)
    // keeps headroom for busy scans, the screen, ECDH pairing and updates, and runs cooler on less power
    setCpuFrequencyMhz(160);
#if !defined(TD_HOST) && __has_include("esp_pm.h")
    {   // fw 2.48 (owner chose, Detector Gemini 35/39): 160 MHz when busy, down to 80 MHz between jobs (no light sleep, so
        // Bluetooth and Wi-Fi scanning are unchanged); a core built without power management keeps 160 MHz
        esp_pm_config_t pm = {}; pm.max_freq_mhz = 160; pm.min_freq_mhz = 80; pm.light_sleep_enable = false;
        if (esp_pm_configure(&pm) != ESP_OK) Serial.println("TDD1,pm,fixed160");
    }
#endif
    // fw 2.36 (Gemini, fw 2.34 review: "verify GPIO 15 power-up timing and shared-SPI CS idle states"): every chip
    // select on a shared bus is held high (idle) before the peripherals are powered, so nothing wakes up selected, and
    // the power rail gets its board's settling time before anything talks on the bus
#ifdef TD_HOLD_HIGH_1
    pinMode(TD_HOLD_HIGH_1, OUTPUT); digitalWrite(TD_HOLD_HIGH_1, HIGH);   // another chip on the screen's bus stays off it
#endif
#ifdef TD_HOLD_HIGH_2
    pinMode(TD_HOLD_HIGH_2, OUTPUT); digitalWrite(TD_HOLD_HIGH_2, HIGH);   // fw 2.34: a second one (T-Embed: its screen)
#endif
#ifdef TD_HOLD_LOW_1
    pinMode(TD_HOLD_LOW_1, OUTPUT); digitalWrite(TD_HOLD_LOW_1, LOW);      // fw 2.34: an unused screen's backlight off
#endif
    if (TD_SD_CS >= 0) { pinMode(TD_SD_CS, OUTPUT); digitalWrite(TD_SD_CS, HIGH); }   // fw 2.36: every board (was shared-bus only)
#ifdef TD_POWER_PIN
    pinMode(TD_POWER_PIN, OUTPUT); digitalWrite(TD_POWER_PIN, TD_POWER_ON); delay(TD_POWER_SETTLE_MS);   // fw 2.5: T-Deck: power the screen and touch (fw 2.52: the V4 kit: LOW)
#endif
#if defined(TD_BOARD_HELTEC_V4) && !defined(TD_HOST)
    {   // fw 2.52: in the touch kit? (Vext LOW powers its touch controller, as it does the OLED)
        pinMode(TD_VEXT_PIN, OUTPUT); digitalWrite(TD_VEXT_PIN, LOW); delay(30);
        // fw 2.53 (Detector Gemini 41): the touch controller is reset (44 low 10 ms, then high 50 ms) so it answers
        pinMode(44, OUTPUT); digitalWrite(44, LOW); delay(10); digitalWrite(44, HIGH); delay(50);
        Wire1.begin(47, 48, 100000); Wire1.beginTransmission(0x2E); v4Kit = Wire1.endTransmission() == 0; Wire1.end();
        if (!v4Kit) pinMode(44, INPUT);   // a plain V4: the pin is left as it was
    }
#endif
    pinOut(LED_R); pinOut(LED_G); pinOut(LED_B);
    pinMode(BOOT_BTN, INPUT_PULLUP);
    keys::load();   // fw 2.47: add-on buttons and the board's own extras
#if TD_TOUCH_XPT_BITBANG
    pinMode(TOUCH_CLK, OUTPUT); pinMode(TOUCH_MOSI, OUTPUT); pinMode(TOUCH_CS, OUTPUT); pinMode(TOUCH_MISO, INPUT);
    digitalWrite(TOUCH_CS, HIGH);
#endif
    pinW(LED_R, TD_LED_OFF); pinW(LED_G, TD_LED_OFF); pinW(LED_B, TD_LED_OFF);
#if TD_HAS_DISPLAY
    gfxBegin();   // fw 2.3: the board's panel (LovyanGFX)
    ui::init(); dash::colors();
    blBegin(); blWrite(255);   // backlight by PWM (after tft.init)
#endif
    if (LDR_PIN >= 0) { analogSetAttenuation(ADC_0db); pinMode(LDR_PIN, INPUT); }   // the light sensor, as in the CYD's own example
    { Preferences pr; pr.begin("tdd", false); bootNo = pr.getULong("boot", 0) + 1; pr.putULong("boot", bootNo); pr.end(); }
    // 0.0.7b: the last run's breadcrumbs (crash detail for the boot line), then a fresh set for this run
    crumbs::tail(crumbTail, sizeof crumbTail, crumbRtc); crumbs::reset(crumbRtc); CRUMB("setup");
    loadSettings(); loadKnown();   // v2.1.67
#if TD_TOUCH_CST3XX
    cst::begin(TD_TP_SDA, TD_TP_SCL, TD_TP_RST);   // fw 2.57
#endif
#if TD_TOUCH_CHSC6X
    chs::begin(TD_TP_SDA, TD_TP_SCL, TD_TP_RST);   // fw 2.62
#endif
    if (!tcal.ok && TD_HAS_DISPLAY && (TD_TOUCH_XPT_BITBANG || TD_TOUCH_LGFX || TD_TOUCH_CST3XX || TD_TOUCH_CHSC6X)) over = Over::CAL;   // first start: touch setup
#ifdef TD_XL9555_ADDR
    xlUp();    // fw 2.61: the T-Lora Pager powers its radio, GPS and card through it
#if TD_MESH_STORE && defined(TD_KB_TCA8418)
    pcomp::begin();   // fw 2.91: its keyboard (powered by the expander just now)
#endif
#endif
#ifdef TD_PMU_RAILS
    pmuUp();   // fw 2.28: the T-Beams power their radio, GPS, screen and card from it
#endif
#if TD_SD_MMC
    SD_MMC.setPins(TD_SD_CLK, TD_SD_CMD, TD_SD_D0); sdOk = SD_MMC.begin("/sdcard", true);   // fw 2.29: 1-bit SDMMC
#elif TD_SD_CS >= 0 && defined(TD_SD_SCK) && (defined(TD_STFT_SHARED) || (defined(TD_CC1101_SCK) && TD_SD_SCK == TD_CC1101_SCK))
    // fw 2.63 (Detector Gemini 52): the card shares its bus with the screen / CC1101 (T-Embed, T-Lora Pager): the one
    // SPI object they use, so all three share its lock (a second SPIClass on the same FSPI could collide mid-transfer)
    SPI.begin(TD_SD_SCK, TD_SD_MISO, TD_SD_MOSI); sdOk = SD.begin(TD_SD_CS, SPI);
#elif TD_SD_CS >= 0 && defined(TD_SD_SCK)
    { static SPIClass sdSpi(FSPI); sdSpi.begin(TD_SD_SCK, TD_SD_MISO, TD_SD_MOSI, TD_SD_CS); sdOk = SD.begin(TD_SD_CS, sdSpi); }   // fw 2.28: its own bus
#elif TD_SD_CS >= 0 && TD_SD_VSPI
    { static SPIClass sdSpi(VSPI); sdOk = SD.begin(TD_SD_CS, sdSpi); }
#elif TD_SD_CS >= 0 && TD_SD_SHARED
    SPI.begin(TD_LCD_SCLK, TD_LCD_MISO, TD_LCD_MOSI); sdOk = SD.begin(TD_SD_CS, SPI);   // fw 2.5: on the screen's bus
#elif TD_SD_CS >= 0
    sdOk = SD.begin(TD_SD_CS);
#endif
    logStoreSetup();   // fw 2.32: card, else flash
    histScan();   // fw 1.8   // microSD on VSPI (CS 5, SCK 18, MISO 19, MOSI 23)
    hits = xQueueCreate(32, sizeof(Hit));
    cmds = xQueueCreate(6, sizeof(Cmd));   // fw 2.0: before the link starts
    raws = xQueueCreate(6, sizeof(Raw));
#if TD_HAS_OLED
    oledBegin(TD_OLED_SDA, TD_OLED_SCL, TD_OLED_RST, TD_OLED_ADDR);   // fw 2.6: no answer: carry on without it
#if TD_STATUS_TFT
    {   // fw 2.45: the board's own small color panel
        TftCfg t; t.kind = TD_STATUS_TFT; t.sck = TD_STFT_SCK; t.mosi = TD_STFT_MOSI; t.miso = TD_STFT_MISO; t.cs = TD_STFT_CS;
        t.dc = TD_STFT_DC; t.rst = TD_STFT_RST; t.bl = TD_STFT_BL; t.w = TD_STFT_W; t.h = TD_STFT_H; t.xoff = TD_STFT_XOFF;
        t.yoff = TD_STFT_YOFF; t.madctl = TD_STFT_MADCTL; t.invert = TD_STFT_INVERT; t.sharedSpi = TD_STFT_SHARED;
        t.power = TD_STFT_PWR; t.powerHigh = TD_STFT_PWR_ON == HIGH;   // fw 2.58: the T190's panel switch
        oledBeginTft(t);
    }
#endif
    disp::load();   // fw 2.45: an add-on screen set from the app
#if defined(TD_KNOB_A)
    uiSetKnob(true);   // 0.0.17b: the T-Embed's knob: "Press" to pick, "Turn" to move
#endif
    if (oledPresent()) { uiBoot(FW_VERSION); oledPush(); }   // fw 2.55
#endif
#if TD_HAS_MESH
    meshSetup();
#endif
#if TD_LORA_ADDON
    loraPinsLoad();   // fw 2.92: the add-on module's pins, set from the app
#endif
#if TD_HAS_LORA_RX
    loraOn = LoraRx::begin();   // fw 2.16
#if TD_HAS_LORA_RX
    if (loraOn) mc::load();   // fw 3.02
#endif
    Serial.println(loraOn ? "TDD1,lora,on" : "TDD1,lora,off");
#endif
#if TD_HAS_GPS
    gpsSetup();   // fw 2.28
#endif
    // 0.0.33b (owner 2:51 PM: "be sure the Detector ID shows" on the phone's pairing screen): Android's pairing request
    // names the device by its Bluetooth device name, which was plain "Dash Detector". The ID comes from the Bluetooth
    // address, which is the chip's BT MAC, so the name with the ID is known before Bluetooth starts
    {
        uint8_t m[6] = {0};
        if (esp_read_mac(m, ESP_MAC_BT) == ESP_OK) { snprintf(devId, sizeof devId, "TD-%02X%02X", m[4], m[5]); snprintf(devName, sizeof devName, "Dash Detector %s", devId); }
    }
    NimBLEDevice::init(devName);
    // fw 2.26 (owner: "encrypt the link"): bond with LE Secure Connections; no screen or keys to compare on most boards,
    // so Just Works (the ECDH still keeps listeners out; the pairing key check (CLAIMX / AUTH) proves it's our phone)
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);   // the app finds it by its service UUID (fw 2.12 advertised "Dash Detector")
    {   // its ID from the last two bytes of its Bluetooth address
        const uint8_t* a = NimBLEDevice::getAddress().getVal();   // least significant byte first
        snprintf(devId, sizeof devId, "TD-%02X%02X", a[1], a[0]);
        snprintf(devName, sizeof devName, "Dash Detector %s", devId);
    }
    { Preferences pr; pr.begin("tdd", true); pr.getString("dname", userName, sizeof userName); pr.end(); }   // fw 2.60
    ownerLoad();   // fw 2.18
    guestLoad();   // fw 2.40
    ltx::load();   // fw 2.35
#if TD_HAS_LORA_RX
    if (loraOn) ltx::applyRadio();   // fw 2.81: the saved region, preset and primary channel
#endif
    trips::load(); Addons::begin();   // fw 2.36
    startLink();
    NimBLEScan* scan = NimBLEDevice::getScan();
    scan->setScanCallbacks(&scanCb, true);   // every advert, so repeats keep coming
    scan->setActiveScan(true);               // scan responses carry names
    scan->setInterval(100);
    scan->setWindow(50);                     // fw 2.59 (owner chose 50 of 100 ms, Gemini detector row 49; was 70): leaves the radio time for Wi-Fi
    scan->setDuplicateFilter(false);
    scan->setMaxResults(0);                  // callbacks only: nothing kept per device
    scan->start(0, false, false);
    startWifi();
    wlink::rekey();   // 0.0.2b: the direct Wi-Fi hop (after Wi-Fi is up and the fleet key is loaded)
    Serial.println("TDD1,hello");
    boardLine();   // fw 2.19
    lastNewAt = millis();   // fw 2.30 (Gemini, detector row 22): the 5-minute quiet clock starts when setup ends
    draw();
#ifndef TD_HOST
    {   // fw 2.58 (Gemini, detector row 46): a task watchdog on loop(): stuck 30 s (an I2C or card hang) and it restarts
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
        esp_task_wdt_config_t c = {}; c.timeout_ms = 30000; c.idle_core_mask = 0; c.trigger_panic = true;
        if (esp_task_wdt_reconfigure(&c) != ESP_OK) esp_task_wdt_init(&c);
#else
        esp_task_wdt_init(30, true);
#endif
        esp_task_wdt_add(nullptr);
    }
#endif
}

/** fw 2.77 (owner chose "Low-battery auto off"): below 3.3 V on three readings in a row (3 minutes, so a dip under load
 *  doesn't count) the detector turns itself off, as the power button does, so the cell isn't drained flat. A reading
 *  under 2.5 V means no battery (USB only) and is ignored; never during an emergency. PRG turns it back on. */
// fw 2.78 (blind review, owner picked "Safer low-battery off"): the rule is core/lowbatt.h: a real cell seen since start,
// three steady low readings, and not during an emergency or while a firmware update is being written
void lowBattCheck() {
    static LowBatt lb;
    if (lb.feed(batMv, sos != Sos::IDLE || ota.running())) powerOff(true);
}
#if defined(TD_BAT_ADC) && !defined(TD_HOST)
/** fw 2.51 (owner: each detector's battery in the app): the battery's millivolts, once a minute while a phone is linked
 *  (8 readings averaged; the divider switched on only while reading). The app works out the percent. */
void batTick(uint32_t now) {
    static uint32_t at = 0;
    if (at && now - at < 60000) return;   // fw 2.55: every minute, phone or not (the screen shows it too)
    at = now | 1;
#ifdef TD_BAT_CTRL
    pinMode(TD_BAT_CTRL, OUTPUT); digitalWrite(TD_BAT_CTRL, TD_BAT_CTRL_ON); delayMicroseconds(500);
#endif
    // fw 2.78 (blind review, owner picked "Small fixes"): the x4.9 dividers (Heltec, Vision Master) read at 2.5 dB, as
    // Meshtastic does and as the trim factors in TD_BAT_MUL were measured (a full cell is about 0.86 V at the pin)
    // 0.0.40b (owner 9:34 PM log: Heltec V4 1381, battery fitted, read 10.3 V; every Heltec log reads 10.8-11.3 V):
    // analogReadMilliVolts converts with the 11 dB calibration even after the pin was set to 2.5 dB, so a 0.8 V pin
    // came back as about 2 V (x2.5). The pin now stays at the default 11 dB, which the conversion matches (0.8 V is
    // well inside its range), and a reading no single cell can give is dropped (no battery, or a bad read).
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(TD_BAT_ADC);
#ifdef TD_BAT_CTRL
    digitalWrite(TD_BAT_CTRL, TD_BAT_CTRL_ON == HIGH ? LOW : HIGH);
#endif
    const uint32_t mv = sum / 8 * TD_BAT_MUL / 1000;
    if (mv < 2500 || mv > 4500) return;
    batMv = mv;
    lowBattCheck();   // fw 2.77
    if (!phoneLinked()) return;
    char l[32]; snprintf(l, sizeof l, "TDD1,batt,%lu", (unsigned long)batMv);
    Serial.println(l); sendToPhone(l);
}
#elif defined(TD_BAT_BQ27220) && !defined(TD_HOST)
/** fw 2.63 (owner chose Detector Gemini 53): a board with a BQ27220 fuel gauge (T-Embed CC1101: I2C 0x55 on its
 *  internal bus) reads the battery's millivolts from the gauge (Voltage, register 0x08, little-endian), once a minute. */
void batTick(uint32_t now) {
    static uint32_t at = 0; static bool begun = false;
    if (at && now - at < 60000) return;
    // 0.0.39b (owner 9:12 PM log: 090D, a T-Embed, froze 4 s after a start, "watchdog ... at=batt"): the first read
    // waits until 15 s after start (the PN532 on the same bus is still starting), and a stuck bus gives up after 20 ms
    if (now < 15000) return;
    at = now | 1;
    if (!begun) { Wire.begin(TD_BAT_SDA, TD_BAT_SCL); Wire.setTimeOut(20); begun = true; }   // same pins as the PN532: begin is shared
    Wire.beginTransmission(0x55); Wire.write((uint8_t)0x08);
    if (Wire.endTransmission(false) != 0 || Wire.requestFrom(0x55, 2) != 2) return;
    const uint32_t mv = (uint32_t)Wire.read() | ((uint32_t)Wire.read() << 8);
    if (mv < 2500 || mv > 4500) return;   // no battery fitted, or a bad read
    batMv = mv;
    lowBattCheck();   // fw 2.77
    if (!phoneLinked()) return;
    char l[32]; snprintf(l, sizeof l, "TDD1,batt,%lu", (unsigned long)batMv);
    Serial.println(l); sendToPhone(l);
}
#endif

void loop() {
    static bool wasProven = false;   // fw 2.78 (blind review): dark once the paired phone has proven itself, every board
    const bool provenNow = phoneProven();
    if (provenNow && !wasProven) screenOffOnLink = true;
    wasProven = provenNow;
    if (screenOffOnLink) {   // fw 2.76 (owner): a phone on Bluetooth: the phone is the screen
        screenOffOnLink = false;
        if (provenNow && sos == Sos::IDLE) {
#if TD_HAS_OLED
            if (!TD_HAS_DISPLAY) oledOffNow();
#endif
#if TD_HAS_DISPLAY
            if (!screenOff && BL_PIN >= 0 && over == Over::NONE) { screenOff = true; quietOff = true; blWrite(0); panelSleep(true); }
#endif
        }
    }
#ifndef TD_HOST
    esp_task_wdt_reset();   // fw 2.58
#endif
    static uint32_t hopAt = 0, drawAt = 0;
    uint32_t& ledOff = ledOffAt;
    static char cmdLine[200]; static uint8_t cmdLen = 0;
    const uint32_t now = millis();
    crumbRtc.loops++; CRUMB("loop");
    CRUMB("bonds"); bondTidy(now, false);   // 0.0.41b: the owner's phone's pairing is never crowded out
#ifndef TD_HOST
    if ((crumbRtc.loops & 63) == 0) crumbs::heap(crumbRtc, ESP.getFreeHeap());   // 0.0.7b
    {   // 0.0.25b (owner picked "Watch V4 free memory": Vehicle crashed at 37 KB): free, lowest and largest block every 5 min
        static uint32_t heapAt = 0; const uint32_t tn = millis();
        if (!heapAt || tn - heapAt >= 300000UL) { heapAt = tn | 1; char b[64];
            snprintf(b, sizeof b, "TDD1,heap,%lu,%lu,%lu", (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(), (unsigned long)ESP.getMaxAllocHeap());
            histAdd(b); }
    }
    {   // 0.0.23b (Gemini detector 91): Bluetooth link events lost to a full queue show in the log (at most every 10 s)
        static uint32_t lostSaid = 0, lostAt = 0; const uint32_t lost = linkQLost, tn = millis();
        if (lost != lostSaid && tn - lostAt > 10000) { lostSaid = lost; lostAt = tn; char b[40]; snprintf(b, sizeof b, "TDD1,linkq,lost,%lu", (unsigned long)lost); histAdd(b); }
    }
#endif
#if (defined(TD_BAT_ADC) || defined(TD_BAT_BQ27220)) && !defined(TD_HOST)
    CRUMB("batt"); batTick(now);   // fw 2.51 (fw 2.63: or a fuel gauge)
#endif
#if defined(TD_IMU_SDA) || defined(TD_IMU_SHARED)
    CRUMB("imu"); imu::tick(now);   // fw 2.22: the optional accelerometer (tilt for the app)
#endif
#if TD_HAS_GPS
    CRUMB("gps"); gpsTick(now);   // fw 2.28
#endif
    while (Serial.available() > 0) {   // commands over USB, one per line
        const int c = Serial.read();
        if (c == '\n' || c == '\r') { if (cmdLen) { cmdLine[cmdLen] = 0; serialCmdAt = millis();
            if (strcmp(cmdLine, "BOARD?") == 0) boardLine(); else command(cmdLine);   // fw 2.19: BOARD? over USB only
            cmdLen = 0; } }
        else if (cmdLen < sizeof cmdLine - 1) cmdLine[cmdLen++] = (char)c;
    }
    {   // fw 2.0: the phone's commands, run here (queued by the Bluetooth task)
        static Cmd in;
        for (int k = 0; k < 6 && xQueueReceive(cmds, &in, 0) == pdTRUE; k++) {
            if (in.h == gslot::h && in.gen == gslot::gen) { if (gslot::secure) guestCommand(in.c); continue; }   // fw 2.40: the guest slot
            if (in.h == connHandle && in.gen == connGen && linkSecure) phoneCommand(in.c);   // fw 2.26: encrypted links only
        }
    }
    CRUMB("link"); linkTick();   // 0.0.15b: connections, encryption and ends, from the Bluetooth task
    CRUMB("auth"); authTick(now);   // fw 2.18
    CRUMB("relay"); relayTick(now);  // fw 2.34
    CRUMB("wlink"); wlink::tick(now);  // 0.0.2b
    ddet::tick();   // 0.0.14b: Dash Detectors free to add, close by
    CRUMB("saver"); saver::tick(now);  // 0.0.2b
    saver::loraTick();  // 0.0.4b
    CRUMB("scankeep"); scanKeepAlive(now);  // fw 2.80
    CRUMB("adv"); advTick(now);   // fw 2.0
    pairTick(now);   // 0.0.17b
    if (picksDueAt && connected && (int32_t)(now - picksDueAt) >= 0) {   // fw 2.2: picks to the phone; ask for the list
        picksDueAt = 0;   // fw 2.17: no gauges on the board any more: no picks to send, no gauge list to ask for
    }
    if (now - hopAt >= hopMs() && !gwBusy) {   // 0.0.2b: 500 ms on battery (saver)
        hopAt = now;
        portENTER_CRITICAL(&floodMux); const bool da = deauth.dwellEnd(now, 10, 60000);
        uint8_t dTx[6], dBssid[6], dRx[6]; memcpy(dTx, deauth.topTx, 6); memcpy(dBssid, deauth.topBssid, 6); memcpy(dRx, deauth.topRx, 6);
        const uint16_t dN = deauth.last, dTop = deauth.topN, dAll = deauth.lastBcast; const int dRssi = deauth.topRssi; const uint8_t dSenders = deauth.senders;
        portEXIT_CRITICAL(&floodMux);
        if (da) {   // 10+ in a quarter second: an attack, not a device leaving
            // 0.0.30b (owner picked "Record sender and target" and "Tell building Wi-Fi apart"):
            // TDD1,deauth,<count>,<channel>,<sender>,<network>,<target or *>,<dBm>,<sender's share %>,<senders>,
            //   <known: 2 a nearby access point, 1 the same radio as one, 0 not>,<that network's name as hex>
            // Older apps read the first two fields only.
            char ap[33] = ""; int known;
            portENTER_CRITICAL(&netsMux);
            known = wifiNets.knownAp(dTx, now, ap); if (!known) known = wifiNets.knownAp(dBssid, now, ap);
            portEXIT_CRITICAL(&netsMux);
            char hx[65]; int k = 0; for (const char* q = ap; *q && k < 64; q++) k += snprintf(hx + k, sizeof hx - k, "%02X", (uint8_t)*q);
            hx[k] = 0;
            char rx[18]; if (dAll * 2 >= dN) snprintf(rx, sizeof rx, "*");
            else snprintf(rx, sizeof rx, "%02X:%02X:%02X:%02X:%02X:%02X", dRx[0], dRx[1], dRx[2], dRx[3], dRx[4], dRx[5]);
            char l[200]; snprintf(l, sizeof l, "TDD1,deauth,%u,%u,%02X:%02X:%02X:%02X:%02X:%02X,%02X:%02X:%02X:%02X:%02X:%02X,%s,%d,%u,%u,%d,%s",
                dN, channel, dTx[0], dTx[1], dTx[2], dTx[3], dTx[4], dTx[5], dBssid[0], dBssid[1], dBssid[2], dBssid[3], dBssid[4], dBssid[5],
                rx, dRssi, dN ? (unsigned)(dTop * 100u / dN) : 0u, dSenders, known, hx);
            char d[20]; snprintf(d, sizeof d, "ch %u, %u frames", channel, dN);
            event(Det::Kind::WIFI_ATTACK, l, "deauth", d);
        }
        // fw 1.0: a beacon flood in this dwell; a burst of pairing popups (checked every hop)
        portENTER_CRITICAL(&floodMux); const bool fl = flood.dwellEnd(now, 15, 60000); const uint16_t fn = flood.last; portEXIT_CRITICAL(&floodMux);
        if (fl) {
            char l[48]; snprintf(l, sizeof l, "TDD1,beaconflood,%u,%u", fn, channel);
            char d[20]; snprintf(d, sizeof d, "ch %u, %u fake nets", channel, fn);
            event(Det::Kind::BEACON_FLOOD, l, "flood", d);
        }
        portENTER_CRITICAL(&spamMux); const bool sp = spam.check(now, 20, 10000, 60000); const uint16_t sn = spam.last; const int sr = spam.lastRssi; portEXIT_CRITICAL(&spamMux);
        if (sp) {
            char l[48]; snprintf(l, sizeof l, "TDD1,blespam,%u,%d", sn, sr);
            char d[20]; snprintf(d, sizeof d, "%u fake devices", sn);
            event(Det::Kind::BLE_SPAM, l, "popups", d);
        }
        portENTER_CRITICAL(&floodMux); const bool af = authFlood.dwellEnd(now, 30, 60000); portEXIT_CRITICAL(&floodMux);
        if (af) {   // 30+ authentications in a quarter second
            char l[48]; snprintf(l, sizeof l, "TDD1,authflood,%u,%u", authFlood.last, channel);
            Serial.println(l); sendToPhone(l); if (!linesReachPhone()) logToSd(l); histAdd(l);
        }
        hopIdx = (hopIdx + 1) % (int)sizeof(HOPS);
        channel = wlink::wantHome() ? WifiLink::HOME_CH : HOPS[hopIdx]; esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);   // 0.0.2b: parked on 1 while a Wi-Fi hop waits
    }
    {   // fw 1.0: Bluetooth and Wi-Fi going quiet together, in 5 s buckets
        static uint32_t qAt = 0;
        if (now - qAt >= 5000) {
            qAt = now;
            const int q = quiet.bucket();
            if (q == 1) {
                char l[64]; snprintf(l, sizeof l, "TDD1,quiet,1,%lu,%d,%lu,%d", (unsigned long)quiet.lastBle, (int)quiet.bleAvg, (unsigned long)quiet.lastWifi, (int)quiet.wifiAvg);
                char d[20]; snprintf(d, sizeof d, "BT %d%% Wi-Fi %d%%", (int)(quiet.lastBle * 100 / (quiet.bleAvg > 1 ? quiet.bleAvg : 1)), (int)(quiet.lastWifi * 100 / (quiet.wifiAvg > 1 ? quiet.wifiAvg : 1)));
                event(Det::Kind::QUIET, l, "quiet", d);
            } else if (q == 2) { Serial.println("TDD1,quiet,0"); sendToPhone("TDD1,quiet,0"); }
        }
    }
    Hit h;
    for (int k = 0; k < 8 && xQueueReceive(hits, &h, 0) == pdTRUE; k++) {
        Serial.println(h.line);
        if (h.isNew && !h.known && campOn && !campQuiet && arrival.device(now, 300000)) arrived = true;
        if (h.isNew && !h.known && Det::wakesScreen((Det::Kind)h.kind)) heardNew();   // fw 2.27 (fw 2.48: alerts only)
        sendToPhone(h.line);
#if TD_HAS_LORA_RX
        if (!h.known) ltx::floraHit(h.kind, hitRssi(h.line), hitDetail(h.line), h.mac, h.isNew);   // fw 2.94: a sentry passes it to the fleet (fw 2.96: and tripwire)
#else
        if (!h.known) wlink::hit(h.kind, hitRssi(h.line), hitDetail(h.line), h.mac);   // 0.0.2b (owner): no LoRa here: to a fleet detector close by over Wi-Fi
#endif
        // fw 2.32 (owner: "log everything it can while disconnected"): camp watch's nearby reports and known trackers too
        if (!linesReachPhone()) logToSd(h.line);
        histAdd(h.line);   // fw 1.8: the permanent history keeps known ones too (as TDD1,known)
        if (h.known) {   // fw 1.1: a known tracker: logged (above), no count or light, but shown in Recent marked Known
            const char* p = strchr(h.line + 5, ',');
            const char* mac = p ? strchr(p + 1, ',') : nullptr;
            uint8_t m[6]; bool found = false;
            if (mac && parseMac(mac + 1, m)) for (int i = 0; i < recentN; i++) if (recent[i].hasMac && memcmp(recent[i].mac, m, 6) == 0) {
                recent[i].hits++; recent[i].at = now; found = true; break; }   // updated in place: it doesn't jump to the top
            if (!found && mac) {
                const char* rs = strchr(mac + 1, ','); const char* chf = rs ? strchr(rs + 1, ',') : nullptr;
                const char* det = chf ? strchr(chf + 1, ',') : nullptr;
                if (rs) pushRecent(h.kind, mac + 1, det ? det + 1 : "", atoi(rs + 1), chf ? (uint8_t)atoi(chf + 1) : 0);
            }
            if ((over == Over::NONE && page == Page::DETECT) || over == Over::DETAIL) redraw = true;   // fw 2.1: not the Dash
            continue;
        }
        // v2.1.67: a repeat of a tracker or device already in Recent counts there (for Mark known)
        if (!h.isNew && h.kind != (uint8_t)Det::Kind::NEARBY) {
            const char* p = strchr(h.line + 5, ','); p = p ? strchr(p + 1, ',') : nullptr;
            uint8_t m[6];
            if (p && parseMac(p + 1, m)) for (int i = 0; i < recentN; i++) if (recent[i].hasMac && memcmp(recent[i].mac, m, 6) == 0) {
                recent[i].hits++; recent[i].at = now; if (over == Over::DETAIL && detailIdx == i) redraw = true; break; }
            continue;
        }
        if (h.isNew && h.kind != (uint8_t)Det::Kind::NEARBY) {
            counts[h.kind]++;
            // TDD1,new,KIND,mac,rssi,channel,detail: the short id (first 3 bytes), signal and detail for the list
            const char* p = h.line + 5; p = strchr(p, ',') + 1;   // past TDD1,new,
            const char* c = strchr(p, ',');
            const char* mac = c + 1; const char* rs = strchr(mac, ',') + 1;
            const char* chf = strchr(rs, ','); const char* det = chf ? strchr(chf + 1, ',') : nullptr;
            pushRecent(h.kind, mac, det ? det + 1 : "", atoi(rs), chf ? (uint8_t)atoi(chf + 1) : 0);
            if ((over == Over::NONE && page == Page::DETECT) || over == Over::DETAIL) redraw = true;   // fw 2.1: not the Dash
            if (ledFlash) { flash(h.kind); ledOff = now + 300; }
#if TD_HAS_OLED
            if (Det::wakesScreen((Det::Kind)h.kind) && autoWake()) oledWake(now);   // fw 2.76: not with a phone on Bluetooth; fw 2.10: something new: the screen comes back on (fw 2.48, owner: alerts only)
#endif
        }
    }
    if (arrived) {
        arrived = false;
        char l[48]; snprintf(l, sizeof l, "TDD1,arrival,%u,%u", arrival.drop, arrival.devs);
        char d[20]; snprintf(d, sizeof d, "lights + %u device%s", arrival.devs, arrival.devs == 1 ? "" : "s");
        event(Det::Kind::ARRIVAL, l, "arrival", d);
    }
    static Raw rw;
    for (int k = 0; k < 4 && xQueueReceive(raws, &rw, 0) == pdTRUE; k++) { Serial.println(rw.line); sendToPhone(rw.line); }
    // 0.0.30b (owner picked "Finer crash crumbs for Embid": the T-Embed's at=log crash): one crumb per step
    CRUMB("log.tick"); logTick(); CRUMB("log.hist"); histTick(now); CRUMB("log.flush"); logFlushTick(now); CRUMB("log.ok");   // fw 2.32
    dimTick(now);
#if TD_HAS_DISPLAY
    // fw 2.27: nothing new for 5 minutes (and nothing on the screen waiting for an answer): backlight off
    if (!screenOff && BL_PIN >= 0 && sos == Sos::IDLE && over == Over::NONE && (int32_t)(now - lastNewAt) >= (int32_t)QUIET_OFF_MS) {
        screenOff = true; quietOff = true; blWrite(0); panelSleep(true); }
    {   // fw 1.1: a touch is a tap or a swipe, decided when the finger lifts (taps go to what's under them: tab
        // bar, tiles, rows, buttons; swipes see onSwipe); a touch only wakes a dark screen
        static bool wasT = false, down = false; static uint32_t tAt = 0, downAt = 0; static int sx = 0, sy = 0, lx = 0, ly = 0;
        static uint8_t gone = 0;   // readings without a touch: the panel sometimes drops one mid-swipe
        if (sos == Sos::IDLE && now - tAt >= (screenOff ? 100u : 25u)) {   // fw 2.58 (Gemini, detector row 51): slower while dark
            tAt = now;
            int tx = 0, ty = 0;
            const bool t = over == Over::CAL ? touched() : touchPoint(tx, ty);
            if (t && !wasT && !down) {
                if (screenOff) setScreen(false);
                else if (over == Over::CAL) {
                    delay(30); int rx, ry;
                    if (touchRaw(rx, ry)) { calRaw[calStep][0] = rx; calRaw[calStep][1] = ry;
                        if (++calStep >= 3) { calFinish(); over = Over::SETTINGS; } redraw = true; drawAt = 0; }
                    else wasT = false;
                } else { down = true; downAt = now; sx = lx = tx; sy = ly = ty; gone = 0; }
            } else if (t && down) { lx = tx; ly = ty; gone = 0; }
            else if (!t && down && ++gone >= 2) {   // lifted
                down = false;
                const int dx = lx - sx, dy = ly - sy, ax = abs(dx), ay = abs(dy);
                if ((ax >= 60 && ax > ay * 3 / 2) || (ay >= 45 && ay > ax * 3 / 2)) onSwipe(dx, dy);
                else if (now - downAt < 1500) onTap(sx, sy);
                drawAt = 0;
            }
            if (!(down && !t)) wasT = t;
        }
        if (over == Over::CAL && digitalRead(BOOT_BTN) == LOW) { over = Over::NONE; redraw = true; while (digitalRead(BOOT_BTN) == LOW) delay(10); }
    }
#endif
    CRUMB("sos"); sosTick(now); CRUMB("sosled"); sosBlink(now); CRUMB("keys"); keys::tick(now);   // fw 2.47: add-on and extra buttons; D0.01: finer crumbs (1381 crash 8:10 AM "at=sos")
#if TD_MESH_UI
    meshpg::keyTick(now);   // fw 2.49: the keyboard
#endif   // fw 2.7: blink on boards with no main screen
    if (sosRedraw) { sosRedraw = false; redraw = true; drawAt = 0; wfFull = true; }
    if (ledOff && (int32_t)(now - ledOff) >= 0) {   // fw 2.58 (Gemini, detector row 47): safe across the 49-day millis() wrap
        if (sos == Sos::IDLE) pinW(LED_R, TD_LED_OFF); pinW(LED_B, TD_LED_OFF); ledOff = 0; }
    // fw 2.47 (Detector Gemini 36): nothing is drawn behind a dark screen; the change waits (redraw stays set) until it's back on
    if (redraw && !(TD_HAS_DISPLAY && screenOff) && now - drawAt >= drawGap()) { redraw = false; drawAt = now; CRUMB("draw"); if (TD_HAS_DISPLAY) { draw(); gfxPush(); } }   // fw 2.0: was 500 ms for every page
#if TD_HAS_MESH
    CRUMB("mesh"); meshLoop(now);
#endif
    CRUMB("lora"); if (loraOn) loraLoop();   // fw 2.16
#if TD_HAS_LORA_RX
    CRUMB("ltxfull"); ltx::fullTick(millis());   // fw 2.82: relays due, and the full node's own announcements (off by default)
    CRUMB("gateway"); ltx::gwTick(millis());   // fw 2.95: the Starlink gateway's check-in (off unless set up)
    CRUMB("fleet"); ltx::floraTick(millis());   // fw 2.96: tripwire batches, roll-call answers, known-device sync
#if TD_HAS_LORA_RX
    CRUMB("meshcore"); if (loraOn) mc::tick(millis());   // fw 3.02: MeshCore sends, DM retries, the name-only advert
#endif
    CRUMB("ltxpump"); ltx::pump();   // fw 2.44: queued sends, one every 2.1 s
#endif
    CRUMB("addons"); addonsLoop();   // fw 2.36
#if TD_HAS_OLED
    CRUMB("oled"); oledTick(now);
    CRUMB("touch"); touchTick(now);   // fw 2.47
#endif
    if (learning && (int32_t)(now - learnUntil) >= 0) { learnFinish(true); if (over == Over::LEARN) redraw = true; }   // fw 1.3
    {   // fw 1.3: the learn page's countdown and count, every second
        static uint32_t lAt = 0;
        if (learning && over == Over::LEARN && sos == Sos::IDLE && now - lAt >= 1000) { lAt = now; redraw = true; }
    }
    CRUMB("age"); ageTick(now);
    // 0.0.22b (owner 7:56 PM: the Embed restarts about every 2 minutes, at=age cb=connect, also on 0.0.17b): the loop
    // marks its idle wait, so a report saying "idle" means another task (Bluetooth, the relay, an add-on) crashed
    CRUMB("idle");
    delay(5);
}
