#!/bin/sh
# Host tests for the detector's classifier and (fw 1.8) microSD history rules (needs g++).
cd "$(dirname "$0")/.." || exit 1
mkdir -p test_host/.build
# fw 2.83: the PC build script only maps "core/..." includes; a "../core/..." one broke it (oledui.cpp, fw 2.78)
if grep -rn "#include \"\.\./" src; then echo "Use #include \"core/...\" (no ../) in firmware sources"; exit 1; fi
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_classify.cpp src/core/classify.cpp -o test_host/.build/test_classify && test_host/.build/test_classify || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_history.cpp src/core/history.cpp -o test_host/.build/test_history && test_host/.build/test_history || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_gauges.cpp src/core/gauges.cpp -o test_host/.build/test_gauges && test_host/.build/test_gauges || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_lora.cpp src/core/lora.cpp -o test_host/.build/test_lora && test_host/.build/test_lora || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_subghz.cpp src/core/subghz.cpp -o test_host/.build/test_subghz && test_host/.build/test_subghz || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_tpms.cpp src/core/tpms.cpp -o test_host/.build/test_tpms && test_host/.build/test_tpms || exit 1
g++ -std=c++17 -Wall -Wextra -O1 -fsanitize=address,undefined test_host/test_oledmenu.cpp -o test_host/.build/test_oledmenu && test_host/.build/test_oledmenu || exit 1   # 0.0.17b
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_button.cpp -o test_host/.build/test_button && test_host/.build/test_button || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_lowbatt.cpp -o test_host/.build/test_lowbatt && test_host/.build/test_lowbatt || exit 1   # fw 2.78
g++ -std=c++17 -Wall -Wextra -O1 -DTD_HOST_OPENSSL -Wno-deprecated-declarations test_host/test_owner.cpp src/core/owner.cpp src/core/lora.cpp src/core/ecdh.cpp src/core/sha256.cpp -lcrypto -o test_host/.build/test_owner && test_host/.build/test_owner || exit 1
g++ -std=c++17 -Wall -Wextra -O1 -DTD_HOST_OPENSSL -Wno-deprecated-declarations test_host/test_guests.cpp src/core/guests.cpp src/core/owner.cpp src/core/lora.cpp src/core/ecdh.cpp src/core/sha256.cpp -lcrypto -o test_host/.build/test_guests && test_host/.build/test_guests || exit 1
g++ -std=c++17 -Wall -Wextra -O1 -Wno-deprecated-declarations test_host/test_pki.cpp src/core/pki.cpp src/core/lora.cpp src/core/sha256.cpp -lcrypto -o test_host/.build/test_pki && test_host/.build/test_pki || exit 1
g++ -std=c++17 -Wall -Wextra -O1 -DTD_HOST_OPENSSL -Wno-deprecated-declarations test_host/test_ota.cpp src/core/ota.cpp src/core/otasig.cpp src/core/sha256.cpp src/core/owner.cpp src/core/lora.cpp src/core/ecdh.cpp -lcrypto -o test_host/.build/test_ota && test_host/.build/test_ota || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_nmea.cpp src/core/nmea.cpp src/core/pmu.cpp -o test_host/.build/test_nmea && test_host/.build/test_nmea || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_wifinets.cpp -o test_host/.build/test_wifinets && test_host/.build/test_wifinets || exit 1
g++ -std=c++17 -Wall -Wextra -O1 -fsanitize=address,undefined test_host/test_fleetlora.cpp src/core/fleetlora.cpp src/core/lora.cpp src/core/sha256.cpp -o test_host/.build/test_fleetlora && test_host/.build/test_fleetlora || exit 1   # fw 2.94
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_rxduty.cpp -o test_host/.build/test_rxduty && test_host/.build/test_rxduty || exit 1   # 0.0.4b
g++ -std=c++17 -Wall -Wextra -O1 -fsanitize=address,undefined test_host/test_wifilink.cpp src/core/wifilink.cpp src/core/fleetlora.cpp src/core/lora.cpp src/core/sha256.cpp -o test_host/.build/test_wifilink && test_host/.build/test_wifilink || exit 1   # 0.0.1b
g++ -std=c++17 -Wall -Wextra -O1 -fsanitize=address,undefined test_host/test_ed25519.cpp src/core/ed25519.cpp src/core/pki.cpp src/core/lora.cpp src/core/sha256.cpp -o test_host/.build/test_ed25519 && test_host/.build/test_ed25519 || exit 1   # fw 3.02
g++ -std=c++17 -Wall -Wextra -O1 -fsanitize=address,undefined test_host/test_meshcore.cpp src/core/meshcore.cpp src/core/ed25519.cpp src/core/pki.cpp src/core/lora.cpp src/core/sha256.cpp -o test_host/.build/test_meshcore && test_host/.build/test_meshcore || exit 1   # fw 3.02
g++ -std=c++17 -Wall -Wextra -Wno-misleading-indentation -O1 -fsanitize=address,undefined test_host/test_gwproto.cpp src/core/gwproto.cpp -o test_host/.build/test_gwproto && test_host/.build/test_gwproto || exit 1   # fw 2.95
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_blenear.cpp -o test_host/.build/test_blenear && test_host/.build/test_blenear || exit 1   # fw 2.72
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_nfcid.cpp src/core/nfcid.cpp -o test_host/.build/test_nfcid && test_host/.build/test_nfcid || exit 1
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all test_host/test_lorafuzz.cpp src/core/lora.cpp -o test_host/.build/test_lorafuzz && test_host/.build/test_lorafuzz || exit 1   # fw 2.81
g++ -std=c++17 -Wall -Wextra -O1 -fsanitize=address,undefined test_host/test_crumbs.cpp -o test_host/.build/test_crumbs && test_host/.build/test_crumbs || exit 1   # 0.0.7b
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_meshradio.cpp src/core/meshradio.cpp -o test_host/.build/test_meshradio && test_host/.build/test_meshradio || exit 1   # fw 2.81
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_meshui.cpp src/core/meshui.cpp -o test_host/.build/test_meshui && test_host/.build/test_meshui || exit 1
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_pagerkb.cpp src/core/pagerkb.cpp -o test_host/.build/test_pagerkb && test_host/.build/test_pagerkb || exit 1   # fw 2.91
g++ -std=c++17 -Wall -Wextra -O1 test_host/test_screens.cpp src/v4/minitft.cpp src/v4/minitouch.cpp -o test_host/.build/test_screens && test_host/.build/test_screens || exit 1
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all test_host/test_blefuzz.cpp src/core/classify.cpp -o test_host/.build/test_blefuzz && test_host/.build/test_blefuzz || exit 1   # 0.0.29b
