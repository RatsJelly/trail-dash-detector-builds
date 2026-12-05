#!/bin/sh
# fw 2.0: host render harness + regression checks, then the short-beacon test and the fuzzer under ASan/UBSan.
cd "$(dirname "$0")" || exit 1
S=../src; C="$S/core/classify.cpp $S/core/history.cpp $S/core/gauges.cpp $S/v4/oled.cpp $S/v4/minitft.cpp $S/v4/minitouch.cpp $S/v4/status.cpp $S/v4/oledui.cpp $S/v4/cst3xx.cpp $S/v4/chsc6x.cpp $S/v4/meshproto.cpp $S/v4/meshlink.cpp $S/v4/meshalert.cpp $S/core/lora.cpp $S/core/owner.cpp $S/core/guests.cpp $S/core/ota.cpp $S/core/otasig.cpp $S/core/ecdh.cpp $S/core/sha256.cpp $S/v4/lorarx.cpp $S/core/nmea.cpp $S/core/pmu.cpp $S/core/subghz.cpp $S/core/tpms.cpp $S/core/pki.cpp $S/core/meshui.cpp $S/core/pagerkb.cpp $S/core/meshradio.cpp $S/v4/addons.cpp $S/core/nfcid.cpp $S/core/fleetlora.cpp $S/core/gwproto.cpp $S/core/ed25519.cpp $S/core/meshcore.cpp $S/core/wifilink.cpp"; I="-DTD_HOST -Istub -I$S -I$S/core"
mkdir -p out png
python3 -c "s=open('harness.cpp').read(); open('harness_main_only.inc','w').write(s[:s.index('static void frame(')])"
g++ -std=gnu++17 -w $I harness.cpp $C -o .sim && ./.sim | tail -1 || exit 1
g++ -std=gnu++17 -w $I -DTD_BOARD_TDECKPLUS=1 mesh_shots.cpp $C -o .ms && ./.ms || exit 1   # fw 2.49: the T-Deck Plus Mesh tab
g++ -std=gnu++17 -w $I -DTD_BOARD_HELTEC_V4_TFT=1 '-DSHOT_PREFIX="v4t_"' mesh_shots.cpp $C -o .ms4 && ./.ms4 || exit 1   # fw 2.90: the V4 touch kit Mesh tab
python3 render.py >/dev/null && echo "screens rendered to png/"
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I wifi_short_test.cpp $C -o .wst && ./.wst || exit 1
g++ -std=gnu++17 -w -g -O1 -fsanitize=address,undefined $I fuzz.cpp $C -o .fz && ./.fz || exit 1
g++ -std=gnu++17 -w -g -O1 -fsanitize=address,undefined $I -DTD_BOARD_HELTEC_V4=1 fuzz.cpp $C -o .fz4 && ./.fz4 || exit 1   # fw 2.7: mesh on the V4
# fw 2.6: the V4 OLED driver
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I oled_test.cpp $S/v4/oled.cpp $S/v4/minitft.cpp -o .ot && ./.ot || exit 1
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I status_test.cpp $S/v4/status.cpp -o .stt && ./.stt || exit 1
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I cst3xx_test.cpp $S/v4/cst3xx.cpp -o .cst && ./.cst || exit 1   # fw 2.57
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I chsc6x_test.cpp $S/v4/chsc6x.cpp -o .chs && ./.chs || exit 1   # fw 2.62
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I oledui_test.cpp $S/v4/oled.cpp $S/v4/oledui.cpp $S/v4/minitft.cpp -o .out && ./.out || exit 1   # fw 2.55
# fw 2.7: Meshtastic link
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I meshproto_test.cpp $S/v4/meshproto.cpp -o .mpt && ./.mpt || exit 1
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I meshlink_test.cpp $S/v4/meshlink.cpp $S/v4/meshproto.cpp -o .mlt && ./.mlt || exit 1
g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I meshalert_test.cpp $S/v4/meshalert.cpp -o .mat && ./.mat || exit 1
# fw 2.4: every board profile builds on the host and passes its own checks (pins, hop list, capacitive calibration)
for b in HEADLESS_S3 FNK0104 WAVESHARE_S3_28 TDECKPLUS HELTEC_V4 HELTEC_V4_TFT HELTEC_V3 HELTEC_TRACKER HELTEC_TRACKER_V2 TBEAM_SUPREME TBEAM_1W VISION_T190 TLORA_PAGER T3S3 TEMBED_CC1101 HELTEC_V4R8 HELTEC_V4R8_TFT TDECK VM_E290; do   # fw 2.40: ESP32-S3 boards only
  g++ -std=gnu++17 -w -g -fsanitize=address,undefined $I -DTD_BOARD_$b=1 board_test.cpp $C -o .bt && ./.bt || exit 1
done
