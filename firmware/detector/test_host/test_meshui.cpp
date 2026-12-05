// fw 2.49: host tests for the on-screen mesh pages' data (messages, nodes, wrap, map fit).
#include "../src/core/meshui.h"
#include <stdio.h>
#include <string.h>
static int pass = 0, fail = 0;
static void check(bool ok, const char* what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }
static int chars(const char* s) { return (int)strlen(s); }
int main() {
    using namespace MeshUi;
    static Store s;
    s.addMsg(0x11, 0xFFFFFFFF, 0, -80, 1000, false, "hello");
    s.addMsg(0x22, 0xFFFFFFFF, 1, -90, 2000, false, "line\nbreak");
    check(s.nMsgs == 2 && !strcmp(s.msgAt(0)->text, "line break") && !strcmp(s.msgAt(1)->text, "hello"), "newest first, control characters cleaned");
    check(s.unread == 2, "two unread");
    s.addMsg(1, 0xFFFFFFFF, 0, 0, 3000, true, "mine"); check(s.unread == 2 && s.msgAt(0)->mine, "my own isn't unread");
    for (int i = 0; i < 30; i++) s.addMsg(5, 6, 0, 0, 4000 + i, false, "x");
    check(s.nMsgs == MSGS && s.msgAt(0)->at == 4029 && !s.msgAt(MSGS), "ring keeps the 24 newest");
    char b[32];
    check(!strcmp(s.nameOf(0x1234abcd, b, sizeof b), "!1234abcd"), "unknown node by number");
    s.name(0x1234abcd, "Base Camp", "BASE", 5000);
    check(!strcmp(s.nameOf(0x1234abcd, b, sizeof b), "Base Camp") && !strcmp(s.find(0x1234abcd)->shortName, "BASE"), "name tag");
    s.heard(0x99, -70, 6000); s.pos(0x99, 0, 0, 6000); check(!s.find(0x99)->hasPos, "0,0 is no position");
    s.pos(0x99, 44.0, -110.0, 6100); check(s.find(0x99)->hasPos, "a position");
    int idx[NODES]; const int k = s.byRecent(idx, NODES); check(k == 2 && s.nodes[idx[0]].id == 0x99, "most recent first");
    for (uint32_t i = 0; i < 40; i++) s.heard(1000 + i, -50, 7000 + i);
    check(s.nNodes == NODES && s.find(1039) && !s.find(1000) && s.find(1039)->rssi == -50, "full table: the longest-unheard goes");
    char out[6][64];
    int n = wrap("the quick brown fox jumps", 10, chars, out, 6);
    check(n == 3 && !strcmp(out[0], "the quick") && !strcmp(out[1], "brown fox") && !strcmp(out[2], "jumps"), "wrap at spaces");
    n = wrap("abcdefghijklmnop", 6, chars, out, 6); check(n == 3 && !strcmp(out[0], "abcdef"), "a long word is cut");
    n = wrap("a b c d e f g h", 3, chars, out, 2); check(n == 2, "stops at maxLines");
    char d[16];
    distText(100, d, sizeof d); check(!strcmp(d, "330 ft"), "feet");
    distText(3700, d, sizeof d); check(!strcmp(d, "2.3 mi"), "miles");
    distText(61000, d, sizeof d); check(!strcmp(d, "38 mi"), "whole miles");
    agoText(30000, d, sizeof d); check(!strcmp(d, "now"), "now");
    agoText(4 * 60000, d, sizeof d); check(!strcmp(d, "4 min"), "minutes");
    agoText(3 * 3600000u, d, sizeof d); check(!strcmp(d, "3 h"), "hours");
    static Store m; MapView v;
    check(!fitMap(m, false, 0, 0, 300, 150, v), "nothing to show");
    check(fitMap(m, true, 44.0, -110.0, 300, 150, v) && v.mPerPx >= 2000.0 / 300, "me alone: 2 km across");
    m.pos(1, 44.05, -110.0, 1); m.pos(2, 43.95, -110.1, 1);
    check(fitMap(m, true, 44.0, -110.0, 300, 150, v), "fits");
    int x, y; bool inside = true;
    for (int i = 0; i < m.nNodes; i++) { project(v, m.nodes[i].lat, m.nodes[i].lon, 300, 150, x, y); inside &= x >= 0 && x < 300 && y >= 0 && y < 150; }
    project(v, 44.0, -110.0, 300, 150, x, y); inside &= x >= 0 && x < 300 && y >= 0 && y < 150;
    check(inside, "every point on the map");
    project(v, 44.05, -110.0, 300, 150, x, y); int x2, y2; project(v, 43.95, -110.1, 300, 150, x2, y2);
    check(y < y2 && x > x2, "north is up, east is right");
    {   // fw 2.90: conversations, replies, duplicates, read marks
        static Store c; bool set[8] = { true, true, false, true, false, false, false, false };
        c.addMsg(0x11, 0xFFFFFFFF, 0, -80, 100, false, "pub", 501);
        c.addMsg(0x22, 0xFFFFFFFF, 3, -80, 200, false, "chan 3", 502);
        c.addMsg(0x33, 0x99, DM, -80, 300, false, "psst", 503);
        check(!c.addMsg(0x11, 0xFFFFFFFF, 0, -90, 310, false, "pub", 501) && c.nMsgs == 3, "the same packet heard twice is shown once");
        c.addMsg(0x99, 0x33, DM, 0, 400, true, "hi back", 900, 503);
        Conv pub, three, dm; three.ch = 3; dm.ch = DM; dm.peer = 0x33;
        check(c.countIn(pub) == 1 && c.countIn(three) == 1 && c.countIn(dm) == 2, "each conversation has its own messages");
        check(!strcmp(c.inAt(dm, 0)->text, "hi back") && c.inAt(dm, 0)->replyTo == 503 && c.byId(503) && !strcmp(c.byId(503)->text, "psst"), "a reply knows what it answers");
        check(c.unread == 3 && c.unreadIn(dm) == 1, "unread per conversation");
        c.markSeen(dm); check(c.unread == 2 && c.unreadIn(dm) == 0, "reading one conversation");
        Conv list[12]; const int n = c.convs(list, 12, set);
        check(n == 4 && list[0].ch == 0 && list[1].ch == 1 && list[2].ch == 3 && list[3].ch == DM && list[3].peer == 0x33, "channels that are set, then people");
        check(!strcmp(QUICK[0], "OK") && strlen(QUICK[5]) < QR_LEN, "quick replies");
    }
    {   // fw 2.90: the pop-up keyboard: every key inside the box, taps land on the right key
        KeyBox k[48]; const int n = keyLayout(0, 240, 140, k, 48);
        bool inside = true; for (int i = 0; i < n; i++) if (k[i].x < 0 || k[i].y < 0 || k[i].x + k[i].w > 240 || k[i].y + k[i].h > 140 || k[i].w < 14) inside = false;
        check(n == 10 + 9 + 9 + 5 && inside, "letters layout fits 240 x 140");
        for (int i = 0; i < n; i++) if (k[i].code == 'q') check(keyAt(0, 240, 140, k[i].x + k[i].w / 2, k[i].y + k[i].h / 2) == 'q', "tap q");
        for (int i = 0; i < n; i++) if (k[i].code == K_SEND) check(keyAt(0, 240, 140, k[i].x + 3, k[i].y + 3) == K_SEND, "tap Send");
        check(keyAt(1, 320, 120, 8, 70) == K_SHIFT, "shift in landscape");
        KeyBox s[48]; const int m = keyLayout(2, 320, 120, s, 48); bool digits = false; for (int i = 0; i < m; i++) if (s[i].code == '7') digits = true;
        check(digits, "numbers layer");
    }
    printf("meshui tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
