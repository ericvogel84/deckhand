# STATUS

_Last updated: 2026-12-04 by tech lead_

**Current milestone:** M5 (more key types + easier key editing). Owner: "tech lead picks the order; keep going unless
feedback is needed". Board flashing allowed. Latest owner instruction: "Push it all. Check what the designer has said
via PR, and then move on to whatever is left to do."

## Done 2026-12-04 (all on the board, pushed to GitHub branch deck-build)
- Vacuum key (T-052), designer state looks (T-054: ring = on its way, blink = needs you, faded = can't tell).
  Owner accepted: blink, vacuum key, North Woods as is.
- Designer's settings page redesign (docs/design/SETTINGS-PAGE.md), all checked in a browser + on the deck:
  T-055 themed page/bezel/look switch/connection rows/save bar; T-056 key editor (preview header, automatic entity
  check, fit badge, Press it now; missing entity = 404); T-057a `GET /api/status` (HA live, Wi-Fi rssi, boot id);
  T-057b status chips, offline banner, signal, saving modal with auto reload, drag looks; T-058 setup page in three
  steps (phone first).
- ADR-014: settings page budget 128 KB (now 118 KB). Socket fix (4 clients + LRU, previews 2 at a time).

## Owner checks waiting
- Save on the real deck: the saving window should reload the page by itself (~10 s). Tested only on the demo.
- HA offline banner on the real deck (demo works). Setup page on a phone in setup mode (keys 1+15 held 5 s).
- Switch / run / cover keys not yet pressed on the deck.

## Next up (tech lead picks)
1. Roadmap #5 tap / double-tap / hold (hold-to-repeat on thermostat +/-), more pages.
2. Public repo (ADR-015): ericvogel84/deckhand, PUBLIC since 2026-12-05 (scrubbed copy, MIT). This repo is now
   ericvogel84/deckhand-private. Update the public one with `bash tools/publish.sh --push`.
3. Ideas: "something fun" on the 1.3" LCD; HA companion for key-sized art. Album art parked (commit 53a170b).

## GitHub
PR #2 deck-build -> main (designer hand-off), #1 key-design spec. #3/#5 merged into deck-build. Push with
`git push origin main:deck-build` after the private-detail scan (HA host, SSID, token, Wi-Fi password, deck IP,
owner entity names).

## Notes
- Flash: `PLATFORMIO_BUILD_DIR=~/.cache/pio-build/deckhand-owner DECKHAND_CONF=~/.config/deckhand/deckhand.conf
  pio run -e esp32s3 -t upload --upload-port /dev/cu.usbserial-2140`; log via pyserial (opening resets the board).
- Tests: native (423), `node --test tests/web/` (87, ~2 min), webdev (56), page.sh (42), setup_page.sh (24), glue
  scripts (key_moves, label_fit, theme). Demo home: `bash tools/webdev/demo/run.sh` (port 18301; shares the webdev
  build dir with the tests, so stop it first: `pkill -f "webdev --port 18301"; pkill -f "demo_ha.py 18300"`).
- Browser checks: Playwright WebKit in the scratchpad against the dev server + fake HA.
- Lessons: the developer's 25 min limit can cut off the report (T-056): verify everything yourself. Unity in the
  native env has no double asserts. Grid items need `minmax(0, 1fr)` to shrink on 320 px phones.
