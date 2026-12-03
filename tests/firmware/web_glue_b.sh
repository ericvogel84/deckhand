#!/usr/bin/env bash
# T-021b acceptance checks: streamed entity list + mDNS (deckhand.local).
# Usage: bash tests/firmware/web_glue_b.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
W=src/web_server.c
H=src/ha_client.c

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "files exist"                      '[ -f $W ] && [ -f $H ] && [ -f src/ha_client.h ]'
check "stream API declared"              'grep -q "ha_client_stream_template" src/ha_client.h && grep -q "ha_stream_cb" src/ha_client.h'
check "streams, not perform"             'grep -q "esp_http_client_open" $H && grep -q "esp_http_client_fetch_headers" $H && grep -q "esp_http_client_read" $H'
check "stream holds the mutex"           'sed -n "/^int ha_client_stream_template/,/^}/p" $H | grep -q "xSemaphoreTake"'
check "template body from deck_core"     'grep -q "web_entity_template_body" $W && ! grep -qE "states\\.|\\{%|\\{\\{" $W $H'
check "entities streamed in chunks"      'grep -q "httpd_resp_send_chunk" $W && grep -q "ha_client_stream_template" $W && grep -q "text/plain" $W'
check "no more 501"                      '! grep -q "not yet" $W'
check "mdns dependency"                  'grep -q "espressif/mdns" src/idf_component.yml && grep -q "mdns" src/CMakeLists.txt'
check "mdns hostname deckhand"           'grep -q "mdns_init" $W && grep -q "mdns_hostname_set(\"deckhand\")" $W && grep -q "mdns_service_add" $W'
check "bodies/secrets never logged"      '! cat $W $H | grep -nE "ESP_LOG[A-Z]*\(.*\",.*(body|buf|data|token|password)"'
check "no unbounded string calls"        '! grep -nE "\b(strcpy|strcat|sprintf|gets)\(" $W $H'
check "page served without NUL"          'grep -q "settings_js_start) - 1" $W && grep -q "settings_html_start) - 1" $W'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests still pass"          'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
