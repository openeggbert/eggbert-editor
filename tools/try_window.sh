#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# For the hosted CI on macOS: starts the packaged editor in a real window and
# keeps pictures of the screen. Fails when the program ends by itself.
# Usage: tools/try_window.sh <directory with the package> <directory for pictures>
set -eu
mkdir -p "$2"
program="$(find "$1" -path '*MacOS/eggbert-editor' | head -1)"
"$program" new "$2/WORLD001.BLP" --game 2
"$program" "$2/WORLD001.BLP" > "$2/output.txt" 2>&1 &
run=$!
sleep 12
screencapture -x "$2/1-start.png" || true
tail -30 "$2/output.txt"
if ! kill -0 "$run" 2>/dev/null; then
    echo "the program ended by itself" >&2
    exit 1
fi
# Typing for other programs may be forbidden on the machine.
osascript -e 'tell application "System Events" to keystroke "n" using command down' || true
sleep 3
screencapture -x "$2/2-dialog.png" || true
kill "$run"
