# Trail Dash Detector web installer

A static site: `index.html` reads `boards.json` and installs `firmware/<id>.bin` through `manifest/<id>.json` with
[ESP Web Tools](https://esphome.github.io/esp-web-tools/) (Chrome or Edge on a computer; Web Serial needs https).

## Update the firmware files
Run `firmware/detector/tools/build_all.ps1` (Windows) or `tools/build_all.sh`. It rewrites `firmware/`, `manifest/`
and `boards.json` here for every board marked `"build": true` in `tools/boards.json`.

## Publish on GitHub Pages
1. Create a public repository (for example `trail-dash-installer`) and put the contents of this `web` folder at its root.
2. Repository Settings → Pages → Source: deploy from branch `main`, folder `/ (root)`.
3. The installer is at `https://<user>.github.io/trail-dash-installer/`. After each build, commit the changed files.

A board's status (tested / beta / planned) is set by hand in `tools/boards.json`.

## Security note (fw 2.7, Gemini review)

`index.html` loads ESP Web Tools 10.1.1 as an ES module from unpkg, which imports further files. A Subresource
Integrity hash on the first file would not cover those, so before the site is published, copy the package's
`dist/web` folder into `web/ewt/` (from `npm pack esp-web-tools@10.1.1`) and point the script tag at
`./ewt/install-button.js`. Then every file the installer runs is served from this repository.
