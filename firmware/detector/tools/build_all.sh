#!/bin/sh
# Dash Detector: build every board for the web flasher (macOS / Linux; needs arduino-cli and python3).
#   firmware/detector/tools/build_all.sh               every board with "build": true
#   firmware/detector/tools/build_all.sh cyd28_ili9341 one board
# Same steps as build_all.ps1: core + libraries if missing, a sketch assembled from src/, one merged image per
# board in web/firmware/, its manifest in web/manifest/, and web/boards.json.
set -e
TOOLS=$(cd "$(dirname "$0")" && pwd); DET=$(dirname "$TOOLS"); WEB="$DET/web"; ONLY="$1"
command -v arduino-cli >/dev/null || { echo "arduino-cli not found"; exit 1; }
arduino-cli core list | grep -q esp32:esp32 || {
  arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json || true
  arduino-cli core update-index && arduino-cli core install esp32:esp32; }
for l in LovyanGFX NimBLE-Arduino; do arduino-cli lib list | grep -q "$l" || arduino-cli lib install "$l"; done

SK=$(mktemp -d)/TrailDashDetector; mkdir -p "$SK"
for f in $(find "$DET/src" -name '*.h' -o -name '*.cpp'); do
  n=$(basename "$f"); [ "$n" = main.cpp ] && n=detector_main.cpp
  sed -E 's#\#include "(core|v4)/#\#include "#' "$f" > "$SK/$n"
done
echo '// Dash Detector: the code is in detector_main.cpp (built by tools/build_all.sh).' > "$SK/TrailDashDetector.ino"
printf '%s\n' -DCONFIG_BT_NIMBLE_MAX_CONNECTIONS=2 -DCONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED \
  -DCONFIG_BT_NIMBLE_ROLE_PERIPHERAL_ENABLED=1 -DCONFIG_BT_NIMBLE_ROLE_OBSERVER_ENABLED=1 \
  -DCONFIG_BT_NIMBLE_ROLE_BROADCASTER_ENABLED=1 -Wno-deprecated-declarations > "$SK/build_opt.h"
mkdir -p "$WEB/firmware" "$WEB/manifest"
# fw 2.20: the Bluetooth update signing key (owner: boards only take firmware signed here). An ECDSA P-256 key made
# once, kept outside the repo, readable only by you. Its public key goes into every build (otakey.h); each Bluetooth
# image gets a signature in its manifest. Lose it and each board needs one cable install with the new key's build.
command -v openssl >/dev/null || { echo "openssl not found (needed to sign Bluetooth updates)"; exit 1; }
KEY="${TRAIL_DASH_OTA_KEY:-$HOME/.config/trail-dash/ota-signing.pem}"
if [ ! -f "$KEY" ]; then
  mkdir -p "$(dirname "$KEY")"; (umask 077; openssl ecparam -name prime256v1 -genkey -noout -out "$KEY")
  echo "Made the Bluetooth update signing key: $KEY (back it up somewhere safe and private)"
fi
PUB=$(openssl ec -in "$KEY" -pubout -conv_form uncompressed -outform DER 2>/dev/null | tail -c 65 | od -An -tx1 | tr -d ' \n')
[ ${#PUB} -eq 130 ] || { echo "could not read the signing key $KEY"; exit 1; }
echo "#define TD_OTA_PUBKEY \"$PUB\"" > "$SK/otakey.h"; echo "Signing key: $(echo "$PUB" | cut -c1-18)..."
export TD_OTA_KEY_FILE="$KEY"

python3 - "$TOOLS/boards.json" "$DET/src/main.cpp" "$SK" "$WEB" "$ONLY" <<'EOF'
import json, re, subprocess, sys, glob, shutil, os, tempfile, datetime, hashlib
def sign(path, version=None):
    """ECDSA P-256 over the image's SHA-256, as r||s hex (what the detector checks). fw 2.26: with [version], over
    SHA-256(image sha256 || "TDDv" || version) (fw 2.26+ detectors refuse older versions)."""
    h = hashlib.sha256(open(path, "rb").read()).digest()
    if version: h = hashlib.sha256(h + b"TDDv" + version.encode()).digest()
    der = subprocess.run(["openssl", "pkeyutl", "-sign", "-inkey", os.environ["TD_OTA_KEY_FILE"]], input=h,
                         capture_output=True, check=True).stdout
    def intat(i):                                   # DER: 30 len 02 lr r 02 ls s
        assert der[i] == 2; n = der[i + 1]; return der[i + 2:i + 2 + n], i + 2 + n
    r, i = intat(2); s, _ = intat(i)
    return (r.lstrip(b"\0").rjust(32, b"\0") + s.lstrip(b"\0").rjust(32, b"\0")).hex()
cfg = json.load(open(sys.argv[1])); version = re.search(r'FW_VERSION = "([^"]+)"', open(sys.argv[2]).read()).group(1)
sk, web, only = sys.argv[3], sys.argv[4], sys.argv[5]
failed = []
for b in cfg["boards"]:
    if not b["build"] or (only and b["id"] != only): continue
    out = os.path.join(os.path.dirname(sk), "build", b["id"])   # fw 2.59: inside this run's own mktemp folder, never shared
    print(f"\n=== {b['id']}: {b['name']} ===", flush=True)
    r = subprocess.run(["arduino-cli", "compile", "--fqbn", b["fqbn"], "--build-property",
                        f"compiler.cpp.extra_flags=-DTD_BOARD_{b['flag']}=1", "--output-dir", out, sk])
    merged = glob.glob(os.path.join(out, "*.merged.bin"))
    if r.returncode or not merged: failed.append(b["id"]); continue
    def sha(p): return hashlib.sha256(open(p, "rb").read()).hexdigest()
    mpath = os.path.join(web, "firmware", b["id"] + ".bin"); shutil.copy(merged[0], mpath)
    # fw 2.20: the app-only image for Bluetooth updates, and SHA-256s the phone app checks before flashing
    app = [p for p in glob.glob(os.path.join(out, "*.ino.bin"))]
    ota = None
    if app:
        opath = os.path.join(web, "firmware", b["id"] + ".ota.bin"); shutil.copy(app[0], opath)
        ota = {"path": f"../firmware/{b['id']}.ota.bin", "size": os.path.getsize(opath), "sha256": sha(opath),
               "sig": sign(opath), "vsig": sign(opath, version)}
    json.dump({"name": f"Dash Detector ({b['name']})", "version": version, "new_install_prompt_erase": True,
               "builds": [{"chipFamily": b["chip"], "parts": [{"path": f"../firmware/{b['id']}.bin", "offset": 0}]}],
               "board": b["id"], "chip": b["chip"], "flash": int((re.search(r"FlashSize=(\d+)M", b["fqbn"]) or [0, 4])[1]) * 1048576,
               "size": os.path.getsize(mpath), "sha256": sha(mpath), "ota": ota},
              open(os.path.join(web, "manifest", b["id"] + ".json"), "w"), indent=2)
    print("OK:", b["id"])
boards = [dict(id=b["id"], family=b["family"], name=b["name"], model=b["model"], chip=b["chip"], screen=b["screen"],
               status=b["status"], tier=b.get("tier", "beta"), available=os.path.exists(os.path.join(web, "firmware", b["id"] + ".bin"))) for b in cfg["boards"]]
json.dump({"version": version, "built": datetime.date.today().isoformat(), "families": cfg["families"], "boards": boards},
          open(os.path.join(web, "boards.json"), "w"), indent=2, ensure_ascii=False)
if failed: print("FAILED:", ", ".join(failed)); sys.exit(1)
print(f"Done: fw {version}. Publish {web}")
EOF
