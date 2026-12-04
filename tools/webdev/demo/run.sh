#!/usr/bin/env bash
# Run the settings page on the Mac against a made-up home (no real Home Assistant, no device needed).
# Usage: bash tools/webdev/demo/run.sh   then open http://127.0.0.1:18301/  (Ctrl-C stops it)
# The made-up Wi-Fi networks on /setup come from the dev server. Saving writes only to a copy of demo.conf.
set -euo pipefail
cd "$(dirname "$0")/../../.."
bash tools/webdev/build.sh >/dev/null
TMP="$HOME/.cache/deckhand-webdev/demo"
mkdir -p "$TMP"
cp tools/webdev/demo/demo.conf "$TMP/demo.conf"
chmod 600 "$TMP/demo.conf"
python3 tools/webdev/demo/demo_ha.py 18300 tests/webdev/fake_ha.py &
HA_PID=$!
trap 'kill $HA_PID 2>/dev/null' EXIT
echo "open http://127.0.0.1:18301/"
"$HOME/.cache/deckhand-webdev/webdev" --port 18301 "$TMP/demo.conf"
