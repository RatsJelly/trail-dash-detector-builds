#!/bin/sh
# fw 2.11 (Trail Dash project chat): makes the Arduino IDE sketch zip from src/, the same layout as the earlier
# TrailDashDetector-arduino-vX.Y.zip files (fw 2.12 alone used DashDetector; fw 2.13 is back to TrailDashDetector):
# every file from src/, src/core/ and src/v4/ in one TrailDashDetector folder,
# main.cpp as detector_main.cpp, "core/" and "v4/" dropped from #include lines, plus tools/arduino/ (.ino, build_opt.h).
# Usage: tools/make_arduino.sh <version> <output folder>
set -e
cd "$(dirname "$0")/.."
V=$1; OUT=$(cd "$2" && pwd); T=$(mktemp -d); S=$T/TrailDashDetector
mkdir -p $S
cp src/*.h $S/; cp src/core/* src/v4/* $S/; cp src/main.cpp $S/detector_main.cpp; cp tools/arduino/* $S/
for f in $S/*.cpp $S/*.h; do sed -i -E 's@#include "(core|v4)/@#include "@' "$f"; done
rm -f "$OUT/TrailDashDetector-arduino-v$V.zip"
(cd $T && zip -q -X -r "$OUT/TrailDashDetector-arduino-v$V.zip" TrailDashDetector)
rm -rf $T
echo "$OUT/TrailDashDetector-arduino-v$V.zip"
