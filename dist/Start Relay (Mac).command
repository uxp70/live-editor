#!/bin/sh
# Double-click launcher for the Live Editor relay (macOS).
# If macOS refuses to run it, right-click -> Open, or run:
#   sh start-relay-mac.command
cd "$(dirname "$0")" || exit 1

if ! command -v node >/dev/null 2>&1; then
    echo ""
    echo "  Node.js is not installed on this Mac."
    echo ""
    echo "  1. A browser is opening the Node.js download page."
    echo "  2. Install the LTS version."
    echo "  3. Double-click this file again."
    echo ""
    open "https://nodejs.org/en/download" 2>/dev/null
    printf "  Press Return to close this window."
    read -r _unused
    exit 1
fi

node "live-editor-relay.js"

echo ""
echo "  The relay has stopped, so the room is closed."
printf "  Press Return to close this window."
read -r _unused
