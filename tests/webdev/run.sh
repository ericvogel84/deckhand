#!/usr/bin/env bash
# T-014 acceptance tests: Mac settings dev server against a fake Home Assistant (made-up entities).
# Usage: bash tests/webdev/run.sh      (prints PASS/FAIL per check; exit code 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

if ! bash tools/webdev/build.sh >/dev/null; then echo "FAIL build"; exit 1; fi
BIN="$HOME/.cache/deckhand-webdev/webdev"
TMP="$HOME/.cache/deckhand-webdev/test"
rm -rf "$TMP"; mkdir -p "$TMP"
HA_PORT=18123; PORT=18080; URL="http://127.0.0.1:$PORT"
CONF="$TMP/test.conf"
cat > "$CONF" <<CONF
ha_url = http://127.0.0.1:$HA_PORT
ha_token = test-token
wifi_ssid = TestNet
wifi_password = testpass
key1 = sensor sensor.solar_power SOLAR
key6 = light light.porch
CONF
chmod 600 "$CONF"

python3 tests/webdev/fake_ha.py "$HA_PORT" "$TMP/calls.log" & HA_PID=$!
"$BIN" --port "$PORT" "$CONF" > "$TMP/server.log" 2>&1 & SRV_PID=$!
trap 'kill $HA_PID $SRV_PID 2>/dev/null; wait 2>/dev/null' EXIT

for _ in $(seq 50); do curl -s -o /dev/null "$URL/" && break; sleep 0.1; done

FAILS=0; N=0
check() { N=$((N+1)); if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
# req METHOD PATH [BODY] -> sets CODE, BODY, CTYPE; appends body to all_bodies for the secret check
req() {
    local data=()
    [ $# -ge 3 ] && data=(--data-binary "$3" -H "Content-Type: application/json")
    CODE=$(curl -s -X "$1" ${data[@]+"${data[@]}"} -o "$TMP/body" -D "$TMP/headers" -w '%{http_code}' "$URL$2")
    BODY=$(cat "$TMP/body")
    CTYPE=$(grep -i '^content-type:' "$TMP/headers" | tr -d '\r' | cut -d' ' -f2-)
    cat "$TMP/body" >> "$TMP/all_bodies"
}
keys_json() {  # keys_json N 'ITEM' -> 15-item list, slot N = ITEM, others none
    python3 -c 'import sys; n=int(sys.argv[1]); print("[" + ",".join(sys.argv[2] if i==n else "{\"kind\":\"none\"}" for i in range(1,16)) + "]")' "$1" "$2"
}

req GET /
check "page served"            '[ "$CODE" = 200 ] && [[ "$CTYPE" == text/html* ]] && [[ "$BODY" == *deckhand* ]]'
req GET /nope
check "unknown path 404"       '[ "$CODE" = 404 ]'

req GET /api/config
check "config 200 json"        '[ "$CODE" = 200 ] && [[ "$CTYPE" == application/json* ]]'
check "config fields"          'python3 -c "import json,sys; d=json.load(open(sys.argv[1])); assert d[\"ha_url\"]==\"http://127.0.0.1:$HA_PORT\" and d[\"ha_token_set\"] is True and d[\"wifi_ssid\"]==\"TestNet\" and len(d[\"keys\"])==15 and d[\"keys\"][5][\"entity_id\"]==\"light.porch\"" "$TMP/body"'

req GET /api/entities
check "entities streamed"      '[ "$CODE" = 200 ] && [[ "$CTYPE" == text/plain* ]] && grep -q "$(printf "^light.porch\tPorch Light$")" "$TMP/body"'

req GET "/api/state?entity=light.porch"
check "state light"            '[ "$CODE" = 200 ] && [ "$BODY" = "{\"state\":\"on\",\"unit\":\"\"}" ]'
req GET "/api/state?entity=sensor.solar_power"
check "state sensor unit"      '[ "$CODE" = 200 ] && [[ "$BODY" == *"\"unit\":\"W\""* ]]'
req GET "/api/state?entity=light.nope"
check "state missing -> 404"   '[ "$CODE" = 404 ] && [[ "$BODY" == *"not found"* ]]'   # T-056 (was 502 "HTTP 404")
req GET "/api/state?entity=Bad%20Id"
check "state bad id -> 400"    '[ "$CODE" = 400 ] && [[ "$BODY" == *"bad entity id"* ]]'
req GET "/api/state"
check "state no param -> 400"  '[ "$CODE" = 400 ]'

cp "$CONF" "$TMP/before"
req POST /api/config "{\"keys\":$(keys_json 3 '{"kind":"light","entity_id":"switch.porch"}')}"
check "invalid save 400"       '[ "$CODE" = 400 ] && [[ "$BODY" == *"key 3: '"'"'switch.porch'"'"' is not a light entity"* ]]'
check "invalid save no write"  'cmp -s "$CONF" "$TMP/before"'
req POST /api/config 'not json'
check "bad json 400"           '[ "$CODE" = 400 ] && [[ "$BODY" == *"bad JSON"* ]]'
req POST /api/config "{\"wifi_ssid\":\"$(head -c 20000 /dev/zero | tr '\0' a)\"}"
check "huge body 413"          '[ "$CODE" = 413 ]'
check "huge body no write"     'cmp -s "$CONF" "$TMP/before"'

req POST /api/config "{\"wifi_ssid\":\"NewNet\",\"keys\":$(keys_json 3 '{"kind":"lock","entity_id":"lock.front_door","label":"FRONT"}')}"
check "valid save 200"         '[ "$CODE" = 200 ] && [ "$BODY" = "{\"ok\":true}" ]'
check "file updated"           'grep -qx "wifi_ssid = NewNet" "$CONF" && grep -qx "key3 = lock lock.front_door FRONT" "$CONF" && ! grep -q "^key6" "$CONF"'
check "secrets kept in file"   'grep -qx "ha_token = test-token" "$CONF" && grep -qx "wifi_password = testpass" "$CONF"'
check "file parses (format)"   'head -1 "$CONF" | grep -qx "# deckhand settings"'
check "file mode 600"          '[ "$(stat -f %Lp "$CONF")" = 600 ]'
check "backup of old file"     'cmp -s "$CONF.bak" "$TMP/before" && [ "$(stat -f %Lp "$CONF.bak")" = 600 ]'
req GET /api/config
check "config reflects save"   '[[ "$BODY" == *"\"wifi_ssid\":\"NewNet\""* ]]'

req POST /api/config '{"ha_token":"wrong-token"}'
check "token change saved"     '[ "$CODE" = 200 ] && grep -qx "ha_token = wrong-token" "$CONF"'
req GET "/api/state?entity=light.porch"
check "new token used (401)"   '[ "$CODE" = 502 ] && [[ "$BODY" == *"HTTP 401"* ]]'
req POST /api/config '{"ha_token":"test-token"}'
req GET "/api/state?entity=light.porch"
check "token restored works"   '[ "$CODE" = 200 ]'

# ---- T-016: Try press ----
: > "$TMP/calls.log"
req POST /api/press '{"kind":"light","entity_id":"light.porch"}'
check "press light 200"        '[ "$CODE" = 200 ] && [[ "$BODY" == *"\"ok\":true"* ]] && [[ "$BODY" == *"light.toggle"* ]]'
check "press light called HA"  'grep -qx "light.toggle light.porch" "$TMP/calls.log"'
req POST /api/press '{"kind":"media_vol_up","entity_id":"media_player.kitchen"}'
check "press media called HA"  '[ "$CODE" = 200 ] && grep -qx "media_player.volume_up media_player.kitchen" "$TMP/calls.log"'
req POST /api/press '{"kind":"lock","entity_id":"lock.back_door"}'
check "press unlocked -> lock" '[ "$CODE" = 200 ] && grep -qx "lock.lock lock.back_door" "$TMP/calls.log"'
req POST /api/press '{"kind":"lock","entity_id":"lock.front_door"}'
check "locked asks confirm"    '[ "$CODE" = 200 ] && [[ "$BODY" == *"\"confirm\":\"unlock\""* ]] && ! grep -q "lock.unlock" "$TMP/calls.log"'
req POST /api/press '{"kind":"lock","entity_id":"lock.front_door","confirm":true}'
check "confirmed unlock"       '[ "$CODE" = 200 ] && grep -qx "lock.unlock lock.front_door" "$TMP/calls.log"'
# T-039b: covers
req POST /api/press '{"kind":"cover","entity_id":"cover.garage_door"}'
check "closed garage asks"     '[ "$CODE" = 200 ] && [[ "$BODY" == *"\"confirm\":\"open\""* ]] && [[ "$BODY" == *"\"state\":\"closed\""* ]] && ! grep -q "open_cover" "$TMP/calls.log"'
req POST /api/press '{"kind":"cover","entity_id":"cover.garage_door","confirm":true}'
check "confirmed garage opens" '[ "$CODE" = 200 ] && grep -qx "cover.open_cover cover.garage_door" "$TMP/calls.log"'
req POST /api/press '{"kind":"cover","entity_id":"cover.blind"}'
check "open blind closes"      '[ "$CODE" = 200 ] && grep -qx "cover.close_cover cover.blind" "$TMP/calls.log"'
req POST /api/press '{"kind":"lock","entity_id":"lock.shed","confirm":true}'
check "jammed lock 409"        '[ "$CODE" = 409 ] && [[ "$BODY" == *jammed* ]] && ! grep -q "lock.shed" "$TMP/calls.log"'
req POST /api/press '{"kind":"lock","entity_id":"lock.missing"}'
check "lock state fail 502"    '[ "$CODE" = 502 ] && [[ "$BODY" == *"HTTP 404"* ]]'
req POST /api/press '{"kind":"light","entity_id":"light.missing"}'
check "HA rejects call 502"    '[ "$CODE" = 502 ] && [[ "$BODY" == *"HTTP 400"* ]]'
req POST /api/press '{"kind":"sensor","entity_id":"sensor.solar_power"}'
check "sensor press 400"       '[ "$CODE" = 400 ] && [[ "$BODY" == *"nothing to press"* ]]'
req POST /api/press '{"kind":"light","entity_id":"switch.x"}'
check "bad press 400"          '[ "$CODE" = 400 ] && [[ "$BODY" == *"is not a light entity"* ]]'
req GET /api/press
check "press GET 405"          '[ "$CODE" = 405 ]'
check "press never saves"      'grep -qx "ha_token = test-token" "$CONF"'

# T-050: key previews, drawn like the deck, as JPEG
jpeg_ok() { [ "$(head -c 2 "$TMP/body" | xxd -p)" = "ffd8" ]; }
req GET '/api/preview.jpg?kind=light&entity_id=light.porch&label=Porch%20Light&theme=north-woods'
check "preview is a JPEG"      '[ "$CODE" = 200 ] && [[ "$CTYPE" == image/jpeg* ]] && jpeg_ok && grep -qi "^cache-control: no-store" "$TMP/headers"'
cp "$TMP/body" "$TMP/porch_nw.jpg"
req GET '/api/preview.jpg?kind=light&entity_id=light.porch&label=Porch%20Light&theme=riso-paper'
check "preview follows theme"  '[ "$CODE" = 200 ] && jpeg_ok && ! cmp -s "$TMP/body" "$TMP/porch_nw.jpg"'
req GET '/api/preview.jpg?kind=light&entity_id=light.porch&theme=riso-paper'
check "busy key preview fits"  '[ "$CODE" = 200 ] && jpeg_ok'
req GET '/api/preview.jpg?kind=none'
check "empty key preview"      '[ "$CODE" = 200 ] && jpeg_ok'
req GET '/api/preview.jpg?kind=light&entity_id=light.missing&theme=auto'
check "unknown entity still draws" '[ "$CODE" = 200 ] && jpeg_ok'
req GET '/api/preview.jpg?kind=toaster&entity_id=light.porch'
check "bad preview 400"        '[ "$CODE" = 400 ]'
req POST '/api/preview.jpg' '{}'
check "preview POST 405"       '[ "$CODE" = 405 ]'

# T-056: a missing entity is a 404 (not "Home Assistant unreachable"), so the page can say "Not found"
req GET '/api/state?entity=light.missing'
check "missing entity 404"     '[ "$CODE" = 404 ] && [[ "$BODY" == *"not found"* ]]'

# T-057a: deck status for the page (chips, offline banner, saving modal)
req GET /api/status
check "status json"            '[ "$CODE" = 200 ] && [[ "$CTYPE" == application/json* ]] && [[ "$BODY" == *"\"ha\":\"connected\""* ]] && [[ "$BODY" == *"\"ssid\":\"NewNet\""* ]] && [[ "$BODY" == *"\"boot\":"* ]]'
BOOT1=$(python3 -c "import json,sys; print(json.load(open(sys.argv[1]))['boot'])" "$TMP/body" 2>/dev/null)
req POST /api/status '{}'
check "status POST 405"        '[ "$CODE" = 405 ]'
req POST /api/config "{\"wifi_ssid\":\"NewNet\",\"keys\":$(keys_json 3 '{"kind":"lock","entity_id":"lock.front_door","label":"FRONT"}')}"
check "status: save ok"        '[ "$CODE" = 200 ]'
req GET /api/status
BOOT2=$(python3 -c "import json,sys; print(json.load(open(sys.argv[1]))['boot'])" "$TMP/body" 2>/dev/null)
check "save = new boot id"     '[ -n "$BOOT1" ] && [ -n "$BOOT2" ] && [ "$BOOT1" != "$BOOT2" ]'

check "no secret in responses" '! grep -q -e "test-token" -e "wrong-token" -e "testpass" "$TMP/all_bodies"'
check "no secret in log"       '! grep -q -e "test-token" -e "wrong-token" -e "testpass" "$TMP/server.log"'
check "listens on loopback only" '! lsof -nP -iTCP:$PORT -sTCP:LISTEN | grep -q "\*:$PORT"'

echo "$((N-FAILS))/$N passed"
[ "$FAILS" -eq 0 ]
