@echo off
rem Double-click launcher for the Live Editor relay (Windows).
rem Starts the relay with no terminal window and opens the relay panel in your
rem browser. Start and stop it from that panel - nothing is typed here.
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0relay-launcher.ps1"
exit /b 0
