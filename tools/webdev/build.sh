#!/usr/bin/env bash
# Build the Mac settings dev server (serves web/ + the same JSON API the ESP32 will serve; real HA via libcurl).
# Output goes to ~/.cache because the repo volume can't execute binaries.
# Usage: bash tools/webdev/build.sh && ~/.cache/deckhand-webdev/webdev [--port N] [config]
#        (config defaults to ~/.config/deckhand/deckhand.conf; open http://127.0.0.1:8080/)
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="$HOME/.cache/deckhand-webdev"
mkdir -p "$OUT"
cc -std=c99 -Wall -Wextra -O1 \
  -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE \
  -DDECKHAND_WEB_DIR="\"$(pwd)/web\"" \
  -I lib/deck_core/include \
  tools/webdev/webdev.c lib/deck_core/src/*.c \
  -lcurl -lm \
  -o "$OUT/webdev"
echo "built $OUT/webdev"
