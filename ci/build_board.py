#!/usr/bin/env python3
"""Dash Detector CI: build ONE board, unsigned, the same way as firmware/detector/tools/build_all.sh.

  python3 ci/build_board.py <board id> <out dir>

Same sketch assembly (src/ flattened, core/ and v4/ includes rewritten, main.cpp -> detector_main.cpp, same
build_opt.h, -DTD_BOARD_<flag>=1). Differences from build_all.sh, on purpose:
  - otakey.h comes from firmware/detector/tools/ota_pubkey.txt (the PUBLIC key). There is no private key here.
  - The Bluetooth image is NOT signed: the manifest's ota.sig and ota.vsig are null. The owner's PC signs them
    afterwards with the Windows key "TrailDashOtaSigning" (pc/sign-gh.ps1). The private key never leaves that PC.
  - The ELF and map are kept next to the images (for crash decoding).
Writes <out>/firmware/<id>.bin (+ .ota.bin), <out>/manifest/<id>.json, <out>/elf/<id>.elf/.map, <out>/log/<id>.log.
"""
import glob, hashlib, json, os, re, shutil, subprocess, sys, tempfile

board_id, out = sys.argv[1], sys.argv[2]
det = os.path.join("firmware", "detector")
cfg = json.load(open(os.path.join(det, "tools", "boards.json"), encoding="utf-8-sig"))
b = next((x for x in cfg["boards"] if x["id"] == board_id), None)
if not b: sys.exit(f"unknown board {board_id}")
version = re.search(r'FW_VERSION = "([^"]+)"', open(os.path.join(det, "src", "main.cpp"), encoding="utf-8").read()).group(1)
pub = open(os.path.join(det, "tools", "ota_pubkey.txt")).read().strip().lower()
if not re.fullmatch(r"04[0-9a-f]{128}", pub): sys.exit("tools/ota_pubkey.txt is not a P-256 public key")

run = tempfile.mkdtemp(prefix="tdd-run-")
sk = os.path.join(run, "TrailDashDetector")
os.makedirs(sk)
for root, _, files in os.walk(os.path.join(det, "src")):
    for n in files:
        if not n.endswith((".h", ".cpp")): continue
        text = open(os.path.join(root, n), encoding="utf-8").read()
        text = re.sub(r'#include "(core|v4)/', '#include "', text)
        open(os.path.join(sk, "detector_main.cpp" if n == "main.cpp" else n), "w", encoding="utf-8").write(text)
open(os.path.join(sk, "TrailDashDetector.ino"), "w").write("// Dash Detector: the code is in detector_main.cpp (built by ci/build_board.py).\n")
open(os.path.join(sk, "build_opt.h"), "w").write("\n".join([
    "-DCONFIG_BT_NIMBLE_MAX_CONNECTIONS=2", "-DCONFIG_BT_NIMBLE_MAX_BONDS=8", "-DCONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED",
    "-DCONFIG_BT_NIMBLE_ROLE_PERIPHERAL_ENABLED=1", "-DCONFIG_BT_NIMBLE_ROLE_OBSERVER_ENABLED=1",
    "-DCONFIG_BT_NIMBLE_ROLE_BROADCASTER_ENABLED=1", "-Wno-deprecated-declarations"]) + "\n")
open(os.path.join(sk, "otakey.h"), "w").write(f'#define TD_OTA_PUBKEY "{pub}"\n')

for d in ("firmware", "manifest", "elf", "log"): os.makedirs(os.path.join(out, d), exist_ok=True)
bout = os.path.join(run, "build")
print(f"=== {b['id']}: {b['name']} (fw {version}) ===", flush=True)
with open(os.path.join(out, "log", b["id"] + ".log"), "w") as log:
    r = subprocess.run(["arduino-cli", "compile", "--fqbn", b["fqbn"], "--build-property",
                        f"compiler.cpp.extra_flags=-DTD_BOARD_{b['flag']}=1", "--output-dir", bout, sk],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    log.write(r.stdout)
print(r.stdout[-4000:], flush=True)
merged = glob.glob(os.path.join(bout, "*.merged.bin"))
if r.returncode or not merged: sys.exit(f"FAILED: {b['id']}")

def sha(p): return hashlib.sha256(open(p, "rb").read()).hexdigest()
mpath = os.path.join(out, "firmware", b["id"] + ".bin"); shutil.copy(merged[0], mpath)
ota = None
app = glob.glob(os.path.join(bout, "*.ino.bin"))
if app:
    opath = os.path.join(out, "firmware", b["id"] + ".ota.bin"); shutil.copy(app[0], opath)
    ota = {"path": f"../firmware/{b['id']}.ota.bin", "size": os.path.getsize(opath), "sha256": sha(opath),
           "sig": None, "vsig": None}      # signed later on the owner's PC (pc/sign-gh.ps1)
for ext in ("elf", "map"):
    for p in glob.glob(os.path.join(bout, f"*.ino.{ext}")): shutil.copy(p, os.path.join(out, "elf", f"{b['id']}.{ext}"))
flash = int((re.search(r"FlashSize=(\d+)M", b["fqbn"]) or [0, 4])[1]) * 1048576
json.dump({"name": f"Dash Detector ({b['name']})", "version": version, "new_install_prompt_erase": True,
           "builds": [{"chipFamily": b["chip"], "parts": [{"path": f"../firmware/{b['id']}.bin", "offset": 0}]}],
           "board": b["id"], "chip": b["chip"], "flash": flash, "size": os.path.getsize(mpath), "sha256": sha(mpath), "ota": ota},
          open(os.path.join(out, "manifest", b["id"] + ".json"), "w"), indent=2)
print(f"OK: {b['id']} {version}")
