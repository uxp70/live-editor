@echo off
rem Double-click launcher for the Live Editor relay (Windows).
rem Keeps the terminal open, checks for Node.js first, and points at the
rem download page instead of failing with a cryptic error.
setlocal
title Live Editor relay
cd /d "%~dp0"

where node >nul 2>nul
if errorlevel 1 goto nonode

echo.
node "live-editor-relay.js"
echo.
echo   The relay has stopped, so the room is closed.
echo   Press any key to close this window.
pause >nul
goto :eof

:nonode
echo.
echo   Node.js is not installed on this PC.
echo.
echo   1. A browser is opening the Node.js download page.
echo   2. Install the LTS version - click Next until it is done.
echo   3. Double-click "Start Relay" again.
echo.
start "" "https://nodejs.org/en/download"
echo   Press any key to close this window.
pause >nul
goto :eof
