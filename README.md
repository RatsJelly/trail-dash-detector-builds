# Dash Detector firmware builds (private)

GitHub compiles the Dash Detector firmware here, unsigned. Signing stays on the owner's PC.

- `firmware/detector/` - the firmware source exactly as the Trail Dash (APP) chat releases it (the contents of
  `trail-dash-detector-v<version>.zip`). Only APP changes it.
- `ci/build_board.py` - builds one board the same way as `firmware/detector/tools/build_all.sh`, but unsigned,
  with `otakey.h` from the public key in `tools/ota_pubkey.txt`, and keeps the ELF/map.
- `ci/collect.py` - merges the boards into one `web/` folder (same layout as the PC build) + `build-info.json`.
- `.github/workflows/build.yml` - runs on every push to `firmware/detector/` (Heltec V4 + T-Embed) or by hand
  (`boards`: ids or `all`). Each board builds in its own runner at the same time. Pinned to the PC's versions:
  esp32 core 3.3.12, NimBLE-Arduino 2.5.2, LovyanGFX 1.3.0. Result: branch `out/v<version>` (the web folder,
  one force-pushed commit) and the artifact `detector-web-<version>` (30 days).
- `pc/sign-gh.ps1` / `.bat` - copied to the PC's TrailDashNightly folder. Signs `ota.sig` / `ota.vsig` with the
  Windows key `TrailDashOtaSigning` and checks it matches the pinned public key.

Never put the private OTA signing key in this repo, its secrets, or its workflow.
