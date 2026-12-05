// fw 2.49: see meshui.h.
#include "meshui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace MeshUi {
const char* const QUICK[QR] = { "OK", "On my way", "Need help", "Stopped for now", "All good here", "Where are you?" };
bool inConv(const Msg& m, const Conv& c) {
    if (m.ch != c.ch) return false;
    return c.ch != DM || (m.mine ? m.to == c.peer : m.from == c.peer);
}
Msg* Store::addMsg(uint32_t from, uint32_t to, uint8_t ch, int rssi, uint32_t now, bool mine, const char* text, uint32_t id, uint32_t replyTo) {
    if (ch > DM) ch = DM;
    if (id && !mine) for (int i = 0; i < nMsgs; i++) { const Msg* o = msgAt(i); if (o->id == id && o->from == from) return nullptr; }   // heard twice (relayed)
    const bool dropUnread = nMsgs == MSGS && !msgs[head].mine && !msgs[head].seen;
    Msg& m = msgs[head]; head = (head + 1) % MSGS; if (nMsgs < MSGS) nMsgs++;
    m = Msg(); m.from = from; m.to = to; m.ch = ch; m.rssi = (int16_t)rssi; m.at = now; m.mine = mine; m.seen = mine;
    m.id = id; m.replyTo = replyTo;
    snprintf(m.text, sizeof m.text, "%s", text ? text : "");
    for (char* p = m.text; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
    if (dropUnread && unread > 0) unread--;
    if (!mine) unread++;
    return &m;
}
const Msg* Store::inAt(const Conv& c, int i) const {
    for (int k = 0; k < nMsgs; k++) { const Msg* m = msgAt(k); if (inConv(*m, c) && i-- == 0) return m; }
    return nullptr;
}
int Store::countIn(const Conv& c) const { int n = 0; for (int k = 0; k < nMsgs; k++) if (inConv(*msgAt(k), c)) n++; return n; }
int Store::unreadIn(const Conv& c) const { int n = 0; for (int k = 0; k < nMsgs; k++) { const Msg* m = msgAt(k); if (!m->seen && inConv(*m, c)) n++; } return n; }
void Store::markSeen(const Conv& c) {
    unread = 0;
    for (int k = 0; k < nMsgs; k++) { Msg& m = msgs[(head - 1 - k + MSGS * 2) % MSGS]; if (inConv(m, c)) m.seen = true; if (!m.seen) unread++; }
}
const Msg* Store::byId(uint32_t id) const { if (!id) return nullptr; for (int k = 0; k < nMsgs; k++) if (msgAt(k)->id == id) return msgAt(k); return nullptr; }
int Store::convs(Conv* out, int max, const bool chanSet[8]) const {
    int n = 0;
    for (uint8_t i = 0; i < 8 && n < max; i++) if (chanSet[i] || i == 0) { out[n] = Conv(); out[n].ch = i; n++; }
    for (int k = 0; k < nMsgs && n < max; k++) {
        const Msg* m = msgAt(k); if (m->ch != DM) continue;
        Conv c; c.ch = DM; c.peer = m->mine ? m->to : m->from;
        bool have = false; for (int j = 0; j < n; j++) if (out[j] == c) have = true;
        if (!have) out[n++] = c;
    }
    return n;
}
const Msg* Store::msgAt(int i) const {
    if (i < 0 || i >= nMsgs) return nullptr;
    return &msgs[(head - 1 - i + MSGS * 2) % MSGS];
}
Node& Store::heard(uint32_t id, int rssi, uint32_t now) {
    for (int i = 0; i < nNodes; i++) if (nodes[i].id == id) { if (rssi) nodes[i].rssi = (int16_t)rssi; nodes[i].at = now; return nodes[i]; }
    int slot = nNodes;
    if (nNodes < NODES) nNodes++;
    else { slot = 0; for (int i = 1; i < NODES; i++) if ((int32_t)(nodes[i].at - nodes[slot].at) < 0) slot = i; }
    nodes[slot] = Node(); nodes[slot].id = id; nodes[slot].rssi = (int16_t)rssi; nodes[slot].at = now;
    return nodes[slot];
}
void Store::name(uint32_t id, const char* l, const char* s, uint32_t now) {
    Node& n = heard(id, 0, now);
    if (l && l[0]) snprintf(n.name, sizeof n.name, "%s", l);
    if (s && s[0]) snprintf(n.shortName, sizeof n.shortName, "%s", s);
}
void Store::pos(uint32_t id, double lat, double lon, uint32_t now) {
    if (lat < -90 || lat > 90 || lon < -180 || lon > 180 || (lat == 0 && lon == 0)) return;
    Node& n = heard(id, 0, now); n.hasPos = true; n.lat = lat; n.lon = lon;
}
const Node* Store::find(uint32_t id) const { for (int i = 0; i < nNodes; i++) if (nodes[i].id == id) return &nodes[i]; return nullptr; }
const char* Store::nameOf(uint32_t id, char* buf, size_t n) const {
    const Node* x = find(id);
    if (x && x->name[0]) snprintf(buf, n, "%s", x->name);
    else if (x && x->shortName[0]) snprintf(buf, n, "%s", x->shortName);
    else snprintf(buf, n, "!%08lx", (unsigned long)id);
    return buf;
}
int Store::byRecent(int* idx, int max) const {
    int k = 0;
    for (int i = 0; i < nNodes && k < max; i++) idx[k++] = i;
    for (int i = 1; i < k; i++) for (int j = i; j > 0 && (int32_t)(nodes[idx[j]].at - nodes[idx[j - 1]].at) > 0; j--) { const int t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t; }
    return k;
}

int keyLayout(int layer, int w, int h, KeyBox* out, int max) {
    static const char* const L[3][3] = { { "qwertyuiop", "asdfghjkl", "zxcvbnm" }, { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" },
                                         { "1234567890", "-/:;()$&@\"", ".,?!'#%*+" } };
    const int rows = 4, gap = 2, rh = (h - gap * (rows + 1)) / rows;
    int n = 0;
    auto add = [&](int x, int y, int bw, uint8_t code, const char* label) {
        if (n >= max) return;
        KeyBox& k = out[n++]; k.x = (int16_t)x; k.y = (int16_t)y; k.w = (int16_t)bw; k.h = (int16_t)rh; k.code = code;
        snprintf(k.label, sizeof k.label, "%s", label);
    };
    const int unit = (w - gap * 11) / 10;   // ten keys on the top row
    for (int r = 0; r < 3; r++) {
        const char* s = L[layer < 0 || layer > 2 ? 0 : layer][r]; const int cnt = (int)strlen(s);
        const int y = gap + r * (rh + gap);
        int x0;
        if (r < 2) x0 = (w - (cnt * unit + (cnt - 1) * gap)) / 2;
        else {   // shift (or nothing on symbols) at the left, backspace at the right
            const int side = (w - cnt * unit - (cnt + 1) * gap - 2 * gap) / 2;
            add(gap, y, side, layer == 2 ? (uint8_t)K_SYM : (uint8_t)K_SHIFT, layer == 2 ? "abc" : layer == 1 ? "ABC" : "abc");
            if (layer == 2) out[n - 1].code = K_SYM;
            add(w - gap - side, y, side, K_BACK, "Del");
            x0 = gap + side + gap;
        }
        for (int i = 0; i < cnt; i++) { char lb[2] = { s[i], 0 }; add(x0 + i * (unit + gap), y, unit, (uint8_t)s[i], lb); }
    }
    const int y = gap + 3 * (rh + gap), sym = unit * 2, hide = unit * 2 - 4, send = unit * 2 + 8;
    const int space = w - 6 * gap - sym - hide - send - unit;
    int x = gap;
    add(x, y, sym, K_SYM, layer == 2 ? "abc" : "123"); x += sym + gap;
    add(x, y, unit, (uint8_t)',', ","); x += unit + gap;
    add(x, y, space, (uint8_t)' ', "space"); x += space + gap;
    add(x, y, hide, K_HIDE, "Hide"); x += hide + gap;
    add(x, y, send, K_SEND, "Send");
    return n;
}
uint8_t keyAt(int layer, int w, int h, int x, int y) {
    KeyBox k[48]; const int n = keyLayout(layer, w, h, k, 48);
    for (int i = 0; i < n; i++) if (x >= k[i].x - 1 && x < k[i].x + k[i].w + 1 && y >= k[i].y - 1 && y < k[i].y + k[i].h + 1) return k[i].code;
    return 0;
}

int wrap(const char* s, int width, int (*measure)(const char*), char out[][64], int maxLines) {
    int lines = 0; if (!s || maxLines <= 0) return 0;
    while (*s && lines < maxLines) {
        while (*s == ' ') s++;
        if (!*s) break;
        char line[64] = ""; int len = 0, lastSpace = -1;
        while (s[len] && len < 63) {
            line[len] = s[len]; line[len + 1] = 0;
            if (measure(line) > width) { line[len] = 0; break; }
            if (s[len] == ' ') lastSpace = len;
            len++;
        }
        if (!len) { line[0] = s[0]; line[1] = 0; len = 1; }   // not even one character fits: show it anyway
        else if (s[len] && s[len] != ' ' && lastSpace > 0) { len = lastSpace; line[len] = 0; }   // break at the last space
        snprintf(out[lines++], 64, "%s", line);
        s += len;
    }
    return lines;
}

double meters(double la1, double lo1, double la2, double lo2) {
    const double r = 6371000.0, d2r = M_PI / 180;
    const double dLa = (la2 - la1) * d2r, dLo = (lo2 - lo1) * d2r;
    const double a = sin(dLa / 2) * sin(dLa / 2) + cos(la1 * d2r) * cos(la2 * d2r) * sin(dLo / 2) * sin(dLo / 2);
    return 2 * r * asin(sqrt(a < 0 ? 0 : a > 1 ? 1 : a));
}
void distText(double m, char* out, size_t n) {
    const double mi = m / 1609.344;
    if (mi < 0.1) snprintf(out, n, "%d ft", (int)lround(m * 3.28084 / 10) * 10);
    else if (mi < 10) snprintf(out, n, "%.1f mi", mi);
    else snprintf(out, n, "%d mi", (int)lround(mi));
}
void agoText(uint32_t ms, char* out, size_t n) {
    const uint32_t m = ms / 60000;
    if (m < 1) snprintf(out, n, "now");
    else if (m < 60) snprintf(out, n, "%lu min", (unsigned long)m);
    else if (m < 48 * 60) snprintf(out, n, "%lu h", (unsigned long)(m / 60));
    else snprintf(out, n, "%lu d", (unsigned long)(m / 1440));
}

bool fitMap(const Store& s, bool haveMe, double myLat, double myLon, int w, int h, MapView& v) {
    double la0 = 0, la1 = 0, lo0 = 0, lo1 = 0; int k = 0;
    auto take = [&](double la, double lo) { if (!k) { la0 = la1 = la; lo0 = lo1 = lo; } else { if (la < la0) la0 = la; if (la > la1) la1 = la; if (lo < lo0) lo0 = lo; if (lo > lo1) lo1 = lo; } k++; };
    if (haveMe) take(myLat, myLon);
    for (int i = 0; i < s.nNodes; i++) if (s.nodes[i].hasPos) take(s.nodes[i].lat, s.nodes[i].lon);
    if (!k || w <= 40 || h <= 40) return false;
    v.lat0 = (la0 + la1) / 2; v.lon0 = (lo0 + lo1) / 2;
    const double hm = meters(la0, v.lon0, la1, v.lon0), wm = meters(v.lat0, lo0, v.lat0, lo1);
    const double fitW = wm / (w - 40), fitH = hm / (h - 40);   // a 20 px margin each side (room for the marks and labels)
    v.mPerPx = fitW > fitH ? fitW : fitH;
    if (v.mPerPx < 2000.0 / w) v.mPerPx = 2000.0 / w;   // never closer than 2 km across
    return true;
}
void project(const MapView& v, double lat, double lon, int w, int h, int& x, int& y) {
    const double mPerDegLat = 111320.0, mPerDegLon = 111320.0 * cos(v.lat0 * M_PI / 180);
    x = w / 2 + (int)lround((lon - v.lon0) * mPerDegLon / v.mPerPx);
    y = h / 2 - (int)lround((lat - v.lat0) * mPerDegLat / v.mPerPx);
}
}  // namespace MeshUi
