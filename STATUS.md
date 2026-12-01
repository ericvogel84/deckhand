# STATUS

_Last updated: 2026-12-01 by tech lead (session wrap)_

**Current milestone:** M1+M2 code done, waiting on the board for the hardware test. M3 in progress (latency work, ADR-008).

## Done this session
- T-017 ESP32: presses handled before every status fetch + timing logs (press -> sent -> HA reply, redraw time).
- T-018 Press feedback: flash on press; `ON...`/`OFF...`/`LOCKING...`/`UNLOCKING...` until HA confirms (3 s lights /
  15 s locks); one press-rule function for deck + settings page. **Owner tried it on the Mac bench: works.**
- T-019 HA WebSocket messages (`ha_ws`); T-019b WebSocket frame codec (`ws_frame`). All first-attempt accepts.
- Plan: V2 macOS app pinned. WebSocket work split into T-019c (client + probe), T-019e (bench), T-019d (ESP32).
- Owner replaced the HA token in `~/.config/deckhand/deckhand.conf` (verified HTTP 200; old file at `.bak`).

- T-019c bench WebSocket client (`tools/bench/ws_client.c`) + `ws_probe`: first-attempt accept (after a tech-lead
  fixture fix). Tried against real HA: 11 entities, live updates.
- T-019e Mac bench over WebSocket (shared `tools/bench/ws_link.c`; `ws_probe` rebuilt on it): first-attempt accept +
  two small tech-lead clock fixes. **Owner demo pending** (tasks/T-019e.md "Manual check").
- Allow list extended with the project test/build scripts (owner approved) to cut permission prompts.

## In progress
- Board test pending: one test covers M1 + M2 + T-017/T-018 (tasks/T-011.md "Manual check": `bash tools/flash.sh`).

## Next up
1. Owner: try T-019e on the Mac bench (4 steps in tasks/T-019e.md). Then T-019d ESP32 over WebSocket (compile-only)
Then T-020..T-023 (NVS, web server + Wi-Fi scan, setup page, setup mode).

## Open questions for the owner
- Emulator trial (esp-emulator) before T-020..T-023? License before going public (MIT suggested).

## Waiting on the owner
- Board (Digi-Key), 5 V USB-A brick, Micro-USB cable. Wi-Fi name/password (2.4 GHz) into the settings before board day.

## Notes
- **Start Claude from `deckhand/`** (not the parent folder) so `.claude/settings.json` permissions load. Keep commands
  simple (one command, matching the allow list); use the file viewer instead of `sed`/`cat`.
- Real settings: `~/.config/deckhand/deckhand.conf` (outside repo, mode 600, developer agents denied). HA: http://homeassistant.local.
- Settings page: `bash tools/webdev/build.sh && ~/.cache/deckhand-webdev/webdev` → http://127.0.0.1:8080/
- Mac bench: quit the Elgato app, `bash tools/bench/build_ha.sh && ~/.cache/deckhand-bench/ha_bench`.
- Tests: `pio test -e native` (196), `bash tests/bench/ws_run.sh` (34), `bash tests/webdev/run.sh` (41), `node --test tests/web/` (10), `bash tests/web/page.sh` (17).

## Risks / lessons
- Power: deck startup surge vs the 500 mA host port. Fallback: DevKitC-1 N16R8 + powered OTG adapter.
- macOS bash 3.2 (`${a[@]+"${a[@]}"}`); builds in ~/.cache; ESP-IDF 6.1.1; guard generated files with `CMAKE_BUILD_EARLY_EXPANSION`.
- Draft next tickets in the scratchpad while the dev runs; files written into the repo mid-run pollute its diff.
- Test shared code the way each caller uses it (T-019e: probe waited 250 ms, bench 0 ms; only the bench broke).
- Review time math across module boundaries: one clock (width + source) per module pair (T-019e wrap bug).
- Fake servers must not count `nc -z` readiness probes as clients (T-019c fixture bug).
- Tech-lead test bugs happen (missing `#include <stdio.h>` in T-019): compile new tests standalone before delegating.
- Dev reports scope gaps instead of overstepping (good): write tickets with exact formats and environment facts.
