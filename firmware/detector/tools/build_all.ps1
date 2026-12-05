# Dash Detector: build every board for the web flasher (Windows, PowerShell).
#
#   powershell -ExecutionPolicy Bypass -File firmware\detector\tools\build_all.ps1            # every board with "build": true
#   powershell -ExecutionPolicy Bypass -File firmware\detector\tools\build_all.ps1 -Board cyd28_ili9341
#
# Uses the arduino-cli that comes with Arduino IDE 2 (or one on PATH). Installs the esp32 core and the libraries if
# they're missing, assembles an Arduino sketch from src\, compiles each board with its -DTD_BOARD_<flag>, and writes
# firmware\detector\web\firmware\<id>.bin (one merged image, flashed at 0), web\manifest\<id>.json and web\boards.json.
# Then publish the web\ folder (GitHub Pages). Close the Arduino IDE's copy of the sketch first if it's open.
param([string]$Board = "")
$ErrorActionPreference = "Stop"

$Det = Split-Path -Parent $PSScriptRoot
$Web = Join-Path $Det "web"
$Cfg = Get-Content (Join-Path $PSScriptRoot "boards.json") -Raw -Encoding UTF8 | ConvertFrom-Json

# --- arduino-cli ---
$Cli = (Get-Command arduino-cli -ErrorAction SilentlyContinue).Source
if (-not $Cli) {
    $cands = @("$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe",
               "$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe")
    $Cli = $cands | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Cli) { throw "arduino-cli not found. Install Arduino IDE 2 or arduino-cli." }
Write-Host "arduino-cli: $Cli"

# --- core and libraries (only if missing) ---
$cores = & $Cli core list
if (-not ($cores -match "esp32:esp32")) {
    & $Cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json 2>$null
    & $Cli core update-index; & $Cli core install esp32:esp32
}
$libs = & $Cli lib list
foreach ($l in @("LovyanGFX", "NimBLE-Arduino")) { if (-not ($libs -match [regex]::Escape($l))) { & $Cli lib install $l } }

# --- the sketch: src\ flattened (core\ includes rewritten), main.cpp as detector_main.cpp ---
$Version = ([regex]::Match((Get-Content (Join-Path $Det "src\main.cpp") -Raw -Encoding UTF8), 'FW_VERSION = "([^"]+)"')).Groups[1].Value
# fw 2.59: every run gets its own temporary folder (sketch and per-board output), so an app build in Android Studio
# and a PC/nightly build running at the same time can't delete each other's files (they used to share
# %TEMP%\TrailDashDetector and %TEMP%\tdd-build). Old run folders are cleared once they're a day old.
Get-ChildItem $env:TEMP -Directory -Filter "tdd-run-*" -ErrorAction SilentlyContinue |
    Where-Object { $_.LastWriteTime -lt (Get-Date).AddDays(-1) } | ForEach-Object { Remove-Item $_.FullName -Recurse -Force -ErrorAction SilentlyContinue }
$Run = Join-Path $env:TEMP ("tdd-run-" + (Get-Date -Format "yyyyMMdd-HHmmss") + "-" + [guid]::NewGuid().ToString("N").Substring(0, 6))
$Sketch = Join-Path $Run "TrailDashDetector"   # the folder name must match the .ino
New-Item -ItemType Directory $Sketch | Out-Null
$files = Get-ChildItem (Join-Path $Det "src") -Recurse -Include *.h, *.cpp
foreach ($f in $files) {
    $name = if ($f.Name -eq "main.cpp") { "detector_main.cpp" } else { $f.Name }
    $text = (Get-Content $f.FullName -Raw -Encoding UTF8) -replace '#include "(core|v4)/', '#include "'
    Set-Content -Path (Join-Path $Sketch $name) -Value $text -NoNewline -Encoding UTF8
}
Set-Content (Join-Path $Sketch "TrailDashDetector.ino") "// Dash Detector: the code is in detector_main.cpp (built by tools/build_all.ps1)." -Encoding UTF8
@"
-DCONFIG_BT_NIMBLE_MAX_CONNECTIONS=2
-DCONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED
-DCONFIG_BT_NIMBLE_ROLE_PERIPHERAL_ENABLED=1
-DCONFIG_BT_NIMBLE_ROLE_OBSERVER_ENABLED=1
-DCONFIG_BT_NIMBLE_ROLE_BROADCASTER_ENABLED=1
-Wno-deprecated-declarations
"@ | Set-Content (Join-Path $Sketch "build_opt.h") -Encoding ASCII

# --- fw 2.20: the Bluetooth update signing key (owner: boards only take firmware signed here) ---
# An ECDSA P-256 key kept by Windows for this user, made once and never exportable: the private key can't be copied
# off this PC, not even by this script. Its public key goes into every build (otakey.h); each Bluetooth image gets a
# signature in its manifest. If this key is ever lost (new PC, Windows reinstall), install each board once by cable
# with a build from the new key; after that Bluetooth updates work again.
Add-Type -AssemblyName System.Core
$KeyName = "TrailDashOtaSigning"
if ([System.Security.Cryptography.CngKey]::Exists($KeyName)) {
    $SignKey = [System.Security.Cryptography.CngKey]::Open($KeyName)
} else {
    $kp = New-Object System.Security.Cryptography.CngKeyCreationParameters
    $kp.ExportPolicy = [System.Security.Cryptography.CngExportPolicies]::None
    $kp.KeyUsage = [System.Security.Cryptography.CngKeyUsages]::Signing
    $SignKey = [System.Security.Cryptography.CngKey]::Create([System.Security.Cryptography.CngAlgorithm]::ECDsaP256, $KeyName, $kp)
    Write-Host "Made the Bluetooth update signing key ($KeyName). Boards built before this need one cable install." -ForegroundColor Yellow
}
$Signer = New-Object System.Security.Cryptography.ECDsaCng($SignKey)
$blob = $SignKey.Export([System.Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)   # magic, length, X, Y
$PubHex = "04" + (($blob[8..71] | ForEach-Object { $_.ToString("x2") }) -join "")
"#define TD_OTA_PUBKEY `"$PubHex`"" | Set-Content (Join-Path $Sketch "otakey.h") -Encoding ASCII
Write-Host "Signing key: $($PubHex.Substring(0, 18))..."
# fw 2.26 (owner: "block older firmware"): also a signature over SHA-256(image sha256 || "TDDv" || version), which
# fw 2.26+ detectors require (they refuse anything older than what they run); "sig" stays for fw 2.20-2.25 detectors
function Sign-Versioned([string]$path, [string]$ver) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $h = $sha.ComputeHash([System.IO.File]::ReadAllBytes($path))
    $d = $sha.ComputeHash([byte[]]($h + [System.Text.Encoding]::ASCII.GetBytes("TDDv" + $ver)))
    ($Signer.SignHash($d) | ForEach-Object { $_.ToString("x2") }) -join ""
}
function Sign-Image([string]$path) {
    $h = [System.Security.Cryptography.SHA256]::Create().ComputeHash([System.IO.File]::ReadAllBytes($path))
    ($Signer.SignHash($h) | ForEach-Object { $_.ToString("x2") }) -join ""          # r||s, 64 bytes
}

New-Item -ItemType Directory (Join-Path $Web "firmware"), (Join-Path $Web "manifest") -Force | Out-Null
$chipFamily = @{ "ESP32" = "ESP32"; "ESP32-S3" = "ESP32-S3"; "ESP32-C3" = "ESP32-C3"; "ESP32-C5" = "ESP32-C5" }
$failed = @()
foreach ($b in $Cfg.boards) {
    if (-not $b.build) { continue }
    if ($Board -and (($Board -split ",") -notcontains $b.id)) { continue }   # fw 2.52: -Board a,b builds several
    Write-Host "`n=== $($b.id): $($b.name) ==="
    $out = Join-Path $Run "build\$($b.id)"   # fw 2.59: inside this run's own folder
    & $Cli compile --fqbn $b.fqbn --build-property "compiler.cpp.extra_flags=-DTD_BOARD_$($b.flag)=1" --output-dir $out $Sketch
    if ($LASTEXITCODE -ne 0) { $failed += $b.id; continue }
    $merged = Get-ChildItem $out -Filter *.merged.bin | Select-Object -First 1
    if (-not $merged) { $failed += "$($b.id) (no merged image)"; continue }
    Copy-Item $merged.FullName (Join-Path $Web "firmware\$($b.id).bin") -Force
    # fw 2.20 (Trail Dash updates the detector from the phone): the app-only image for Bluetooth updates, and SHA-256s
    # the app checks before flashing (merged image over a cable, app image over Bluetooth)
    $app = Get-ChildItem $out -Filter *.ino.bin | Select-Object -First 1
    $ota = $null
    if ($app) {
        Copy-Item $app.FullName (Join-Path $Web "firmware\$($b.id).ota.bin") -Force
        $ota = [ordered]@{ path = "../firmware/$($b.id).ota.bin"; size = $app.Length; sha256 = (Get-FileHash $app.FullName -Algorithm SHA256).Hash.ToLower()
                                sig = (Sign-Image $app.FullName); vsig = (Sign-Versioned $app.FullName $Version) }
    }
    $mf = Get-Item (Join-Path $Web "firmware\$($b.id).bin")
    $manifest = [ordered]@{
        name = "Dash Detector ($($b.name))"; version = $Version; new_install_prompt_erase = $true
        builds = @([ordered]@{ chipFamily = $chipFamily[$b.chip]; parts = @(@{ path = "../firmware/$($b.id).bin"; offset = 0 }) })
        board = $b.id; chip = $b.chip; flash = $(if ($b.fqbn -match "FlashSize=(\d+)M") { [int]$Matches[1] } else { 4 }) * 1048576; size = $mf.Length; sha256 = (Get-FileHash $mf.FullName -Algorithm SHA256).Hash.ToLower(); ota = $ota
    }
    $manifest | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $Web "manifest\$($b.id).json") -Encoding UTF8
    Write-Host "OK: web\firmware\$($b.id).bin"
}

# web\boards.json: every board, with whether a firmware file exists
$list = foreach ($b in $Cfg.boards) {
    [ordered]@{ id = $b.id; family = $b.family; name = $b.name; model = $b.model; chip = $b.chip; screen = $b.screen
                status = $b.status; tier = $(if ($b.tier) { $b.tier } else { "beta" })   # fw 2.57: Supported / Basic / Beta
                available = (Test-Path (Join-Path $Web "firmware\$($b.id).bin")) }
}
[ordered]@{ version = $Version; built = (Get-Date -Format "yyyy-MM-dd"); families = $Cfg.families; boards = @($list) } |
    ConvertTo-Json -Depth 6 | Set-Content (Join-Path $Web "boards.json") -Encoding UTF8

Remove-Item $Run -Recurse -Force -ErrorAction SilentlyContinue   # fw 2.59: this run's temporary files
if ($failed.Count) { Write-Host "`nFAILED: $($failed -join ', ')" -ForegroundColor Red; exit 1 }
Write-Host "`nDone: fw $Version. Publish the web folder: $Web" -ForegroundColor Green
