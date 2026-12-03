# STATUS

_Last updated: 2026-12-02 by tech lead (board day)_

**Current milestone:** M3 (settings web page). Done + board-checked: T-020 (NVS), T-021 (web server), T-021b (entity
list, deckhand.local), T-022a (phone fixes). Remaining: T-022 (setup page + Wi-Fi scan), T-023 (setup mode).

## Done this session
- Board test: deck runs from the ESP32 with no computer; live values, presses control HA, HA changes update keys.
  Fixes (tech lead, direct): ADR-009 USB full-speed workarounds + 16 KB main stack; ws:// URL; GET header-clear error.
- T-020, T-021, T-021b, T-022a. Tech-lead fixes: served page had EMBED_TXTFILES' trailing NUL (blank grid);
  first POST after boot failed (set Content-Type before set_post_field). Owner fixed 5 renamed HA entities (conf).
- Design spec merged locally (design/key-theme, ADR-011); M4 key-look tickets T-024..T-027 planned.

## Board access (tech lead can flash/read directly, owner granted full access)
- Wiring: Mac -> USB_DEV (powers board, used for first flash), Mac -> Micro-USB (UART: flash + log), deck -> USB_HOST.
- Flash: `PLATFORMIO_BUILD_DIR=~/.cache/pio-build/deckhand-owner DECKHAND_CONF=~/.config/deckhand/deckhand.conf
  pio run -e esp32s3 -t upload --upload-port /dev/cu.usbserial-2140`. Native USB vanishes once firmware runs (host mode).
- Log: pyserial via `/opt/homebrew/Cellar/platformio/6.2.0_1/libexec/bin/python`; opening the port resets the board.

## Next up
1. T-022 (setup page + device Wi-Fi scan), T-023 (setup mode). Then M4 key look (T-024..T-027).
2. Owner idea: "something fun" on the board's 1.3" LCD once everything works (plan a ticket; ask what they want).
3. Untested on board: HA restart -> HTTP fallback -> ws recovery (T-019f manual check, last step).
4. Owner to approve adding `Bash(bash tests/firmware/ws_glue.sh)` to `.claude/settings.json` (my edit was blocked).

## Open questions for the owner
- License before going public (MIT suggested). (Emulator trial no longer needed: real board works.)

## Waiting on the owner
- Push to GitHub? (closes the design PR; ~80 local commits never pushed). Ask before pushing.
- Real-iPhone check of T-022a (keyboard appears?). Design spec gaps: pending / unlock-confirm / offline / setup looks.

## Notes
- Board tests: WebKit iPhone emulation script in the scratchpad (Playwright, not a repo dependency). `git merge`
  fails on this network volume ("stash failed"): merge with merge-tree + commit-tree + read-tree.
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
