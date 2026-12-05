// fw 2.40 (owner: a second phone at camp; "you approve it in your app"): guest phones and camp texts.
//
// The detector still belongs to one phone (core/owner.h). A guest is a second phone the owner lets on:
//   detector: TDD1,auth,<nonce>,1                 (the same challenge every connection gets)
//   guest:    GJOINX <130 hex>|<name>             a new guest: its fresh P-256 public key and a display name
//   detector: TDD1,auth,gjoinx,<130 hex>          its own fresh public key; both sides take the guest key as the first
//                                                 16 bytes of SHA-256("TDD guest v1" || ECDH x || nonce)
//   detector: TDD1,auth,guestwait                 to the guest, and TDD1,guest,ask,<id>,<name> to the owner's phone
//   owner:    GUESTOK <id> | GUESTNO <id>         Allow / Deny in the owner's app (owner only)
//   detector: TDD1,auth,guest,<name> | TDD1,auth,denied
//   guest:    GAUTH <32 hex> = AES-128(guest key, nonce)   every later connection, one try
//   owner:    GUESTS? -> TDD1,guest,list,<id>,<name> per guest; GUESTDEL <id> | GUESTDEL all
// A guest gets detections, alerts, camp watch and texts, and may send camp texts; it can't change settings, update
// the detector, pair or unpair. At most [MAX] guests are kept; forgetting the owner forgets them too.
//
// Camp texts (owner and guests, no cell, Wi-Fi or LoRa needed, within Bluetooth range of the detector):
//   phone:    CAMPMSG <text>      -> TDD1,campmsg,<seq>,<from>,<text> to every other phone; TDD1,campsent,<seq> back
//   phone:    CAMPSINCE <seq>     -> the kept texts newer than <seq> (a phone back in range catches up)
// The last [CampLog::N] texts are kept in RAM only (gone at power off). Pure: tested on the host (test_guests.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

class Guests {
public:
    static constexpr int MAX = 4;
    static constexpr int NAME = 20;
    // fw 2.96 (owner: "share a detector ... relatively full functionality of sending messages over lora"; picked LoRa
    // texts, Detector Fleet alerts, fleet commands, their own SOS; set per guest at Allow). A guest never sends a
    // location, except its own SOS (its phone's GPS, exact).
    enum Perm : uint8_t { P_TEXTS = 1, P_FLEET = 2, P_CMDS = 4, P_SOS = 8, P_ALL = 15 };
    struct G { bool used = false; uint8_t key[16] = {0}; char name[NAME] = ""; uint32_t id = 0; uint8_t perms = 0; };
    /** One connection's guest state. */
    struct Session {
        uint8_t nonce[16] = {0};
        bool authed = false, tried = false, pending = false;
        int slot = -1;                 // which stored guest this is, once proven
        uint8_t pendKey[16] = {0}; char pendName[NAME] = ""; uint32_t pendId = 0; uint32_t pendAt = 0;
        void reset(const uint8_t n16[16]) { *this = Session(); for (int i = 0; i < 16; i++) nonce[i] = n16[i]; }
    };
    enum class Do : uint8_t { NOT_MINE, OK, DENIED, WAIT };
    /** GAUTH / GJOINX from a phone that isn't the proven owner. [id32] a fresh random id for a join. On WAIT, [reply]
     *  gets the TDD1,auth,gjoinx line for the guest. */
    Do command(Session& s, const char* c, uint32_t id32, uint32_t now, char* reply = nullptr, size_t n = 0);
    /** The owner's Allow: stores the pending guest (replacing the oldest when full). True if [s] was waiting as [id]. */
    bool approve(Session& s, uint32_t id, uint8_t perms = 0);
    /** fw 2.96: changes a stored guest's permissions; false if there's no such guest. */
    bool setPerms(uint32_t id, uint8_t perms);
    uint8_t permsOf(const Session& s) const { return s.authed && s.slot >= 0 ? g_[s.slot].perms : 0; }
    /** A join nobody answered in [ms] is dropped. */
    bool expired(const Session& s, uint32_t now, uint32_t ms = 60000) const { return s.pending && (int32_t)(now - s.pendAt) >= (int32_t)ms; }
    bool remove(uint32_t id);
    void clear();
    const G& at(int i) const { return g_[i]; }
    G& slot(int i) { return g_[i]; }
    const char* nameOf(const Session& s) const { return s.authed && s.slot >= 0 ? g_[s.slot].name : ""; }
private:
    G g_[MAX];
    uint32_t order_[MAX] = {0}; uint32_t stamp_ = 0;
};

/** fw 2.40: the camp texts kept for phones that step away (RAM only). */
class CampLog {
public:
    static constexpr int N = 20;
    static constexpr int TEXT = 161;
    struct M { uint32_t seq = 0; char from[Guests::NAME] = ""; char text[TEXT] = ""; };
    /** Adds a text; returns its number (1, 2, ...). Commas in the name become spaces; the text is cut to fit. */
    uint32_t add(const char* from, const char* text);
    /** The kept texts newer than [after], oldest first: calls [f] with each line. */
    template <class F> void since(uint32_t after, F f) const {
        for (int k = 0; k < N; k++) {
            const M& m = m_[(next_ + k) % N];
            if (m.seq && m.seq > after) { char l[16 + Guests::NAME + TEXT]; line(m, l, sizeof l); f(l); }
        }
    }
    static void line(const M& m, char* out, size_t n);
    uint32_t last() const { return seq_; }
private:
    M m_[N]; int next_ = 0; uint32_t seq_ = 0;
};
/** A display name: printable ASCII, no commas or '|', at most NAME-1 characters; "Guest" if empty. */
void guestName(const char* in, char out[Guests::NAME]);
