#!/usr/bin/env python3
"""fw 2.41: the dual-boot partition tables as the binary the ESP32 reads at 0x8000 (same format as ESP-IDF's
gen_esp32part.py: 32-byte entries, magic AA 50, then the MD5 entry EB EB, padded with FF to 0xC00).
Usage: python3 gen.py  (writes dualboot_8MB.bin and dualboot_16MB.bin next to the .csv files)"""
import hashlib, os, struct, sys
TYPES = {"app": 0, "data": 1}
SUB = {"app": {"factory": 0, "test": 0x20, **{f"ota_{i}": 0x10 + i for i in range(16)}},
       "data": {"ota": 0, "phy": 1, "nvs": 2, "coredump": 3, "nvs_keys": 4, "efuse": 5, "undefined": 6, "fat": 0x81, "spiffs": 0x82, "littlefs": 0x83}}
def build(csv):
    out = b""; end = 0x9000
    for raw in open(csv, encoding="utf-8"):
        line = raw.split("#")[0].strip()
        if not line: continue
        name, t, st, off, size = [x.strip() for x in line.split(",")[:5]]
        ti = TYPES[t]; si = SUB[t].get(st) if st in SUB[t] else int(st, 0)
        o = int(off, 0); z = int(size, 0)
        if o < end: sys.exit(f"{csv}: {name} overlaps")
        if ti == 0 and o % 0x10000: sys.exit(f"{csv}: app {name} not 64 KB aligned")
        if o % 0x1000 or z % 0x1000: sys.exit(f"{csv}: {name} not 4 KB aligned")
        end = o + z
        out += struct.pack("<2sBBLL16sL", b"\xaa\x50", ti, si, o, z, name.encode()[:16].ljust(16, b"\0"), 0)
    out += b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(out).digest()
    return out + b"\xff" * (0xC00 - len(out)), end
here = os.path.dirname(os.path.abspath(__file__))
for mb in (8, 16):
    b, end = build(os.path.join(here, f"dualboot_{mb}MB.csv"))
    if end > mb * 1048576: sys.exit(f"{mb} MB table runs past the flash")
    open(os.path.join(here, f"dualboot_{mb}MB.bin"), "wb").write(b)
    print(f"dualboot_{mb}MB.bin: {len(b)} bytes, ends at {end:#x}")
