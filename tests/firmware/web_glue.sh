#!/usr/bin/env bash
# T-021 acceptance checks: ESP32 web server (settings page + JSON API), same routes as tools/webdev.
# Usage: bash tests/firmware/web_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
W=src/web_server.c

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "server files exist"               '[ -f $W ] && [ -f src/web_server.h ]'
check "server in the build"              'grep -q "\"web_server.c\"" src/CMakeLists.txt && grep -q "esp_http_server" src/CMakeLists.txt'
check "page files embedded"              'grep -q "EMBED_TXTFILES" src/CMakeLists.txt && grep -q "settings.html" src/CMakeLists.txt && grep -q "settings.js" src/CMakeLists.txt'
check "uses esp_http_server"             'grep -q "httpd_start" $W && grep -q "httpd_register_uri_handler" $W'
for route in '"/"' '"/settings.js"' '"/api/config"' '"/api/press"' '"/api/state"' '"/api/entities"'; do
  check "route $route"                   "grep -qF '$route' $W"
done
check "JSON from deck_core"              'grep -q "web_config_to_json" $W && grep -q "web_config_from_json" $W && grep -q "web_press_from_json" $W && grep -q "web_press_action" $W && grep -q "web_state_to_json" $W'
check "save goes through the store"      'grep -q "settings_store_apply" $W'
check "no hand-written settings JSON"    '! grep -qE "\\\\\"(ha_url|ha_token|wifi_ssid|wifi_password|keys|entity_id|kind)\\\\\"" $W'
check "body read in a loop"              'grep -q "httpd_req_recv" $W'
check "too-large body refused"           'grep -q "413" $W'
check "unknown route / wrong method"     'grep -q "405" $W && grep -q "method not allowed" $W'
check "entities not yet"                 'grep -q "501" $W'
check "ha_client has a mutex"            'grep -qE "xSemaphoreCreateMutex|xSemaphoreCreateRecursiveMutex" src/ha_client.c && grep -q "xSemaphoreTake" src/ha_client.c && grep -q "xSemaphoreGive" src/ha_client.c'
check "main starts the server"           'grep -q "web_server_start" src/main.c'
check "bodies/secrets never logged"      '! grep -nE "ESP_LOG[A-Z]*\(.*\",.*(body|buf|token|password)" $W'
check "no unbounded string calls"        '! grep -nE "\b(strcpy|strcat|sprintf|gets)\(" $W'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests still pass"          'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
