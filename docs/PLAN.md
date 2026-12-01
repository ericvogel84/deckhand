# Plan

Each milestone ends with a demo the owner can try themselves.

## Milestone 1: Hello, Stream Deck (feasibility test)
**Demo:** Plug the Stream Deck into the ESP32-S3 (no computer involved besides power). A key lights up with a color
and a word on it; press any key and it changes color. If this fails after reasonable effort, we switch to a Raspberry Pi.

- [x] T-001 Walking skeleton: PlatformIO project (esp32s3 + native test envs), one passing test, firmware builds and logs a hello message
- [x] T-002 Stream Deck MK.2 protocol in `deck_core`: decode key-press reports, build image packets, brightness command (unit-tested)
- [x] T-003 Key image rendering in `deck_core`: 72x72 solid color + short text label (1–3 lines) as RGB pixels, plus 180° rotation for the MK.2 (unit-tested)
- [x] T-004 JPEG encoding of a key image in `deck_core` (vendored TinyJPEG; unit-tested by decoding)
- [x] T-005 Mac bench test: shared `sd_draw_key` in `deck_core` + a Mac tool (hidapi) that drives the real Stream Deck: brightness, draw all keys, recolor on press (owner runs it)
- [ ] T-006 USB host glue: detect the Stream Deck, set brightness, draw a key, log presses and recolor the pressed key (owner tests on hardware)

## Milestone 2: Home Assistant link (rough)
**Demo:** Keys show live solar output and lock/light state and update by themselves. Pressing toggles lights/locks;
Sonos keys do play/pause, next/previous, volume. (Wi-Fi + HA token come from a temporary git-ignored file until M3.)
Built Mac-first (ADR-005): demoed on the Mac + real deck + real HA, then ported to the ESP32.

Owner-approved layout (2026-11-30), 5 across x 3 rows:
- Row 1: Solar now | Solar today | Front Door lock | Den Door lock | Garage Door lock
- Row 2: Front Porch | Entrance | Living Room Lamp | Kitchen Counter | Den Lights (lights toggle)
- Row 3: Sonos (Guest Bedroom): Previous | Play/Pause | Next | Volume - | Volume +
- Locks: one press locks; unlocking needs a confirming second press within 3 s (key shows "UNLOCK?").

- [x] T-007 Config file parser in `deck_core`: HA URL/token, Wi-Fi, and 15 key definitions from a simple text file (unit-tested)
- [x] T-008 Home Assistant REST helpers in `deck_core`: parse entity-state JSON, build service-call requests (vendored cJSON; unit-tested)
- [x] T-009 Key behavior in `deck_core`: entity state -> key color/label; key press -> action, incl. lock unlock confirmation (unit-tested)
- [x] T-010 Mac bench M2: poll HA every 2 s, draw keys, handle presses on the real deck (libcurl; owner demo on the Mac)
- [ ] T-011 ESP32: Wi-Fi + HTTP glue reusing T-007..T-009 (code done; owner board test pending, `bash tools/flash.sh`)

## Milestone 3: Settings web page (rough)
**Demo:** On first boot the device creates its own Wi-Fi network; from your phone you enter home Wi-Fi + HA details.
Afterwards, a page on the home network lets you choose what each of the 15 keys shows/does; changes apply without re-flashing.
Design: ADR-006 (setup password shown on the deck, no page login, searchable entity dropdown streamed from HA).
Built Mac-first: the page is tried in a browser against a Mac dev server + real HA, then ported.

- [x] T-012 Settings writer in `deck_core`: `deck_config_format` turns settings back into the text file (round-trips with the parser; unit-tested)
- [x] T-013 Web API JSON in `deck_core`: settings -> JSON without secrets; JSON -> settings with validation, empty secret = keep; HA entity-list template request (unit-tested)
- [ ] T-014 Mac settings dev server: serves the page + the same JSON API the device will (real HA, entity list streamed; curl-tested against a fake HA)
- [ ] T-015 Settings page (one HTML/JS file): 5x3 key grid, type picker, searchable entity dropdown, label, Test button, Save (owner tries it in a browser)
- [ ] T-016 ESP32: save/load settings in NVS, apply changes live (compile-only until the board)
- [ ] T-017 ESP32: web server on the home network (page, JSON API, streamed entity list, `deckhand.local`)
- [ ] T-018 Setup page (one HTML/JS file): Wi-Fi network + password, HA URL + token (Mac dev server too)
- [ ] T-019 ESP32: setup mode: own Wi-Fi network with a random password shown on the keys; keys 1+15 held 5 s re-enters it

## Parking lot (ideas, not scheduled)
- Sonos album art on a key
- Over-the-air firmware updates
- Icons per key
- Multiple pages/folders (explicitly not v1)
