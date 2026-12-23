# Theme packages

`thymewm` runtime themes are directories containing `theme.json` plus raw
assets. The format stays small and LVGL-friendly so launcher APKs can be
normalized on the host and loaded with a fixed memory budget on the G1.

## Rules

- `schema` is required and must be `1`.
- Missing optional fields inherit the built-in defaults in
  `thyme_theme_defaults()`; the bundled Crazy Home Lite theme spells most of
  them out.
- Malformed JSON, wrong value types, bad colours, missing/short assets and
  invalid paths are errors, not warnings.
- Colours are `#rgb` or `#rrggbb`, **no alpha**. Use opacity fields for tiles and
  LVGL's built-in opacities.
- Numeric knobs are clamped after parsing (ranges noted below). Strings are
  copied into fixed buffers; JSON escapes are not decoded, so keep names and
  paths plain ASCII.
- A theme contains **no commands**. Launcher commands live in `apps.json`.
- `motion` is accepted/validated; transitions are not animated yet.

## Top level

| Key | Default | Notes |
|---|---|---|
| `schema` | required | must be `1` |
| `id`, `name`, `version`, `author` | defaults | up to 47/63/23/47 chars |
| `palette` | see below | object |
| `wallpaper` | gradient of palette background→end | object |
| `images` | empty | named raw assets used by dock/buttons/clock/drawer |
| `icons` | empty | named app icon pack (48x48 ARGB8888 convention) |
| `widgets` | empty | ordered home widgets: `clock`, `search` |
| `status_bar` | visible 24 px | object |
| `dock` | visible 58 px floating | object |
| `nav_bar` | hidden, 34 px | optional virtual Android Back/Home/Recents bar |
| `launcher` | 4 columns, tiles | object |
| `editor` | 3D carousel, all effects on | screen organizer / edit-mode behaviour |
| `window` | margin 0 | object |
| `motion` | enabled, 120 ms | reserved for transitions |

### `palette`

`background`, `background_end`, `surface`, `surface_alt`, `accent`,
`on_background`, `on_surface`, `on_accent`, `muted`.

Defaults: `#0b1622`, `#17384a`, `#132b3a`, `#1f3b4d`, `#5ad1e6`, `#f2f7fa`,
`#dce8ef`, `#04212b`, `#8aa4b5`.

Dependent defaults follow a palette override unless the component overrides
them: `status_bar.background/text`, `dock.background/accent/text`,
`launcher.tile/tile_pressed/label`, and the wallpaper gradient.

### `wallpaper`

| Key | Default | Notes |
|---|---|---|
| `type` | `gradient` | `solid`, `gradient`, or `image` |
| `colors` | from palette | `[top]` or `[top, bottom]` |
| `image` | none | relative path inside the theme (no leading `/`, no `..`) |
| `width`, `height` | none | required for `image` |

`image` is **raw little-endian RGB565**, exactly `width * height * 2` bytes,
at most 1,048,576 pixels. Generate at panel size (320x480 = 307,200 bytes).
Images are centered, not scaled; unreadable images fall back to the gradient.

### `images` — named raw assets

```json
"images": {
  "dock_bg":      { "image": "assets/dock_bg.rgb565", "width": 320, "height": 56, "format": "rgb565" },
  "dock_home":    { "image": "assets/icons/home.argb", "width": 48, "height": 48 },
  "dock_tasks":   { "image": "assets/icon_tasks.argb", "width": 48, "height": 48 },
  "dock_all_apps":{ "image": "assets/dock_all_apps.argb", "width": 48, "height": 48 },
  "drawer_bg":    { "image": "assets/drawer_bg.rgb565", "width": 320, "height": 399, "format": "rgb565" },
  "clock_dial":   { "image": "assets/clock_dial.argb", "width": 256, "height": 256 },
  "nav_back":     { "image": "assets/nav_back.argb", "width": 32, "height": 32 },
  "nav_home":     { "image": "assets/nav_home.argb", "width": 32, "height": 32 },
  "nav_recent":   { "image": "assets/nav_recent.argb", "width": 32, "height": 32 }
}
```

The Crazy Home Lite `dock_bg` is `assets/dock_bg.argb` (ARGB8888, 320x56) so
the tray keeps its alpha channel and the wallpaper/lockscreen background shows
through it.

| Field | Notes |
|---|---|
| `image` | required, relative path inside the theme |
| `width`, `height` | required, positive; max 128,000 pixels total |
| `format` | `argb8888` (default) or `rgb565` |

- `argb8888` files are bytes in **B, G, R, A** order (LVGL little-endian
  ARGB8888 layout).
- `rgb565` files are little-endian 16-bit pixels.
- File length must equal `width * height * (4 or 2)` exactly.
- Up to 16 images. Images are loaded lazily on first use and cached until exit.

Names referenced by the dock: `background_image`, `home_image`, `tasks_image`,
`center_image`; `nav_bar` references `back_image`, `home_image`, `recent_image`;
widgets look for `clock_dial`; the app drawer looks for `drawer_bg`. Unknown
references fail validation.

### `icons` — app icon pack

Same object shape as `images`, keyed by icon name (max 48 icons, names up to 31
chars). `apps.json` entries select one with `"icon": "<name>"`.

```json
"icons": {
  "clock": { "image": "assets/icons/clock.argb", "width": 48, "height": 48 },
  "notes": { "image": "assets/icons/notes.argb", "width": 48, "height": 48 }
}
```

Theme icon-pack keys win first. Desktop entries with an `Icon=` that is not a
pack key resolve PNG/XPM files from hicolor/pixmaps and draw the supplied icon
in front of a rounded palette-coloured box with an accent border. An app whose
`icon` is empty, unknown, or fails to load falls back to its glyph on that same
palette tile.
Icons are used in the launcher (icons style), app drawer, centre dock quick apps
and recent-task cards.

### `widgets` — home widgets

An ordered array (top to bottom, max 4; at most one `clock` and one `search`).
Widgets sit at the top of the launcher page; the app grid scrolls below them.
Layout constants: 14 px top pad, 6 px gap, search bar inset 12 px each side.
The default Crazy Home Lite package enables only the **clock** (matching the
reference home screen); add the Search widget below or re-import with
`--with-search` to opt in.

**Clock** (analog, driven by local time; ticks every second):

| Key | Default | Notes |
|---|---|---|
| `type` | — | `"clock"` |
| `size` | `146` | diameter 64–320 px visible area |
| `hand_color` | palette `on_background` | hour + minute hands |
| `second_color` | palette `accent` | second hand |
| `hub_color` | palette `surface_alt` | centre cap |

Uses the `clock_dial` image if present (stretched to `size` if dimensions
differ); otherwise draws a circle dial with theme colours. Hands are LVGL lines
with a light 4 px / 3 px / 1 px styling. Crazy Home Lite's APK supplies the
dial; its hand sprites are not loaded.

**Search** (quick app filter; physical keyboard input):

| Key | Default | Notes |
|---|---|---|
| `type` | — | `"search"` |
| `size` | `34` | bar height 24–64 px |
| `radius` | `17` | corner radius 0–32 px |

Tapping opens a full-screen search overlay. Typing filters by app name/id/icon
key (case-insensitive); Backspace deletes; Return launches the first match;
Escape, Cancel or Back closes. If an icon named `search` exists in the icon
pack it is drawn scaled at the left of the bar.

### `status_bar`

| Key | Default | Range / values |
|---|---|---|
| `visible` | `true` | `height <= 0` also disables it |
| `height` | `24` | 12–96 px |
| `font_size` | `12` | 8–32, snapped to built-in fonts |
| `show_clock` | `true` | |
| `clock_format` | `%H:%M` | `strftime`, max 31 chars |
| `clock_align` | `left` | `left` or `right` |
| `show_title` | `true` | active window title; blank on launcher |
| `show_battery` | `true` | scans `/sys/class/power_supply/*/capacity` for the first valid 0–100 value; blank if absent |
| `background`, `text` | palette-derived | colours |

### `dock`

| Key | Default | Range / values |
|---|---|---|
| `visible` | `true` | |
| `height` | `58` | 32–128 px |
| `margin` | `8` | 0–32 px; used when floating |
| `floating` | `true` | inset rounded panel with shadow/border |
| `radius` | `20` | 0–64; 0 when not floating |
| `capacity` | `4` | 1–8 slots used when `app_slots` is `-1` |
| `gap` | `6` | 0–24 px between chip buttons |
| `pad_x` | `8` | 0–24 px inside dock edges |
| `home_button` | `true` | leading Home button (tap = home, hold = recent tasks) |
| `tasks_button` | `true` | virtual Tasks button (tap = toggle recent tasks) |
| `center_action` | `none` | `none` or `apps` (All Apps / drawer button) |
| `app_slots` | `-1` | explicit quick-app count 0–8; `-1` = capacity − special buttons |
| `icon_size` | `48` | 16–96 px, tray icon mode |
| `center_lift` | `10` | 0–32 px upward offset for the centre button |
| `background_image` | empty | image name for the dock tray art |
| `home_image` | empty | image name for the Home icon |
| `tasks_image` | empty | image name for the Tasks icon |
| `center_image` | empty | image name for the centre button |
| `show_labels` | `true` | chip mode only |
| `font_size` | `12` | 8–32 |
| `background`, `accent`, `text` | palette-derived | colours |

**Chip mode** (no images and `center_action: none`): equal-width chips with
glyph + optional label, laid out Home / Tasks / centre / dock apps.

**Tray icon mode** (any of `background_image`, `home_image`, `tasks_image`,
`center_action: apps` with `center_image`): the dock is a row of `icon_size`
icon buttons spaced evenly over the width, with no labels. The leading
Home/Tasks buttons are optional; then half of the quick apps, the centre
button, and the other half of the quick apps. With four quick apps and no
Home/Tasks this is `[app, app, ALL, app, app]`. The centre button is translated
up by `center_lift`; dock overflow is visible so it can overlap the tray notch.
`background_image` is drawn stretched to the dock rect and excluded from the
row layout. Tray mode is designed for edge-to-edge `floating: false` docks.

Crazy Home Lite sets `home_button: false`, `tasks_button: false`,
`app_slots: 4` and `center_action: "apps"`: the four quick-dock apps are
Browser, Music, Clock and Notes around the raised All Apps button.

### `nav_bar`

Optional Android-style virtual navigation bar. **The runtime preference in
Settings defaults to off**, even when the theme enables `nav_bar`; when
enabled, three equal touch targets sit at the very bottom as the topmost LVGL
layer: Back (toggles the same Back stack as the physical button), Home (short
press = launcher, long press = recent tasks), and Recents (toggle recent
tasks).

| Key | Default | Range / values |
|---|---|---|
| `visible` | `false` | theme support for the bar; `height <= 0` also disables it |
| `height` | `34` | 24–48 px |
| `background` | `#07090c` | bar background colour |
| `back_image` | empty | optional image name; glyph fallback |
| `home_image` | empty | optional image name; glyph fallback |
| `recent_image` | empty | optional image name; glyph fallback |

The theme decides whether the bar exists and how it looks; the user decides
whether to show it in Settings. Unknown image references fail validation.

Quick-dock apps are the entries with `"dock": true` in `apps.json`, in file
order, truncated to the computed app slot count. Absolute slot total is capped
at 8.

### `editor`

Controls how the screen organizer behaves for this theme. This is how e.g. a
TouchWiz 2 theme can disable the 3D all-screens carousel without changing the
launcher itself.

| Key | Default | Values / notes |
|---|---|---|
| `style` | `carousel` | `carousel` (closed regular N-gon prism: 5 pages = pentagon; 1-2 pages flat), `single` (flat edit of one page at a time), or `none` (long-press does nothing; no edit mode) |
| `pullback` | `true` | dragging dollies the virtual camera back to frame all current panels |
| `orbit` | `true` | while pulled back, drag freely orbits the camera (yaw + pitch) instead of scrolling pages |
| `blur_background` | `true` | blur and dim the current wallpaper behind the editor instead of a blank gradient |
| `background_dim` | `30` | 0–90 darkening applied to the blurred backdrop |
| `panel_pop` | `true` | drop shadows / lifted-panel pop while the camera is pulled back |
| `wrap` | `false` | loop scrolling around the screen ring (last panel scrolls forward to the first and vice versa; `loop` is accepted as an alias) |

The editor previews follow the current display orientation: landscape snapshots
and carousel panels are wide, with the launcher's landscape layout (app grid on
the left, clock/widgets on the right) reflected in each page card. Long-press an
app icon for single-page edit mode; its top-right **Edit Screens** button opens
the multi-screen carousel.

With `style: "single"` the editor renders only the selected page flat; side
taps/Left-Right switch pages, and the gear / centre / add-page controls keep
working. With `style: "none"` long-press home is ignored. One or two pages in
`carousel` style also default to a flat side-by-side view. With `wrap: true`,
carousel scrolling/arrow navigation loops past the ends (1 → 2 → 3 → 4 → 1).
While orbiting/pulling back, the panel closest to the camera becomes the
selected edit screen, and releasing the drag settles that panel to the front.

### `launcher`

| Key | Default | Range / values |
|---|---|---|
| `tile_style` | `tile` | `tile`, `bare`, or `icons` |
| `columns` | `4` | 2–6 |
| `padding` | `12` | 0–48 px around the grid |
| `gap` | `10` | 0–32 px row/column gap |
| `tile_radius` | `14` | 0–64 |
| `tile_opacity` | `88` | 0–100 %, `tile` mode |
| `tile_shadow` | `true` | `tile` mode |
| `glyph_font_size` | `28` | 10–64 |
| `label_font_size` | `12` | 8–24 |
| `icon_size` | `48` | 16–96 (documentation for icon assets; images draw at native size) |
| `cell_height` | `84` | 40–160 px, `icons` mode |
| `tile`, `tile_pressed`, `label` | palette-derived | colours |

- `tile`: rounded coloured square per app; tile is app colour if set, else
  `tile`; glyph and label inside.
- `bare`: transparent square tile with glyph + label.
- `icons`: transparent cell of `cell_height`; the app's theme icon (native
  48x48) or fallback glyph sits above the label; pressed feedback is a
  translucent `tile_pressed` fill. On the launcher page (not the drawer) only
  apps with `"home": true` in `apps.json` are shown; every app appears in the
  All Apps drawer, whose first two cells are the built-in **Themes** picker
  and **Settings** entries.
- In `tile`/`bare` style the home page shows the whole catalogue and appends
  built-in **Themes** and **Settings** tiles at the end, so both are reachable
  from every theme. Settings is built into ThymeWM, not an `apps.json` entry.

The same grid builder is used for the home page and the All Apps drawer.
Cells are square in `tile`/`bare`; in `icons` mode width is derived from
columns/padding/gap and height is `cell_height`. The grid scrolls vertically
when it overflows.

Built-in font sizes: 12, 14, 16, 20, 28. Requests `<=12` use 12; 13–14 use 14;
15–16 use 16; 17–20 use 20; larger uses 28.

### `window` and `motion`

`window.margin`: 0–64 px inset inside the work area. `motion.enabled` /
`motion.duration_ms` (0–2000) are accepted and reserved.

## Geometry and stacking

- Launcher page: status bar at top, optional dock reserve at bottom plus the
  virtual nav bar height when the runtime toggle is on and the theme's
  `nav_bar.visible` is true; home widgets at the top, app grid below.
- Client area: screen minus status bar, minus dock reserve (`height + 2*margin`
  when floating, `height` otherwise) and minus the visible virtual nav bar,
  then inset by `window.margin`. The dock itself sits immediately above the
  nav bar.
- With an app active, a shaped X overlay shows only the status bar, dock and
  (when enabled) virtual nav bar rectangles; both shell windows render the
  same LVGL frame, so there is no compositor or alpha requirement. Without the
  X SHAPE extension the overlay is skipped while an app is active.
- Recent tasks, the Themes carousel, Settings and the Search overlay are
  full-screen opaque LVGL views shown on the desktop window after the active
  client is hidden; the virtual nav bar, when enabled, stays on top and its
  height is reserved by these overlays. The app drawer sits between the status
  bar and dock and keeps the dock visible. Toggling the virtual nav bar is
  deferred through the WM loop and rebuilds the shell like a theme switch.
- The Themes carousel lists the current theme first plus other valid packages
  found beside it / in the standard theme directories. Selecting a theme is
  handled by the WM loop, which rebuilds the LVGL shell, re-fits clients and
  updates `_NET_WORKAREA` without restarting the process.
- Launcher pages are laid out horizontally inside the home viewport; swipe
  slides the strip, and hold-to-edit captures each page into an RGB565 texture
  (with the screen's real widget sizes) and renders a true-perspective 3D
  carousel: panels connected edge-to-edge in a folding polygon chain and
  projected through a pinhole camera onto a soft-rendered framebuffer (1-2
  pages use a flat view). Dragging dollies the camera back to frame all current
  panels edge-to-edge and returns on release. The quick-settings dropdown, Settings
  overlay, editor bottom bar and system toggles are built-in ThymeWM UI
  (palette-derived, not theme JSON).

## Recent tasks (ICS style)

ICS-style full-screen task switcher: a translucent dark blue/purple overlay
over the current wallpaper, a compact Done button, and a vertical scrollable
stack of rows. Each row shows the app name large on the left and a wide
landscape screenshot card on the right (the WM thumbnail is centre-cropped and
scaled into the card), matching the Android 4.0 organizer look. Tapping a row
switches to that app; the bottom has `Remove all` and an empty state. Triggers
are WM-level: mapped Home held ≥450 ms, optional dock Home held, mapped
Menu / Recents, or the virtual Recents button when enabled. Recent order is
MRU.

## From an Android theme APK

```
themes/incoming/foo.apk
        │  tools/apk_probe.py           manifest / resources inventory
        │  tools/theme_import.py        family normalizer (host: Pillow + numpy)
        ▼
themes/<id>/theme.json + assets/ + provenance.json
        │  thyme_theme_load()             schema 1 validation
        ▼
LVGL shell
```

The first supported family is `crazyhome-lite`
(`com.cdproductions.apps.crazyhomelite` 2.16). Re-import with:

```sh
python3 tools/theme_import.py crazyhome-lite \
    themes/incoming/Crazy_Home_Lite-2.16.apk themes/crazyhome-lite --wallpaper 1
```

`--wallpaper` selects one of the three bundled NYC night photos (1 mono,
2 blue-gray, 3 harbour gold); `--with-search` additionally enables the Search
widget. The importer rewrites `assets/` and writes `provenance.json` with the
APK SHA-256 and per-asset source resource paths. It generates the 32x32 ARGB
`nav_back`, `nav_home` and `nav_recent` icons, enables the theme's `nav_bar`
block, keeps the transparent ARGB dock tray, and sets the Crazy Home dock to
four quick apps around the raised All Apps button. The generated clock dial is
256x256 so it matches the reference home screen; the APK's hand strips are
replaced by LVGL-drawn hands.

Why normalize instead of reading APKs at runtime:

- Android launcher themes are zips with binary XML and `resources.arsc`; layout
  is usually code, not portable data.
- APK drawables are density buckets and 9-patches; the G1 needs exact-size raw
  assets. Icon packs here use the 48x48 mdpi set.
- Executable commands must stay out of themes.

## apps.json (not part of a theme)

```json
{
  "apps": [
    {
      "id": "notes",
      "name": "Notes",
      "glyph": "N",
      "icon": "messaging",
      "exec": ["xmessage", "-center", "ThymeWM demo window"],
      "color": "#8a5a44",
      "dock": true,
      "home": false
    }
  ]
}
```

`id` and a non-empty `exec` array define a full manual app; `name` falls back
to `id`, `glyph` to the first letter of the name (uppercased), `icon` is
optional, `color` is optional, `dock` defaults to false, and `home` defaults to
true (`home` only filters the launcher page in the `icons` style).

### Merging XDG `.desktop` apps

At runtime ThymeWM also scans `$XDG_DATA_HOME/applications` (or
`~/.local/share/applications`) and each `$XDG_DATA_DIRS/applications` directory
(default `/usr/local/share:/usr/share`). Visible `Type=Application` entries
(not `NoDisplay`/`Hidden`) are sorted by name and appended after `apps.json`
entries.

- `Name=` → label, `Exec=` → argv (field codes `%f %F %u %U %i %c %k ...`
  stripped, quotes/backslashes handled), `Terminal=true` → prefixed with
  `xterm -e`.
- `Icon=` → theme icon key if the pack has a matching `icons` entry; otherwise
  the generated glyph is used.
- Desktop apps start **drawer-only** (`home: false`, `dock: false`).

An `apps.json` entry **without** `exec` is a placement/style override for a
matching desktop id and is not added as a separate app:

```json
{ "id": "xterm", "home": true, "dock": true, "icon": "terminal", "name": "Terminal" }
```

Only the supplied fields override the desktop entry (`name`, `glyph`, `icon`,
`color`, `home`, `dock`; `"icon": ""` clears the icon key). An exec-less entry
with no matching `.desktop` file is an error. `thymewm --list-apps` prints the
merged catalogue and current placement. `THYMEWM_DESKTOP_DIRS` overrides the
search path for tests and custom images.

Limits: 128 apps total, 8 argv entries including argv[0], 95 chars per argument,
23 chars per icon key.

## Launcher layout (`launcher.conf`)

Not part of a theme: the user's screens/widgets/icon order live in
`$XDG_CONFIG_HOME/thymewm/launcher.conf` (or `~/.config/thymewm/`). The first
run seeds screen 0 from the theme's home widgets and the apps marked
`"home": true` (icons style) or the whole catalogue (tile/bare styles). The
file records `screen_count`, `current_screen`, and per screen
`screenN.widgets = clock search` / `screenN.apps = id id ...`. Up to 8 screens;
each screen can hold one Clock and one Search widget, and the same app
placement/order is editable via long-press edit mode. Unknown app ids are
dropped on load. `settings.conf` beside it stores `virtual_nav`, `wifi`,
`bluetooth`, `volume` and `brightness` (0–100).
