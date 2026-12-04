#!/usr/bin/env bash
# T-015 acceptance check: load the real page in headless Chrome against the dev server + fake HA, inspect the DOM.
# Usage: bash tests/web/page.sh
set -uo pipefail
cd "$(dirname "$0")/../.."
CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
if ! bash tools/webdev/build.sh >/dev/null; then echo "FAIL build"; exit 1; fi
BIN="$HOME/.cache/deckhand-webdev/webdev"
TMP="$HOME/.cache/deckhand-webdev/pagetest"
rm -rf "$TMP"; mkdir -p "$TMP"
HA_PORT=18124; PORT=18081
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
  --virtual-time-budget=8000 --dump-dom "http://127.0.0.1:$PORT/" > "$TMP/dom.html" 2>/dev/null

FAILS=0; N=0
check() { N=$((N+1)); if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
tile() {  # inner text-ish of the element with data-key="$1"
  python3 - "$TMP/dom.html" "$1" <<'PY'
import sys, html.parser
class P(html.parser.HTMLParser):
    def __init__(s, k): super().__init__(); s.k=k; s.depth=0; s.out=[]
    def handle_starttag(s, t, a):
        if s.depth: s.depth += 1
        elif dict(a).get('data-key') == s.k: s.depth = 1
    def handle_endtag(s, t):
        if s.depth: s.depth -= 1
    def handle_data(s, d):
        if s.depth: s.out.append(d)
p = P(sys.argv[2]); p.feed(open(sys.argv[1]).read()); print(' '.join(' '.join(p.out).split()))
PY
}
check "page loaded"              '[ -s "$TMP/dom.html" ]'
check "15 key tiles"             '[ "$(grep -o "data-key=\"[0-9]*\"" "$TMP/dom.html" | sort -u | wc -l | tr -d " ")" = 15 ]'
check "tile 1 shows SOLAR"       '[[ "$(tile 1)" == *SOLAR* ]]'
check "tile 6 friendly name"     '[[ "$(tile 6)" == *"Porch Light"* ]]'
check "tile 6 default title"     '[[ "$(tile 6)" == *PORCH* ]]'
check "tile 12 play title"       '[[ "$(tile 12)" == *PLAY* ]]'
check "html name shown as text"  '[[ "$(tile 2)" == *"<img src=x id=pwned>Evil"* ]]'
check "html name not injected"   '! grep -q "id=\"pwned\"" "$TMP/dom.html"'
check "url filled in"            'grep -q "127.0.0.1:$HA_PORT" "$TMP/dom.html"'
check "no secrets in page"       '! grep -q -e test-token -e testpass "$TMP/dom.html"'
check "no external resources"    '! grep -E -i -q "(src|href)=\"(https?:)?//" web/settings.html'
check "size budget (<128 KB, ADR-014; served from flash, no RAM copy)" '[ $(( $(wc -c < web/settings.html) + $(wc -c < web/settings.js) )) -lt 131072 ]'
check "no innerHTML with data"   '! grep -n "innerHTML" web/settings.html web/settings.js | grep -v "innerHTML = \x27\x27" | grep -q .'
check "reveal token button"      'grep -q "data-reveal=\"ha-token\"" "$TMP/dom.html"'
check "reveal wifi pw button"    'grep -q "data-reveal=\"wifi-password\"" "$TMP/dom.html"'
check "discard button"           'grep -q "id=\"discard\"" "$TMP/dom.html"'
check "try press button"         'grep -q "id=\"try-press\"" "$TMP/dom.html"'
# T-051: each tile shows the device's drawing of the key (the text stays for screen readers and as a fallback)
check "tile 6 preview image"     'python3 -c "
import re,sys; d=open(sys.argv[1]).read(); m=re.search(r\"data-key=.6.(.*?)</button>\", d, re.S); sys.exit(0 if m and \"/api/preview.jpg?kind=light&amp;entity_id=light.porch&amp;theme=\" in m.group(1) else 1)" "$TMP/dom.html"'
check "empty tile preview"       'python3 -c "
import re,sys; d=open(sys.argv[1]).read(); m=re.search(r\"data-key=.3.(.*?)</button>\", d, re.S); sys.exit(0 if m and \"/api/preview.jpg?kind=none&amp;theme=\" in m.group(1) else 1)" "$TMP/dom.html"'
check "previews loaded"          'grep -q "GET /api/preview.jpg -> 200" "$TMP/server.log"'
check "tile 6 text kept"         '[[ "$(tile 6)" == *PORCH* ]]'

# T-055: the redesign (docs/design/SETTINGS-PAGE.md): themed page, deck bezel, look switch, connection rows, save bar
pos() { python3 -c "import sys; d=open(sys.argv[1]).read(); print(d.find(sys.argv[2]))" "$TMP/dom.html" "$1"; }
inside() {  # inside ID NEEDLE: NEEDLE appears within the element with id=ID
  python3 - "$TMP/dom.html" "$1" "$2" <<'PY'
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
check "page wears the theme"     'grep -q "<html[^>]*data-theme=\"riso-paper\"" "$TMP/dom.html"'
check "keys in a deck bezel"     'inside deck "data-key=\"1\"" && inside deck "data-key=\"15\""'
check "look switch radiogroup"   'grep -q "role=\"radiogroup\"" "$TMP/dom.html" && [ "$(grep -o "name=\"theme\"" "$TMP/dom.html" | wc -l | tr -d " ")" = 3 ]'
check "no theme select left"     '! grep -q "<select[^>]*id=\"theme\"" "$TMP/dom.html"'
check "connection rows collapse" '[ "$(grep -o "aria-expanded=\"false\"" "$TMP/dom.html" | wc -l | tr -d " ")" -ge 2 ]'
check "save bar hidden at rest"  'grep -q "id=\"save-bar\"[^>]*hidden\|hidden[^>]*id=\"save-bar\"" "$TMP/dom.html" && inside save-bar "id=\"save\"" && inside save-bar "id=\"discard\""'
check "keys, editor, connections" '[ "$(pos "id=\"grid\"")" -lt "$(pos "id=\"editor-heading\"")" ] && [ "$(pos "id=\"editor-heading\"")" -lt "$(pos "id=\"ha-url\"")" ]'
check "system fonts only"        '! grep -qiE "@font-face|[^a-z]url\\(" web/settings.html'

# T-056: the key editor (SETTINGS-PAGE.md section 4); key 1 (sensor.solar_power, SOLAR) is selected at load
check "editor preview header"    'grep -q "id=\"editor-preview\"[^>]*src=\"/api/preview.jpg?kind=sensor&amp;entity_id=sensor.solar_power\|src=\"/api/preview.jpg?kind=sensor&amp;entity_id=sensor.solar_power[^\"]*\"[^>]*id=\"editor-preview\"" "$TMP/dom.html"'
check "entity checked by itself" 'inside entity-check "Found · Solar Power is 1534 W"'
check "no Test button"           '! grep -q "id=\"test\"" "$TMP/dom.html"'
check "Press it now"             'inside try-press "Press it now" && grep -q "id=\"press-note\"" "$TMP/dom.html"'
check "label fit badge"          'inside label-badge "Fits"'
check "entity count in the list" 'inside suggestions "id=\"entities-status\""'

# T-057b: status chips, offline banner, connection lines (dev server: HA live, Wi-Fi rssi -55), saving modal, drag pill
check "deck chip"                'inside chip-deck "Deck online"'
check "home assistant chip"      'inside chip-ha "Home Assistant connected"'
check "offline banner hidden"    'grep -q "id=\"ha-banner\"[^>]*hidden\|hidden[^>]*id=\"ha-banner\"" "$TMP/dom.html"'
check "wifi line with signal"    'inside wifi-summary "TestNet · good signal"'
check "ha line connected"        'inside ha-summary "Connected · 127.0.0.1:$HA_PORT"'
check "saving modal at rest"     'grep -q "id=\"save-modal\"[^>]*hidden\|hidden[^>]*id=\"save-modal\"" "$TMP/dom.html" && inside save-modal "Saving your deck"'
check "drag pill at rest"        'grep -q "id=\"drag-pill\"[^>]*hidden\|hidden[^>]*id=\"drag-pill\"" "$TMP/dom.html"'

echo "$((N-FAILS))/$N passed"
[ "$FAILS" -eq 0 ]
