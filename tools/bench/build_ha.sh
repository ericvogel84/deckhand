#!/usr/bin/env bash
# Build the Mac Home Assistant bench (real Stream Deck via hidapi + real HA via libcurl).
# Output goes to ~/.cache because the repo volume can't execute binaries.
# Usage: bash tools/bench/build_ha.sh && ~/.cache/deckhand-bench/ha_bench [config]
#        (config defaults to ~/.config/deckhand/deckhand.conf)
set -euo pipefail
cd "$(dirname "$0")/../.."
HIDAPI="$(brew --prefix hidapi)"
OUT="$HOME/.cache/deckhand-bench"
mkdir -p "$OUT"
cc -std=c99 -Wall -Wextra -O1 \
  -I lib/deck_core/include -I "$HIDAPI/include/hidapi" \
  tools/bench/ha_bench.c lib/deck_core/src/*.c \
  -L "$HIDAPI/lib" -lhidapi -lcurl -lm \
  -Wl,-rpath,"$HIDAPI/lib" \
  -o "$OUT/ha_bench"
echo "built $OUT/ha_bench"
