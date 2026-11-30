#!/usr/bin/env bash
# Build the Mac bench tool (talks to a real Stream Deck over USB via hidapi).
# Output goes to ~/.cache because the repo volume can't execute binaries.
# Usage: bash tools/bench/build.sh && ~/.cache/deckhand-bench/bench [seconds]
set -euo pipefail
cd "$(dirname "$0")/../.."
HIDAPI="$(brew --prefix hidapi)"
OUT="$HOME/.cache/deckhand-bench"
mkdir -p "$OUT"
cc -std=c99 -Wall -Wextra -O1 \
  -I lib/deck_core/include -I "$HIDAPI/include/hidapi" \
  tools/bench/bench.c lib/deck_core/src/*.c \
  -L "$HIDAPI/lib" -lhidapi -lm \
  -Wl,-rpath,"$HIDAPI/lib" \
  -o "$OUT/bench"
echo "built $OUT/bench"
