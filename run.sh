#!/usr/bin/env bash
# Launch telemetry server in a NEW Terminal window, then start ground station here.
#
# Usage:
#   ./run.sh               — normal flight at 5x speedup
#   ./run.sh --fault       — inject fault during ascent → triggers ABORT
#   ./run.sh --realtime    — 1x (real-time) speed
#   ./run.sh --speedup 10  — custom multiplier

set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVER="$SCRIPT_DIR/build/telemetry_server"
GS="$SCRIPT_DIR/src/python/ground_station.py"

if [[ ! -x "$SERVER" ]]; then
    echo "Binary not found. Build first:"
    echo "  cmake -S . -B build && cmake --build build --parallel"
    exit 1
fi

# Build the arg string to forward to the server
ARGS="$*"

echo "Opening telemetry server in a new Terminal window..."
osascript - "$SERVER" "$SCRIPT_DIR" "$ARGS" << 'APPLESCRIPT'
on run argv
    set serverBin  to item 1 of argv
    set scriptDir  to item 2 of argv
    set extraArgs  to item 3 of argv
    tell application "Terminal"
        do script "cd " & quoted form of scriptDir & " && " & quoted form of serverBin & " " & extraArgs
        activate
    end tell
end run
APPLESCRIPT

echo "Waiting for server to start..."
# Retry connecting up to 12 times (1s each)
for i in $(seq 1 12); do
    if python3 -c "import socket; s=socket.create_connection(('127.0.0.1',9000),1); s.close()" 2>/dev/null; then
        echo "Server ready."
        break
    fi
    echo "  waiting... ($i/12)"
    sleep 1
done

echo "Starting ground station..."
python3 "$GS" "$@"
