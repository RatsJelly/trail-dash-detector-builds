// fw 2.18 (owner: "a detector can only be paired with a single phone at a time"; security is a priority): the detector
// belongs to one phone. The first Trail Dash that connects claims it with a random 128-bit key of its own; after that,
// every connection must prove it holds that key before the detector sends it anything or takes any command:
//   detector: TDD1,auth,<32 hex nonce>,<1 if claimed>         (fresh random nonce per connection)
//   phone:    AUTH <32 hex>   = AES-128(key, nonce), the key itself never crosses the air after the claim
//             0.0.32b: AUTH <32 hex> <32 hex phone nonce>: the detector answers TDD1,auth,ok,<detector proof> (detProof)
//   phone:    CLAIMX <130 hex>  only while unclaimed (or from the owner, to change keys). fw 2.26 (owner: "key
//             exchange without sending the key"): the phone's fresh P-256 public key; the detector answers
//             TDD1,auth,claimx,<130 hex> (its own fresh public key) and both sides take the key as the first 16 bytes
//             of SHA-256("TDD claim v1" || ECDH shared x || this connection's nonce). The key itself never crosses the
//             air. (fw 2.18-2.25's "CLAIM <32 hex key>" sent the key in the open; it's refused now.)
//   phone:    UNCLAIM           only from the owner ("Forget" in the app)
//   detector: TDD1,auth,ok | TDD1,auth,denied   (denied: the detector drops the link)
// fw 2.34 (owner: detectors placed beyond the phone's Bluetooth range, relayed by another of the same phone's
// detectors): a fleet key the owner's phone gives each of its detectors over the proven link:
//   phone:    FLEET <32 hex> | FLEET 0     (only from the proven owner; saved)
//   relay:    FAUTH <32 hex>  = AES-128(fleet key, nonce): a sibling detector proving it's in the same fleet. It gets
//             the detection lines only (to pass on to the phone): no commands, no updates, no pairing changes.
//   detector: TDD1,auth,relay
// One try per connection, compared in constant time. A lost phone: hold the button 10 s within 2 minutes of power-up
// to clear the claim. Pure (no radio, no flash): tested on the host (test_host/test_owner.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

class OwnerLock {
public:
    enum class Do : uint8_t { NOT_MINE, OK, DENIED, CLAIMED, UNCLAIMED, FLEET, RELAY };
    /** At start: the stored key, or nullptr if none. */
    void begin(const uint8_t* key16);
    /** A new connection, with 16 fresh random bytes. */
    void onConnect(const uint8_t nonce16[16]);
    void onDisconnect() { authed_ = false; tried_ = false; relay_ = false; }
    /** The hello line for the phone. */
    void hello(char* out, size_t n) const;
    /** A phone command: NOT_MINE for anything that isn't AUTH / CLAIMX / CLAIM / UNCLAIM. CLAIMED / UNCLAIMED mean
     *  save. On CLAIMED from CLAIMX, [reply] gets the TDD1,auth,claimx line to send before the ok. */
    Do command(const char* c, char* reply = nullptr, size_t n = 0);
    /** May this connection get lines and send commands? (An unclaimed detector serves whoever connects.) */
    bool allows() const { return authed_ || (!claimed_ && !gate_); }
    /** 0.0.32b (blind review Dec 5): an unclaimed detector that can show a code serves nothing (no lines, no commands)
     *  until a link paired with that code has claimed it; only the hello and CLAIMX go through. */
    void setGate(bool g) { gate_ = g; }
    bool gated() const { return gate_ && !claimed_; }
    /** 0.0.32b (blind review): the detector's own proof for the phone's nonce, so a look-alike can't fake "auth,ok".
     *  "TDD1,auth,ok,<32 hex>" = AES-128(key, SHA-256("TDD det v1" || this connection's nonce || phone nonce)[0..16]). */
    bool detProof(const uint8_t phone16[16], char* out, size_t n) const;
    bool claimed() const { return claimed_; }
    /** fw 2.34: a sibling detector relaying for the phone: it may receive lines, nothing more. */
    bool relay() const { return relay_; }
    bool linesOk() const { return allows() || relay_; }
    void setFleet(const uint8_t* k16);   // nullptr or all zero: none
    bool hasFleet() const { return fleetSet_; }
    const uint8_t* fleet() const { return fleet_; }
    /** The FAUTH line a relaying detector sends for [nonce] (needs a fleet key). */
    bool fleetProof(const uint8_t nonce16[16], char* out, size_t n) const;
    const uint8_t* key() const { return key_; }
    const uint8_t* nonce() const { return nonce_; }   // fw 2.40: a connection that turns out to be a guest keeps its challenge
    /** The physical reset (button held 10 s soon after power-up). */
    void clear();
private:
    bool claimed_ = false, authed_ = false, tried_ = false, relay_ = false, fleetSet_ = false, gate_ = false;
    uint8_t key_[16] = {0}, nonce_[16] = {0}, fleet_[16] = {0};
};
/** Two hex digits per byte, exactly 2 * n of them; false on anything else. */
bool hexBytes(const char* s, uint8_t* out, size_t n);
