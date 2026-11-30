# STATUS

_Last updated: 2026-11-30 by tech lead_

**Current milestone:** M1 — Hello, Stream Deck (feasibility test)

## Done
- Kickoff: brief, stack (ADR-001), plan, AGENTS.md
- T-001 walking skeleton (native tests + ESP32-S3 firmware build)
- ADR-002: hardware switched to ESP32-S3-USB-OTG board; GitHub backup repo created
- T-002 Stream Deck MK.2 protocol (`deck_core/streamdeck.h`): key reports, image/brightness/reset packets, key diffing

## In progress
-

## Next up
- T-003 key image rendering (no hardware needed)
- T-004 USB host glue (needs the board; must enable the board's host-port power GPIOs, see ADR-002)

## Open questions for the owner
- License before going public (MIT suggested)

## Waiting on the owner
- Buy hardware: Espressif ESP32-S3-USB-OTG board + 5V/2A USB-A power brick + USB-C-to-USB-A adapter (see ADR-002)
- Later: flash T-001 and confirm `deckhand 0.1.0 booting` in the serial monitor

## Notes
- Backup: private GitHub repo https://github.com/ericvogel84/deckhand (owner plans to make it public for the HA community; pick a license first, MIT suggested)

## Risks / lessons
- Repo is on a volume that can't execute binaries → builds go to ~/.cache/pio-build/deckhand (set in platformio.ini).
- ESP32 USB host driving the Stream Deck is unproven; M1 decides ESP32 vs Raspberry Pi.
- Firmware uses ESP-IDF 6.1.1 (PlatformIO default). Newer than most online examples; watch for API differences.
- Dev handled an unexpected env problem with a fragile workaround (symlink to temp). Tickets should state the build/test environment facts up front.
- When hardware is involved, verify vendor-board details (e.g. VBUS power) before recommending purchases.
