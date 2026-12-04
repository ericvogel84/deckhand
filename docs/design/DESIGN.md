# Key design spec (themes: North Woods + Riso Paper)

_From the owner's design session in Claude (chat), 2026-12-02. The owner picked the two palettes; layout choices
below are a proposal for the tech lead to fold into T-003. Machine-readable values: `tokens.json`. Pictures of
the example layout at native 72 px: `previews/`._

## Why it looks like this
Keys are 72×72 px on a ~14 mm screen, read from ~2 ft. At that distance one pixel is about the limit of normal
vision, so: no hairlines, gradients, shadows or small text. Big filled icons, one short word, and state shown by a
whole-tile color change. Every color passes at least 4:1 against what it sits on (most are 7:1 or better).

## Key anatomy (all coordinates in key pixels, before the 180° rotation)
1. Fill all 72×72 with `ground`.
2. Rounded tile at x=3,y=3, 66×66, radius 12: `tile` color when inactive, the key's `role` color when active.
3. Content, centered, kept 6 px inside the key edge:
   - **icon + label** (toggles and most actions): 36 px icon at (18,8); label baseline y=62.
   - **icon only** (media transport, volume): 44 px icon at (14,14).
   - **value** (status numbers): number centered on y=30, label baseline y=62.

## Three key kinds
| Kind | Example | Inactive | Active |
|---|---|---|---|
| `value` | Solar 4.2 kW | tile; number in role color; label in `ink` | (no active state) |
| `toggle` | light, lock, play/pause | tile; icon+label in `ink` | tile = role color; icon+label in `on_role[role]` |
| `action` | next track, volume, all off | tile; icon in `ink` (media icons use the role color) | flash role color ~150 ms on press |

## Roles (meaning → color)
- `energy` solar/power values · `light` lights · `media` Sonos · `neutral` scenes/misc
- `alert` = needs attention. **A lock shows `alert` when unlocked**; locked is the calm, inactive look.
- Unavailable entity (HA `unavailable`/`unknown`): value shows `--` in `neutral`; toggles draw inactive with the icon in `neutral`.

## Type
- Labels: Inter Bold 14 px, uppercase, ≤7 characters. Shrink to fit 58 px wide, minimum 9 px (10 and 9 px are a last resort, added 2026-12-03 at the owner's request); then truncate.
- Values: Anton 36 px, shrink to fit 60 px, minimum 20 px. Charset: `0123456789.,-:%°kWh`.

## Icons
Material Symbols Rounded, filled, weight 600 (Apache-2.0); rendered at weight 700, see ADR-011. v1 set: `lock`, `lock_open_right`, `lightbulb`,
`light_group`, `skip_previous`, `skip_next`, `play_arrow`, `pause`, `volume_down`, `volume_up`, `solar_power`.

## Suggested implementation (tech lead's call)
The board has no PSRAM and can't render TTF/SVG well at runtime, so:
- A host-side script (runs on the Mac, output committed) rasterizes each icon to an 8-bit alpha mask at 36 and 44 px,
  and each font size to a glyph atlas (alpha masks + advance widths), emitted as C arrays in `deck_core`.
- At runtime `deck_core` fills a 72×72 RGB888 buffer (~15.5 KB): ground, rounded tile, then alpha-blends the masks
  tinted with the theme color, then hands off to the existing JPEG + rotate step. Pure C, unit-testable on the Mac.
- A theme is just a struct of the colors in `tokens.json`, so both themes cost almost nothing to ship.

## Open questions for the owner (the "what")
- Default theme, and whether to switch automatically: North Woods after sunset, Riso Paper by day (from HA `sun.sun`).
  Riso Paper is the brightest look in a dark room.
- Fonts are OFL and icons are Apache-2.0: fine for an MIT open-source release, but add attribution in a NOTICE file.

## Tech-lead notes for the hardware (2026-12-02, ADR-011)
- **Fits the board:** colors, contrast (all pairs >= 4.1:1, checked), 72 px geometry, RAM (one 72x72 buffer) and flash
  (assets < ~120 KB; ~350 KB free after T-021). JPEG is 4:4:4 at top quality, so colored labels stay crisp.
- **Device:** the owner's deck is the Stream Deck *Original V2*; same keys and pixels as the MK.2.
- **Shrink to fit uses fixed steps** (one glyph atlas per size): labels 14/12/11/10/9 px, values 36/30/24/20 px.
- **Labels:** "uppercase" applies to user labels; unit text (kW, kWh) keeps its case, as in the previews.
  The config allows 15-character labels; long ones (e.g. "DEN DOOR", "ENTRANCE") shrink, then truncate.
- **Not covered yet (owner to decide the look):** pending state after a press ("ON...", "LOCKING..." today, T-018),
  the unlock confirm (second press needed), Wi-Fi/HA down, and setup mode (T-023 shows a password across the keys).
- **Icons vs ADR-007:** this set becomes the default icon per key kind; per-key icons picked in the page come later.

## States (designer, 2026-12-04, answers DECK-FEEDBACK.md item 3)
One rule for the whole deck: **filled = it is so, ring = on its way, blinking = needs you, faded = can't tell.**
Picture: `previews/states-now-vs-proposed.png` (rendered with the real `key_face.c`; the "proposed" rows use a
local prototype of the two changes below, not committed code).

| State | Look |
|---|---|
| Off / locked / closed | tile, icon + label in `ink` (unchanged) |
| On / unlocked / open | tile filled with the role color (unchanged) |
| **Pending** (after a press, and HA `locking` / `unlocking` / `opening` / `closing`) | tile + a **3 px ring in the role color** just inside the tile edge (role-color tile, then the tile color inset 3 px, radius 9); icon in the role color; label = the action word in `ink` |
| **Confirm** ("UNLOCK?", "OPEN?") | **alternate every 400 ms** between the filled look and the ring look, for the whole confirm window (`KEY_CONFIRM_MS`); label "UNLOCK?" / "OPEN?" in both frames |
| **Jammed** / any other lock state HA reports as a problem | filled with `alert`, label = the state word ("JAMMED"). Static, not blinking |
| **Unavailable** | icon in a **faded ink**: `blend(tile, ink, 80/255)`, ~30 % ink. Label stays `ink` so you can still read which key it is. Values keep "--" in `neutral` |

Why:
- Today the confirm look is pixel-for-pixel the "unlocked" look with a different word. From 2 ft, a key asking
  "unlock?" looks like a door that is already unlocked. Movement is the one cue no steady state uses.
- Today pending, moving covers and "jammed" all share the accent look. Jammed is a problem and should be loud.
- Today the unavailable icon (`neutral`) is close to the normal `ink` icon in both themes (dark grey vs near-black in
  Riso Paper; grey-green vs cream in North Woods), so a dead key looks like an off key. Faded reads as "disabled".
- Inside a ring the label has ~58 px; 9-character words ("UNLOCKING") fit at 9 px but touch it. Keep pending words
  to 8 characters where you can.

Offline (HA link down for the whole deck): the per-key unavailable look is fine. Optional later: key 1 shows a
`cloud_off` icon in `alert`, label "NO HA", so the deck says why. Setup mode: not reviewed on a render yet; the
filled light-role password keys (ink on orange, 5.4:1) are fine on paper.
