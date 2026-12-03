#!/usr/bin/env bash
# T-026b acceptance checks: the firmware draws keys with key_view_face + sd_draw_face (new look).
# Usage: bash tests/firmware/look_glue.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
M=src/main.c

touch src/*.c
BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
check "firmware builds"                  '[ "$RC" = 0 ]'
check "no warnings in src/"              '! printf "%s\n" "$BUILD" | grep -E "src/[a-z_]+\.[ch]:[0-9]+:[0-9]+: warning:" -q'
check "main.c exists"                    '[ -f $M ]'
check "uses key_view_face"               'grep -q "key_view_face(" $M && ! grep -q "key_view_look(" $M'
check "uses sd_draw_face"                'grep -q "sd_draw_face(" $M && ! grep -q "sd_draw_key(" $M'
check "look arrays are key_face_look_t"  'grep -q "key_face_look_t" $M && ! grep -q "key_look_t" $M'
check "converts with key_face_from_look" 'grep -q "key_face_from_look(" $M'
check "North Woods theme"                'grep -q "key_theme(KEY_THEME_NORTH_WOODS)" $M'
check "setup keys use faces"             'python3 -c "import sys;s=open(sys.argv[1]).read();b=s[s.index(\"draw_setup_screen(void)\"):];b=b[:b.index(\"\n}\n\")];sys.exit(0 if all(k in b for k in [\"KEY_FACE_EMPTY\",\"KEY_ROLE_LIGHT\",\"KEY_ROLE_NEUTRAL\"]) else 1)" $M'
check "no unbounded string calls"        '! grep -nE "\b(strcpy|strcat|sprintf|gets)\(" $M'
NATIVE="$(pio test -e native 2>&1 | tail -1)"
check "native tests pass"                'printf "%s\n" "$NATIVE" | grep -q "succeeded" && ! printf "%s\n" "$NATIVE" | grep -q "failed"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
