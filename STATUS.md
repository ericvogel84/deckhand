# STATUS

_Last updated: 2026-12-03 by tech lead_

**Current milestone:** M3 accepted by the owner (setup hold test passed). M4 key look: T-024..T-031b and T-033 done
and on the board (Riso Paper default). Open in M4: T-034 Riso Paper colors for the deck's screen (needs the owner at
the deck), T-032 label warning on the settings page.

## Done this session (2026-12-03)
- Owner checks passed: new look on the deck, setup-mode hold test (M3 closed).
- T-028 unit on the number ("4.2 kW"), T-029 labels shrink to 10/9 px (tech lead), T-030 keys 1+15 hold runs no
  action (tech lead), T-031 Riso Paper default + Automatic theme (tech-lead fix: Riso Paper is theme id 0 so a
  zeroed/setup config gets the default), T-031b firmware follows sun.sun (board: subscribes 12; switch at sunset
  not yet seen live).
- T-033 / ADR-012 firmware size: new partitions.csv (nvs unchanged, 2 x 3.4 MB app, 1 MB storage) + size settings.
  1.36 MB -> 1.13 MB in a 3.4 MB slot. Board: boots from ota_0, settings kept, page/API/deckhand.local fine.

## Board access (tech lead can flash/read directly, owner granted full access)
- Wiring: Mac -> USB_DEV (power), Mac -> Micro-USB (UART: flash + log), deck -> USB_HOST.
- Flash: `PLATFORMIO_BUILD_DIR=~/.cache/pio-build/deckhand-owner DECKHAND_CONF=~/.config/deckhand/deckhand.conf
  pio run -e esp32s3 -t upload --upload-port /dev/cu.usbserial-2140`.
- Log: pyserial via `/opt/homebrew/Cellar/platformio/6.2.0_1/libexec/bin/python`; opening the port resets the board.
- esptool: `~/.platformio/packages/tool-esptool/esptool` (native binary).

## Next up
1. T-034 Riso Paper colors: owner picks from the swatch firmware (worktree `~/.cache/deckhand-swatch`, build dir
   `~/.cache/pio-build/deckhand-swatch`; flash it, owner reports 1-5 orange, A-E cream, bottom row muted?), then
   flash the normal build back. Designer notes drafted in the scratchpad (DECK-FEEDBACK.md) for a PR, if wanted.
2. T-032 label "will be cut off" warning on the settings page (width tables from the asset generator; owner chose it).
3. Owner idea: "something fun" on the board's 1.3" LCD (ask what they want).
4. Untested on board: HA restart -> HTTP fallback -> ws recovery; Automatic theme switching at sunset.

## Open questions for the owner
- Swatch picks (needs them at the deck). Designer PR: push all 108+ local commits + new PR with notes, notes-only
  PR, or wait? (Owner suggested involving the designer; not pushed yet; ask before pushing.)
- License before going public (MIT suggested). Before going public: STATUS/notes mention the HA LAN address.

## Notes
- Board tests: WebKit iPhone emulation script in the scratchpad (Playwright, not a repo dependency). `git merge`
  fails on this network volume ("stash failed"): merge with merge-tree + commit-tree + read-tree.
- **Start Claude from `deckhand/`**. Keep commands simple; prefer Edit/Write over shell/python edits of files.
- Real settings: `~/.config/deckhand/deckhand.conf` (outside repo, mode 600, developer agents denied).
- Mac bench: quit the Elgato app, `bash tools/bench/build_ha.sh && ~/.cache/deckhand-bench/ha_bench`.
- Tests: `pio test -e native` (310), `node --test tests/web/` (27), `bash tests/webdev/run.sh` (41),
  `bash tests/web/page.sh` (17), firmware glue scripts in `tests/firmware/` (incl. size_check.sh, sun_glue.sh).

## Risks / lessons
- Power: deck startup surge vs the 500 mA host port. Fallback: DevKitC-1 N16R8 + powered OTG adapter.
- PlatformIO caches generated files: web pages (fixed by `tools/pio_web_refresh.py`) and the certificate bundle
  (sdkconfig changes need the build folder deleted). Still `cmp` the served page after flashing web/ changes.
- The deck's LCD shows colors darker/less saturated than a monitor: judge colors on the deck, not in PNG previews.
- A zeroed config must mean the defaults (T-031: theme id 0 is now Riso Paper); check this when adding settings.
- -Os turns on stricter format-truncation warnings: build bounded strings with the copy helpers, not snprintf.
- macOS bash 3.2; builds in ~/.cache; ESP-IDF 6.1.1; new managed components only download on reconfigure.
- Test shared code the way each caller uses it; one clock per module pair; lock order with esp_websocket_client.
- Grep-based checks: pair "! grep" with an "exists" check. Compile new tests standalone before delegating.
- Draft next tickets in the scratchpad while the dev runs; repo files written mid-run pollute its diff.
