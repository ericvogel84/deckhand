#!/usr/bin/env bash
# T-032: refresh (or --check) the label-widths block in web/settings.js from deck_core's font data.
#
#   bash tools/label_widths/run.sh            # rewrite the block between the BEGIN/END markers
#   bash tools/label_widths/run.sh --check    # exit 1 if the block is missing or stale
#   bash tools/label_widths/run.sh --measure "BACK DOOR" ...   # widths at every size (for tests)
#
# Rerun after bash tools/assets/run.sh changes the label fonts.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$DIR/../.." && pwd)"
JS="$ROOT/web/settings.js"
BIN="$HOME/.cache/deckhand-label-widths/label_widths"
mkdir -p "$(dirname "$BIN")"
cc -std=c99 -Wall -Wextra -Werror -O1 -I "$ROOT/lib/deck_core/include" \
   "$DIR/label_widths.c" "$ROOT/lib/deck_core/src/key_assets.c" "$ROOT/lib/deck_core/src/key_assets_data.c" \
   -o "$BIN"

if [ "${1:-}" = "--measure" ]; then
    shift
    "$BIN" "$@"
    exit 0
fi

BLOCK="$("$BIN")"
if ! grep -q "BEGIN label widths" "$JS" || ! grep -q "END label widths" "$JS"; then
    echo "run.sh: no BEGIN/END label widths markers in web/settings.js" >&2
    exit 1
fi
CURRENT="$(awk '/BEGIN label widths/{on=1} on{print} /END label widths/{on=0}' "$JS")"
if [ "${1:-}" = "--check" ]; then
    if [ "$CURRENT" != "$BLOCK" ]; then
        echo "run.sh: the label widths in web/settings.js are stale (run: bash tools/label_widths/run.sh)" >&2
        exit 1
    fi
    echo "label widths up to date"
    exit 0
fi
TMP="$(mktemp "${TMPDIR:-/tmp}/settings.js.XXXXXX")"
BLOCKFILE="$(mktemp "${TMPDIR:-/tmp}/block.XXXXXX")"
printf "%s\n" "$BLOCK" > "$BLOCKFILE"
awk -v blockfile="$BLOCKFILE" '
    /BEGIN label widths/ { while ((getline line < blockfile) > 0) print line; skip=1; next }
    /END label widths/   { skip=0; next }
    !skip { print }' "$JS" > "$TMP"
cat "$TMP" > "$JS"
rm -f "$TMP" "$BLOCKFILE"
echo "label widths written to web/settings.js"
