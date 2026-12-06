#!/bin/sh
# Double-click launcher for the Live Editor relay (macOS).
# Starts the relay in the background and opens the relay panel in your browser;
# stop it from the panel. Nothing is typed here.
#
# If macOS refuses to run it, right-click -> Open, or run:
#   sh start-relay-mac.command
cd "$(dirname "$0")" || exit 1

PORT_NUMBER=3004
HEALTH="http://127.0.0.1:$PORT_NUMBER/api/health"
PANEL="http://127.0.0.1:$PORT_NUMBER/"

if ! command -v node >/dev/null 2>&1; then
    echo ""
    echo "  Node.js is not installed on this Mac."
    echo ""
    echo "  A download page just opened. Install the LTS version, then"
    echo "  double-click this file again. Only the host needs Node.js."
    echo ""
    open "https://nodejs.org/en/download" 2>/dev/null
    printf "  Press Return to close this window."
    read -r _unused
    exit 1
fi

# Already running? Just bring its panel back.
if curl -fsS --max-time 1 "$HEALTH" >/dev/null 2>&1; then
    open "$PANEL" 2>/dev/null
    exit 0
fi

nohup node "live-editor-relay.js" > "live-editor-relay.log" 2>&1 &

attempt=0
while [ "$attempt" -lt 40 ]; do
    sleep 0.25
    if curl -fsS --max-time 1 "$HEALTH" >/dev/null 2>&1; then
        echo ""
        echo "  Relay running. The panel is open in your browser."
        echo "  You can close this window; use Stop the relay in the panel."
        echo ""
        exit 0
    fi
    attempt=$((attempt + 1))
done

echo ""
echo "  The relay did not start. Details:"
echo ""
tail -n 20 "live-editor-relay.log" 2>/dev/null | sed 's/^/    /'
echo ""
printf "  Press Return to close this window."
read -r _unused
exit 1
