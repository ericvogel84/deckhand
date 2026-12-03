#!/usr/bin/env bash
# T-023b acceptance checks: setup mode wiring (flag, AP, key texts, hold, /setup redirect).
# Usage: bash tests/firmware/setup_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
M=src/main.c; N=src/net_wifi.c; S=src/settings_store.c; W=src/web_server.c

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "flag API declared"                'grep -q "settings_store_request_setup" src/settings_store.h && grep -q "settings_store_setup_requested" src/settings_store.h'
check "flag stored in NVS"               'grep -q "nvs_set_u8" $S && grep -q "nvs_get_u8" $S && grep -qF "\"setup\"" $S'
check "apply clears the flag"            'python3 -c "import re,sys;s=open(sys.argv[1]).read();b=s[s.index(\"int settings_store_apply\"):];b=b[:b.index(\"\n}\n\")];sys.exit(0 if \"setup\" in b else 1)" $S'
check "setup AP API"                     'grep -q "net_wifi_start_setup" src/net_wifi.h'
check "AP+STA mode, WPA2"                'grep -q "WIFI_MODE_APSTA" $N && grep -q "WIFI_AUTH_WPA2_PSK" $N && grep -q "esp_netif_create_default_wifi_ap" $N'
check "AP never calls connect in setup"  'python3 -c "import sys;s=open(sys.argv[1]).read();b=s[s.index(\"esp_err_t net_wifi_start_setup\"):];b=b[:b.index(\"\n}\n\")];sys.exit(1 if \"esp_wifi_connect\" in b else 0)" $N'
check "boot uses setup_needed"           'grep -q "setup_needed(" $M && grep -q "settings_store_setup_requested()" $M'
check "random password + MAC name"       'grep -q "esp_fill_random" $M && grep -q "setup_password(" $M && grep -q "setup_ssid(" $M && grep -q "ESP_MAC_WIFI_SOFTAP" $M'
check "keys show setup texts"            'grep -q "setup_key_texts(" $M'
check "hold detector used"               'grep -q "setup_hold_init(" $M && grep -q "setup_hold_update(" $M'
check "hold requests + restarts"         'grep -q "settings_store_request_setup(true)" $M && grep -q "settings_store_request_setup(false)" $M && grep -q "esp_restart" $M'
check "password never logged"            '! grep -nE "ESP_LOG[A-Z]\(.*(password|s_setup_pw|setup_pw)" $M $N | grep -v "wifi_password\"" | grep -q .'
check "old SETUP ERROR screen gone"      '! grep -q "SETUP\\\\nERROR" $M'
check "web setup mode + redirect"        'grep -q "web_server_set_setup_mode" src/web_server.h && grep -q "302" $W && grep -qF "/setup" $W && grep -q "Location" $W'
check "web logs AP IP in setup"          'grep -q "WIFI_AP_DEF\|esp_netif_get_handle_from_ifkey(\"WIFI_AP" $W'
check "no unbounded string calls"        '! grep -nE "\b(strcpy|strcat|sprintf|gets)\(" $M $N $S $W'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests pass"                'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
