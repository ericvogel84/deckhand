# STATUS

_Last updated: 2026-12-01 by tech lead (after T-017..T-019)_

**Current milestone:** M1+M2 code done, waiting on the board for the hardware test. M3 (settings page) in progress.

## Done this session
- T-017 ESP32: presses jump the line (handled before every status fetch) + timing logs (press -> sent -> HA reply, and redraw time).
- T-018 Press feedback: keys flash on press; lights/locks show `ON...`/`OFF...`/`LOCKING...`/`UNLOCKING...` until HA
  confirms (revert after 3 s lights / 15 s locks); one press-rule function shared by the deck and the settings page.
  Mac bench + ESP32 both updated. **Owner tried it on the bench: works.**
- T-019 HA WebSocket messages in `deck_core` (`ha_ws`): auth, subscribe_entities, live state diffs, service calls, ping.
- Plan: V2 macOS app pinned (after V1 = ESP32 done). T-019 split into T-019/b/c.
- Owner replaced the HA token; it's in `~/.config/deckhand/deckhand.conf` (verified HTTP 200; old file at `.bak`).

## In progress
- Nothing mid-flight.
- Board test pending: one test covers M1 + M2 + T-017/T-018 (tasks/T-011.md "Manual check": `bash tools/flash.sh`).

## Next up
1. T-019b Mac bench over WebSocket (frame codec in `deck_core`; HA is plain http on the LAN, macOS curl has no ws)
2. T-019c ESP32 over WebSocket (`esp_websocket_client`, compile-only)
Then the board-side M3 tickets T-020..T-023 (NVS, web server + Wi-Fi scan, setup page, setup mode).

## Open questions for the owner
- Emulator trial (espressif/esp-emulator): can't test the Stream Deck (no USB host), could test Wi-Fi/HA/web server/NVS. Short capped trial before T-020..T-023?
- License before going public (MIT suggested).

## Waiting on the owner
- Board (Digi-Key). Also a 5 V USB-A power brick and a Micro-USB cable. Put Wi-Fi name/password (2.4 GHz) into the settings (settings page or the file) before board day.

## Notes
- Real settings: `~/.config/deckhand/deckhand.conf` (outside repo, mode 600, developer agents denied). HA: http://homeassistant.local.
- Settings page on the Mac: `bash tools/webdev/build.sh && ~/.cache/deckhand-webdev/webdev` → http://127.0.0.1:8080/ (saving keeps a `.bak`).
- M2 Mac demo: quit the Elgato app, `bash tools/bench/build_ha.sh && ~/.cache/deckhand-bench/ha_bench`.
- Tests: `pio test -e native` (142), `bash tests/webdev/run.sh` (41), `node --test tests/web/` (10), `bash tests/web/page.sh` (17).

## Risks / lessons
- Power: deck startup surge vs the board's 500 mA host port (ESPDeck saw resets). Fallback: DevKitC-1 N16R8 + powered OTG adapter.
- macOS bash 3.2: no empty arrays under `set -u` (`${a[@]+"${a[@]}"}`). Check tech-lead test scripts against it.
- Headless Chrome won't go below 500 px wide: check phone layouts with a 375 px iframe wrapper.
- ESP-IDF runs component CMakeLists in script mode with the repo as binary dir: guard generated files with `CMAKE_BUILD_EARLY_EXPANSION`.
- Owner builds with secrets use a separate build dir (tools/flash.sh). Run delegate as `bash ~/.claude/skills/delegate/delegate.sh`.
- Builds must live in ~/.cache (repo volume can't execute binaries). ESP-IDF 6.1.1 is newer than most examples.
- Dev reports scope gaps instead of overstepping (good): write tickets with exact error lists and environment facts.
