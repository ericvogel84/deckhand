#!/usr/bin/env bash
# T-025: render the design's example layout (15 keys) for both themes to PNG.
#
#   bash tools/preview/run.sh
#
# Builds tools/preview/preview.c against the hardware-free deck_core sources and
# writes ~/.cache/deckhand-preview/{north-woods,riso-paper}.png (468 x 288).
# The PPM -> PNG step uses the T-024 asset venv, which has the pinned Pillow:
#   bash tools/assets/run.sh   (once, if the venv is missing)
set -euo pipefail

DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$DIR/../.." && pwd)"
OUT="$HOME/.cache/deckhand-preview"
PYTHON="$HOME/.cache/deckhand-assets/venv/bin/python"
SOURCES=(
    "$ROOT/lib/deck_core/src/key_face.c"
    "$ROOT/lib/deck_core/src/key_image.c"
    "$ROOT/lib/deck_core/src/key_assets.c"
    "$ROOT/lib/deck_core/src/key_assets_data.c"
)

mkdir -p "$OUT"

if ! command -v cc >/dev/null 2>&1; then
    echo "run.sh: cc not found (a host C compiler is needed)" >&2
    exit 1
fi

echo "building $OUT/preview"
cc -std=c99 -Wall -Wextra -O1 \
    -I "$ROOT/lib/deck_core/include" \
    "$ROOT/tools/preview/preview.c" "${SOURCES[@]}" \
    -o "$OUT/preview"

if [ ! -x "$PYTHON" ]; then
    echo "run.sh: $PYTHON not found; run 'bash tools/assets/run.sh' once to create it" >&2
    exit 1
fi
if ! "$PYTHON" -c 'import PIL.Image' >/dev/null 2>&1; then
    echo "run.sh: Pillow is missing from $PYTHON; run 'bash tools/assets/run.sh' to repair it" >&2
    exit 1
fi

for THEME in north-woods riso-paper; do
    PPM="$OUT/$THEME.ppm"
    PNG="$OUT/$THEME.png"
    "$OUT/preview" "$THEME" "$PPM"
    "$PYTHON" - "$PPM" "$PNG" <<'PY'
import sys
from PIL import Image

with Image.open(sys.argv[1]) as image:
    image.save(sys.argv[2], format="PNG")
PY
    rm -f "$PPM"
    echo "wrote $PNG"
done
