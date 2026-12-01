# STATUS

_Last updated: 2026-12-01 by tech lead (session wrap)_

**Current milestone:** M1+M2 code done, waiting on the board for the hardware test. M3 (settings page) in progress.

## Done this session
- M2 on the Mac (T-007..T-010), **owner confirmed** on the real deck + real HA. T-011 ESP32 Wi-Fi/HA firmware written (compile-only).
- M3 Mac side: T-012 settings writer, T-013 web JSON API, T-014 Mac dev server, T-015 settings page, T-016 extras
  (show/hide, Discard, Try press). **Owner tried the page: works well.**
- Plan: M4 icons + roadmap from ESPDeck lessons (ADR-007); latency made a priority (ADR-008, target: key reacts < 50 ms).

## In progress
- Nothing mid-flight. Working tree clean after this commit.
- Board test pending: one test covers M1 + M2 (tasks/T-011.md "Manual check": `bash tools/flash.sh`). M1 closes on it.

## Next up
1. T-017 ESP32: presses jump the line + timing logs (compile-only)
2. T-018 Press feedback (pending looks, press rules in one place; Mac bench first)
3. T-019 Instant updates: HA WebSocket `subscribe_entities` (only our entities), polling fallback (Mac bench first)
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
