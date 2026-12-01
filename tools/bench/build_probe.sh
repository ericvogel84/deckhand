#!/usr/bin/env bash
# Build ws_probe: the bench WebSocket client as a small command-line tool (no Stream Deck needed).
# Output goes to ~/.cache because the repo volume can't execute binaries.
# Usage: bash tools/bench/build_probe.sh && ~/.cache/deckhand-bench/ws_probe [config] [--seconds N] [--call d.s entity] [--ping]
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="$HOME/.cache/deckhand-bench"
mkdir -p "$OUT"
cc -std=c99 -D_DEFAULT_SOURCE -Wall -Wextra -O1 \
  -I lib/deck_core/include -I tools/bench \
  tools/bench/ws_probe.c tools/bench/ws_link.c tools/bench/ws_client.c lib/deck_core/src/*.c \
  -lm -o "$OUT/ws_probe"
echo "built $OUT/ws_probe"
