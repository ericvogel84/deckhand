#!/usr/bin/env bash
# T-020 acceptance checks: settings saved in NVS (ESP32 glue around deck_core's settings_plan).
# Usage: bash tests/firmware/settings_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "store files exist"                '[ -f src/settings_store.c ] && [ -f src/settings_store.h ]'
check "store in the build"               'grep -q "\"settings_store.c\"" src/CMakeLists.txt'
check "store API declared"               'grep -q "settings_store_init" src/settings_store.h && grep -q "settings_store_load" src/settings_store.h && grep -q "settings_store_save" src/settings_store.h && grep -q "settings_store_apply" src/settings_store.h'
check "NVS namespace and keys"           'grep -q "\"deckhand\"" src/settings_store.c && grep -q "\"conf\"" src/settings_store.c && grep -q "\"seed\"" src/settings_store.c'
check "store commits"                    'grep -q "nvs_commit" src/settings_store.c'
check "apply restarts via timer"         'grep -q "esp_restart" src/settings_store.c && grep -q "esp_timer_create\|esp_timer_start_once" src/settings_store.c'
check "main uses the plan"               'grep -q "settings_plan(" src/main.c && grep -q "settings_text_hash" src/main.c && grep -q "settings_store_load" src/main.c'
check "source line logged"               'grep -q "settings: saved" src/main.c && grep -q "settings: built-in" src/main.c && grep -q "settings: none usable" src/main.c'
check "plan logic stays in deck_core"    '! grep -qE "FNV|0x811C9DC5|16777619" src/*.c'
check "settings text never logged"       '! cat src/settings_store.c src/main.c | grep -nE "ESP_LOG[A-Z]*\(.*\",.*(conf_text|saved_text|\btext\b|token|password)"'
check "no unbounded string calls"        '! grep -nE "\b(strcpy|strcat|sprintf|gets)\(" src/settings_store.c'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests still pass"          'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
