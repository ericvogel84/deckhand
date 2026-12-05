# deckhand

Firmware that turns an Elgato Stream Deck (15 keys) into a stand-alone Home Assistant control panel. An
ESP32-S3 board plugs into the deck's USB cable and talks to Home Assistant over Wi-Fi. No computer and no Elgato
app are needed.

![The settings page](docs/design/previews/settings/desktop-riso.png)

## What it does
- **Live keys:** solar power and energy, locks, lights, switches, doors and motion, garage doors, the weather, the
  thermostat, a robot vacuum, and Sonos (or any media player) controls. Keys update the moment Home Assistant
  changes.
- **Press to act:** toggle a light, lock or unlock (press twice to unlock), open the garage (asks first), run a
  scene or script, play/pause and change the volume.
- **Full-deck pages:** tap the weather key for the next 12 hours, or the thermostat key for a thermostat page.
- **Two looks:** Riso Paper (light) and North Woods (dark), or Automatic, which follows sunrise and sunset.
- **Set up from your phone:** with no Wi-Fi saved, the deck makes its own Wi-Fi network and shows its name and
  password on the keys. A three-step page then gets it onto your Wi-Fi and Home Assistant.
- **Settings page:** at `http://deckhand.local/`, it shows your keys as the deck draws them. Pick a type and an
  entity for each key, drag keys around, and press Save.

## Hardware
- **Elgato Stream Deck:** 15 keys, either the Original V2 (USB id 0x006D) or the MK.2 (0x0080).
- **Espressif ESP32-S3-USB-OTG board:** its USB-A host port powers the deck (about 500 mA). The firmware switches
  that power on (see `src/board_otg.c`).
- **Power:** a USB power supply for the board.

## Build and flash
Install [PlatformIO](https://platformio.org/), then:

```sh
pio run -e esp32s3 -t upload        # build and flash
pio device monitor -e esp32s3       # watch the log
```

On first start the deck enters setup mode:
1. Join the `deckhand-XXXX` network shown on the keys.
2. Open the page it points you to.
3. Pick your Wi-Fi, then enter your Home Assistant address and a long-lived access token. The page explains
   where to get the token.

Hold keys 1 and 15 for 5 seconds to return to setup mode later.

**Optional, for development:** put your settings in a file outside the repo (see `tools/webdev/demo/demo.conf`
for the format) and flash with `bash tools/flash.sh path/to/your.conf`. The file is baked into that build only.
Never commit it.

## Develop without the hardware
- `pio test -e native`: unit tests for the pure C core (`lib/deck_core`). They run on your computer.
- `node --test tests/web/`: tests for the settings page logic.
- `bash tools/webdev/demo/run.sh`: the real settings page against a fake Home Assistant with a made-up home, at
  http://127.0.0.1:18301/.

## Layout
- `lib/deck_core/`: Stream Deck protocol, key drawing, JPEG encoding, Home Assistant parsing and the settings API.
  It is pure C99, with no ESP-IDF.
- `src/`: ESP-IDF glue (USB host, Wi-Fi, web server, Home Assistant websocket, settings storage).
- `web/`: the settings and setup pages. They are self-contained and served from flash.
- `docs/`: the brief, plan, decisions (`DECISIONS.md`) and the design system (`docs/design/`).
- `tests/`, `tools/`: tests, the dev server, asset and preview generators.

## How it was built
The project was built by AI agents, with a human owner deciding what to build and testing on the hardware. Claude
acted as tech lead (tickets, tests, review) and a separate coding agent wrote most of the code. `AGENTS.md`,
`CLAUDE.md` and `tasks/` are that workflow's files, kept for anyone curious.

## License
MIT. See [LICENSE](LICENSE). Not affiliated with Elgato or Home Assistant.
