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

## Parking lot (ideas, not scheduled)
- Sonos album art on a key
- Over-the-air firmware updates
- Icons per key
- Multiple pages/folders (explicitly not v1)
