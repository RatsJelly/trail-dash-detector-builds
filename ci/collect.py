#!/usr/bin/env python3
"""Dash Detector CI: merge the per-board results into one web/ folder, laid out like the PC build's
work\\v<ver>-quick\\firmware\\detector\\web\\ (firmware/, manifest/, boards.json), plus elf/ and build-info.json.

  python3 ci/collect.py <folder with one sub-folder per board> <web out> <wanted ids comma list>
"""
import datetime, json, os, re, shutil, sys

parts, web, wanted = sys.argv[1], sys.argv[2], [w for w in sys.argv[3].split(",") if w]
det = os.path.join("firmware", "detector")
cfg = json.load(open(os.path.join(det, "tools", "boards.json"), encoding="utf-8-sig"))
version = re.search(r'FW_VERSION = "([^"]+)"', open(os.path.join(det, "src", "main.cpp"), encoding="utf-8").read()).group(1)
for d in ("firmware", "manifest", "elf", "log"): os.makedirs(os.path.join(web, d), exist_ok=True)
for sub in sorted(os.listdir(parts)):
    for d in ("firmware", "manifest", "elf", "log"):
        src = os.path.join(parts, sub, d)
        if os.path.isdir(src):
            for f in os.listdir(src): shutil.copy(os.path.join(src, f), os.path.join(web, d, f))
built = sorted(f[:-5] for f in os.listdir(os.path.join(web, "manifest")) if f.endswith(".json"))
failed = [w for w in wanted if w not in built]
boards = [dict(id=b["id"], family=b["family"], name=b["name"], model=b["model"], chip=b["chip"], screen=b["screen"],
               status=b["status"], tier=b.get("tier", "beta"),
               available=os.path.exists(os.path.join(web, "firmware", b["id"] + ".bin"))) for b in cfg["boards"]]
json.dump({"version": version, "built": datetime.date.today().isoformat(), "families": cfg["families"], "boards": boards},
          open(os.path.join(web, "boards.json"), "w", encoding="utf-8"), indent=2, ensure_ascii=False)
info = {"version": version, "commit": os.environ.get("GITHUB_SHA", ""), "run": os.environ.get("GITHUB_RUN_ID", ""),
        "built_utc": datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ"), "wanted": wanted, "built": built,
        "failed": failed, "signed": False}
json.dump(info, open(os.path.join(web, "build-info.json"), "w"), indent=2)
print(json.dumps(info, indent=2))
if failed: print("FAILED:", ", ".join(failed))
