#!/usr/bin/env bash
# T-027 acceptance checks: theme select on the page, firmware uses the saved theme.
# Usage: bash tests/firmware/theme_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
H=web/settings.html; M=src/main.c

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "files exist"                      '[ -f $H ] && [ -f $M ]'
check "theme select on the page"         'grep -q "<select id=\"theme\"" $H && grep -q "value=\"north-woods\"" $H && grep -q "value=\"riso-paper\"" $H'
check "theme read into the form"         'grep -q "theme:" $H'
# T-031: Automatic choice, Riso Paper first (the default), no North Woods fallback when the saved theme is missing.
check "automatic theme on the page"      'grep -q "<option value=\"auto\"" $H'
check "riso-paper is the first option"   '[ "$(grep -o "<option value=\"[a-z-]*\"" $H | grep -E "north-woods|riso-paper|auto" | head -1)" = "<option value=\"riso-paper\"" ]'
check "page defaults to riso-paper"      '! grep -q ": .north-woods.;" $H'
check "firmware uses the saved theme"    'grep -q "deck_theme_for_sun(&g_config" $M'   # T-031b: via the sun rule
check "North Woods fallback kept"        'grep -q "KEY_THEME_NORTH_WOODS" $M'
check "page size budget (<96 KB; served from flash, no RAM copy)"        '[ $(( $(wc -c < web/settings.html) + $(wc -c < web/settings.js) )) -lt 98304 ]'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests pass"                'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
