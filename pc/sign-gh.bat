@echo off
rem Trail Dash (Claude, 2026-12-05): sign the newest GitHub-built detector folder (work\*-gh) with this PC's key. Result: sign-gh-result.txt
set R=%~dp0
powershell -NoProfile -ExecutionPolicy Bypass -File "%R%sign-gh.ps1"
