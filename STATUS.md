# STATUS

_Last updated: 2026-11-30 by tech lead_

**Current milestone:** M1 — Hello, Stream Deck (feasibility test)

## Done
- Kickoff: brief, stack (ADR-001), plan, AGENTS.md
- T-001 walking skeleton (native tests + ESP32-S3 firmware build)
- ADR-002: hardware switched to ESP32-S3-USB-OTG board; GitHub backup repo created
- T-002 Stream Deck MK.2 protocol (`deck_core/streamdeck.h`): key reports, image/brightness/reset packets, key diffing
- T-003 key image rendering (`deck_core/key_image.h`): color + 1–3 line text label, 180° rotation
- T-004 JPEG encoding (`deck_core/key_jpeg.h`, vendored TinyJPEG): text keys ~2.5–4.5 KB; encoder needs ~4.5 KB stack
- T-005 Mac bench test (`tools/bench`, hidapi): **owner confirmed on the real deck** — protocol, images and key presses all work. Deck is the "Original V2" (PID 0x006D, same protocol; ADR-003)

## In progress
-

## Next up
- T-006 ESP32 USB host glue — reuse `sd_draw_key` with a USB-host write callback; match PID 0x0080 or 0x006D. Blocked on the board arriving ( must enable the board's host-port power GPIOs, see ADR-002)

## Open questions for the owner
- License before going public (MIT suggested)

## Waiting on the owner
- Buy hardware: Espressif ESP32-S3-USB-OTG board + 5V/2A USB-A power brick + USB-C-to-USB-A adapter (see ADR-002)
- Later: flash T-001 and confirm `deckhand 0.1.0 booting` in the serial monitor

## Notes
- Re-run the Mac bench anytime: quit the Elgato app, then `bash tools/bench/build.sh && ~/.cache/deckhand-bench/bench 120`
- Backup: private GitHub repo https://github.com/ericvogel84/deckhand (owner plans to make it public for the HA community; pick a license first, MIT suggested)

## Risks / lessons
- Running `delegate.sh` directly from the network volume sometimes fails with "permission denied"; run it as `bash ~/.claude/skills/delegate/delegate.sh ...`.
- Repo is on a volume that can't execute binaries → builds go to ~/.cache/pio-build/deckhand (set in platformio.ini).
- ESP32 USB host driving the Stream Deck is unproven; M1 decides ESP32 vs Raspberry Pi.
- Firmware uses ESP-IDF 6.1.1 (PlatformIO default). Newer than most online examples; watch for API differences.
- Dev handled an unexpected env problem with a fragile workaround (symlink to temp). Tickets should state the build/test environment facts up front.
- When hardware is involved, verify vendor-board details (e.g. VBUS power) before recommending purchases.
