// fw 2.72: the nearby Bluetooth list (core/blenear.h)
#include "../src/core/blenear.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); exit(1); } } while (0)
int main() {
    // flags 06, complete name "MX Anywhere", appearance 0x03C2 (mouse), 16-bit services incl. 0x1812, Logitech 0x046D
    const uint8_t adv[] = { 2, 0x01, 0x06, 12, 0x09, 'M','X',' ','A','n','y','w','h','e','r','e', 3, 0x19, 0xC2, 0x03,
                            5, 0x03, 0x0F, 0x18, 0x12, 0x18, 3, 0xFF, 0x6D, 0x04 };
    Det::BleNear::Info in = Det::BleNear::parse(adv, sizeof adv);
    CHECK(strcmp(in.name, "MX Anywhere") == 0, "name");
    CHECK(in.flags == 0x06 && in.appearance == 0x03C2 && in.company == 0x046D && in.hid, "flags, appearance, maker, HID");
    const uint8_t bad[] = { 9, 0x09, 'x' };   // length past the end: ignored
    Det::BleNear::Info b = Det::BleNear::parse(bad, sizeof bad);
    CHECK(b.name[0] == 0 && b.company == 0xFFFF, "a broken advert is ignored");
    const uint8_t comma[] = { 4, 0x09, 'a', ',', 'b' };
    CHECK(strcmp(Det::BleNear::parse(comma, sizeof comma).name, "a?b") == 0, "no commas in names");

    static Det::BleNear bn;
    uint8_t m1[6] = {1,2,3,4,5,6}, m2[6] = {1,2,3,4,5,7};
    bn.add(m1, in, -60, true, 1000);
    Det::BleNear::Info none{}; none.company = 0xFFFF;
    bn.add(m1, none, -60, false, 2000);   // a scan answer without the name keeps it
    CHECK(bn.n == 1 && strcmp(bn.devs[0].name, "MX Anywhere") == 0 && bn.devs[0].hid && !bn.devs[0].connectable, "kept details");
    bn.add(m2, none, -40, true, 2000);
    Det::BleNear::Dev out[Det::BleNear::N];
    int k = bn.list(out, Det::BleNear::N, 3000);
    CHECK(k == 2 && out[0].rssi == -40, "strongest first");
    CHECK(bn.list(out, Det::BleNear::N, 2000 + Det::BleNear::KEEP_MS + 1) == 0, "gone after 2 minutes");
    for (int i = 0; i < 40; i++) { uint8_t m[6] = {9, 9, 9, 9, 9, (uint8_t)i}; bn.add(m, none, -90 + i, false, 5000); }
    CHECK(bn.n == Det::BleNear::N, "never more than N");
    printf("blenear: all pass\n"); return 0;
}
