// fw 2.2: host tests for the gauge list from the app and the board's picks.
#include "../src/core/gauges.h"
#include <cstdio>
#include <cstring>
#include <string>
static int fails = 0, passes = 0;
static void check(bool c, const char* what) { if (c) passes++; else { fails++; printf("FAIL %s\n", what); } }
int main() {
    using namespace Gauges;
    {   // one part
        List l;
        check(l.add("1/1 rpm,RPM,rpm|trans,Trans temp,F|volts,House batt,V"), "single part completes");
        check(l.n == 3 && l.complete, "three items");
        check(!strcmp(l.items[1].id, "trans") && !strcmp(l.items[1].label, "Trans temp") && !strcmp(l.items[1].unit, "F"), "fields");
        check(l.find("volts") == 2 && l.find("nope") == -1 && l.find("") == -1, "find");
        check(l.findLabel("Trans temp") == 1 && l.findLabel("Trans") == -1 && l.findLabel("") == -1, "find by label");
    }
    {   // two parts, and part 1 starting a fresh list
        List l;
        check(!l.add("1/2 a,A,u|b,B,u"), "part 1 of 2 not complete");
        check(!l.complete && l.n == 2, "half list kept, not complete");
        check(l.add("2/2 c,C,u"), "part 2 completes");
        check(l.n == 3 && l.complete, "joined");
        check(!l.add("1/2 x,X,") && l.n == 1 && !l.complete, "a new part 1 replaces the list");
    }
    {   // parts out of order or for another list are ignored
        List l;
        check(!l.add("2/2 c,C,u") && l.n == 0, "part 2 without part 1 ignored");
        l.add("1/3 a,A,u");
        check(!l.add("3/3 c,C,u") && l.n == 1, "skipped part ignored");
        check(!l.add("2/4 b,B,u") && l.n == 1, "part of a different-sized list ignored");
    }
    {   // bad input
        List l;
        check(!l.add("") && !l.add("garbage") && !l.add("0/1 a,A,u") && !l.add("1/0 a,A,u") && l.n == 0, "malformed headers");
        l.add("1/1 good,Good,u|bad id,Bad,u|,NoId,u|ok.2,Ok,|semi;colon,X,u|x");
        check(l.n == 3 && l.find("good") == 0 && l.find("ok.2") == 1 && l.find("x") == 2, "only valid ids kept");
        check(!strcmp(l.items[2].label, "x"), "missing label falls back to the id");
        l.add("1/1 averyveryverylongid123,An extremely long label name,longunit");
        check(l.n == 0, "an id too long is rejected, not cut");
        l.add("1/1 id,An extremely long label name,longunit");
        check(l.n == 1 && strlen(l.items[0].label) == LABEL - 1 && strlen(l.items[0].unit) == UNIT - 1, "label and unit cut to fit");
        std::string big = "1/1 ";
        for (int i = 0; i < 80; i++) { char b[24]; snprintf(b, sizeof b, "g%d,G%d,u|", i, i); big += b; }
        l.add(big.c_str());
        check(l.n == MAX && l.complete, "capped at MAX");
        check(l.find("g0") == 0 && l.find("g63") == 63 && l.find("g64") == -1, "first MAX kept");
    }
    {   // picks: saved text and the line to the phone
        char p[4][ID] = {};
        check(picksParse("rpm,trans,,volts", p) == 3, "three picks, one empty");
        check(!strcmp(p[0], "rpm") && !strcmp(p[1], "trans") && p[2][0] == 0 && !strcmp(p[3], "volts"), "picks in order");
        char out[96]; picksFormat(out, sizeof out, p);
        check(!strcmp(out, "TDD1,picks,rpm,trans,,volts"), "line to the phone");
        char q[4][ID] = {};
        check(picksParse("", q) == 0 && q[0][0] == 0, "nothing saved");
        check(picksParse("a,b", q) == 2 && q[2][0] == 0 && q[3][0] == 0, "short list");
        check(picksParse("a,b,c,d,e,f", q) == 4 && !strcmp(q[3], "d"), "extra ignored");
        check(picksParse("bad id,ok", q) == 1 && q[0][0] == 0 && !strcmp(q[1], "ok"), "an invalid saved id is dropped");
        char s[80]; picksSave(s, sizeof s, p);
        check(!strcmp(s, "rpm,trans,,volts"), "saved form");
    }
    printf("gauge tests: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
