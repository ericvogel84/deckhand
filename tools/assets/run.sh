#!/usr/bin/env bash
# T-024: generate the key assets (fonts, icons, themes) as C data in deck_core.
#
#   bash tools/assets/run.sh           # write lib/deck_core/{include/key_tokens.h,src/key_assets_data.c}
#   bash tools/assets/run.sh --check   # generate into a temp dir and verify the committed files match
#
# The sources (pinned in sources.json, never committed) live in
# ~/.cache/deckhand-assets: a private venv with the pinned Pillow, and the
# downloaded fonts/icons. Every download is SHA-256 checked on every run.
set -euo pipefail

DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$DIR/../.." && pwd)"
CACHE="$HOME/.cache/deckhand-assets"
SRC="$CACHE/src"
VENV="$CACHE/venv"
SOURCES="$DIR/sources.json"
HEADER="$ROOT/lib/deck_core/include/key_tokens.h"
DATA="$ROOT/lib/deck_core/src/key_assets_data.c"

usage() {
    echo "usage: bash tools/assets/run.sh [--check]"
}

CHECK=0
for arg in "$@"; do
    case "$arg" in
        --check) CHECK=1 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "run.sh: unknown argument: $arg" >&2; usage >&2; exit 2 ;;
    esac
done

PYTHON="${PYTHON:-python3}"
if ! command -v "$PYTHON" >/dev/null 2>&1; then
    echo "run.sh: $PYTHON not found (needed to create the asset venv)" >&2
    exit 1
fi

sha256_of() {
    "$PYTHON" -c 'import hashlib, sys
with open(sys.argv[1], "rb") as handle:
    print(hashlib.sha256(handle.read()).hexdigest())' "$1"
}

pillow_pin() {
    "$PYTHON" -c 'import json, sys
with open(sys.argv[1], "r", encoding="utf-8") as handle:
    print(json.load(handle)["pillow"])' "$SOURCES"
}

source_table() {
    "$PYTHON" -c 'import json, sys
with open(sys.argv[1], "r", encoding="utf-8") as handle:
    sources = json.load(handle)["sources"]
for name, entry in sources.items():
    print(name, entry["url"], entry["sha256"])' "$SOURCES"
}

mkdir -p "$CACHE" "$SRC"

# --- venv + pinned Pillow ---------------------------------------------------
if [ ! -x "$VENV/bin/python" ]; then
    echo "creating venv $VENV"
    "$PYTHON" -m venv "$VENV"
fi
PILLOW="$(pillow_pin)"
INSTALLED="$("$VENV/bin/python" -c 'import PIL; print(PIL.__version__)' 2>/dev/null || true)"
if [ "$INSTALLED" != "$PILLOW" ]; then
    echo "installing pillow==$PILLOW"
    "$VENV/bin/python" -m pip install --quiet --disable-pip-version-check "pillow==$PILLOW"
fi

# --- sources: download once, verify always ---------------------------------
TABLE="$(source_table)"
if [ -z "$TABLE" ]; then
    echo "run.sh: no sources in $SOURCES" >&2
    exit 1
fi
while read -r NAME URL WANT; do
    [ -n "$NAME" ] || continue
    DEST="$SRC/$NAME"
    if [ ! -f "$DEST" ]; then
        echo "downloading $NAME"
        TMP="$DEST.part"
        if ! curl -fsSL --retry 3 -o "$TMP" "$URL"; then
            rm -f "$TMP"
            echo "run.sh: download failed for $NAME ($URL)" >&2
            exit 1
        fi
        mv "$TMP" "$DEST"
    fi
    GOT="$(sha256_of "$DEST")"
    if [ "$GOT" != "$WANT" ]; then
        rm -f "$DEST"
        echo "run.sh: SHA-256 mismatch for $NAME (want $WANT, got $GOT); deleted it" >&2
        exit 1
    fi
done <<< "$TABLE"

# --- generate ---------------------------------------------------------------
WORK="$(mktemp -d "${TMPDIR:-/tmp}/deckhand-assets.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

if [ "$CHECK" = 1 ]; then
    OUT_HEADER="$WORK/key_tokens.h"
    OUT_DATA="$WORK/key_assets_data.c"
else
    OUT_HEADER="$HEADER"
    OUT_DATA="$DATA"
fi

"$VENV/bin/python" "$DIR/gen_assets.py" \
    --repo-root "$ROOT" \
    --src-dir "$SRC" \
    --out-header "$OUT_HEADER" \
    --out-source "$OUT_DATA"

if [ "$CHECK" = 1 ]; then
    STALE=0
    compare() {
        COMMITTED="$1"
        GENERATED="$2"
        NAME="$3"
        if [ ! -f "$COMMITTED" ]; then
            echo "run.sh: missing $NAME (run: bash tools/assets/run.sh)" >&2
            return 1
        fi
        if ! cmp -s "$COMMITTED" "$GENERATED"; then
            echo "run.sh: $NAME is out of date (run: bash tools/assets/run.sh)" >&2
            return 1
        fi
        return 0
    }
    compare "$HEADER" "$WORK/key_tokens.h" "lib/deck_core/include/key_tokens.h" || STALE=1
    compare "$DATA" "$WORK/key_assets_data.c" "lib/deck_core/src/key_assets_data.c" || STALE=1
    if [ "$STALE" != 0 ]; then
        exit 1
    fi
    echo "assets up to date"
fi
