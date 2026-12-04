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
- [x] T-014 Mac settings dev server: serves the page + the same JSON API the device will (real HA, entity list streamed; curl-tested against a fake HA)
- [x] T-015 Settings page (one HTML/JS file): 5x3 key grid, type picker, searchable entity dropdown, label, Test button, Save (owner tries it in a browser)
- [x] T-016 Settings page extras (owner feedback): show/hide password, Discard changes, "Try press" (runs the key's real action; unlock asks to confirm)
Latency first (owner priority 2026-12-01, ADR-008), then the rest of M3:
- [x] T-017 ESP32: presses jump the line (sent immediately, even mid-poll) + timing logs (press -> sent -> HA reply -> redrawn) (compile-only)
- [x] T-018 Press feedback: key flashes on press; lights/locks show a pending look ("ON...", "LOCKING...") until HA confirms, revert after a timeout; press rules in one place (key_view) (Mac bench first, then ESP32)
- [x] T-019 HA WebSocket messages in `deck_core` (`ha_ws`): auth, `subscribe_entities` for just our entities, apply live state diffs, service calls, ping (unit-tested)
- [x] T-019b WebSocket frame codec in `deck_core` (`ws_frame`): handshake request/response check, client frames (masked), server frames (unit-tested)
- [x] T-019c Bench WebSocket client + `ws_probe` tool: login, subscribe, live states, calls, reconnect with backoff (tested against a fake HA, no deck needed)
- [x] T-019e Mac bench uses it: instant updates + presses on one connection, 2 s polling fallback while the WebSocket is down (owner demo on the Mac)
- [x] T-019d `ha_session` in deck_core: the HA WebSocket conversation (login, subscribe, events, call results per key) as pure, unit-tested C
- [x] T-019f ESP32 over WebSocket (`esp_websocket_client` + `ha_session`), same behavior as T-019e (compile-only)
- [x] T-020 ESP32: settings saved in NVS; apply = save + restart (ADR-010); board-checked
- [x] T-021 ESP32: web server on the home network (page, config GET/POST via settings_store_apply, Try press, state); board-checked
- [x] T-021b ESP32: streamed entity list, `deckhand.local` (mDNS); board-checked
- [x] T-022a Settings page phone fixes (entity search on iPhone, Clear keeps type, touch scrolling)
- [x] T-022 Wi-Fi scan: deck_core JSON + `GET /api/wifi/scan` on the device and the Mac dev server (fake list)
- [x] T-022b Setup page (one HTML/JS file): Wi-Fi network picked from the scan + password (show/hide), HA URL + token
- [x] T-023 Setup mode logic (deck_core): password, network name, key texts, keys 1+15 hold detector, boot choice
- [x] T-023b ESP32: setup mode wiring (owner hold test passed 2026-12-03): own Wi-Fi network (password shown on the keys), /setup page, hold 1+15 for 5 s

## Milestone 4: Key look (docs/design, ADR-011) + icons (rough)
**Demo:** In the settings page, pick a Home Assistant icon (e.g. `mdi:lightbulb`) for any key, optionally one per state
(on/off, locked/unlocked); the deck shows the icon tinted by state with a short label underneath. Design: ADR-007.
Key look first (owner's design spec, replaces the T-003 look):
- [x] T-024 Asset generator (Mac script, output committed): icons + font atlases as 8-bit alpha C arrays, theme structs from tokens.json; NOTICE file
- [x] T-025 Key renderer v2 in `deck_core`: ground, rounded tile, tinted masks, three key kinds (value/toggle/action), roles, unavailable (unit-tested, Mac bench preview PNGs)
- [x] T-026a Key looks in the new design (deck_core): key_view_face (kind/role/icon per key, pending/confirm/offline defaults), sd_draw_face, EMPTY + accent
- [x] T-026b Firmware uses the new look (owner checked on the deck 2026-12-03) (+ setup-mode keys); theme North Woods until T-027
- [x] T-027 Theme setting (North Woods / Riso Paper) in settings + page
Owner feedback 2026-12-03 (M3 accepted: setup hold test passed; new look checked on the deck):
- [x] T-028 Unit on the number for value keys ("4.2 kW"); the label holds just the name
- [x] T-029 Labels shrink to 10 / 9 px before being cut off (DEN DOOR, ENTRANCE fit)
- [x] T-030 Key 1 or 15 pressed while the other is held runs no action (setup hold)
- [x] T-031 Riso Paper is the default theme; new "Automatic" theme (light while sun.sun is above the horizon, dark after sunset): config, JSON, page (deck_core + web)
- [x] T-031b ESP32: follow sun.sun for the Automatic theme and redraw every key when it switches
- [x] T-033 Firmware size (ADR-012): new flash layout (two 3.4 MB app slots + 1 MB storage, settings kept), size build settings; 1.36 MB -> 1.13 MB (tech lead, board-checked)
- [x] T-034 Riso Paper colors tuned for the deck's screen (owner: orange looks brown, cream looks gray); swatch picks from the owner, possibly with the designer
- [x] T-032 Settings page: warn while typing when a label will be cut off on the key (shows what will be drawn)

## Milestone 5: More key types + easier key editing (rough)
**Demo:** On the settings page, pick a Switch key (switch, helper, fan, automation) or a Run key (scene, script,
button) and it works on the deck. Drag keys around the grid, and copy/paste them with a right click (long press on a
phone). Owner 2026-12-03: "slide in the low-effort ones early"; tech lead picks the order.
- [x] T-035 deck_core: "switch" kind (toggle switch / input_boolean / fan / automation, power icon) and "run" kind
  (scene / script turn_on, button / input_button press, sparkles icon)
- [x] T-035b Settings page: switch and run kinds (multi-domain entity search + validation)
- [x] T-036 Settings page key grid: drag a key onto another (empty: move; set up: ask replace / swap / cancel); right
  click (long press on phones) menu Copy / Paste / Clear, paste over a set-up key asks first; all in the draft until Save
- [x] T-037a Entity states carry the device class (door, motion, ...)
- [x] T-037b Status keys (display only): binary_sensor (door/window open/closed, motion, other), person / device_tracker (home)
- [x] T-040 Album art (ADR-013) part 1: box downscaler to a center-cropped 72x72 + art key face (dimmed + play icon
  when paused) in deck_core
- ~~T-041 Album art part 2: on-deck PNG/JPEG decode~~ built and tested, then parked by the owner (2026-12-03: too
  tight on RAM). Removed from the tree; it lives in commit 53a170b. See ADR-013 update.
- ~~T-042 / T-043~~ parked with it (draft in `~/.cache/deckhand-drafts/T-042/`)
- [x] T-044 Weather key (owner, 2026-12-03, like Elgato's weather plugin): condition icon + temperature + condition word
- [x] T-045 Weather tap: the next 12 hours as a small chart (temperature line, rain bars, high/low), back after 10 s
  (owner picked 12 h and 10 s). deck_core: streaming forecast parser + chart face
- [x] T-046 Weather firmware + settings page: fetch `weather.get_forecasts` (hourly) on tap; "Weather" in the kind list
- [x] T-055 Settings page redesign 1 (designer #5): themed page, deck bezel, look switch, connection rows, save bar
- [x] T-056 Settings page redesign 2: key editor (preview header, automatic entity check, fit badge, Press it now)
- [ ] T-057a Device status endpoint (HA live, Wi-Fi signal, boot id)
- [ ] T-057b Settings page redesign 3: status chips, offline banner, signal, saving modal, drag looks
- [ ] T-058 Setup page redesign (three steps)
- [x] T-054 Designer state looks (PR #3): ring = on its way, blinking confirm, filled jammed, faded unavailable
- [x] T-052 / T-052b Vacuum key (owner HA: one robot vacuum): press starts it, or sends it home while cleaning; settings page kind
- [x] T-050 Settings page shows each key as the deck draws it (owner, 2026-12-03): device serves key previews as JPEG
- [x] T-051 Settings page grid uses the previews (live state, theme, unsaved edits)
- [x] T-047 / T-048 / T-049 / T-049b Thermostat key + thermostat page (owner approved the mock-up, 2026-12-03); on the deck,
  owner tested on the deck 2026-12-04: works. Key: inside temp + mode. Tap: the
  whole deck becomes the thermostat. Row 1: Back, inside temp, humidity, heating/cooling/idle, fan (tap cycles fan
  modes). Row 2: minus, target temperature one giant digit per key ("6" "8" "° HEAT TO"), plus; in auto (heat_cool)
  the middle shows HEAT 66° and COOL 74°, tapping one picks which minus/plus changes. Row 3: Heat, Cool, Auto,
  Off, Eco (toggles the energy preset). Changes show at once, sent to HA after a short pause; back after a minute
  idle.
- [x] T-039 / T-039b Cover keys: garage door / gate / door ask before opening (second press, like unlock); blinds open, close, stop; Try press asks "Really open ...?"
- [x] T-038 Picking an entity fills in its Home Assistant name as the label, shortened to fit ("Good Night", not "GOOD_NIGH")

## Later (owner-approved roadmap, 2026-12-01; in this order)
1. Install from the browser (ESP Web Tools: flash the firmware from a web page, no developer tools)
2. ~~Scene and script keys~~ (done early as T-035 "run" keys)
3. ~~"Everything locked?" key~~ dropped by the owner (2026-12-03)
4. ~~Sonos album art on the play key~~ parked: on-deck decoding is too tight on RAM (see "Idea: HA companion")
5. Tap / double-tap / hold actions; pages of keys (hold for a brightness/color mini page)

### Idea: HA companion (owner, 2026-12-03; not scheduled)
A small Home Assistant companion (custom integration, or an app/add-on) that does the heavy image work on the HA
machine and hands the deck finished, key-sized pictures: album art already shrunk to 66x66 (the deck draws it with
T-040's art look), and camera snapshots cut into key tiles for a camera view. Decide integration vs add-on first.

## V2: macOS app (pinned by the owner 2026-12-01; features to be planned later)
**V1** = the ESP32 implementation, done and accepted by the owner. **V2** = a separate macOS app that does the
ESP32's job on a Mac (Stream Deck plugged into the Mac), for people who want better Home Assistant integration than the
native Stream Deck software gives them. Eventual goal: publish on the Mac App Store. Small audience, which is fine.
Notes: `deck_core` stays pure C so the app can reuse it (the Mac bench tools already do). Check App Store sandbox
rules for USB/HID access before choosing the app's stack.

## Parking lot (ideas, not scheduled)
Owner ideas 2026-12-03 (feasibility notes from the tech lead; RAM, ~240 KB free at boot and no PSRAM, is the limit):
- **HA Bluetooth proxy (setting, off by default):** speak the ESPHome native API so HA adopts the deck as a proxy;
  passive first (forward advertisements), active connections later. ~300-500 KB flash, ~60-80 KB RAM; Wi-Fi and
  BLE share the radio, so measure press latency (ADR-008) with it on.
- **More device kinds:** cheap (reuse toggle/action): switch, input_boolean, fan on/off, automation on/off, scene,
  script, button; display only: binary_sensor (door/motion), person, any number sensor. Medium: cover (garage
  door/blinds: open/close/stop, "opening" look, confirm press), alarm panel (confirm), vacuum (start/dock). Bigger:
  climate (value key + a -/+/mode mini page; needs pages of keys), weather (value + icon).
- **Camera key + live view (stretch):** key shows `/api/camera_proxy/<camera>?width=72&height=72` (HA scales the
  snapshot); tap = whole-deck view: fetch a 360x216 snapshot, decode one key-row band at a time (~80 KB), re-encode
  15 tiles, send; loop at an estimated 2-5 fps until any key is pressed. Prototype first: it sets the RAM budget.
- Updates over Wi-Fi (OTA)
- Live solar sparkline key; weather key; thermostat / fan / cover keys
- Alerts take over a key (doorbell, washer done, door left open)
- Night mode (auto-dim, follow an HA bedtime switch, off when away)
- Deck as an HA device (brightness, current page, key-press events for automations)
- Animated states (locking spinner, playing pulse); screensaver (big clock / color drift); whole-deck pictures (360x216)
- Themes; backup/restore settings file; status key when Wi-Fi/HA is down; second deck support
