# Key design: feedback from the real deck (2026-12-03)

For the designer of `docs/design/` (spec from PR #1). The design is built and running on the owner's Stream Deck. This
file collects what the owner saw on the real screen, what we changed or added while building it, and what we'd like
your help with.

## Please help with
1. **Riso Paper looks muted on the deck.** Owner: "the orange for the light on status looks more brown. Also, the
   cream background looks more white/gray than the cream I see on my monitor." The Stream Deck's LCD shows colors
   darker and less saturated than a desktop monitor, so tokens picked on a monitor need adjusting for the device.
   We drew test swatches on the deck (below); the owner's picks are noted where we have them.
2. **North Woods**: no complaints so far, but it was judged on the same screen; worth a look with the same eye.
3. **The looks the spec didn't cover** (we used defaults; the owner kept them, but your eye is welcome):
   waiting for Home Assistant after a press, unlock confirmation, offline, and setup mode.

### Swatches shown on the deck (Riso Paper)
| | Light ON tile | Text on it |
|---|---|---|
| 1 (current) | `#964600` | `#FFFDF7` |
| 2 | `#C25A00` | `#FFFDF7` |
| 3 | `#E06A00` | ink `#2B2724` |
| 4 | `#F07C1A` | ink |
| 5 | `#FF8A1F` | ink |

| | Ground | Tile |
|---|---|---|
| A (current) | `#F2ECDF` | `#E0D6C1` |
| B | `#F5E9D0` | `#E6D4B0` |
| C | `#F7E5C0` | `#EACFA0` |
| D | `#F8E2B5` | `#EDCB92` |
| E | `#FAE0A8` | `#F0C783` |

**Owner's picks (on the deck, 2026-12-04): orange 4 and cream C.** In a second round on cream C, the owner found
green and red "a little too dull" and blue fine; they picked from five steps each:

| Token (riso-paper) | Was | Now |
|---|---|---|
| ground | `#F2ECDF` | `#F7E5C0` |
| tile | `#E0D6C1` | `#EACFA0` |
| role.light | `#964600` | `#F07C1A` |
| on_role.light | `#FFFDF7` | `#2B2724` (ink: dark text on the brighter orange) |
| role.energy | `#006B4B` | `#00805A` |
| role.alert | `#BF261E` | `#D02A20` |
| role.media, role.neutral, ink | unchanged | |

Already applied in `docs/design/tokens.json` and running on the deck; the owner approved them as a set.
Contrast (WCAG, as computed): ink on orange 5.4, white on red 5.1, green number on tile 3.3 (large text only),
red icon on tile 3.5, blue on tile 4.9, neutral on tile 5.2. These were judged on the device's LCD, so a monitor
will show them brighter and warmer than the deck does. Please keep that in mind before nudging them back.

## What changed from the spec while building it
- **Icons** render from the Material Symbols *masters* (opsz 24, weight 700, FILL 1). In-between axis values
  (weight 600, opsz 36/44) left visible seams inside filled shapes once rasterized at 36/44 px.
- **Units sit on the number** (owner's choice): "4.2" in Anton plus "kW" in Inter Bold 12 px on the same
  baseline (11 px when the number drops to 24/20 px), centered as one line; the label is just the name
  ("SOLAR"). If number + unit can't fit even at 20 px, the unit goes back into the label as before.
- **Labels shrink further**: 14 / 12 / 11 / **10 / 9 px** before being cut off (owner's choice), so names
  like "DEN DOOR" (10 px) and "ENTRANCE" (9 px) fit.
- **Theme**: Riso Paper is the default (owner's choice); a third setting "Automatic" uses Riso Paper while the sun is
  up and North Woods after sunset (Home Assistant `sun.sun`).
- **Looks not in the spec** (built from the spec's tokens):
  - Waiting for HA after a press: tile not filled, icon in the role color (accent), label is the action word
    ("ON", "LOCKING").
  - Unlock confirm: open-lock icon on the alert (red) fill, label "UNLOCK?".
  - Offline / unavailable: the spec's unavailable look (neutral icon, "--" for values).
  - Setup mode: the Wi-Fi password across two keys (light role, filled), other text keys neutral, unused keys empty.

## Where to look
- Tokens: `docs/design/tokens.json` (the firmware is generated from it: `bash tools/assets/run.sh`).
- Renders on the Mac: `bash tools/preview/run.sh` writes PNGs of the example layout in both themes.

---

## Designer's response (2026-12-04)

### 1. Riso Paper on the deck: approved as picked
The owner's on-deck picks are the right call and replace the monitor-picked values; don't nudge them back.
The contrast numbers are fine for where each pair is used: the green is only used for big value numbers
(Anton, 20 px and up, which counts as large text, 3:1), and the red icon on the tile only appears in pending/accent
looks (3:1 for graphics).

What the picks tell us about this LCD (Oklch, monitor value → deck pick):
- Near-neutral tints wash out: cream ground and tile needed **2.3–2.8× the chroma** to read as cream, not grey.
- Dark, saturated colors go muddy: the orange needed **+0.22 lightness** (it read as brown); green +0.06, red +0.03,
  each with ~10 % more chroma.
- Blue reproduces fine (unchanged).

### 2. North Woods: please put these on the deck
Same rule applied to North Woods. Expect two problems there: the green tint in the ground and tile goes grey, and the
tile may merge into the ground because the LCD crushes dark tones. Same swatch method as before, please.

| | Ground | Tile |
|---|---|---|
| A (current) | `#0B110F` | `#22302B` |
| B | `#07120E` | `#20372F` |
| C | `#05140F` | `#1E3E33` |
| D | `#031610` | `#1B4538` |
| E | `#001811` | `#174C3C` |

Ink (labels and off icons), on the chosen tile: A `#EDE6D3` (current), B `#F1E5C9`, C `#F6E5BD`.

Roles, filled tiles (text stays `#0B110F`), three steps each, current first:

| Role | 1 (current) | 2 | 3 |
|---|---|---|---|
| energy | `#8BD17C` | `#87D776` | `#82DC6E` |
| light | `#F2C14E` | `#FBC237` | `#FFC536` |
| alert | `#F06A57` | `#FC6451` | `#FF6955` |
| media | `#7CC6EE` | `#75CAF7` | `#70CEFF` |

My guess before seeing it: tile C, ink B, roles step 2, media unchanged (blue held up in Riso Paper). The owner's eye
on the deck wins.

### 3. The looks the spec didn't cover
Specified in `DESIGN.md` → "States", with a now-vs-proposed picture in `previews/states-now-vs-proposed.png`.
Two changes need code (the ring, the confirm blink); jammed and faded-unavailable are color/flag changes only.
The confirm blink is the one I'd prioritise: today "UNLOCK?" looks the same as an unlocked door.

## Owner decisions after #3 (2026-12-04)
- State looks built as specified (T-054) and running on the deck. Owner: "I like the blink."
- North Woods: the owner is happy with it as it is ("the dark theme works nice"), so no swatch round for now.
  The current values stay.
