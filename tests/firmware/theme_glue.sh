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
check "firmware uses the saved theme"    'grep -q "key_theme(g_config.theme)" $M'
check "North Woods fallback kept"        'grep -q "KEY_THEME_NORTH_WOODS" $M'
check "page size budget (<60 KB)"        '[ $(( $(wc -c < web/settings.html) + $(wc -c < web/settings.js) )) -lt 61440 ]'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests pass"                'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
