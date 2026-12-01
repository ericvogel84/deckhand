# STATUS

_Last updated: 2026-12-01 by tech lead (session wrap, 2nd session of the day)_

**Current milestone:** M1+M2 code done, waiting on the board for the hardware test. M3 in progress (latency, ADR-008).

## Done this session
- T-019c bench WebSocket client + `ws_probe` (first-attempt accept; tech-lead fixture fix). Real HA: 11 entities live.
- T-019e Mac bench over WebSocket (shared `tools/bench/ws_link.c`). Tech-lead fixes: clock width/wrap, and a zero-wait
  read bug found in the owner demo. **Owner tried it: works, presses confirm in 73–165 ms.** (Wi-Fi off/on not yet tried.)
- T-019d `ha_session` in deck_core: HA WebSocket conversation as pure, unit-tested C (first-attempt accept, 216 tests).
- Allow list extended with the project test/build scripts (owner approved).

## In progress
- **T-019f ESP32 over WebSocket: draft only** (`tasks/T-019f.md` holds the checked library facts + design). Committed
  config: `esp_websocket_client` 1.8.0 dependency + CMake requirement (firmware builds). `tests/firmware/ws_glue.sh`
  drafted, not run; fix its two fragile checks (listed in the ticket) before use. Then write the full ticket and delegate.
- Board test pending: one test covers M1 + M2 + T-017/T-018 (tasks/T-011.md "Manual check": `bash tools/flash.sh`).

## Next up
1. Finish T-019f ticket + tests, delegate (compile-only).
2. T-020..T-023 (NVS, web server + Wi-Fi scan, setup page, setup mode).

## Open questions for the owner
- Emulator trial (esp-emulator) before T-020..T-023? License before going public (MIT suggested).

## Waiting on the owner
- Board (Digi-Key), 5 V USB-A brick, Micro-USB cable. Wi-Fi name/password (2.4 GHz) into the settings before board day.

## Notes
- **Start Claude from `deckhand/`**. Keep commands simple (one command, matching the allow list); prefer Edit/Write over
  shell/python edits of files (owner stopped a python-heredoc edit this session).
- Real settings: `~/.config/deckhand/deckhand.conf` (outside repo, mode 600, developer agents denied). HA: http://homeassistant.local.
- Mac bench: quit the Elgato app, `bash tools/bench/build_ha.sh && ~/.cache/deckhand-bench/ha_bench`.
- Tests: `pio test -e native` (216), `bash tests/bench/ws_run.sh` (38), `bash tests/webdev/run.sh` (41),
  `node --test tests/web/` (10), `bash tests/web/page.sh` (17).

## Risks / lessons
- Power: deck startup surge vs the 500 mA host port. Fallback: DevKitC-1 N16R8 + powered OTG adapter.
- macOS bash 3.2; builds in ~/.cache; ESP-IDF 6.1.1; new managed components only download on reconfigure (touch CMake).
- Test shared code the way each caller uses it (T-019e: probe waited 250 ms, bench 0 ms; only the bench broke).
- Review time math across module boundaries: one clock (width + source) per module pair.
- Fake servers must not count `nc -z` readiness probes as clients. Compile new tests standalone before delegating.
- Lock order with esp_websocket_client: never call the client while holding our own mutex (see T-019f).
- Draft next tickets in the scratchpad while the dev runs; repo files written mid-run pollute its diff.
