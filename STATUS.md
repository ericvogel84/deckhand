# STATUS

_Last updated: 2026-12-03 (session wrap) by tech lead_

**Current milestone:** M5 (more key types + easier key editing + album art). Owner: "slide in the low-effort ones
early; tech lead picks the order; keep going unless feedback is needed". M4 done (T-034 colors picked on the deck 2026-12-04).

## Done this session (2026-12-03), all on the board unless noted
- M3 accepted; M4 T-028..T-033 (ADR-012 flash layout); T-032 label "will be cut off" hint.
- M5: T-035/b switch + run keys, T-036 drag and drop + Copy/Paste/Clear, T-037a/b status keys (doors, motion,
  people), T-038 HA name fills the label, T-039/b cover keys (garage asks before opening), T-040/T-041 album art
  downscaler, art look and streaming PNG/JPEG decode (deck_core only; real Sonos art decodes fine on the Mac). Heap log once a minute: ~100 KB free, 56 KB largest block (idle, owner config).
- Weather key (T-044..T-046): condition icon + temperature; tap = next 12 h chart (temp line, rain bars), 10 s.
- Thermostat key + full-deck thermostat page (T-047..T-049b): owner-approved mock-up; +/- debounced 1.2 s, modes,
  fan cycles, eco toggles, Back / 60 s idle. Both on the deck + settings page; static RAM +3.2 KB.
- T-050/T-051 settings grid shows each key as the deck draws it (device JPEG previews, live every 10 s, draft +
  theme). Checked on the real deck: 15/15 tiles, ~0.25 s per preview. Preview peak heap ~40 KB (watch).
- Bug fixed 2026-12-04: settings page's 15-preview bursts exhausted lwIP sockets (10): page unreachable, HA calls
  at risk. Web server now 4 clients + LRU purge; page loads previews 2 at a time (T-053). Checked on the deck: page
  held open 55 s, second client 12/12, HA reads 6/6, no accept errors.
- Owner tested weather + thermostat on the deck 2026-12-04: "work great". Switch/run/cover keys not yet pressed.

- Album art PARKED by the owner (RAM too tight): decoder removed, kept in commit 53a170b; T-040 art look stays.
  Owner idea for later: an HA companion that sends key-sized art / camera tiles (PLAN "Idea: HA companion").

## Next up
1. Owner tries the vacuum key (T-052/T-052b, on the deck). Designer #3 (docs, targets deck-build): owner to try
   North Woods swatches on the deck; ticket the proposed state looks (pending ring, blinking confirm, jammed, faded
   unavailable). Designer #4: settings/setup page request (sent 2026-12-04, docs + demo only).
   No alarm panel in their HA: alarm kind dropped.
2. Designer hand-off: PR #2 (branch deck-build, owner OK 2026-12-04) carries the build + docs/design/DECK-FEEDBACK.md.
   Later commits on main are not on GitHub until pushed again (ask first).
3. Roadmap #5 tap / double-tap / hold (hold-to-repeat on thermostat +/-), more pages. "Everything locked?" dropped by the owner.

## Open questions for the owner
- Merge order on GitHub: #3 and #4 into deck-build, then #2 into main (covers #1). Main has newer commits: push later (ask).
- License (MIT suggested); before going public: old commits still hold the HA LAN address (rewrite history or
  publish a fresh copy); "something fun" on the 1.3" LCD.

## Notes
- Flash: `PLATFORMIO_BUILD_DIR=~/.cache/pio-build/deckhand-owner DECKHAND_CONF=~/.config/deckhand/deckhand.conf
  pio run -e esp32s3 -t upload --upload-port /dev/cu.usbserial-2140`; log via pyserial (opening resets the board).
- Tests: native (416), `node --test tests/web/` (69, ~2 min), webdev (51), page.sh (21), web/firmware glue scripts.
- Browser checks: Playwright WebKit in the scratchpad (no Chromium) against the dev server + fake HA.
- Key kinds: one table in deck_config.c; icons appended in gen_assets.py ICONS + key_assets.h, then
  `bash tools/assets/run.sh`; label widths `bash tools/label_widths/run.sh --check`.
- lib/deck_core/CMakeLists.txt lists sources explicitly: new deck_core .c files must be added there.

## Risks / lessons
- RAM is the limit (no PSRAM): ~100 KB free, 56 KB largest block. Heavy image work belongs off the deck.
- Tests I wrote were wrong 3 times this session (title cap 9, pending "ON" vs "ON...", exact KINDS list,
  touchstart ban): check existing behavior/tests before asserting; old exact-list tests need updating with new kinds.
- Background delegate commits: the commit inside the backgrounded command finishes later; check `git log` after.
- My weather-chart test contradicted its own ticket (rain scale): recompute test numbers from the spec.
- Render real faces/pages on the Mac (scratch C harness over lib/deck_core/src/*.c) before accepting looks.
- Check new web features with a browser left open on the real device (socket limits don't show in the dev server).
- Judge colors on the deck, not PNGs. -Os: build strings with copy helpers. Never `exit` inside a `check` eval.
