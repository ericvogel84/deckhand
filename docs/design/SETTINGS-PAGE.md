# Settings page and setup page: design (answers SETUP-PAGE-REQUEST.md)

_Designer, 2026-12-04. Mock-ups were rendered in a browser; the screenshots are in `previews/settings/`. They are
mock-ups, not page code: the tech lead turns this into tickets. The key tiles in them were drawn with the real
`key_face.c` (demo home), so they match what the page already shows._

| | |
|---|---|
| Desktop, Riso Paper, editing key 8 (unsaved) | ![](previews/settings/desktop-riso.png) |
| Desktop, North Woods, key with a problem | ![](previews/settings/desktop-nw.png) |
| Desktop, dragging a key, empty key | ![](previews/settings/desktop-drag.png) |
| Phone: editing · Home Assistant offline · saving | ![](previews/settings/phone-riso.png) ![](previews/settings/phone-nw-offline.png) ![](previews/settings/phone-saving.png) |
| Setup page, steps 1-3 | ![](previews/settings/setup-1.png) ![](previews/settings/setup-2.png) ![](previews/settings/setup-3.png) |

## 1. The look: the page wears the key theme; the keys sit in a black deck
- **Themed.** The page takes the chosen look: paper and ink for Riso Paper, spruce dark for North Woods.
  Picking a look in the switch re-themes the page at once, which is the clearest preview there is.
  "Automatic" shows the look the deck has right now.
- **Monitor colours, not deck colours.** The page is seen on screens, so it uses the original monitor-picked
  tokens (below). The deck-calibrated tokens in `tokens.json` look too yellow and loud on a monitor.
- **The grid is drawn as the deck:** a `#141414` bezel with rounded corners in both themes, so the key previews look
  like the hardware and stand out on paper and on dark alike.
- **Type:** system font stack only (`ui-sans-serif, -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto,
  sans-serif`); "deckhand" in weight 800. No font files, so no bytes spent.

```css
/* Riso Paper (page) */
--bg:#F2ECDF; --surface:#FBF7EE; --raised:#F3ECDD; --field:#FFFDF8; --line:#DCD1BA;
--ink:#2B2724; --muted:#665F57; --ok:#006B4B; --warn:#964600;
--alert:#BF261E; --alertText:#A82019; --alertBg:#F8E1DB; --focus:#00589A;
/* North Woods (page) */
--bg:#0B110F; --surface:#141D1A; --raised:#1B2723; --field:#0F1714; --line:#2B3A34;
--ink:#EDE6D3; --muted:#A3AEA8; --ok:#8BD17C; --warn:#F2C14E;
--alert:#F06A57; --alertText:#F48A7A; --alertBg:#2A1713; --focus:#7CC6EE;
```
Contrast on `--surface`, Riso / North Woods: ink 13.8/13.8, muted 5.9/7.5, ok 6.1/9.4, warn 6.2/10.3,
alertText 6.8/7.2, focus 6.9/9.2. All pass 4.5:1.

## 2. Layout and hierarchy
- **Desktop:** two columns. Left: **Keys** card (title, one-line hint, the look switch at the top right, the deck),
  then **Connections**. Right: the **key editor**, sticky so it stays in view. Page max width 1240 px.
- **The look switch moves next to the keys** it changes: a 3-way segmented control (`role="radiogroup"`) with a
  half-and-half swatch dot per option (Riso Paper / North Woods / Automatic). It replaces the bottom "Key look" card.
- **Connections shrink to two summary rows:** coloured dot, name, one status line ("Connected ·
  homeassistant.local:8123", "HomeNet · good signal") and a **Change** button that opens the fields inline.
  Secrets stay write-only, with the placeholder "Saved. Type to replace". They used to have the same weight as the
  keys; now they take two lines until needed.
- **Save lives in a sticky bar that only appears when something changed** (see states). No Save/Discard in the
  header.
- **Phone (container width ≤ 760 px):** one column in the order **keys → editor → connections** (today the editor
  sits under Wi-Fi). Keys 54 px with 6 px gaps (the deck is 318 px wide, so it fits a 390 px screen with 16 px page
  padding). The look switch goes full width. Tapping a key should `scrollIntoView` the editor's header.
  The save bar sits at the bottom edge, full width, above the safe area.
- The mock-ups use a container query (`container-type: inline-size` on the page wrapper). A plain
  `@media (max-width: 760px)` works the same for the real page.

## 3. The key grid
- **Numbers go under the keys, on the bezel**, like printing on the hardware: 11 px, `#8C8C8C`, tabular figures
  (5.5:1 on the bezel). Nothing sits over the drawings any more.
- **Selected:** a ring outside the key, `box-shadow: 0 0 0 3px #141414, 0 0 0 6px #F2ECDF`. That is a 3 px
  bezel-coloured gap, then a 3 px cream ring, the same in both themes. The number turns cream and bold.
- **Edited, not saved:** a dot before the number, in `#F2C14E` ("● 8").
- **Problem:** a 20 px red `#E5484D` circle with "!", at the key's top-right corner, half on the bezel, with a 2 px
  bezel outline. The key's accessible name says "has a problem".
- **Empty key:** a dashed 2 px `#4A4A4A` rounded slot; the number reads "+ add".
- **Drag:** the source slot turns into the empty slot. The dragged tile is lifted (scale 1.06, rotate −4°, big
  shadow). The target gets the selection ring in `#F2C14E`. An ink pill under the deck says "Drop to swap PORCH
  with key 9 · Esc to cancel".
- Keys are `<button aria-pressed>`, with names like "Key 8 LAMP, edited".

## 4. The key editor
Top to bottom:
1. **Header:** a 64 px live preview of the key (the existing `/api/preview.jpg` with the unsaved values), in a 5 px
   bezel frame; "Key 8" small and muted; the entity's friendly name as the title ("Reading lamp").
2. **Problem box** (only when there is one): alert-tinted box, "This key can't find its device", then one sentence
   on why and what to do.
3. **What it does:** the type select, with plain names: "Light on/off", "Lock (press twice to unlock)", "Show a
   sensor value", "Media: next track", and so on.
4. **Home Assistant entity:** search field with a magnifier icon. **The entity check happens on its own**, shown as
   one line under the field: green dot "Found · Reading lamp is on", red dot "Not found in Home Assistant" (with a
   red field border), grey dot "Last known: on" while HA is offline. **This replaces the Test button.** The "12
   entities loaded" text moves into the bottom of the search results list, where it no longer crowds Label.
5. **Label on the key:** the field (uppercase, letter-spaced) with a fit badge on the label's row: **Fits** (ok) /
   **Drawn smaller** (warn) / **Too long** (alert), from the existing `labelFit`. Help line: "Up to 7 letters at full
   size; longer names are drawn smaller." The header preview shows the real result. Keys with no label (media,
   weather, thermostat) show one sentence instead: "This key shows an icon only." / "The label is the weather".
6. A divider, then **Press it now** (renamed from "Try press"), with a note under it: "Does what the key does on the
   deck." For locks and the garage the note is in alert colour: "This really unlocks the door." **Clear key** is a
   text button in alert colour at the right.

## 5. States
- **Unsaved changes:** a floating bar at the bottom in inverted colours (`--ink` background, `--bg` text):
  "**1 unsaved change** · key 8 label" (a short list of what changed), **Discard** (text) and **Save & restart
  deck** (`--bg` button). It appears only when there are changes.
- **Saving + restarting:** a modal over a dimmed page, "Saving your deck", three steps: ✓ Settings saved →
  ◐ Restarting the deck · about 10 s → ○ Reconnecting. Then "Keep this page open. It reloads by itself when the
  deck is back." Done steps are an `--ok` circle with ✓, the current step a ring spinner.
- **Home Assistant unreachable:** the header chip turns into "● Home Assistant offline" in alert colour, plus a banner
  under the header: "Can't reach Home Assistant. The deck keeps showing the last state it knew. Keys can still be
  edited and saved." with a **Check** button that opens the Home Assistant connection row. The editor's check line
  reads "Last known: …".
- **Key with a problem:** "!" on the grid plus the problem box in the editor (above).
- **Drag, empty:** see the grid section above.
- Header chips always show "● Deck online" and the Home Assistant status, so the page's health reads at a glance.

## 6. The setup page (`/setup`), phone first, Riso Paper
- **Top:** a small CSS drawing of the deck (5 × 3 squares on a black rounded rectangle; no image file), a friendly
  heading and one line on what is happening: "Hi! Let's get your deck online." / "The deck made its own Wi-Fi so
  you can set it up from this phone."
- **Step bar:** three segments, Wi-Fi → Home Assistant → Done (`aria-current="step"`).
- **Step 1, Wi-Fi:** "Pick your home Wi-Fi", with **Scan again** as a text button at the top right. The networks are
  rows (name, lock icon, signal bars). Tapping one **opens it in place**, with the password field, Show, and a big
  "Use HomeNet" button. "Not listed? Type the name" is the manual entry.
- **Step 2, Home Assistant:** Address prefilled with `http://homeassistant.local:8123`, with a help line. Access
  token, then an open **"Where do I get a token?"** `<details>` with the 4 steps in Home Assistant. Then "Save and
  connect" and a "Back to Wi-Fi" link.
- **Step 3, Done:** "Your deck is joining HomeNet", with the same three-step progress as saving. Then "Switch your
  phone back to HomeNet and open: `deckhand.local` [Copy]", and two reassurances: the page stops working when setup
  mode ends, and the deck returns to setup mode by itself if joining fails.
- Inputs are 16 px so iPhone Safari doesn't zoom in on focus. Buttons are at least 44 px tall.

## 7. Budget and build notes
- No fonts, no images: the key pictures already come from the device, and the setup-page deck drawing is CSS.
  Icons are 4 inline SVG paths (search, warning, play, lock), under 1 KB.
- Expect about 6-8 KB of CSS for both pages, all themable through the custom properties above
  (`<html data-theme="riso-paper|north-woods">`).
- Accessibility: visible focus (3 px `--focus` outline, 2 px offset), a radiogroup for the look, `aria-pressed` on
  keys, `aria-expanded` on the Change buttons, `role="dialog"` on the saving modal, and a status role on the offline
  banner.
- Note: the request says the page is about 69 KB today, but `web/settings.html` + `web/settings.js` are 69.4 KB and
  `web/setup.html` is another 19.8 KB. If all three count against the 96 KB, there are about 7 KB left, not 28.
  Please check which number the limit applies to before ticketing.
