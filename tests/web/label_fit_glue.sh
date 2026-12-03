#!/usr/bin/env bash
# T-032 checks: the page shows the label-fit hint, and the width table matches deck_core's fonts.
# Usage: bash tests/web/label_fit_glue.sh   (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."
FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
H=web/settings.html; J=web/settings.js

check "width table matches the fonts"        'bash tools/label_widths/run.sh --check >/dev/null'
check "labelFit exported"                    'grep -qE "^ *labelFit: labelFit,?$" $J'
check "hint element under the label field"   'grep -q "id=\"label-fit\"" $H && grep -q "aria-live=\"polite\"" $H'
check "page calls labelFit on the title"     'grep -q "S.labelFit(S.tileTitle(" $H'
check "hint refreshed while typing"          'grep -A8 "function onLabelInput" $H | grep -q "updateLabelFit()"'
check "hint refreshed on key/entity change"  '[ "$(grep -c "updateLabelFit()" $H)" -ge 4 ]'
check "warning does not block saving"        '! grep -n "labelFit" $J | grep -q validateKey && ! grep -A25 "function validateKey" $J | grep -q labelFit'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
