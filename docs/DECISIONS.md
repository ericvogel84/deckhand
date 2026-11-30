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
