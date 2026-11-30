# Project brief

_Written by the tech lead from the owner's interview. Plain language. The owner approves changes._

## The problem
An Elgato Stream Deck (15-key MK.2) only works while the Elgato app runs on a computer. The owner wants it as a
standalone smart-home control panel that works with no computer involved.

## Who it's for
The owner and their household. The deck sits in a room away from the Home Assistant server.

## What v1 lets you do (must-haves)
- **Status tiles:** keys show live Home Assistant info, such as solar production (number), lock state (locked/unlocked) and light on/off.
  They update on their own when things change.
- **Sonos controls:** keys for play/pause, next/previous and volume up/down on a Sonos speaker (via Home Assistant).
- **Press to act:** pressing a status tile toggles it where that makes sense (light on/off, lock/unlock).
- **Set up from a web page:** the device serves a small settings page on the home network for choosing Wi-Fi, the
  Home Assistant address and token, and what each of the 15 keys shows and does. No re-flashing needed to change the layout.

## Nice to have (later)
- Sonos album art as a key image.
- Over-the-air firmware updates (no USB cable).
- Icons per key.

## Explicitly NOT in v1
- Multiple pages or folders: one 15-key page only.
- Battery power or a 3D-printed enclosure.

## Where it runs / who uses it
- An **ESP32-S3** microcontroller plugs into the Stream Deck by USB, runs on wall power and joins home Wi-Fi.
- It talks to Home Assistant, which runs on a Pi or mini-PC elsewhere in the house.
- **Fallback:** if the ESP32-S3 can't drive the Stream Deck reliably (proved or disproved in milestone 1),
  we switch to a Raspberry Pi. The Home Assistant and settings-page design stays the same.

## Data & privacy
- The device stores the Wi-Fi password and a Home Assistant long-lived access token in its own flash memory. They are entered on
  the settings page and never stored in the code or the repo.
- The AI models that build this will see entity names (e.g. `lock.front_door`). The owner approved this.

## Integrations & accounts
- Home Assistant (WebSocket API, long-lived access token). Sonos goes through Home Assistant's existing integration.
- No cloud services and no paid APIs.

## Budget / constraints
- Hardware up to about $75 (ESP32-S3 board plus power for the Stream Deck, e.g. a powered USB hub if needed).
- Developer agents can't touch the hardware, so the owner flashes the board and reports what happens at each hardware step.

## How we'll know it works
With the computer off, the Stream Deck plugged into the ESP32 shows live solar output and lock state.
Pressing keys controls Sonos playback and volume, and the layout can be changed from a phone's browser.
