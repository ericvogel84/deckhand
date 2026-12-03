#!/usr/bin/env bash
# T-036 checks: the key grid wires drag and drop, the right-click / long-press menu and the question dialog.
# Usage: bash tests/web/key_moves_glue.sh   (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."
FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
H=web/settings.html; J=web/settings.js

exported() { for f in "$@"; do grep -qE "^ *$f: $f,?$" $J || return 1; done; }
check "helpers exported"              'exported isEmptyKey moveKey swapKeys copyKeyForClipboard pasteKey clearKey dropQuestion pasteQuestion'
check "tiles are draggable"           'grep -q "draggable" $H && grep -q "dragstart" $H && grep -q "\"drop\"\|'"'"'drop'"'"'" $H && grep -q "dragover" $H'
check "drop uses the shared helpers"  'grep -q "S.dropQuestion(" $H && grep -q "S.moveKey(" $H && grep -q "S.swapKeys(" $H'
check "right-click menu"              'grep -q "contextmenu" $H && grep -q "id=\"key-menu\"" $H'
check "menu items"                    'grep -q ">Copy<" $H && grep -q ">Paste<" $H && grep -q ">Clear<" $H'
check "long press on touch"           'grep -q "touchstart" $H && grep -qE "LONG_PRESS_MS *= *[0-9]+" $H'
check "paste asks first"              'grep -q "S.pasteQuestion(" $H && grep -q "S.pasteKey(" $H'
check "question dialog with choices"  'grep -q "<dialog id=\"key-question\"" $H && grep -q ">Replace<" $H && grep -q ">Swap<" $H && grep -q ">Cancel<" $H'
check "question text via textContent" '! grep -n "innerHTML" $H | grep -qi "question"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
