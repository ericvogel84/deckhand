# Decisions (ADR log)

Short records of decisions that shouldn't be re-argued. Newest at the bottom.

## ADR-000: Team setup
- **Decision:** Claude (Claude Code) is tech lead/PM/reviewer. The opencode `coder` agent (see opencode.json) implements tickets, with `senior` as the escalation.
- **Why:** Saves Claude usage for planning and review; the open models are cheap for implementation.
- **Consequence:** Tickets must be self-contained and tests are written before the code.

<!-- ## ADR-001: Stack
- Decision:
- Alternatives considered:
- Why: -->

## ADR-001: Stack (2026-11-30)
- **Decision:** ESP32-S3 firmware in C using **ESP-IDF** (Espressif's official framework), built with **PlatformIO**.
  Pure logic (Stream Deck protocol, key rendering, config/HA message parsing) lives in a hardware-free library
  (`lib/deck_core`) that is unit-tested on the Mac with PlatformIO's `native` environment + Unity.
  Hardware: ESP32-S3-DevKitC-1 N16R8 + USB-C OTG adapter with power pass-through + 5V/2A supply.
- **Alternatives considered:** Arduino-ESP32 (simpler, but weak USB-host support, which is our riskiest part);
  plain `idf.py` without PlatformIO (fine, but harder install and no built-in host test runner);
  Raspberry Pi + Python (most reliable; kept as the fallback if the M1 spike fails).
- **Why:** USB host on the ESP32-S3 is best supported and documented in ESP-IDF. PlatformIO installs toolchains
  automatically and gives us Mac-side tests, so the developer's work can be verified without hardware.
- **Consequence:** Anything touching USB/Wi-Fi/hardware can only be compiled, not tested, by the team; the owner
  flashes and reports. Keep hardware glue thin and push logic into `lib/deck_core`.

## ADR-002: Hardware revised to ESP32-S3-USB-OTG board (2026-11-30)
- **Decision:** Use Espressif's **ESP32-S3-USB-OTG** dev board instead of DevKitC-1 + OTG adapter.
- **Why:** Research while making the shopping list: the DevKitC-1's native USB port does not supply 5V to a
  connected device, and phone-style OTG pass-through adapters are unreliable with it. The USB-OTG board has a
  real USB-A host port with switchable, current-limited (~500 mA) power, designed for exactly this.
- **Consequence:** No PSRAM (fine for 72x72 key images). Firmware must enable host-port power via the board's
  GPIOs (T-004). Fallback if 500 mA is not enough for the deck: DevKitC-1 + USB-A breakout with external 5V.

## ADR-003: Owner's deck is the Stream Deck "Original V2" (2026-11-30)
- **Finding:** The owner's Stream Deck reports USB product ID 0x006D ("Original V2"), not 0x0080 (MK.2).
- **Decision:** Support both IDs. They are the same 15-key, 72x72 JPEG, 180°-rotated protocol; all `deck_core` code applies unchanged.
- **Evidence:** T-005 Mac bench test drove the real deck end-to-end (reset, brightness, 15 key images, key presses) successfully.
- **Consequence:** T-006 (ESP32 USB glue) must match either product ID.

## ADR-004: ESP32 USB host via the `espressif/usb` component (2026-11-30)
- **Decision:** Use Espressif's USB Host library (`espressif/usb` 1.6.x, a managed component since ESP-IDF v6) directly,
  talking raw HID reports to the deck (SET_REPORT control transfers for feature reports, interrupt OUT for images,
  interrupt IN for keys). No HID class driver: we already have the protocol in `deck_core`.
- **Board config (ESP32-S3-USB-OTG user guide):** GPIO13=0, GPIO12=1 (host port powered from USB_DEV), GPIO17=1 (500 mA limiter),
  GPIO18=1 (USB to host port); GPIO21 = over-current. Flash 8 MB (fixed `platformio.ini`/`sdkconfig.defaults`, was 16 MB).
- **Risks:** (1) The deck is a high-speed USB device; the ESP32-S3 host is full-speed only. USB 2.0 requires high-speed
  devices to work at full speed, but this is the M1 feasibility question. (2) The deck may request up to 500 mA, exactly the port
  limit; start at 50% brightness and watch over-current. Fallback for either: ADR-002's fallback / Raspberry Pi.

## ADR-005: Milestone 2 built Mac-first, HA REST polling (2026-11-30)
- **Decision:** All Home Assistant logic (config, state parsing, service calls, key behavior) lives in `deck_core` and is
  demoed first by the Mac bench tool (libcurl) on the real deck + real HA, before the ESP32 board arrives. The ESP32 port
  is then a thin Wi-Fi/HTTP ticket. Owner approved (2026-11-30).
- **HA link:** REST API with a long-lived access token: `GET /api/states/<entity_id>` per key every 2 s (about 11
  small requests per cycle; `GET /api/states` for everything is too big for the ESP32's RAM), and
  `POST /api/services/<domain>/<service>` with `{"entity_id": ...}` for presses. WebSocket push can come later if 2 s feels slow.
- **Config:** a simple `key = value` text file. The real one lives **outside the repo** at `~/.config/deckhand/deckhand.conf`
  (mode 600, holds the token) so the developer agent can never read it; `deckhand.conf.example` in the repo uses made-up IDs. M3 replaces the file with
  the settings page + NVS, using the same format.
- **JSON:** vendored cJSON (MIT) in `deck_core/third_party`, same code on the Mac and the ESP32.
- **Privacy:** real entity IDs and the token stay in the git-ignored config; tests and examples use made-up IDs, since code
  is sent to third-party models.

## ADR-006: Milestone 3 settings page design (2026-12-01)
- **Owner choices:** setup Wi-Fi network is protected by a random password shown on the deck's keys; the settings page on
  the home network has **no login**; entities are picked from a **searchable dropdown** (friendly names).
- **Memory:** the board has ~320 KB RAM (8 MB is flash). The entity list is never held on the device: the device asks HA
  for a filtered list via `POST /api/template` (only `sensor/light/lock/media_player`, id + friendly name) and streams the
  answer to the browser in ~2 KB chunks; the browser builds the dropdown. The token never reaches the browser.
- **Storage:** the settings stay in the existing `key = value` text format (T-007 parser) and are saved as one NVS blob;
  `deck_config_format` writes it back. Changes apply live, no reboot (Wi-Fi changes reboot).
- **Web API (JSON, cJSON):** the page talks to the device with small JSON requests; secrets are write-only (never sent
  back; empty = keep). The page is one static HTML/JS file embedded in the firmware.
- **Mac first again:** a Mac dev server (`tools/webdev`) implements the same API against the real HA so the owner tries
  the page in a browser before the ESP32 version exists.
- **Default (owner may change):** setup mode starts when no settings are saved, or when keys 1 and 15 are held for 5 s.
  A temporary Wi-Fi outage never switches to setup mode by itself.

## ADR-007: Lessons from ESPDeck; icons approach; roadmap (2026-12-01)
- **ESPDeck** (github.com/jangellx/ESPDeck, MIT): ESP32-S3 + Espressif USB host HID drives Stream Decks (lists the
  Original V2). It is HomeKit-only and needs a Mac running at all times; owner rejects any runtime Mac dependency, so we
  keep the direct ESP32 -> Home Assistant design. Their board: DevKitC-1 N16R8 (8 MB PSRAM) + powered OTG adapter,
  deck fed from a 2 A+ supply. They report the deck's startup surge resetting the board / deck stuck on the logo.
- **Board:** stay on the ESP32-S3-USB-OTG (ordered). Their setup is our fallback if the 500 mA host-port limit
  bites (small ticket: skip host-power GPIOs, enable PSRAM). Owner: wait and see, no backup ordered.
- **Icons (M4):** Material Design Icons (HA's set, Apache-2.0), chosen in the settings page, optionally per state.
  The **browser** rasterizes the chosen icon to a small 1-bit bitmap and uploads it (no Mac, tiny flash/RAM cost);
  the device tints it by state and adds the label. No PSRAM needed.
- **Roadmap:** owner approved the "Later" list in PLAN.md and the parking lot.

## ADR-008: Latency is a priority (2026-12-01)
- **Goal (owner):** the key reacts visibly in **< 50 ms** of a press; the press reaches HA within ~50 ms of our own time;
  key images show confirmed HA state as soon as HA knows it. Device/radio time (Z-Wave locks etc.) is outside our control.
- **Measured:** HA REST round trip ~6 ms from the Mac (LAN). ESP32 Wi-Fi expected ~10-40 ms.
- **Fixes, in order:** presses never wait behind a status poll; timing logs; press feedback with *pending* looks
  (never claim "LOCKED" before HA reports it; revert after a timeout); HA WebSocket `subscribe_entities` limited to the
  configured entities (NOT `subscribe_events`: 300+ sensors would flood the board), service calls over the same
  connection, 2 s polling as fallback. Expected extra RAM ~15-25 KB; measure on the board.

## ADR-009: Full-speed workarounds for the deck on the ESP32-S3 (2026-12-02, board test)
- **Finding:** At full speed the deck still reports high-speed endpoint sizes: interrupt IN 512, OUT 1024. Its IN really
  sends 512-byte packets; it accepts 64-byte OUT packets. The S3's USB FIFO is ~800 bytes in total.
- **Decision:** `CONFIG_USB_HOST_HW_BUFFER_BIAS_IN` (IN limit ~596 bytes) and clamp the OUT endpoint's MPS to 64 in the
  host's cached config descriptor before claiming the interface (`deck_usb.c`). Main task stack 8 KB -> 16 KB (overflowed
  on first real draw). Read errors now flush + clear the IN endpoint so key reading recovers.
- **Result:** keys draw, presses arrive (press-to-redraw ~67 ms). A brief over-current flag at deck power-up, no cut-off.

## ADR-010: Settings live in NVS; applying = save + restart (2026-12-02)
- **Decision:** The device keeps its settings text in NVS (namespace `deckhand`, blob `conf` + u32 `seed`). Boot picks
  saved vs built-in with `settings_plan` (deck_core): a re-flash with a *changed* built-in file wins (seed hash differs),
  otherwise saved settings win. Applying new settings from the web page = save + restart ~1 s later.
- **Why restart:** the WebSocket subscription, Wi-Fi and HA client are all set up from the settings at boot; a restart
  (~4 s) re-runs that one well-tested path instead of adding live teardown/rebuild for each. Revisit if the owner finds
  the pause annoying when editing keys. **Supersedes** ADR-006's "changes apply live, no reboot".

## ADR-011: Key look follows docs/design (North Woods / Riso Paper); format decisions (2026-12-02)
- **Adopted:** `docs/design/DESIGN.md` + `tokens.json` (owner's design session) replace the M1 look (solid color + 8x8
  font, T-003). T-003 stays as history; the new renderer is new tickets (M4 "Key look", PLAN.md). `tokens.json` is
  the source of truth for colors/geometry; C code is generated from it, never hand-copied.
- **Asset format:** a Mac-side script (Python + Pillow/FreeType, run by the tech lead, output committed) rasterizes
  icons and fonts into C arrays in `deck_core`: 8-bit alpha masks, row-major, one byte per pixel. Fonts: one atlas per
  **discrete** size (labels 14/12/11 px, values 36/30/24/20 px) with per-glyph width, advance, and baseline offset;
  "shrink to fit" = the largest discrete size that fits, then truncate. Charset: label `A-Z 0-9 space . - % ° / k W h`,
  value per spec. Icons at 36 and 44 px. Font/icon source files are not committed (fetched by the script, pinned by
  URL + SHA-256); attribution in `NOTICE`.
- **Render path:** pure C in `deck_core`: 72x72 RGB888 buffer (as today) -> ground -> rounded tile (anti-aliased
  corners via coverage) -> alpha-blend masks tinted with theme colors -> existing 180° rotate + JPEG (tje quality 3,
  which encodes 4:4:4, so no chroma smear on colored text). A theme is a const struct generated from tokens.json.
- **Budget (measured 2026-12-02):** firmware 1.11 MB of the 1.5 MB app partition before T-021; assets estimated
  < 120 KB. Contrast checked from tokens.json: every pair >= 4.1:1 (WCAG formula), matches the spec's claim.
- **Icon weight (2026-12-02):** icons are rasterized at the font's master axes `opsz=24, wght=700` (FILL=1), not
  the spec's wght 600: any in-between axis value is interpolated and leaves visible seams inside filled shapes
  (checked at 36/44 px). 700 is slightly bolder than the spec, which suits 2-ft viewing.
- **Icons vs ADR-007:** the spec's fixed Material Symbols set becomes the **default icon per key kind**. ADR-007's
  browser-picked per-key icons (M4 later) will upload the same 8-bit alpha mask format; that needs more than the
  24 KB NVS partition (revisit partition table then).

## ADR-012: Flash layout and firmware size (2026-12-03)
**Context:** the firmware reached 1.36 MB of the stock 1.5 MB single-app slot, while the board has 8 MB of flash.
The owner asked for room for future features. Measured (cumulative, clean builds): -Os -103 KB, silent asserts
-53 KB, common certificate bundle -50 KB, no IPv6 -24 KB, no WPA2-Enterprise ~0. Our own code is small: deck_core
without assets ~30 KB; icons + fonts 92 KB; Wi-Fi, TCP/IP and TLS (~750 KB) are the fixed cost of being on Wi-Fi.
**Decision:**
- `partitions.csv`: nvs unchanged (0x9000, 24 KB, so saved settings survive), otadata, two 3.4 MB app slots
  (ota_0/ota_1, ready for updates over Wi-Fi), 1 MB `storage` reserved (icon library or other data later).
- `sdkconfig.defaults`: optimize for size, silent asserts, common root certificates (https HA URLs still work for
  nearly every public certificate), IPv6 off, WPA2-Enterprise off. Result: 1.13 MB in a 3.4 MB slot (31%).
- Budget (tests/firmware/size_check.sh): firmware under 1.8 MB, about half a slot, so an update over Wi-Fi always
  fits. Raise it on purpose here, not silently.
**Not done (not worth it now):** a size refactor of our code (tens of KB at most); a lower log level (logs are how
the board is debugged); dropping mDNS (37 KB) or the setup page (19 KB).
**Later:** icons/fonts as 4-bit alpha + run-length coding (92 KB -> roughly 25-35 KB), worth doing with the icon
library (ADR-007), which should live in `storage`, not the app.
**Switching an existing board:** `pio run -t upload` writes the new table, otadata and app (to 0x20000); settings
in nvs are kept (board-checked 2026-12-03). Changing sdkconfig needs a clean build dir: PlatformIO kept a stale
certificate bundle until the build folder was deleted.

## ADR-013: Album art on the play/pause key (2026-12-03)
**Context:** roadmap #4. The owner's Sonos reports `entity_picture` = `/api/media_player_proxy/<entity>?token=...`
(an entity token in the URL, no auth header needed). The image is whatever the music service gives: Sonos returned
a 400x400 **PNG of 276 KB**; other services give JPEGs. Home Assistant cannot resize media-player art. The board,
idle with the owner's settings, has ~100 KB heap free and a 56 KB largest block (no PSRAM).
**Decision:**
- Fetch the picture over the HA base URL with the existing HTTP client, **streaming**: never hold the file.
- Decode while streaming with vendored, permissively licensed decoders in deck_core (so the Mac tests run them):
  **pngle** (MIT) on **miniz's tinfl** (public domain) for PNG, **TJpgDec** (ChaN, BSD-style) for JPEG. Each decoded pixel
  goes into a **box downscaler** to a center-cropped 72x72 RGB image (15.5 KB).
- Memory: PNG inflate needs a 32 KB window + ~11 KB state; allocated only during a decode and freed after. If the
  largest free block is too small, skip the art (the key keeps its normal look) and log it. Keep one 72x72 art
  buffer only while there is art to show.
- Look: art fills the key's rounded tile. Playing: the art as is. Paused or idle: the art dimmed with the play icon
  on top. No art / unavailable / failure: today's look. Fetch again only when `entity_picture` changes.
**Rejected:** asking the owner to add an HA image/template entity that resizes (setup burden); a full-size decode
buffer (400x400x3 = 480 KB, no PSRAM).
**Update 2026-12-03 (owner): parked.** The decoder worked (owner's real 400x400 Sonos PNG decoded correctly on the Mac,
peak 46 KB) but that leaves ~10 KB of the 56 KB largest free block, and free memory moves as the deck runs, so the
art would fail unpredictably. The decoder (T-041) was removed from the tree and is kept in commit 53a170b. T-040's
downscaler and art look stay: if a future HA companion sends pictures already at key size, the deck needs no decoding.

## ADR-014: Settings page size budget 128 KB (2026-12-04)
**Decision:** `web/settings.html` + `web/settings.js` together stay under 128 KB (was 96 KB, before that 60 KB).
`web/setup.html` is separate. **Why:** the designer's settings-page redesign (`docs/design/SETTINGS-PAGE.md`, T-055..T-057)
took the page to 88.8 KB after part 1. The limit was ours, not the device's: the files are embedded in the app image
and served straight from flash with no RAM copy (ADR-012 leaves ~2.4 MB of app slot free), and 128 KB loads in well
under a second on the home Wi-Fi. The cost is flash and load time, so the budget stays a guard against bloat.
**Still true:** no external resources, no font files, no images in the page (key pictures come from the device).

## ADR-015: Public repo is a scrubbed copy; MIT license (2026-12-04, owner)
**Decision:** The project is shared as `ericvogel84/deckhand` (public 2026-12-05; this repo was renamed `deckhand-private`).
It carries main's full history run through git-filter-repo: the owner's HA LAN address, home folder path and two
sample entity ids replaced, author email mapped to the GitHub noreply address. License MIT (owner's pick).
**Why:** old commits held the HA LAN address. Rewriting this repo in place can't remove it: GitHub keeps old
commits reachable through the PRs. A separate repo keeps this one, its PRs and the designer's branches intact.
**How to update:** `bash tools/publish.sh` (scan only), then `bash tools/publish.sh --push`. The scrub lists live in
`~/.config/deckhand/publish-*.txt`, outside the repo. Scrubbing is deterministic, so pushes fast-forward.
