# STATUS

_Last updated: 2026-12-01 by tech lead (session wrap, 3rd session of the day)_

**Current milestone:** M1+M2 code done, waiting on the board for the hardware test. M3 in progress (latency, ADR-008):
WebSocket work (T-019..T-019f) all done; settings/setup tickets T-020..T-023 remain.

## Done this session
- T-019f ESP32 over WebSocket (`src/ha_link.c`): live states + presses over one connection, HTTP fallback.
  First-attempt accept + 2 tech-lead line fixes. Compile-only; board test adds T-019f "Manual check".

## In progress
- Board test pending: one test covers M1 + M2 + T-017/T-018 (tasks/T-011.md "Manual check": `bash tools/flash.sh`)
  and now T-019f (tasks/T-019f.md "Manual check").

## Next up
1. T-020..T-023 (NVS, web server + Wi-Fi scan, setup page, setup mode).
2. Owner to approve adding `Bash(bash tests/firmware/ws_glue.sh)` to `.claude/settings.json` (my edit was blocked).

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
  `node --test tests/web/` (10), `bash tests/web/page.sh` (17), `bash tests/firmware/ws_glue.sh` (12).

## Risks / lessons
- Power: deck startup surge vs the 500 mA host port. Fallback: DevKitC-1 N16R8 + powered OTG adapter.
- macOS bash 3.2; builds in ~/.cache; ESP-IDF 6.1.1; new managed components only download on reconfigure (touch CMake).
- Test shared code the way each caller uses it (T-019e: probe waited 250 ms, bench 0 ms; only the bench broke).
- Review time math across module boundaries: one clock (width + source) per module pair.
- Fake servers must not count `nc -z` readiness probes as clients. Compile new tests standalone before delegating.
- Lock order with esp_websocket_client: never call the client while holding our own mutex (see T-019f).
- Grep-based checks: a missing file makes `! grep` pass silently; pair them with an "exists" check. Check that
  forbidden-pattern greps don't match harmless existing lines (T-019f "token never logged" nearly did).
- Library facts in tickets need the exact condition (T-019f: "payload_offset == 0" also matched continuation frames).
- Draft next tickets in the scratchpad while the dev runs; repo files written mid-run pollute its diff.
