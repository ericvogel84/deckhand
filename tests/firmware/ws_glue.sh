#!/usr/bin/env bash
# T-019f acceptance checks (compile-only: no board yet). ESP32 WebSocket glue around deck_core's ha_session.
# Usage: bash tests/firmware/ws_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }

# Force src/ to recompile so its warnings show up in this build's output.
touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "link file exists"                 '[ -f src/ha_link.c ] && [ -f src/ha_link.h ]'
check "link uses ha_session"             'grep -q "ha_session_on_message" src/ha_link.c && grep -q "ha_session_call" src/ha_link.c'
check "link uses esp_websocket_client"   'grep -q "esp_websocket_client_init" src/ha_link.c && grep -q "esp_websocket_client_send_text" src/ha_link.c'
check "protocol stays in deck_core"      '! grep -qE "subscribe_entities|access_token|auth_required" src/ha_link.c src/main.c'
check "main uses the link"               'grep -q "ha_link_start" src/main.c && grep -q "ha_link_live" src/main.c && grep -q "ha_link_call" src/main.c'
check "HTTP fallback kept"               'grep -q "ha_client_call" src/main.c && grep -q "ha_client_get_state" src/main.c'
check "auth stop outside handler"        'grep -q "ha_link_service" src/main.c && grep -q "esp_websocket_client_stop" src/ha_link.c'
check "token never logged"               '! cat src/ha_link.c src/main.c 2>/dev/null | grep -nE "ESP_LOG[A-Z]*\(.*\",.*token"'
check "no unbounded string calls"        '! grep -nE "\b(strcpy|strcat|sprintf|gets)\(" src/ha_link.c'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests still pass"          'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
