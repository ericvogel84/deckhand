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
check "Other network row"            'grep -q "Other network" "$D"'
check "saved name shown (not listed)" 'grep -q "TestNet" "$D"'
check "url prefilled"                'grep -q "127.0.0.1:$HA_PORT" "$D"'
check "no secrets in page"           '! grep -q -e test-token -e testpass "$D"'
check "reveal buttons"               'grep -q "data-reveal=\"setup-password\"" "$D" && grep -q "data-reveal=\"setup-token\"" "$D"'
check "no external resources"        '! grep -E -i -q "(src|href)=\"(https?:)?//" web/setup.html'
check "no innerHTML with data"       '! grep -n "innerHTML" web/setup.html | grep -v "innerHTML = \x27\x27" | grep -q .'
check "16px inputs"                  'grep -Eq "font-size:\s*16px" web/setup.html'
check "device serves /setup"         'grep -qF "\"/setup\"" src/web_server.c && grep -q "setup.html" src/CMakeLists.txt && grep -q "setup_html_start) - 1" src/web_server.c'
check "dev server serves /setup"     'grep -qF "\"/setup\"" tools/webdev/webdev.c'
echo "$((N-FAILS))/$N passed"
[ "$FAILS" -eq 0 ]
