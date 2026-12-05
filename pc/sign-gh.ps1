# Trail Dash (Claude, 2026-12-05): sign the Bluetooth images of a GitHub-built detector web folder on THIS PC.
# GitHub compiles unsigned (it never has the private key). This fills ota.sig and ota.vsig in each manifest with the
# Windows key "TrailDashOtaSigning", exactly as tools\build_all.ps1 does. The key is opened, never exported.
#   powershell -ExecutionPolicy Bypass -File sign-gh.ps1                 # newest work\*-gh folder
#   powershell -ExecutionPolicy Bypass -File sign-gh.ps1 -Web <web dir>
param([string]$Web = "")
$ErrorActionPreference = "Stop"
$Root = $PSScriptRoot
$Result = Join-Path $Root "sign-gh-result.txt"
"started $(Get-Date -Format s)" | Set-Content $Result
try {
    if (-not $Web) {
        $d = Get-ChildItem (Join-Path $Root "work") -Directory -Filter "*-gh*" | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if (-not $d) { throw "no work\*-gh folder" }
        $Web = Join-Path $d.FullName "firmware\detector\web"
    }
    if (-not (Test-Path (Join-Path $Web "manifest"))) { throw "not a web folder: $Web" }
    "web: $Web" | Add-Content $Result

    Add-Type -AssemblyName System.Core
    $KeyName = "TrailDashOtaSigning"
    if (-not [System.Security.Cryptography.CngKey]::Exists($KeyName)) { throw "signing key $KeyName not found on this PC (nothing signed)" }
    $Key = [System.Security.Cryptography.CngKey]::Open($KeyName)
    $Signer = New-Object System.Security.Cryptography.ECDsaCng($Key)
    $blob = $Key.Export([System.Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    $PubHex = "04" + (($blob[8..71] | ForEach-Object { $_.ToString("x2") }) -join "")
    $Pinned = "04f98df8f9077cfad9bed1afd236721e2fb3633489047d9173fd05496017c1eba343e2efda3bc187c109bd66b22eb18e8a81db40eb6700b347130462c35ea4a5fa"
    if ($PubHex -ne $Pinned) { throw "this PC's key is not the pinned Dash Detector key (nothing signed)" }

    $sha = [System.Security.Cryptography.SHA256]::Create()
    $n = 0
    foreach ($m in Get-ChildItem (Join-Path $Web "manifest") -Filter *.json) {
        $j = Get-Content $m.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
        if (-not $j.ota) { continue }
        $img = Join-Path $Web ("firmware\" + $j.board + ".ota.bin")
        if (-not (Test-Path $img)) { throw "$($j.board): $img missing" }
        $bytes = [System.IO.File]::ReadAllBytes($img)
        $h = $sha.ComputeHash($bytes)
        $hex = ($h | ForEach-Object { $_.ToString("x2") }) -join ""
        if ($hex -ne $j.ota.sha256 -or $bytes.Length -ne $j.ota.size) { throw "$($j.board): image does not match its manifest (nothing signed for it)" }
        $j.ota.sig = ($Signer.SignHash($h) | ForEach-Object { $_.ToString("x2") }) -join ""
        $d2 = $sha.ComputeHash([byte[]]($h + [System.Text.Encoding]::ASCII.GetBytes("TDDv" + $j.version)))
        $j.ota.vsig = ($Signer.SignHash($d2) | ForEach-Object { $_.ToString("x2") }) -join ""
        $j | ConvertTo-Json -Depth 6 | Set-Content $m.FullName -Encoding UTF8
        "signed $($j.board) $($j.version)" | Add-Content $Result
        $n++
    }
    $info = Join-Path $Web "build-info.json"
    if (Test-Path $info) { $i = Get-Content $info -Raw | ConvertFrom-Json; $i.signed = $true; $i | ConvertTo-Json -Depth 4 | Set-Content $info -Encoding UTF8 }
    "OK $n signed $(Get-Date -Format s)" | Add-Content $Result
} catch {
    "FAIL $($_.Exception.Message)" | Add-Content $Result
    exit 1
}
