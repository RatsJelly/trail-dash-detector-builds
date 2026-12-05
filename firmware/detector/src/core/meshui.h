// fw 2.49 (owner: "for lilytdeck plus, with the detector running, ... all the integrated meshtastic features", chose
// messages + compose, a nodes list, a map of nodes and send my position; T-Deck Plus first, the layout scaling with the
// screen): what the on-screen mesh pages show, kept apart from the drawing so it can be tested on the PC. Texts, names
// and positions heard by the detector's LoRa radio (Meshtastic LongFast, the private channel, direct messages) and the
// ones sent from the board. RAM only: nothing here is saved.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace MeshUi {
constexpr int MSGS = 24, NODES = 32, TEXT = 120, QR = 6, QR_LEN = 40;
constexpr uint8_t DM = 8;   // fw 2.90: ch 0-7 = the detector's channel slots (as the app), 8 = a direct message
// fw 2.90: id = the packet id (for replies), replyTo = the message it answers, seen = read on the screen
struct Msg { uint32_t from = 0, to = 0; uint8_t ch = 0; int16_t rssi = 0; uint32_t at = 0; bool mine = false; bool seen = false;
             uint32_t id = 0, replyTo = 0; char text[TEXT] = ""; };
/** fw 2.90 (owner picked "All 8 channels" and "Reply and DMs"): what the messages page shows: one channel, or the direct
 *  messages with one person. */
struct Conv { uint8_t ch = 0; uint32_t peer = 0; bool operator==(const Conv& o) const { return ch == o.ch && (ch != DM || peer == o.peer); } };
bool inConv(const Msg& m, const Conv& c);
/** fw 2.90 (owner picked "Quick replies"): the one-tap texts until the app sets its own. */
extern const char* const QUICK[QR];
struct Node { uint32_t id = 0; char name[24] = ""; char shortName[5] = ""; int16_t rssi = 0; uint32_t at = 0; bool hasPos = false; double lat = 0, lon = 0; };

struct Store {
    Msg msgs[MSGS]; int nMsgs = 0, head = 0;   // a ring; msgAt(0) is the newest
    Node nodes[NODES]; int nNodes = 0;
    int unread = 0;
    Msg* addMsg(uint32_t from, uint32_t to, uint8_t ch, int rssi, uint32_t now, bool mine, const char* text, uint32_t id = 0, uint32_t replyTo = 0);
    const Msg* msgAt(int i) const;
    /** fw 2.90: the newest-first index'th message of [c] (null past the end), how many it has, and its unread count. */
    const Msg* inAt(const Conv& c, int i) const;
    int countIn(const Conv& c) const;
    int unreadIn(const Conv& c) const;
    /** Marks [c]'s messages read and recounts [unread] (all conversations). */
    void markSeen(const Conv& c);
    const Msg* byId(uint32_t id) const;
    /** The conversations to offer: each channel that's set (chanSet[i]), then the people with direct messages, most recent
     *  first. Returns how many (at most max). */
    int convs(Conv* out, int max, const bool chanSet[8]) const;
    /** The node's row, added (or the longest-unheard one replaced) when new; its signal and time updated. */
    Node& heard(uint32_t id, int rssi, uint32_t now);
    void name(uint32_t id, const char* longName, const char* shortName, uint32_t now);
    void pos(uint32_t id, double lat, double lon, uint32_t now);
    const Node* find(uint32_t id) const;
    /** Its name, or "!a1b2c3d4" (Meshtastic's way of writing a node number). */
    const char* nameOf(uint32_t id, char* buf, size_t n) const;
    /** Indexes of the nodes, most recently heard first. */
    int byRecent(int* idx, int max) const;
};

/** fw 2.90 (owner picked the Heltec V4 touch kit, no keyboard): the pop-up keyboard's keys in a w x h box, laid out the
 *  same way for drawing and for taps. layer 0 = letters, 1 = capitals, 2 = numbers and symbols. code: the character, or
 *  K_SHIFT, K_SYM, K_BACK, K_SEND, K_HIDE. Returns how many keys (at most max). */
enum : uint8_t { K_SHIFT = 1, K_SYM = 2, K_HIDE = 3, K_BACK = 8, K_SEND = 13 };
struct KeyBox { int16_t x, y, w, h; uint8_t code; char label[6]; };
int keyLayout(int layer, int w, int h, KeyBox* out, int max);
/** The key at (x, y) in that box, or 0. */
uint8_t keyAt(int layer, int w, int h, int x, int y);

/** Word wrap: up to maxLines lines of s that each fit [width] by [measure] (pixels on the board, characters in the
 *  tests); a word too long for a line is cut. Returns the number of lines. */
int wrap(const char* s, int width, int (*measure)(const char*), char out[][64], int maxLines);

double meters(double lat1, double lon1, double lat2, double lon2);
/** "450 ft", "2.3 mi", "38 mi" (as the app writes distances). */
void distText(double m, char* out, size_t n);
/** "now", "4 min", "2 h", "3 d" */
void agoText(uint32_t ms, char* out, size_t n);

/** A simple flat map of the nodes with positions (and you): the middle and the scale that fit them all in w x h with a
 *  margin. False when there's nothing to show. One point alone is shown at the middle, 2 km across. */
struct MapView { double lat0 = 0, lon0 = 0, mPerPx = 1; };
bool fitMap(const Store& s, bool haveMe, double myLat, double myLon, int w, int h, MapView& v);
void project(const MapView& v, double lat, double lon, int w, int h, int& x, int& y);
}  // namespace MeshUi
