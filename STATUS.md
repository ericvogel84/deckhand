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
- M2 (Home Assistant): T-007..T-010 done; **owner confirmed the M2 demo on the Mac** (real deck + real HA). T-011 (ESP32 Wi-Fi/HTTP firmware) code done + reviewed; needs the board.
- T-006 ESP32 USB host glue: code done + reviewed (2 attempts); **waiting for the board (ordered from Digi-Key) for the owner's hardware test**: one board test now covers M1 + M2: tasks/T-011.md "Manual check" (`bash tools/flash.sh`).

## Next up
- M3 planned (T-012..T-018, ADR-006). T-012..T-015 done; settings page done incl. owner extras (T-016). Latency is now a priority (ADR-008): next T-017 presses jump the line + timing logs, T-018 press feedback, T-019 instant updates; then T-020..T-023 board-side M3. Emulator trial (capped) still pending. Board-side tickets renumbered T-016..T-019

## Open questions for the owner
- Emulator (espressif/esp-emulator): cannot test USB host/Stream Deck (it only emulates USB device mode), but could test Wi-Fi/HA/web server/NVS. Suggested: short capped trial after T-014, before the board-side M3 tickets (T-020..T-023).
- License before going public (MIT suggested)

## Waiting on the owner
- Add `wifi_ssid` / `wifi_password` (2.4 GHz) to ~/.config/deckhand/deckhand.conf before the board test
- ESP32-S3-USB-OTG board ordered (Digi-Key). Also needed: a 5 V USB-A power brick for the board's USB_DEV plug, and a Micro-USB cable to the Mac for flashing/logs

## Notes
- M4 (icons) + roadmap + parking lot agreed with owner (PLAN.md, ADR-007).
- Real config (HA URL/token, key layout) lives at `~/.config/deckhand/deckhand.conf` (outside the repo, mode 600; developer agents are denied access). HA is at http://homeassistant.local (port 80; `homeassistant.local` doesn't resolve from the Mac).
- Run the M2 Mac demo: quit the Elgato app, then `bash tools/bench/build_ha.sh && ~/.cache/deckhand-bench/ha_bench`
- Re-run the Mac bench anytime: quit the Elgato app, then `bash tools/bench/build.sh && ~/.cache/deckhand-bench/bench 120`
- Backup: private GitHub repo https://github.com/ericvogel84/deckhand (owner plans to make it public for the HA community; pick a license first, MIT suggested)

## Risks / lessons
- Desktop Chrome headless will not go below 500 px wide; check phone layouts with a 375 px iframe wrapper.
- macOS ships bash 3.2: no empty-array expansion under `set -u` (use `${a[@]+"${a[@]}"}`), no `mapfile`, etc. Check test scripts against it.
- ESPDeck reports Stream Deck startup surge resetting the board: watch power on board day (ADR-007).
- Firmware build files: ESP-IDF evaluates component CMakeLists once in script mode with the repo as binary dir; never generate files there without `if(NOT CMAKE_BUILD_EARLY_EXPANSION)`.
- Owner builds with real secrets use a separate build dir (tools/flash.sh → ~/.cache/pio-build/deckhand-owner; developer agents denied).
- Running `delegate.sh` directly from the network volume sometimes fails with "permission denied"; run it as `bash ~/.claude/skills/delegate/delegate.sh ...`.
- Repo is on a volume that can't execute binaries → builds go to ~/.cache/pio-build/deckhand (set in platformio.ini).
- ESP32 USB host driving the Stream Deck is unproven; M1 decides ESP32 vs Raspberry Pi.
- Firmware uses ESP-IDF 6.1.1 (PlatformIO default). Newer than most online examples; watch for API differences.
- Dev handled an unexpected env problem with a fragile workaround (symlink to temp). Tickets should state the build/test environment facts up front.
- When hardware is involved, verify vendor-board details (e.g. VBUS power) before recommending purchases.
