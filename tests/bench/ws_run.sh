#!/usr/bin/env bash
# T-019c acceptance tests: the bench WebSocket client (ws_probe) against a fake Home Assistant (made-up entities).
# Usage: bash tests/bench/ws_run.sh     (prints PASS/FAIL per check; exit code 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

if ! bash tools/bench/build_probe.sh >/dev/null; then echo "FAIL build"; exit 1; fi
BIN="$HOME/.cache/deckhand-bench/ws_probe"
TMP="$HOME/.cache/deckhand-bench/test"
rm -rf "$TMP"; mkdir -p "$TMP"
PORT=18124

conf() {  # conf FILE URL TOKEN
    cat > "$1" <<CONF
ha_url = $2
ha_token = $3
wifi_ssid = TestNet
wifi_password = testpass
key1 = sensor sensor.solar_power SOLAR
key3 = lock lock.front FRONT
key6 = light light.porch PORCH
key7 = light light.porch AGAIN
key11 = media_prev media_player.guest
CONF
    chmod 600 "$1"
}
GOOD="$TMP/good.conf"; conf "$GOOD" "http://127.0.0.1:$PORT" test-token
BAD="$TMP/bad.conf";   conf "$BAD"  "http://127.0.0.1:$PORT" wrong-token
TLS="$TMP/tls.conf";   conf "$TLS"  "https://127.0.0.1:$PORT" test-token
DOWN="$TMP/down.conf"; conf "$DOWN" "http://127.0.0.1:18199" test-token

HA_PID=""
start_ha() {  # start_ha LOG [MODE]
    [ -n "$HA_PID" ] && { kill "$HA_PID" 2>/dev/null; wait "$HA_PID" 2>/dev/null; }
    : > "$1"
    python3 tests/bench/fake_ha_ws.py "$PORT" "$1" "${2:-normal}" & HA_PID=$!
    for _ in $(seq 50); do nc -z 127.0.0.1 "$PORT" 2>/dev/null && return; sleep 0.1; done
}
trap '[ -n "$HA_PID" ] && kill "$HA_PID" 2>/dev/null; wait 2>/dev/null' EXIT

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
has() { grep -qxF "$2" "$1"; }   # exact whole line

# 1. normal run: auth, subscribe, fragmented first event, server ping, change event, a light call, our ping
start_ha "$TMP/ha1.log"
"$BIN" "$GOOD" --seconds 2 --call light.toggle light.porch --ping > "$TMP/out1" 2>"$TMP/err1"; RC1=$?
check "normal exit 0"              '[ "$RC1" = 0 ]'
check "connected"                  'has "$TMP/out1" "connected"'
check "subscribed 3 unique"        'has "$TMP/out1" "subscribed 3"'
check "added light"                'has "$TMP/out1" "state light.porch off"'
check "added lock"                 'has "$TMP/out1" "state lock.front locked"'
check "added sensor with unit"     'has "$TMP/out1" "state sensor.solar_power 1534 W"'
check "changed sensor"             'has "$TMP/out1" "state sensor.solar_power 2100 W"'
check "call ok"                    'has "$TMP/out1" "call light.toggle light.porch: ok"'
check "light flipped by event"     'has "$TMP/out1" "state light.porch on"'
check "our ping answered"          'has "$TMP/out1" "pong"'
check "order: subscribed first"    '[ "$(grep -n "^subscribed" "$TMP/out1" | cut -d: -f1)" -lt "$(grep -n "^state" "$TMP/out1" | head -1 | cut -d: -f1)" ]'
check "auth message sent"          'grep -qxF "{\"type\":\"auth\",\"access_token\":\"test-token\"}" "$TMP/ha1.log"'
check "subscribe exact list"       'grep -qF "\"type\":\"subscribe_entities\",\"entity_ids\":[\"sensor.solar_power\",\"lock.front\",\"light.porch\"]" "$TMP/ha1.log"'
check "server ping got pong"       'grep -qF "{\"_pong\": \"hi\"}" "$TMP/ha1.log"'
check "frames masked"              '! grep -q "not masked" "$TMP/ha1.log"'
check "token not printed"          '! grep -q "test-token" "$TMP/out1" "$TMP/err1"'

# 2. a failing call reports HA's message
start_ha "$TMP/ha2.log"
"$BIN" "$GOOD" --seconds 1 --call lock.lock lock.front > "$TMP/out2" 2>&1
check "call failed message"        'has "$TMP/out2" "call lock.lock lock.front: failed: Service not found."'

# 3. bad token: stop, don't retry
start_ha "$TMP/ha3.log"
"$BIN" "$BAD" --seconds 3 > "$TMP/out3" 2>&1; RC3=$?
check "auth failed line"           'has "$TMP/out3" "auth failed: Invalid access token or password"'
check "auth failed exit 1"         '[ "$RC3" = 1 ]'
check "no retry after bad token"   '[ "$(grep -c "^{\"type\":\"auth\"" "$TMP/ha3.log")" = 1 ]'

# 4. server drops the connection: reconnect after 1 s and subscribe again
start_ha "$TMP/ha4.log" drop_once
"$BIN" "$GOOD" --seconds 3 > "$TMP/out4" 2>&1
check "disconnect reported"        'grep -q "^disconnected: " "$TMP/out4"'
check "reconnect backoff 1000"     'has "$TMP/out4" "reconnecting in 1000 ms"'
check "connected twice"            '[ "$(grep -cx connected "$TMP/out4")" = 2 ]'
check "subscribed twice"           '[ "$(grep -cx "subscribed 3" "$TMP/out4")" = 2 ]'

# 5. https is refused clearly
"$BIN" "$TLS" --seconds 1 > "$TMP/out5" 2>&1; RC5=$?
check "https exit 2"               '[ "$RC5" = 2 ]'
check "https message"              'grep -q "https is not supported by the bench" "$TMP/out5"'

# 6. nobody listening: keeps retrying with growing backoff, exits on time
START=$(date +%s)
"$BIN" "$DOWN" --seconds 4 > "$TMP/out6" 2>&1; RC6=$?
END=$(date +%s)
check "down: exit 0 on time"       '[ "$RC6" = 0 ] && [ $((END - START)) -le 6 ]'
check "down: backoff 1000"         'has "$TMP/out6" "reconnecting in 1000 ms"'
check "down: backoff 2000"         'has "$TMP/out6" "reconnecting in 2000 ms"'
check "down: not connected"        '! grep -qx connected "$TMP/out6"'

# 7. (T-019e) the deck bench builds with the shared WebSocket link, warning-free
HA_BUILD="$(bash tools/bench/build_ha.sh 2>&1)"; RC7=$?
check "ha_bench builds"            '[ "$RC7" = 0 ]'
check "ha_bench no warnings"       '! printf "%s" "$HA_BUILD" | grep -v "^ld: warning" | grep -q "warning:"'  # compiler only; Homebrew dylib SDK notes are environmental
check "probe uses ws_link"         'grep -q "ws_link.h" tools/bench/ws_probe.c && ! grep -q "wsc_" tools/bench/ws_probe.c'
check "bench uses ws_link"         'grep -q "ws_link.h" tools/bench/ha_bench.c'

# 8. the link driven like ha_bench: wsl_step(now, 0) only. Must still go live and get a call result.
ZW="$HOME/.cache/deckhand-bench/link_zero_wait"
cc -std=c99 -D_DEFAULT_SOURCE -Wall -Wextra -O1 -I lib/deck_core/include -I tools/bench \
  tests/bench/link_zero_wait.c tools/bench/ws_link.c tools/bench/ws_client.c lib/deck_core/src/*.c -lm -o "$ZW" \
  2> "$TMP/zw_build"; RC8B=$?
check "zero-wait harness builds"   '[ "$RC8B" = 0 ]'
start_ha "$TMP/ha8.log"
"$ZW" "http://127.0.0.1:$PORT" test-token 3 > "$TMP/out8" 2>&1; RC8=$?
check "zero-wait: subscribed"      'has "$TMP/out8" "subscribed 3"'
check "zero-wait: goes live"       'has "$TMP/out8" "live"'
check "zero-wait: call result"     '[ "$RC8" = 0 ] && has "$TMP/out8" "result ok"'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
