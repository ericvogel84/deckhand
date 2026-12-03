#!/usr/bin/env bash
# T-031b acceptance checks: the firmware follows sun.sun for the Automatic theme.
# Usage: bash tests/firmware/sun_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
M=src/main.c; S=lib/deck_core/include/ha_session.h

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                    '[ "$RC" = 0 ]'
check "no warnings in src/"                '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "files exist"                        '[ -f $M ] && [ -f $S ]'
check "room for sun.sun in the session"    'grep -Eq "define HA_SESSION_MAX_ENTITIES +\(SD_KEY_COUNT \+ 1\)" $S'
check "sun entity named once"              'grep -q "define APP_SUN_ENTITY \"sun.sun\"" $M && [ "$(grep -c "\"sun.sun\"" $M)" = 1 ]'
check "theme picked by the sun rule"       '[ "$(grep -c "deck_theme_for_sun(" $M)" -ge 2 ]'
check "no direct saved-theme lookup"       '! grep -q "key_theme(g_config.theme)" $M'
check "sun only followed for auto"         'grep -q "theme_auto" $M'
check "sun state stored"                   'grep -q "g_sun_state" $M'
check "theme switch logged"                'grep -q "\"theme: %s (sun %s)\"" $M'
check "forced redraw on switch"            'grep -Eq "draw_current_looks\(last, true, true\)" $M'
check "North Woods fallback kept"          'grep -q "KEY_THEME_NORTH_WOODS" $M'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests pass"                  'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
