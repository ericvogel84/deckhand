#!/bin/bash
# Owner-only: build the firmware with YOUR settings file baked in, flash the board, and show its log.
#   bash tools/flash.sh [settings_file]        (default: ~/.config/deckhand/deckhand.conf)
# Uses its own build folder (~/.cache/pio-build/deckhand-owner) so the real token never lands in the
# developer's build folder. Quit the log monitor with Ctrl+C.
set -euo pipefail
cd "$(dirname "$0")/.."

CONF="${1:-$HOME/.config/deckhand/deckhand.conf}"
if [ ! -f "$CONF" ]; then
    echo "settings file not found: $CONF" >&2
    exit 1
fi
if ! grep -q '^[[:space:]]*wifi_ssid[[:space:]]*=' "$CONF"; then
    echo "warning: $CONF has no wifi_ssid line; the board will not get on Wi-Fi" >&2
fi

export PLATFORMIO_BUILD_DIR="$HOME/.cache/pio-build/deckhand-owner"
export DECKHAND_CONF="$CONF"
# Force CMake to re-read the settings file (PlatformIO caches the configuration).
rm -rf "$PLATFORMIO_BUILD_DIR/esp32s3/.cmake/api/v1/reply"

pio run -e esp32s3 -t upload
pio device monitor -e esp32s3
