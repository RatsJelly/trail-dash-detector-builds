// fw 2.7: see meshlink.h.
#include "meshlink.h"
#include "meshproto.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <new>

static_assert(sizeof(mp::Deframer) <= 600, "Deframer storage");

MeshLink::MeshLink(Writer w) : out(w) {
    memset(nodes, 0, sizeof nodes); memset(chans, 0, sizeof chans); memset(ring, 0, sizeof ring); memset(pend, 0, sizeof pend);
    deframer = new (rx) mp::Deframer();
}

void MeshLink::writeFrame(const uint8_t* pb, size_t n) {
    uint8_t f[mp::MAX_PB + 4]; const size_t m = mp::frame(pb, n, f, sizeof f);
    if (m) { out(f, m); nTx++; }
}

void MeshLink::push(const MeshEvent& e) {
    if (evN == EVENTS) { evHead = (evHead + 1) % EVENTS; evN--; }   // full: the oldest is dropped
    evq[(evHead + evN) % EVENTS] = e; evN++;
}

bool MeshLink::popEvent(MeshEvent& e) {
    if (!evN) return false;
    e = evq[evHead]; evHead = (evHead + 1) % EVENTS; evN--; return true;
}

void MeshLink::startConfig(uint32_t nowMs) {
    uint8_t wake[32]; memset(wake, 0xC3, sizeof wake); out(wake, sizeof wake);   // wakes a node whose serial API sleeps
    nonce = (nonce * 1103515245u + 12345u + nowMs) | 1u;
    uint8_t pb[16]; writeFrame(pb, mp::toRadioWantConfig(nonce, pb, sizeof pb));
    cfgAt = nowMs; nNodes = 0; nChans = 0; chansSent = false;
    memset(chans, 0, sizeof chans);
}

MeshLink::Node* MeshLink::node(uint32_t num, bool create, uint32_t nowMs) {
    for (int i = 0; i < nNodes; i++) if (nodes[i].num == num) { nodes[i].seenMs = nowMs; return &nodes[i]; }
    if (!create) return nullptr;
    int slot = nNodes;
    if (nNodes == NODES) { slot = 0; for (int i = 1; i < NODES; i++) if (nodes[i].seenMs < nodes[slot].seenMs) slot = i; }
    else nNodes++;
    memset(&nodes[slot], 0, sizeof nodes[slot]); nodes[slot].num = num; nodes[slot].seenMs = nowMs;
    return &nodes[slot];
}

void MeshLink::nodeName(uint32_t num, char* o, size_t cap) const {
    for (int i = 0; i < nNodes; i++) if (nodes[i].num == num && nodes[i].shortName[0]) { snprintf(o, cap, "%s", nodes[i].shortName); return; }
    snprintf(o, cap, "!%08x", (unsigned)num);
}

const char* MeshLink::channelName(int index) const {
    if (index < 0 || index >= CHANS || !chans[index].used) return "";
    return chans[index].name;
}

const MeshMsg* MeshLink::msgBySeq(uint32_t sq) const {
    for (int i = 0; i < nMsgs; i++) { const MeshMsg& m = msg(i); if (m.seq == sq) return &m; }
    return nullptr;
}

static void clean(char* s) { for (; *s; s++) if ((uint8_t)*s < 0x20 || *s == 0x7F) *s = ' '; }   // names come over the air

void MeshLink::linkDown(uint32_t nowMs) {
    isLinked = false; MeshEvent e{}; e.kind = MeshEvent::LINK; push(e);
    nRx = nOk = nBad = 0; diagFrom = nowMs;   // fw 2.9: diagnose the wires afresh
    for (auto& p : pend) if (p.used) { MeshEvent s{}; s.kind = MeshEvent::SENT; s.appId = p.appId; s.state = SendState::FAIL; push(s); p.used = false; }
    startConfig(nowMs);
}

const MeshMsg& MeshLink::msg(int i) const {
    if (i < 0) i = 0;
    if (i >= nMsgs) i = nMsgs ? nMsgs - 1 : 0;
    return ring[(head - nMsgs + i + RING) % RING];
}

void MeshLink::feed(uint8_t b, uint32_t nowMs) {
    mp::Deframer& d = *(mp::Deframer*)deframer;
    nRx++; lastByte = nowMs ? nowMs : 1;
    if (d.feed(b)) { lastRx = nowMs; handle(nowMs); }
}

void MeshLink::handle(uint32_t nowMs) {
    mp::Deframer& d = *(mp::Deframer*)deframer;
    static mp::FromRadio f;   // large: kept off the stack
    if (!mp::parseFromRadio(d.buf, d.want, f)) { nBad++; return; }
    nOk++;
    switch (f.type) {
        case mp::FromRadio::MY_INFO: me = f.myNode; break;
        case mp::FromRadio::NODE: {
            Node* n = node(f.node.num, true, nowMs);
            snprintf(n->shortName, sizeof n->shortName, "%s", f.node.shortName); clean(n->shortName);
            break;
        }
        case mp::FromRadio::CHANNEL:
            if (f.chan.index >= 0 && f.chan.index < CHANS && f.chan.role != 0) {
                chans[f.chan.index].used = true;
                snprintf(chans[f.chan.index].name, sizeof chans[f.chan.index].name, "%s", f.chan.name); clean(chans[f.chan.index].name);
                if (f.chan.index + 1 > nChans) nChans = f.chan.index + 1;
            }
            break;
        case mp::FromRadio::CONFIG_DONE:
            if (f.configId == nonce && !isLinked) {
                isLinked = true; lastHb = nowMs;
                MeshEvent e{}; e.kind = MeshEvent::LINK; push(e);
                e.kind = MeshEvent::CHANNELS; push(e); chansSent = true;
            }
            break;
        case mp::FromRadio::QUEUE:
            for (auto& p : pend) if (p.used && p.packetId == f.queue.packetId && f.queue.packetId) {
                MeshEvent e{}; e.kind = MeshEvent::SENT; e.appId = p.appId; e.state = f.queue.res == 0 ? SendState::OK : SendState::FAIL;
                if (f.queue.res != 0 || !p.dm) p.used = false;   // only a DM waits on for its ack
                push(e);
            }
            break;
        case mp::FromRadio::PACKET:
            if (f.pkt.port == mp::PORT_ROUTING && f.pkt.hasRouting) {
                for (auto& p : pend) if (p.used && p.packetId == f.pkt.requestId) {
                    MeshEvent e{}; e.kind = MeshEvent::SENT; e.appId = p.appId; e.state = f.pkt.routingError == 0 ? SendState::ACKED : SendState::FAIL;
                    p.used = false; push(e);
                }
            } else if (f.pkt.port == mp::PORT_TEXT) {
                MeshMsg& m = ring[head]; memset(&m, 0, sizeof m);
                m.seq = ++seq; m.from = f.pkt.from; m.channel = f.pkt.channel;
                m.dm = me && f.pkt.to == me;
                m.unixTime = f.pkt.rxTime ? f.pkt.rxTime : unixNow;
                nodeName(f.pkt.from, m.fromShort, sizeof m.fromShort);
                size_t n = f.pkt.len; if (n > sizeof m.text - 1) n = sizeof m.text - 1;
                for (size_t i = 0; i < n; i++) { const uint8_t c = f.pkt.payload[i]; m.text[i] = (c < 0x20 || c == 0x7F) ? ' ' : (char)c; }
                head = (head + 1) % RING; if (nMsgs < RING) nMsgs++;
                MeshEvent e{}; e.kind = MeshEvent::MSG; e.msgIndex = nMsgs - 1; e.seq = m.seq; push(e);
            } else if (f.pkt.port == mp::PORT_POSITION && me && f.pkt.from == me) {
                // fw 2.11: the node copies its own position broadcasts to the serial client. Only a GPS fix counts
                // (LOC_INTERNAL): our own pushes come back marked LOC_EXTERNAL, a fixed position LOC_MANUAL.
                mp::PosInfo p;
                if (mp::parsePosition(f.pkt.payload, f.pkt.len, p) && p.source == mp::LOC_INTERNAL && p.hasLat && p.hasLon &&
                    !(p.latI == 0 && p.lonI == 0) && p.latI >= -900000000 && p.latI <= 900000000 && p.lonI >= -1800000000 && p.lonI <= 1800000000) {
                    fix.lat = p.latI / 1e7; fix.lon = p.lonI / 1e7; fix.alt = p.alt; fix.atMs = nowMs ? nowMs : 1; fix.valid = true;
                    MeshEvent e{}; e.kind = MeshEvent::FIX; push(e);
                }
            }
            if (f.pkt.from) node(f.pkt.from, false, nowMs);
            break;
        case mp::FromRadio::REBOOTED:   // the node restarted: it says nothing more until asked for its config again
            if (isLinked) linkDown(nowMs); else startConfig(nowMs);
            break;
        default: break;
    }
}

void MeshLink::tick(uint32_t nowMs, uint32_t unixT) {
    if (unixT) unixNow = unixT;
    if (!started) { started = true; diagFrom = nowMs; startConfig(nowMs); return; }
    if (isLinked && nowMs - lastRx > 60000) { linkDown(nowMs); return; }   // a minute without a frame: the node is gone
    if (!isLinked && nowMs - cfgAt > 60000) { startConfig(nowMs); return; }
    if (isLinked && nowMs - lastHb >= 30000) {
        lastHb = nowMs; uint8_t pb[16]; writeFrame(pb, mp::toRadioHeartbeat(0, pb, sizeof pb));
    }
}

bool MeshLink::sendText(uint32_t appId, int channel, uint32_t dest, const char* text, uint32_t nowMs) {
    MeshEvent e{}; e.kind = MeshEvent::SENT; e.appId = appId;
    const size_t len = text ? strlen(text) : 0;
    if (!isLinked || !len || len > 200 || channel < 0 || channel > 7) { e.state = SendState::FAIL; push(e); return false; }
    if (!nextId) nextId = (nowMs ^ 0x5EEDu) | 1u;
    const uint32_t id = nextId++;
    const bool dm = dest != mp::BROADCAST;
    uint8_t pb[mp::MAX_PB]; const size_t n = mp::toRadioText(id, dest, (uint8_t)channel, dm, text, pb, sizeof pb);
    if (!n) { e.state = SendState::FAIL; push(e); return false; }
    writeFrame(pb, n);
    Pend* slot = nullptr;
    for (auto& p : pend) if (!p.used) { slot = &p; break; }
    if (!slot) {   // all waiting: give up on the oldest, and say so
        slot = &pend[0]; for (auto& p : pend) if (p.at < slot->at) slot = &p;
        MeshEvent f{}; f.kind = MeshEvent::SENT; f.appId = slot->appId; f.state = SendState::FAIL; push(f);
    }
    slot->used = true; slot->appId = appId; slot->packetId = id; slot->dm = dm; slot->at = nowMs;
    e.state = SendState::QUEUED; push(e);
    return true;
}

bool MeshLink::setPosition(double lat, double lon, int altM, uint32_t unixT, uint32_t nowMs) {
    if (!isLinked || !me) return false;
    if (posSet) {
        const double R = 6371000.0, k = M_PI / 180.0;
        const double dLat = (lat - posLat) * k, dLon = (lon - posLon) * k;
        const double a = sin(dLat / 2) * sin(dLat / 2) + cos(lat * k) * cos(posLat * k) * sin(dLon / 2) * sin(dLon / 2);
        const double dist = 2 * R * atan2(sqrt(a), sqrt(1 - a));
        if (nowMs - posAt < 30000 && dist < 50) return false;
    }
    if (!nextId) nextId = (nowMs ^ 0x5EEDu) | 1u;
    uint8_t pb[96]; const size_t n = mp::toRadioPosition(nextId++, me, (int32_t)lrint(lat * 1e7), (int32_t)lrint(lon * 1e7), altM, unixT, pb, sizeof pb);
    if (!n) return false;
    writeFrame(pb, n);
    posLat = lat; posLon = lon; posAt = nowMs; posSet = true;
    return true;
}

MeshLink::Diag MeshLink::diag(uint32_t nowMs) const {   // fw 2.9
    if (isLinked) return Diag::LINKED;
    if (nowMs - diagFrom < 10000) return Diag::CONNECTING;
    if (!nRx) return Diag::NO_DATA;
    if (!nOk) return Diag::BAD_DATA;
    return Diag::NO_CONFIG;
}
const char* MeshLink::diagName(Diag d) {
    switch (d) {
        case Diag::LINKED: return "linked";
        case Diag::CONNECTING: return "connecting";
        case Diag::NO_DATA: return "no-data";
        case Diag::BAD_DATA: return "bad-data";
        default: return "no-config";
    }
}
