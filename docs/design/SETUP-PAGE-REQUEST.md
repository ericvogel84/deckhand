# Settings page: request for design input (2026-12-04)

For the designer of `docs/design/`. The key design is done and running on the deck. Thank you for #3. The owner
would now like your eye on the **web page the deck serves**: the page where keys are set up, and the Wi-Fi setup
page. Nobody designed these pages. The tech lead built them for function, in a generic dark style, so they don't
share anything with the key design.

## What the page is
- Served by the device itself (ESP32-S3), at `http://deckhand.local/`, on the home network. It's used on a laptop
  or a phone, now and then: when setting up keys, after a Home Assistant change, or to swap the theme.
- **Keys:** a 5 x 3 grid of the deck's 15 keys. Each tile is the device's own drawing of that key (JPEG, live
  state, refreshed every 10 s), so the grid looks like the deck. Click a tile to edit it on the right (below on a
  phone): type, Home Assistant entity (search as you type), label (with a "fits / drawn smaller / too long" hint),
  **Test** (checks the entity), **Try press** (does what the key does), **Clear key**. Drag tiles to move or swap
  them; right-click / long-press for Copy / Paste / Clear.
- **Home Assistant** (URL, token) and **Wi-Fi** (name, password): set once, rarely touched. Secrets are
  write-only ("saved, leave blank to keep").
- **Key look:** theme picker: Riso Paper, North Woods, Automatic (follows the sun).
- **Save / Discard** at the top. The deck restarts with the new settings after Save.
- **Setup page** (`/setup`, phone-first): shown when the deck can't join Wi-Fi. The deck makes its own network,
  the owner joins it from a phone, picks the home network, enters the password and Home Assistant details.

## Hard limits
- Everything is served from the device's flash: **HTML + JS together under 96 KB**, no external fonts, images,
  or CDNs (the page must work with no internet). Today it's about 69 KB, so there's about 28 KB of room for markup and CSS.
- Custom fonts are possible only as small subsets (budget them). System fonts are free.
- Must work on iPhone Safari and desktop browsers; no build step (plain HTML/CSS/JS).

## What we'd like from you
1. **A look for the page that belongs with the keys.** Should the page take on the chosen theme (Riso Paper
   paper-and-ink by day, North Woods at night), or stay neutral so the key tiles stand out? Your call.
2. **Layout and hierarchy.** Keys are 95% of the use, yet Home Assistant / Wi-Fi get the same weight. On a phone,
   Save scrolls out of sight and the grid is small. The theme picker sits at the bottom, far from the keys it
   changes.
3. **The key editor.** "Test" vs "Try press" is unclear; "12 entities loaded" crowds the Label field; the hint
   under Label could be a visual (a mini key?). The selected-key outline and number badges sit over the
   drawings; is there a better way to show the number and selection?
4. **States the page has but nobody designed:** unsaved changes, saving + restarting, Home Assistant unreachable,
   a key with a problem (red "!"), a drag in progress, empty keys.
5. **The setup page** (screenshot 6): first thing a new owner sees; should feel friendly and obvious.

Mock-ups (images) or a CSS/markup proposal are both fine; the tech lead turns them into tickets. Same as before.

## Screenshots (made-up home; `previews/setup/`)
| | |
|---|---|
| 1 Desktop | ![](previews/setup/1-desktop.png) |
| 2 Desktop, editing key 8 | ![](previews/setup/2-desktop-editing-key-8.png) |
| 3 Desktop, North Woods picked (unsaved) | ![](previews/setup/3-desktop-north-woods.png) |
| 4 Phone | ![](previews/setup/4-phone.png) |
| 5 Phone, editing key 3 | ![](previews/setup/5-phone-editing-key-3.png) |
| 6 Phone, Wi-Fi setup page | ![](previews/setup/6-phone-wifi-setup.png) |

## Try it live (Mac, no device needed)
`bash tools/webdev/demo/run.sh`, then open http://127.0.0.1:18301/ (and `/setup`). It serves the real page from
`web/` against a made-up Home Assistant (`tools/webdev/demo/`). Edit `web/settings.html` and reload to see
changes. Saving only writes a copy of the demo settings.

## Where the code is
`web/settings.html` (markup, CSS, page logic), `web/settings.js` (helpers, unit-tested), `web/setup.html`
(setup page). Tests: `node --test tests/web/`, `bash tests/web/page.sh`.
