#!/bin/sh
# Launcher for the Live Editor relay (Linux).
# Starts the relay in the background and opens the relay panel in your browser;
# stop it from the panel.
#
#   sh start-relay-linux.sh
cd "$(dirname "$0")" || exit 1

PORT_NUMBER=3004
HEALTH="http://127.0.0.1:$PORT_NUMBER/api/health"
PANEL="http://127.0.0.1:$PORT_NUMBER/"

if ! command -v node >/dev/null 2>&1; then
    echo ""
    echo "  Node.js is not installed. Install the LTS version from:"
    echo "    https://nodejs.org/en/download"
    echo ""
    echo "  Then run this file again. Only the host needs Node.js."
    echo ""
    exit 1
fi

if curl -fsS --max-time 1 "$HEALTH" >/dev/null 2>&1; then
    xdg-open "$PANEL" >/dev/null 2>&1 &
    exit 0
fi

nohup node "live-editor-relay.js" > "live-editor-relay.log" 2>&1 &

attempt=0
while [ "$attempt" -lt 40 ]; do
    sleep 0.25
    if curl -fsS --max-time 1 "$HEALTH" >/dev/null 2>&1; then
        echo ""
        echo "  Relay running: $PANEL"
        echo "  Stop it from the panel (Stop the relay)."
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
exit 1
