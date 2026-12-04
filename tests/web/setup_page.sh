#!/usr/bin/env bash
# T-022b acceptance check: load the setup page in headless Chrome against the dev server + fake HA, inspect the DOM.
# Usage: bash tests/web/setup_page.sh
set -uo pipefail
cd "$(dirname "$0")/../.."
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
if ! bash tools/webdev/build.sh >/dev/null; then echo "FAIL build"; exit 1; fi
BIN="$HOME/.cache/deckhand-webdev/webdev"
TMP="$HOME/.cache/deckhand-webdev/setuptest"
rm -rf "$TMP"; mkdir -p "$TMP"
HA_PORT=18125; PORT=18082
cat > "$TMP/test.conf" <<CONF
ha_url = http://127.0.0.1:$HA_PORT
ha_token = test-token
wifi_ssid = TestNet
wifi_password = testpass
key1 = sensor sensor.solar_power SOLAR
key2 = sensor sensor.evil
key6 = light light.porch
key12 = media_play_pause media_player.kitchen
CONF
python3 tests/webdev/fake_ha.py "$HA_PORT" & HA_PID=$!
"$BIN" --port "$PORT" "$TMP/test.conf" > "$TMP/server.log" 2>&1 & SRV_PID=$!
trap 'kill $HA_PID $SRV_PID 2>/dev/null; wait 2>/dev/null' EXIT
for _ in $(seq 50); do curl -s -o /dev/null "http://127.0.0.1:$PORT/" && break; sleep 0.1; done

"$CHROME" --headless=new --disable-gpu --no-first-run --user-data-dir="$TMP/chrome" \
  --virtual-time-budget=8000 --dump-dom "http://127.0.0.1:$PORT/setup" > "$TMP/dom.html" 2>/dev/null

FAILS=0; N=0
check() { N=$((N+1)); if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
D="$TMP/dom.html"
check "setup page loaded"            '[ -s "$D" ] && grep -q "id=\"setup-save\"" "$D"'
check "networks listed"              'grep -q "HomeNet" "$D" && grep -q "CoffeeShop" "$D" && grep -q "Neighbors 5G" "$D"'
check "strongest first"              'python3 -c "import sys;d=open(sys.argv[1]).read();a=d.find(\"HomeNet\");b=d.find(\"CoffeeShop\");c=d.find(\"Neighbors 5G\");sys.exit(0 if -1<a<b<c else 1)" "$D"'
check "HomeNet listed once"          '[ "$(grep -o ">HomeNet<" "$D" | wc -l | tr -d " ")" = 1 ]'
check "manual entry link"            'grep -q "Not listed? Type the name" "$D"'   # T-058 (was "Other network")
check "saved name shown (not listed)" 'grep -q "TestNet" "$D"'
check "url prefilled"                'grep -q "127.0.0.1:$HA_PORT" "$D"'
check "no secrets in page"           '! grep -q -e test-token -e testpass "$D"'
check "reveal buttons"               'grep -q "data-reveal=\"setup-password\"" "$D" && grep -q "data-reveal=\"setup-token\"" "$D"'
check "no external resources"        '! grep -E -i -q "(src|href)=\"(https?:)?//" web/setup.html'
check "no innerHTML with data"       '! grep -n "innerHTML" web/setup.html | grep -v "innerHTML = \x27\x27" | grep -q .'
check "16px inputs"                  'grep -Eq "font-size:\s*16px" web/setup.html'
check "device serves /setup"         'grep -qF "\"/setup\"" src/web_server.c && grep -q "setup.html" src/CMakeLists.txt && grep -q "setup_html_start) - 1" src/web_server.c'
check "dev server serves /setup"     'grep -qF "\"/setup\"" tools/webdev/webdev.c'
# T-058: the designer's three-step setup page (docs/design/SETTINGS-PAGE.md section 6)
inside() {  # inside ID NEEDLE
  python3 - "$D" "$1" "$2" <<'PY'
import sys, html.parser
class P(html.parser.HTMLParser):
    def __init__(s, i): super().__init__(); s.i=i; s.depth=0; s.buf=[]
    def handle_starttag(s, t, a):
        if s.depth: s.depth += 1; s.buf.append(s.get_starttag_text())
        elif dict(a).get('id') == s.i: s.depth = 1
    def handle_startendtag(s, t, a):
        if s.depth: s.buf.append(s.get_starttag_text())
    def handle_endtag(s, t):
        if s.depth: s.depth -= 1
    def handle_data(s, d):
        if s.depth: s.buf.append(d)
p = P(sys.argv[2]); p.feed(open(sys.argv[1]).read()); sys.exit(0 if sys.argv[3] in ''.join(p.buf) else 1)
PY
}
hidden() { grep -q "id=\"$1\"[^>]*hidden\|hidden[^>]*id=\"$1\"" "$D"; }
check "greeting"                     'grep -q "Let.s get your deck online" "$D"'
check "deck drawing, 15 keys"        'inside setup-deck "deck-key" && [ "$(grep -o "class=\"deck-key[^\"]*\"" "$D" | wc -l | tr -d " ")" = 15 ]'
check "step bar"                     'inside setup-steps "Wi-Fi" && inside setup-steps "Home Assistant" && inside setup-steps "Done" && [ "$(grep -o "aria-current=\"step\"" "$D" | wc -l | tr -d " ")" = 1 ]'
check "step 1 shown, 2 and 3 hidden" '! hidden step-wifi && hidden step-ha && hidden setup-done'
check "Scan again"                   'inside setup-rescan "Scan again"'
check "Pick your home Wi-Fi"         'inside step-wifi "Pick your home Wi-Fi"'
check "token help, 4 steps"          'grep -q "<details[^>]*id=\"token-help\"" "$D" && [ "$(python3 -c "import sys;d=open(sys.argv[1]).read();i=d.find(\"id=\\\"token-help\\\"\");print(d[i:d.find(\"</details>\",i)].count(\"<li\"))" "$D")" = 4 ]'
check "back to Wi-Fi"                'inside step-ha "Back to Wi-Fi"'
check "done: address + copy"         'inside setup-done "deckhand.local" && inside setup-done "id=\"copy-address\""'
check "44 px buttons"                'grep -Eq "min-height:\s*44px" web/setup.html'

echo "$((N-FAILS))/$N passed"
[ "$FAILS" -eq 0 ]
