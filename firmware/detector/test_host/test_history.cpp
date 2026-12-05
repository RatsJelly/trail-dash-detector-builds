// fw 1.8: host tests for the microSD history rules.
#include "../src/core/history.h"
#include <cstdio>
#include <cstring>
static int fails = 0, passes = 0;
static void check(bool c, const char* what) { if (c) passes++; else { fails++; printf("FAIL %s\n", what); } }
int main() {
    // what is kept
    check(History::keep("TDD1,new,AIRTAG,d4:11:22:33:44:01,-60,0,separated"), "new kept");
    check(History::keep("TDD1,seen,CAMERA,ac:9f:c3:65:57:cc,-95,1,Ring"), "seen kept");
    check(History::keep("TDD1,pair,claimed") && History::keep("TDD1,fwupdate,bluetooth") && History::keep("TDD1,jam900,1,-60") && History::keep("TDD1,fpv,1,3,-50"), "fw 2.25: pairing, updates, jamming, FPV kept");
    check(History::keep("TDD1,known,GOOGLE_TAG,6d:f7:0f:96:30:d2,-66,0,"), "known kept");
    check(History::keep("TDD1,arrival,3"), "arrival kept");
    check(History::keep("TDD1,blespam,40,-70"), "ble spam kept");
    check(History::keep("TDD1,beaconflood,12,6"), "beacon flood kept");
    check(History::keep("TDD1,authflood,30,6"), "auth flood kept");
    check(History::keep("TDD1,deauth,50,6"), "deauth kept");
    check(History::keep("TDD1,quiet,1,3,40,2,30"), "quiet start kept");
    check(History::keep("TDD1,sos,send"), "sos kept");
    check(!History::keep("TDD1,sen,7d:af:2f:29:39:ed,-74,0,0201"), "sensor adverts not kept");
    check(!History::keep("TDD1,new,NEARBY,11:22:33:44:55:66,-50,0,"), "nearby not kept");
    check(!History::keep("TDD1,known,NEARBY,11:22:33:44:55:66,-50,0,"), "known nearby not kept");
    check(!History::keep("TDD1,quiet,0"), "quiet end not kept");
    check(!History::keep("TDD1,hello"), "hello not kept");
    check(!History::keep("TDD1,camp,off"), "camp not kept");
    check(!History::keep("TDD1,log,0,-1,TDD1,new,AIRTAG,x"), "log replay not kept");
    check(!History::keep("TDD1,logend,3"), "logend not kept");
    check(!History::keep("TDD1,hub,on"), "hub not kept");
    check(!History::keep(""), "empty not kept");
    check(!History::keep("garbage"), "garbage not kept");

    // a repeat sighting at most once a minute per device
    {
        History::Throttle t;
        const char* n = "TDD1,new,AIRTAG,d4:11:22:33:44:01,-60,0,";
        const char* s = "TDD1,seen,AIRTAG,d4:11:22:33:44:01,-61,0,";
        const char* o = "TDD1,seen,AIRTAG,d4:11:22:33:44:02,-61,0,";
        check(t.allow(n, 1000), "first new passes");
        check(!t.allow(s, 16000), "seen 15 s later held");
        check(!t.allow(s, 60999), "seen just under a minute held");
        check(t.allow(s, 61000), "seen a minute later passes");
        check(!t.allow(s, 76000), "next seen held again");
        check(t.allow(o, 76000), "another device passes");
        check(t.allow(n, 80000), "new always passes");
        check(!t.allow(s, 90000), "new restarts the minute");
        check(t.allow("TDD1,arrival,3", 90000) && t.allow("TDD1,arrival,3", 90001), "events without a device always pass");
        check(!t.allow("TDD1,known,AIRTAG,d4:11:22:33:44:01,-61,0,", 100000), "known shares the device's minute");
        // millis() wrap: a time before the stored one is not 'within a minute'
        History::Throttle w;
        check(w.allow(s, 0xFFFFF000u), "before wrap");
        check(!w.allow(s, 0xFFFFF000u + 30000u), "30 s across the wrap held");
        check(w.allow(s, 0xFFFFF000u + 61000u), "61 s across the wrap passes");
        // more devices than the table: the oldest is forgotten, nothing breaks
        History::Throttle f; char l[64];
        for (int i = 0; i < 200; i++) { snprintf(l, sizeof l, "TDD1,seen,TILE,aa:bb:cc:dd:%02x:%02x,-70,0,", i / 256, i % 256); f.allow(l, 1000 + i); }
        check(f.allow("TDD1,seen,TILE,aa:bb:cc:dd:00:00,-70,0,", 2000), "evicted device passes again");
    }

    // file names
    {
        char f[40];
        History::fileName(f, sizeof f, 1795737600L, 7);   // 2026-11-27 00:00 UTC
        check(strcmp(f, "/history/2026-11-27.csv") == 0, "dated file");
        History::fileName(f, sizeof f, 1795737599L, 7);
        check(strcmp(f, "/history/2026-11-26.csv") == 0, "a second before midnight UTC");
        History::fileName(f, sizeof f, 0, 123);
        check(strcmp(f, "/history/boot-123.csv") == 0, "no clock yet: boot file");
    }

    // which file goes first when the card is full: boot files, then the oldest day
    {
        check(History::pruneRank("boot-5.csv") < History::pruneRank("2026-01-01.csv"), "boot files first");
        check(History::pruneRank("2026-01-01.csv") < History::pruneRank("2026-01-02.csv"), "oldest day next");
        check(History::pruneRank("2025-12-31.csv") < History::pruneRank("2026-01-01.csv"), "across the year");
        check(History::pruneRank("notes.txt") < 0, "other files never pruned");
        check(History::pruneRank("/history/2026-01-01.csv") == History::pruneRank("2026-01-01.csv"), "full path or name");
    }
    printf("history tests: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
