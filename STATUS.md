# STATUS

_Last updated: 2026-12-03 (session wrap) by tech lead_

**Current milestone:** M5 (more key types + easier key editing + album art). Owner: "slide in the low-effort ones
early; tech lead picks the order; keep going unless feedback is needed". M4 done except T-034 (needs owner at deck).

## Done this session (2026-12-03), all on the board unless noted
- M3 accepted; M4 T-028..T-033 (ADR-012 flash layout); T-032 label "will be cut off" hint.
- M5: T-035/b switch + run keys, T-036 drag and drop + Copy/Paste/Clear, T-037a/b status keys (doors, motion,
  people), T-038 HA name fills the label, T-039/b cover keys (garage asks before opening), T-040 art downscaler +
  art look (deck_core only). Heap log once a minute: ~100 KB free, 56 KB largest block (idle, owner config).
- Owner has not yet pressed switch/run/cover keys or seen status keys on the real deck (previews sent).

## In progress
- **T-041** (album art decode, attempt 1) was still running in the developer when the session ended; its output
  lands uncommitted in the working tree (`lib/deck_core/src/art_decode.c`, build wrappers, CMakeLists.txt).
  Next: `git status`; if files changed, review (`git diff 872fd13`), run `pio test -e native` +
  `pio run -e esp32s3`; accept or `delegate.sh --feedback`. If nothing changed, rerun
  `~/.claude/skills/delegate/delegate.sh tasks/T-041.md`. Do not commit it unreviewed.

## Next up
1. T-042 entity_picture in ha_state_t: ticket + test drafted in `~/.cache/deckhand-drafts/T-042/` (copy into tasks/
   and tests/ after T-041 is settled).
2. T-043 firmware: art task fetches `ha_url + picture` on change, memory guard (largest block >=
   ART_DECODE_HEAP_MAX + margin), 13 KB art buffer, face.art / art_dim on the play key; add log of decode time/heap.
3. T-034 Riso colors (owner at deck, swatch firmware in `~/.cache/deckhand-swatch`).

## Open questions for the owner
- "Everything locked?": HA lock group on a normal lock key (no firmware) vs a deck-native all-locks key?
- Swatch picks; designer PR (push + PR with `~/.cache/deckhand-drafts/DECK-FEEDBACK.md`)? Not pushed; ask first.
- License (MIT suggested); scrub the HA LAN address before going public; "something fun" on the 1.3" LCD.

## Notes
- Flash: `PLATFORMIO_BUILD_DIR=~/.cache/pio-build/deckhand-owner DECKHAND_CONF=~/.config/deckhand/deckhand.conf
  pio run -e esp32s3 -t upload --upload-port /dev/cu.usbserial-2140`; log via pyserial (opening resets the board).
- Tests: native (366 + T-041's), `node --test tests/web/` (59), webdev (44), page.sh (17), web/firmware glue scripts.
- Browser checks: Playwright WebKit in the scratchpad (no Chromium) against the dev server + fake HA.
- Key kinds: one table in deck_config.c; icons appended in gen_assets.py ICONS + key_assets.h, then
  `bash tools/assets/run.sh`; label widths `bash tools/label_widths/run.sh --check`.
- lib/deck_core/CMakeLists.txt lists sources explicitly: new deck_core .c files must be added there.

## Risks / lessons
- RAM is the limit (no PSRAM): album art PNG decode needs ~44 KB contiguous; skip art when it does not fit.
- Tests I wrote were wrong 3 times this session (title cap 9, pending "ON" vs "ON...", exact KINDS list,
  touchstart ban): check existing behavior/tests before asserting; old exact-list tests need updating with new kinds.
- Background delegate commits: the commit inside the backgrounded command finishes later; check `git log` after.
- Judge colors on the deck, not PNGs. -Os: build strings with copy helpers. Never `exit` inside a `check` eval.
