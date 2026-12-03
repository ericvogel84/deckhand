#!/usr/bin/env bash
# T-022 acceptance checks: GET /api/wifi/scan on the device and the Mac dev server.
# Usage: bash tests/firmware/wifi_scan_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
W=src/web_server.c
D=tools/webdev/webdev.c

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "files exist"                      '[ -f $W ] && [ -f $D ]'
check "device route"                     'grep -qF "\"/api/wifi/scan\"" $W'
check "device scans"                     'grep -q "esp_wifi_scan_start" $W && grep -q "esp_wifi_scan_get_ap_records" $W'
check "device JSON from deck_core"       'grep -q "web_wifi_scan_to_json" $W && ! grep -qE "\\\\\"networks\\\\\"" $W'
check "device scan error 503"            'grep -q "503" $W && grep -q "scan failed" $W'
check "dev server route"                 'grep -qF "\"/api/wifi/scan\"" $D && grep -q "web_wifi_scan_to_json" $D'
check "dev server fake list"             'grep -q "HomeNet" $D && grep -q "CoffeeShop" $D'
check "no unbounded string calls"        '! grep -nE "\b(strcpy|strcat|sprintf|gets)\(" $W lib/deck_core/src/web_api.c'
WEBDEV="$(bash tools/webdev/build.sh 2>&1)"; WRC=$?
check "dev server builds"                '[ "$WRC" = 0 ]'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests pass"                'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
