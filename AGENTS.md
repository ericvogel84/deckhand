# AGENTS.md — project rules (read by both the tech lead and the developer)

## Project
deckhand: firmware for an ESP32-S3 that drives an Elgato Stream Deck MK.2 (15 keys) over USB, without a computer,
as a Home Assistant control panel. Keys show live status (solar, locks, lights) and control lights/locks/Sonos.
Configured from a web page the device serves. Full detail: docs/BRIEF.md

## Stack
C (C99), ESP-IDF framework on ESP32-S3, built with PlatformIO. Unit tests: Unity via PlatformIO `native` env
(runs on the Mac). Reasons: docs/DECISIONS.md (ADR-001)

## Commands
| Purpose | Command |
|---|---|
| Install deps | automatic on first `pio` command |
| Run tests | `pio test -e native` |
| Lint / typecheck | `pio run -e esp32s3` (firmware build must succeed, `-Wall -Wextra` clean) |
| Run the app | `pio run -e esp32s3 -t upload && pio device monitor` (needs the board; owner only) |

## Layout
- `lib/deck_core/` — pure C logic, NO ESP-IDF includes (protocol, rendering, parsing). Must be unit-testable on the Mac.
- `src/` — ESP-IDF firmware glue (USB host, Wi-Fi, HTTP, NVS). Keep thin; push logic into `deck_core`.
- `tests/` — acceptance and unit tests (written by the tech lead)
- `docs/` — brief, plan, decisions
- `tasks/` — one file per ticket

## Conventions
- Small, readable functions; clear names over comments.
- Handle errors explicitly; never swallow exceptions silently.
- No secrets in code or the repo. Wi-Fi/HA credentials live on the device (NVS), or in a git-ignored file during M2.
- Bounded buffers only: always pass sizes, check returns, no unbounded `strcpy`/`sprintf`.
- You cannot access the hardware. Never claim hardware behavior works; say it compiles and needs an owner test.
- Prefer the standard library and the existing dependencies. New dependencies need a reason.

## Team roles
- **Tech lead (Claude):** plans, writes tickets and tests, reviews, commits. Owns `docs/`, `tasks/`, `tests/`, and the config files.
- **Developer (opencode agent):** implements one ticket at a time.

### Rules for the developer
1. Read the ticket fully, and stay inside its scope.
2. Never edit tests, docs, tasks, STATUS.md, AGENTS.md, CLAUDE.md, opencode.json, or `.env*`.
3. Never commit, push, or rewrite git history.
4. Never hard-code results to satisfy a test; implement the real behavior.
5. Run the test command before finishing, and end with the `## Report` block the ticket asks for.
