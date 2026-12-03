# STATUS

_Last updated: 2026-12-03 by tech lead_

**Current milestone:** M5 (more key types + easier key editing), started early on the owner's say-so ("slide in the
low-effort ones early; tech lead picks the order; keep going unless feedback is needed"). M4 is done except T-034
(Riso Paper colors, needs the owner at the deck).

## Done this session (2026-12-03)
- M3 accepted (setup hold test). M4: T-028..T-031b, T-033 (ADR-012 flash layout, 1.36 -> 1.13 MB), T-032 label
  "will be cut off" hint (width table generated from deck_core's fonts: `bash tools/label_widths/run.sh [--check]`).
- M5: T-035/T-035b switch + run kinds, T-036 drag and drop + Copy/Paste/Clear on the key grid, T-037a device_class,
  T-037b status keys (doors, motion, people), T-038 HA name fills the label, T-039/T-039b cover keys (garage asks
  before opening). All flashed; board boots, ws subscribes, page served identical. Firmware ~1.2 MB of a 3.4 MB slot.
- Owner has NOT yet pressed a switch/run/cover key or seen status keys on the real deck (previews sent).

## Board access (tech lead can flash/read directly, owner granted full access)
- Wiring: Mac -> USB_DEV (power), Mac -> Micro-USB (UART: flash + log), deck -> USB_HOST.
- Flash: `PLATFORMIO_BUILD_DIR=~/.cache/pio-build/deckhand-owner DECKHAND_CONF=~/.config/deckhand/deckhand.conf
  pio run -e esp32s3 -t upload --upload-port /dev/cu.usbserial-2140`.
- Log: pyserial via `/opt/homebrew/Cellar/platformio/6.2.0_1/libexec/bin/python`; opening the port resets the board.
- esptool: `~/.platformio/packages/tool-esptool/esptool` (native binary).

## Next up
1. Roadmap #4 Sonos album art on the play key (measure RAM first: stream-decode HA's media_player_proxy JPEG).
2. Roadmap #3 "Everything locked?": ask the owner: an HA lock group on a normal lock key (no firmware) vs a
   deck-native "all locks" key. Then alarm panel, vacuum kinds.
3. T-034 Riso Paper colors: owner picks from the swatch firmware (worktree `~/.cache/deckhand-swatch`, build dir
   `~/.cache/pio-build/deckhand-swatch`; owner reports 1-5 orange, A-E cream), then flash the normal build back.
4. Roadmap #1 install from the browser needs hosting (outward-facing: ask first). #4 Sonos album art, #5 tap/hold
   + pages. Parking lot: BT proxy, camera live view (prototype first).

## Open questions for the owner
- Swatch picks (needs them at the deck). Designer PR: push all local commits + PR with notes (scratchpad
  DECK-FEEDBACK.md), notes-only PR, or wait? Not pushed; ask before pushing.
- License before going public (MIT suggested). Before going public: notes mention the HA LAN address.
- "Something fun" on the board's 1.3" LCD (what?).

## Notes
- Browser checks: Playwright WebKit in the scratchpad `pw/` (no Chromium installed), against the Mac dev server +
  `tests/webdev/fake_ha.py` (never the real device for edits). `git merge` fails on this network volume: merge
  with merge-tree + commit-tree + read-tree.
- **Start Claude from `deckhand/`**. Keep commands simple; prefer Edit/Write over shell/python edits of files.
- Real settings: `~/.config/deckhand/deckhand.conf` (outside repo, mode 600, developer agents denied).
- Mac bench: quit the Elgato app, `bash tools/bench/build_ha.sh && ~/.cache/deckhand-bench/ha_bench`.
- Tests: `pio test -e native` (351), `node --test tests/web/` (59), `bash tests/webdev/run.sh` (44),
  `bash tests/web/page.sh` (17), web glue: `label_fit_glue.sh`, `key_moves_glue.sh`; firmware glue in
  `tests/firmware/` (size_check.sh, sun_glue.sh, theme_glue.sh).
- Key kinds: one table in deck_config.c (word + allowed domains); add icons in gen_assets.py ICONS (append) and
  the key_assets.h enum, then `bash tools/assets/run.sh`.

## Risks / lessons
- Power: deck startup surge vs the 500 mA host port. Fallback: DevKitC-1 N16R8 + powered OTG adapter.
- PlatformIO caches generated files: web pages (fixed by `tools/pio_web_refresh.py`) and the certificate bundle
  (sdkconfig changes need the build folder deleted). Still `cmp` the served page after flashing web/ changes.
- The deck's LCD shows colors darker/less saturated than a monitor: judge colors on the deck, not in PNG previews.
- A zeroed config must mean the defaults (theme id 0 is Riso Paper); check this when adding settings.
- -Os turns on stricter format-truncation warnings: build bounded strings with the copy helpers, not snprintf.
- Page budget 96 KB (served from flash, no RAM copy). Default titles stop at 9 letters (TITLE_DEFAULT_MAX).
- macOS bash 3.2; builds in ~/.cache; ESP-IDF 6.1.1; new managed components only download on reconfigure.
- Test shared code the way each caller uses it; one clock per module pair; lock order with esp_websocket_client.
- Grep-based checks: pair "! grep" with an "exists" check; never `exit` inside a `check` eval (it ends the script).
- Draft next tickets in the scratchpad while the dev runs; repo files written mid-run pollute its diff.
