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
- Labels: Inter Bold 14 px, uppercase, ≤7 characters. Shrink to fit 58 px wide, minimum 11 px; then truncate.
- Values: Anton 36 px, shrink to fit 60 px, minimum 20 px. Charset: `0123456789.,-:%°kWh`.

## Icons
Material Symbols Rounded, filled, weight 600 (Apache-2.0). v1 set: `lock`, `lock_open_right`, `lightbulb`,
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
