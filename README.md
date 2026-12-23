# ThymeWM

A small, mobile-first X11 window manager for the HTC Dream and Motorola
Backflip (`motus-mainline`) with an **LVGL** shell, Android-launcher-style
**theme packages**, home-screen widgets, an **ICS-style recent-tasks** view,
a **Themes carousel** for switching themes at runtime, a **multi-screen
launcher** with hold-to-edit coverflow and drag re-ordering, a **quick settings**
status dropdown, and a **Settings app** for system controls, physical buttons
and an optional Android-style virtual navigation bar.

The default — and currently only bundled — theme is **Crazy Home Lite 2.16**,
normalized from its APK into `themes/crazyhome-lite/`. Its home screen follows
the reference: large Crazy Clock, one row of four icons, and a five-slot tray
with the raised All Apps button. The tray art is ARGB, so the wallpaper shows
through it. The **virtual Back / Home / Recents bar is off by default**; enable
it in **Settings** (or set `virtual_nav = on` in `settings.conf`). Additional
theme packages placed beside it in the theme directory automatically appear as
side cards in the carousel.

| Crazy Home Lite home (default, virtual nav off) | ThymeWM Themes carousel |
|---|---|
| ![home](docs/screenshot-crazyhome-home.png) | ![themes](docs/screenshot-themes-carousel.png) |

| Settings: physical buttons + virtual nav toggle | Home with virtual navigation bar enabled |
|---|---|
| ![settings](docs/screenshot-settings.png) | ![nav on](docs/screenshot-crazyhome-nav-on.png) |

| ICS recent tasks (virtual nav enabled) | Crazy Home Lite app drawer |
|---|---|
| ![recents](docs/screenshot-crazyhome-recents.png) | ![drawer](docs/screenshot-crazyhome-drawer.png) |

| Quick settings dropdown | Hold-to-edit screen carousel |
|---|---|
| ![quick settings](docs/screenshot-quick-settings.png) | ![edit screens](docs/screenshot-edit-screens.png) |

*Screenshots are real 320x480x16 captures from the Motorola Backflip
(`motus-mainline`); the same build runs on the HTC Dream target.*

## What works today

- **X11 WM core** (`src/wm.c`)
  - `SubstructureRedirect` window manager; refuses to start when another WM
    owns the display; adopts windows that were already open.
  - One foreground app at a time, fitted between status bar and dock; other
    managed apps stay hidden (iconified) without reparenting or a compositor.
  - EWMH/ICCCM basics: `_NET_SUPPORTING_WM_CHECK`, `_NET_CLIENT_LIST(_STACKING)`,
    `_NET_ACTIVE_WINDOW`, `_NET_WORKAREA`, `_NET_WM_STATE` (focused/hidden/
    fullscreen), `WM_STATE`, `WM_CHANGE_STATE` iconify, `_NET_CLOSE_WINDOW`,
    `WM_DELETE_WINDOW`, title updates.
  - **Recent tasks**: in direct-fb mode the task manager tracks recent app launches and lets you switch/relaunch, remove individual entries via `close_task`, or Remove all; in X11 mode it is the live client MRU list below. Opens on **holding the mapped Home button** (450 ms),
    the **mapped Menu / Recents button**, or the virtual Recents button when
    enabled. Back / second Menu closes it and restores the previous app; card
    tap switches apps (rows use the ICS layout: large app name on the left and
    a wide screenshot card on the right); **Remove all** closes all managed
    apps. Cards carry a real downscaled RGB565 screenshot captured when
    the app was hidden.
  - Launch matching via pending child PIDs / `_NET_WM_PID` (with an oldest
    launch fallback for plain Xt clients such as `xmessage`), so cards show the
    catalogue name/icon instead of the raw X title.
  - In-process theme switching re-fits client geometry, overlay shape and
    `_NET_WORKAREA`; running/hidden apps survive a theme change (the Settings
    virtual-nav toggle rebuilds the shell through the same deferred path).
  - **Launcher screens** (`src/launcher.c`, `src/carousel3d.c`): the home pages
    are a persisted model (`launcher.conf`) of up to 8 screens, each with an
    ordered app list and optional Clock/Search widgets. Icon and widget grid
    slots are stored per orientation (`_l` lines hold the landscape grid), so
    rotating never reshuffles the other layout. Swipe left/right to
    change pages; long-press home (background or an icon) opens the
    **true-perspective 3D screen carousel**: each screen is snapshotted
    (reflecting its real widget sizes) and texture-mapped onto panels joined
    **edge-to-edge into a closed regular N-gon prism** (no overlapping panels:
    5 pages form a pentagon, 6 a hexagon, and so on). One or two pages use a
    flat layout. On drag the camera dollies backwards to frame the whole
    polygon; panels pop outward with overshoot animation and lifted drop
    shadows, the current wallpaper is blurred/dimmed behind them, and the drag
    freely orbits the camera around the polygon (yaw + pitch).
    Releasing eases the camera back to the selected page. Tap a side screen to
    select it, drag icons to reorder or to an edge to move them between
    screens. The carousel keeps the SPB-style organizer controls
    only: left **gear** opens the widget chooser (Clock/Search), centre **home**
    exits edit mode, right **+** adds a page (long-press removes the current
    page). Entering edit mode, page swipes, icon drags and quick-panel
    open/close transitions are animated. In landscape the launcher reflows
    (app grid left, clock/widgets in the right half), and the editor snapshots
    and carousel panels use the matching landscape aspect instead of portrait.
    Long-pressing an app icon opens a single-screen **Edit mode** overlay
    directly over that page (status bar replaced with "Edit mode" on the left
    and an **Edit Screens** button on the right); icons can be dragged/removed
    there and the button hands off to the multi-screen carousel. Theme packages
    configure the editor through the `editor` block (`style: carousel|single|none`,
    `pullback`, `orbit`, `blur_background`, `background_dim`, `panel_pop`, `wrap`); e.g. TouchWiz
    style themes can select `style: "none"` or `"single"`.
  - **Status-bar quick settings** (tap the status bar): dropdown panel with
    Brightness and Volume sliders, Wi-Fi/Bluetooth toggles, and a scrollable
    notification list with Clear. Slider writes go straight to the kernel:
    ALSA `Master Playback Volume` via `/dev/snd/controlC*`, backlight via
    `/sys/class/backlight/*/brightness`, Wi-Fi via `wlan0` interface flags, and
    Bluetooth via HCI when an adapter exists. Values persist in
    `settings.conf` alongside `virtual_nav`.
  - **Settings app** (`src/keymap.c`): a settings hub with pages for
    **Wireless** (Wi-Fi/Bluetooth), **Sound & display** (the same brightness
    and volume controls as quick settings), **Hardware buttons**, **Navigation**
    (virtual bar) and **Apps** (per-app window mode); maps the Backflip's
    physical/capacitive buttons to **Home**, **Back**, **Menu / Recents**,
    **Volume Up**, **Volume Down**, **Mute** and **Power**. Capture records the
    **raw X11 keycode**
    (`Linux evdev code + 8`), not a keysym, so buttons work even where Xorg
    leaves them without symbols. Mappings persist in
    `$XDG_CONFIG_HOME/thymewm/buttons.conf` (or `~/.config/thymewm/`); the
    virtual-nav preference persists in `settings.conf` and defaults to off.
    Defaults are Home=110, Back=166, Menu=147; reset restores them.
  - The X cursor is hidden over ThymeWM-owned surfaces (launcher, picker,
    recents, overlay); apps keep their own cursor.
  - On SIGINT/SIGTERM it drops WM state, un-hides clients and leaves them
    visible.
- **Samsung-style Apps drawer**
  - Opening slides the desktop down over the blurred wallpaper while the app
    pages fly in from below; closing flies the pages out while the desktop
    slides back up. Pages swipe horizontally.
  - After the last app page is a **Widgets picker** showing Clock, Search and
    every installed custom widget package with previews. Press-drag a widget
    onto the desktop to add it (or move an existing one) at the drop cell.
- **Internal apps & Xorg placeholder**
  - Default shortcuts are the four internal apps: **About**, **Themes**,
    **Settings** and **Terminal**, all running inside the shell without Xorg.
    About shows version/theme/display/widget-package info; Terminal provides a
    command prompt with scrollback (`clear`/`exit` work).
  - **On-screen keyboard**: a responsive QWERTY/123-symbol keyboard slides up
    for Terminal and the Search overlay, with Shift, Backspace, Space, Enter,
    digits and common shell punctuation. It sits above the nav bar and resizes
    Terminal's input/output area while open. When a hardware keyboard is
    detected (any X11 display, or a full keyboard on the fbdev evdev node) it
    stays hidden; the **ABC** button in the Terminal header toggles it manually.
  - External Xorg applications still use the offscreen X-server handoff. While
    it starts (and if it fails because Xorg/Xvfb is missing) a full-screen app
    placeholder is shown with the app icon/name and the error; Back/Home returns
    to the launcher instead of flashing straight back.
- **Widget packages** (`src/widgets.[ch]`, `widgets/README.md`)
  - Apps can ship home-screen widgets as declarative `.thwg` directories
    containing `widget.json` + optional PNG/raw assets. Packages live under
    `~/.local/share/thymewm/widgets/`, `/usr/share/thymewm/widgets/`, `./widgets/`
    or `$THYMEWM_WIDGET_DIRS` and are data-only (no code execution).
  - Manifest declares `size` in `"x,y"` icon cells, optional `open_app` tap
    target, box styling and up to 24 percent-positioned elements: `rect`,
    `text` (with `{time}`, `{date}`, `{battery}`, `{volume}`, `{wifi}`,
    `{bluetooth}` tokens), `image` (PNG/ARGB8888/RGB565) and live `bar`
    bindings. Custom widgets appear in Edit mode's **+ Widget** panel, drag and
    snap on the same grid as icons and built-in widgets, and persist by id in
    `launcher.conf`. A working `System Monitor` example lives in
    `widgets/system-monitor/`.
- **LVGL shell** (`src/ui.c`)
  - Status bar: clock, active-window title, and a battery icon with fill +
    percentage when a `power_supply` battery exists (the fill switches to the
    accent color while charging; `capacity_level` is used when `capacity` is
    absent). Crazy Home Lite uses a right-aligned 12-hour clock.
  - Launcher styles: coloured `tile`, glyph `bare`, or `icons` (theme icon pack
    with glyph fallback). In **icons** style the launcher page shows apps with
    `"home": true`; the rest live in the All Apps drawer.
  - All Apps drawer with optional theme background (`drawer_bg`), opened by the
    dock centre All Apps button. The first two drawer cells are built-in
    **Themes** (opens the carousel, using the APK themes icon when available)
    and **Settings**. Tile/bare launchers append built-in Themes and Settings
    tiles at the end of the home grid.
  - **Settings overlay**: three hardware-action rows with the current captured
    key label and a Press/Cancel button (tap Press, then press a phone button;
    Esc cancels), Reset buttons to defaults, Done, and the Virtual navigation
    bar On/Off toggle.
  - **Virtual navigation bar** (opt-in): three bottom buttons — Back, Home
    (short press = home, long press = recents), Recents — styled by the theme's
    `nav_bar` block (`nav_back`, `nav_home`, `nav_recent` images or glyph
    fallbacks). When enabled it is the topmost LVGL layer and its height is
    reserved by the launcher, drawer, dock, overlays, client work area and
    shaped X overlay.
  - **Home widgets** (`widgets` in `theme.json`): analog **Crazy Clock** (APK
    dial, LVGL-drawn hour/minute/second hands, updates every second) and an
    opt-in **Search** bar (physical-keyboard filtering over the app catalogue;
    Return opens the first match, Esc/Cancel/Back closes). Widgets declare
    their footprint in launcher icon cells, e.g. `"size": "3,3"` for Clock
    and `"size": "4,1"` for Search; the launcher grid is dynamic and square
    on both phones and tablets.
  - Dock supports chip buttons or tray art: Home, Tasks, optional centre action
    and quick-dock apps. Home long-press opens recent tasks. Tray images may be
    ARGB8888, so wallpaper shows through the tray on the launcher.
  - Pointer input arrives as X11 events on the shell windows and is fed to
    LVGL; 16-bit RGB565 rendering is converted to the X visual (tested at 16 bpp
    and 24 bpp TrueColor).
- **App catalogue and `.desktop` discovery** (`src/apps.c`, `config/apps.json`)
  - Every visible XDG `.desktop` application (`Type=Application`, not
    `NoDisplay`/`Hidden`) is merged into the catalogue and gets a drawer cell.
    `Icon=` is matched against the theme icon pack; otherwise the freedesktop
    icon name is resolved to a raster PNG/XPM file across the installed icon
    themes (hicolor first, then breeze/oxygen/etc.) and shown in front of a
    rounded palette-derived tile with an accent border. Unknown or SVG-only
    icons fall back to the app glyph on the same palette tile. `Terminal=true` entries are launched through `xterm -e`.
    Field codes (`%f`, `%U`, `%i`, ...) are stripped from `Exec=`.
  - `.desktop` apps are drawer-only by default. Place any of them on the home
    page or dock with an exec-less `apps.json` override:
    ```json
    { "id": "xterm", "home": true, "dock": true, "icon": "terminal", "name": "Terminal" }
    ```
    Use `./build/thymewm --list-apps` to see merged ids, names, icon keys and
    current placement. `apps.json` entries with `exec` remain full manual apps
    and take precedence over same-id desktop entries. User icon choices come
    from `"icon"` in `apps.json` or new `"icons"` entries in the theme.
  - `THYMEWM_DESKTOP_DIRS` (colon-separated `applications` dirs) overrides the
    XDG search path for tests.
- **Themes carousel** (the "ThymeWM themes carosal" sketch)
  - Full-screen overlay: "Themes" title + accent underline, cover-flow preview
    cards (previous/next peeking at the screen edges when more than one theme
    is installed, selected card large in the centre), selected theme name,
    square page-indicator strip, hint and THYMEWM THEMES footer.
  - Preview cards are rendered from each theme package: RGB565 wallpaper
    downsample (or gradient), mini clock, four-icon row and mini dock.
  - Tap a side card or use **Left/Right** to browse; tap the centre card or
    press **Return** to apply; **Back/Esc** cancels. Hidden/running apps survive
    the switch.
  - Discovered from the current theme's parent directory, `./themes`, XDG data
    dirs and `/usr/local/share/thymewm/themes`, `/usr/share/thymewm/themes`;
    the current theme is first. Up to 8 themes.
- **Theme packages** (`src/theme.c`, `themes/`)
  - Schema 1 `theme.json`: palette, gradient/raw-RGB565 wallpaper, status bar,
    dock, launcher, optional `nav_bar`, window margins, motion, named raw
    **images** (dock art, buttons, clock dial, drawer background, nav icons),
    an **icon pack**, and **widgets**.
  - Bundled `themes/crazyhome-lite`; `thymewm --check` validates a package
    without opening X. See [`themes/README.md`](themes/README.md).
- **APK tooling**
  - `tools/apk_probe.py` — stdlib-only manifest/AXML/resource inventory.
  - `tools/theme_import.py` — `crazyhome-lite` normalizer (Pillow + numpy on the
    import host only).

### Not implemented yet

- Swipe-to-dismiss on recent cards (Remove all, Back, Menu and card tap
  work); animated picker transitions; wallpaper picker (the carousel picks
  themes; `--wallpaper` selects the Crazy Home Lite wallpaper at import).
- Direct `.apk` loading at runtime: APKs are normalized first. Third-party
  Android AppWidgets and Crazy Clock's APK hand sprites are not executed; the
  clock uses the APK dial with LVGL-drawn hands.
- Loading freedesktop SVG icons directly: PNG and XPM `.desktop` icons are
  resolved through hicolor/pixmaps; SVG-only icon names still use the palette
  tile + glyph fallback (override `"icon"` to pick a pack icon).
- `.desktop` `OnlyShowIn`/`NotShowIn`/`TryExec` filtering, single-instance
  launching, startup notification, client-side frames, RandR rotation.
- On-device verification on the HTC Dream itself; the Motorola Backflip
  (`motus-mainline`, Debian 12 + Xorg fbdev) is verified.
- Recents cards for Xorg apps are not yet wired in direct-fbdev mode (single
  active app handoff works: launch, capture/input, and return to the shell).
- The Dream emulator initramfs has no offscreen X server installed, so on that
  emulator only the direct-fb shell path has been exercised; Xvfb handoff is
  covered by the host `xhandoff` integration test.

## HTC Dream / Backflip constraints

- HTC Dream: MSM7201A / ARM1136JF-S (ARMv6, no VFP), 528 MHz, 192 MB RAM
  (~96 MB usable). Motorola Backflip: MSM7201A ARMv6, 244 MB RAM in the
  motus-mainline Debian image.
- Both panels are 320x480 RGB565; Xorg `fbdev` (Backflip) or `fbdev`/`msm`
  (Dream) over plain X11 + SHAPE, no compositor assumed. The 2D LVGL shell is
  rasterized in software; the 3D screen editor uses OpenGL ES 1.1 (via the
  static Adreno 130 EGL/OSMesa stack) when built with `THYMEWM_GL_A130`, and
  falls back to the fixed-point software renderer on non-GL hosts or when
  `THYMEWM_GL=0`.
- On the MSM7201A phones ThymeWM takes over the VT/framebuffer console at
  startup (`KDSETMODE KD_GRAPHICS` + unbinds the `fbcon` vtconsole) so the
  console cursor/getty cannot paint over the WM, and re-unblanks `fb0` every
  two seconds to defeat stray framebuffer blanking.
- Memory choices:
  - LVGL heap: 768 KB; partial draw buffer about 30 KB at 320x480.
  - X11 `XImage` framebuffer: 300 KB at 16 bpp.
  - Theme images load lazily from raw files and are cached: wallpaper 300 KB
    (320x480 RGB565), drawer background ~250 KB (only when opened), 256x256
    clock dial ~262 KB, transparent dock tray ~70 KB (ARGB), icons/buttons
    ~9 KB each (48x48).
  - Recent thumbnails: 76 px wide, max 128 px tall, RGB565 (~15-19 KB each,
    capped by 24 clients ≈ 0.45 MB worst case).
  - The theme picker temporarily downsamples up to three preview wallpapers
    (about 50-85 KB each) and frees them when closed.
  - The 3D editor temporarily captures one 224x336 RGB565 screen texture per
    page (~150 KB each, up to ~1.2 MB for 8 pages) and renders into a
    320x386 RGB565 carousel buffer (~247 KB); textures are freed when leaving
    edit mode. With GL enabled the EGL pbuffer renders on the Adreno 130 and
    reads back into that buffer; power-of-two RGBA8888 copies are uploaded
    only when textures change. The software fallback uses integer fixed-point
    scanline rasterization.
  - Fixed-size client/app/theme tables; no per-frame heap allocation in the WM.
  - Expect roughly 2.5-3 MB of WM heap/static with the full Crazy Home Lite
    assets in use, before Xlib/Xorg overhead.
- The 2D shell is software rendered; per-channel lookup tables convert RGB565
  to the X visual. The 3D screen editor uses GLES 1.1 when built with
  `THYMEWM_GL_A130` (the static Adreno 130 build is ~15 MB because it embeds
  Mesa/OSMesa), otherwise the built-in software renderer.
- Cross toolchain file for the blmobile ARMv6 musl compiler is included; the
  resulting static binary (LVGL + X11/Xext included, plus Mesa when
  `THYMEWM_GL_A130=ON`) was tested on the Backflip.

## Build and run on the host

Arch packages: `base-devel cmake ninja pkgconf libx11 libxext` (plus
`xorg-server-xvfb` for a throwaway display). Importing themes additionally
needs `python-pillow` and `python-numpy`.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
./build/thymewm --check
./build/thymewm --list-apps | head -30
```

First configure downloads the pinned LVGL 9.6.1 archive and checks its SHA-256.
Offline builds can pass `-DTHYMEWM_LVGL_DIR=/path/to/lvgl`.

Run on a dedicated/test X server, not your live desktop session:

```sh
Xvfb :2 -screen 0 320x480x16 -nolisten tcp -ac -noreset &
DISPLAY=:2 ./build/thymewm --display :2
```

Theme selection: `--theme DIR` > `$THYMEWM_THEME` > `crazyhome-lite` in
`$XDG_DATA_HOME/thymewm/themes`, `~/.local/share/thymewm/themes`,
`/usr/share/thymewm/themes`, `/usr/local/share/thymewm/themes`, `./themes`.
Apps: `--apps FILE` > `$THYMEWM_APPS` > `~/.config/thymewm/apps.json` >
`/etc/thymewm/apps.json` > `/usr/share/thymewm/apps.json` >
`./config/apps.json`. Other flags: `-d/--display NAME` (also exported to
launched apps), `--check`, `--list-apps`, `--help`, `--version`.

```sh
cmake --install build --prefix /usr
# installs bin/thymewm, share/thymewm/themes/crazyhome-lite,
# and share/thymewm/apps.json
```

### Controls

| Input | Action |
|---|---|
| Swipe launcher left / right | Change home screen (animated slide) |
| Long-press an app icon | Open single-screen **Edit mode** (drag/reorder icons, red x remove badges, widget remove badges) |
| Long-press home background | Enter multi-screen **Edit Screens** 3D carousel |
| In single Edit mode: top-right **Edit Screens** | Switch to the multi-screen 3D screen editor |
| In single Edit mode: red x badge / Back | Remove a home icon, dock app icon, or widget / exit back to home |
| Drawer: press-and-hold an app, then drag | Drag from the Apps drawer onto the home grid or bottom dock to add it back/place it |
| In edit mode: drag carousel | Camera pulls back, panels detach/pop with shadows, drag orbits the camera freely; the panel closest to the camera becomes the selected edit screen and release eases it to the front |
| In edit mode: tap side screen / swipe | Navigate pages; with theme `editor.wrap: true` scrolling loops last ↔ first |
| In edit mode: tap a side screen | Select that screen |
| In single Edit mode: drag icon | Drop on any grid cell (empty space leaves a gap; occupied cell swaps); red x badge removes icon |
| In edit mode: left gear button | Open **Screen & Widgets** panel (remove clock/search widgets, **Remove screen**, or long-press `+` to remove) |
| In edit mode: centre home button | Exit edit mode (saves the selected screen) |
| In edit mode: right + button / long-press | Add a page after this screen / remove current page |
| Tap status bar, or swipe down from it | Open/close Quick settings dropdown (partial pull follows the finger) |
| Volume Up / Down / Mute keys (X11 and fbdev) | Adjust/mute system volume with a transient on-screen Volume HUD; works globally even while an X11 app is focused |
| Power key (X11 and fbdev) | Open/close the Power menu (Power off / Reboot / Cancel) |
| Quick settings: Brightness / Volume | Drag sliders (kernel backlight / ALSA mixer) |
| Quick settings: Wi-Fi / Bluetooth | Toggle interface; notifications show result |
| Quick settings: Clear | Clear the notification list |
| Quick settings: swipe a notification sideways | Dismiss that notification |
| Tap an app / dock quick app | Launch it |
| Mapped Home (short) or virtual Home | Go to launcher |
| Hold mapped Home ≥450 ms, or hold dock Home | Open recent tasks |
| Mapped Menu / Recents or virtual Recents | Toggle recent tasks |
| Mapped Back or virtual Back | Close picker → search → settings → drawer → recents (restore app) → home |
| Alt+Tab | Cycle managed apps (closes recents) |
| Dock centre All Apps | Toggle app drawer from launcher; from an app, go home |
| Drawer Themes / Settings cells | Open the ThymeWM Themes carousel / Settings app |
| Settings: category row | Open that page (Wireless, Sound & display, Hardware buttons, Navigation, Apps, Device info); Back returns to the hub |
| Settings: Press then a phone button | Capture that button's raw X keycode for Home, Back, Menu / Recents, Volume Up/Down, Mute or Power (Esc cancels) |
| Settings: Virtual navigation bar | Toggle the bottom Back / Home / Recents bar (default Off) |
| Settings: Reset buttons | Restore default keycodes 110 / 166 / 147 |
| Carousel: tap side cards, Left/Right | Browse themes (when 2+ are installed) |
| Carousel: tap centre card, Return | Apply selected theme |
| Carousel: Back / Esc | Close without applying |
| Tap Search widget or Terminal | Open with the on-screen keyboard (physical keys still work too) |
| OSK: 123 / ABC, Shift, Del, Space, Enter | Switch symbols/letters, uppercase, backspace, space, run/submit |
| Esc on desktop | Close search, picker or recents |

## Theme workflow (including the APK)

Runtime themes are normalized directories (`theme.json` + raw assets). The
default Crazy Home Lite theme is already imported; re-run or adapt the importer
for new drops:

```sh
# 1. Inspect any new APK
tools/apk_probe.py themes/incoming/<theme>.apk

# 2. Re-import Crazy Home Lite (wallpaper 1=NYC mono, 2=NYC blue, 3=harbour gold)
python3 tools/theme_import.py crazyhome-lite \
    themes/incoming/Crazy_Home_Lite-2.16.apk themes/crazyhome-lite --wallpaper 1

# Optional: also enable the Search home widget (not shown in the reference)
python3 tools/theme_import.py crazyhome-lite \
    themes/incoming/Crazy_Home_Lite-2.16.apk themes/crazyhome-lite --with-search

# 3. Validate and run
./build/thymewm --check
DISPLAY=:2 ./build/thymewm --display :2
```

What the Crazy Home Lite importer pulls from the APK:

- `res/drawable-mdpi/wallpaper*.jpg` → centre-cropped 320x480 RGB565 wallpaper.
- 37 `res/drawable-mdpi/icon_*.png` → 48x48 ARGB8888 icon pack (includes
  `themes`, used by the Themes drawer cell, and `search`).
- `res/drawable-port/dock_tray.png` → **ARGB8888** dock tray with its original
  alpha preserved, so wallpaper shows through; `all_apps_button.png` → All Apps
  icon; the theme uses four quick-dock apps around the centre All Apps button
  (built-in Settings is not a tray app). The importer also generates the 32x32
  ARGB `nav_back`, `nav_home` and `nav_recent` icons and enables the theme's
  `nav_bar` block; Home has no dock button in this layout. Preview clock hands
  are drawn by ThymeWM.
- `res/drawable-hdpi/drawer_bg.png` → 320x399 RGB565 drawer background.
- `res/drawable-hdpi/clock_dial.png` → 256x256 Crazy Clock dial, positioned
  below the status bar above the four-icon home row and tray.
- `provenance.json` records APK SHA-256, package/version and every source
  resource. `themes/incoming/` is git-ignored; the imported theme directory is
  kept in the tree.

Add another normalized theme directory under `themes/` (or the installed theme
directory) and it appears in the carousel next to Crazy Home Lite. A different
launcher-theme family needs its own normalizer branch because launcher layouts
usually live in app code rather than portable resources.

## Direct framebuffer shell (scaffold)

`src/fbdev.[ch]` adds a direct Linux framebuffer backend that bypasses the
Xorg desktop for the shell. It uses LVGL's `lv_linux_fbdev` driver on
`/dev/fb0` and reads touch/keypad events directly from evdev with the same
raw-code button map (`Linux evdev code + 8`) as the X11 WM. Touchscreens are
mapped through the panel; a relative pointer device (PS/2 or USB mouse, e.g.
under QEMU) is also accepted on the touch node: it gets a small on-screen
cursor and its `REL_X`/`REL_Y` motion and left button drive the shell.

```sh
# Backflip: auto-rotate from the LIS331DLH accelerometer (default)
./build/thymewm --fbdev /dev/fb0 --fb-rotate auto \
  --fb-touch /dev/input/event1 --fb-keys /dev/input/event0 \
  --xdisplay :1
```

`--fb-rotate auto` (the default when no rotation is given) reads the
Backflip LIS331DLH accelerometer directly through `/dev/i2c-0` (loading the
`i2c-dev` module if needed), classifies gravity into 0/90/180/270 with a
short stability filter, and rebuilds the shell for the new logical
resolution. Lying flat keeps the current orientation. Touch coordinates are
mapped through the physical panel and rotated by LVGL. Fixed rotations
`0/90/180/270` are still supported via `--fb-rotate N` or
`THYMEWM_FB_ROTATE`.

For app handoff, make sure an offscreen X server is available, e.g. install
`xvfb` or set `--xserver '/usr/local/bin/my-xorg :{display} -screen 0
{width}x{height}x16 ...'`.

`--fbdev` can also be set through `THYMEWM_FBDEV`; input paths and transform
have `THYMEWM_FB_TOUCH`, `THYMEWM_FB_KEYS`, `THYMEWM_FB_ROTATE` and
`THYMEWM_FB_TOUCH_TRANSFORM=swap,invert-x,invert-y` equivalents. The touch
transform matches Xorg's landscape `SwapAxes` + `InvertY` mapping and is
covered by `tests/test_fbdev.c`.

Implemented: framebuffer display via LVGL, direct evdev touch/keypad input,
physical Home/Back/Menu mapping and key capture, virtual nav setting, theme
switching, console takeover/blank prevention on MSM7201A phones, and X app
handoff. On launch, `src/xhandoff.[ch]` starts an offscreen X server for the
app-surface size, runs the app with `DISPLAY` pointing at it, resizes/focuses
its top-level window, captures the root window with `XGetImage` into an LVGL
RGB565 image, and injects touch/key events with XTest via `xcb-xtest`. The
LVGL image is positioned below the status bar and extends over the dock
strip (statusbar mode) or fills the screen (full-screen mode), and Home/Back
or app exit tears down the server and returns to the shell.

The offscreen server command defaults to
`Xvfb :{display} -screen 0 {width}x{height}x16 -nolisten tcp -ac -noreset -br`
and can be changed with `--xserver CMD` / `THYMEWM_XSERVER`; tokens are
`{display}`, `{screen}`, `{width}` and `{height}`. `--xdisplay NAME` /
`THYMEWM_XDISPLAY` select the display (default `:1`). Install `xvfb` (or point
the template at an Xorg dummy/fbdev config) for app handoff; if the server
cannot start, ThymeWM logs the error and stays on the launcher. The host test
`tests/test_xhandoff.c` runs Xvfb + `xmessage`, verifies captured RGB565
pixels, and is skipped if `Xvfb` is unavailable (`THYMEWM_TEST_XVFB` selects
the binary).

## Cross build (ARMv6, Backflip/Dream)

The toolchain file targets ARMv6 soft-float musl with static linking. For
hardware-accelerated 3D editing on the Adreno 130, build with
`-DTHYMEWM_GL_A130=ON` and point `THYMEWM_MESA_A130_DIR` at an
`adreno130-mesa` tree with `libOSMesa.a` built for gcc-13-musl-armv6 (the
same stack used by glasshome):

```sh
export PATH=/run/media/brewmasters/codestuff/blmobile/toolchain/prefix/gcc-13-musl-armv6/bin:$PATH
cmake -S . -B build-arm -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/armv6-linux-musleabi.cmake \
  -DTHYMEWM_LVGL_DIR=/path/to/lvgl-9.6.1 \
  -DTHYMEWM_GL_A130=ON \
  -DTHYMEWM_MESA_A130_DIR=/path/to/adreno130-mesa \
  -DCMAKE_PREFIX_PATH=/path/to/merged/target/usr \
  -DPKG_CONFIG_LIBDIR=/path/to/merged/target/usr/lib/pkgconfig
cmake --build build-arm -j"$(nproc)"
```

The Adreno 130 GL backend needs the GPU microcode at runtime (`A130_UCODE`,
or `/opt/thymewm/ucode.bin` next to the binary); without `/dev/a130` and the
microcode it automatically uses the software carousel renderer.

The overlay needs `libX11`, `libXext` and their static deps (`libxcb`, `libXau`,
`libXdmcp`); the blmobile `.work/*/stage` trees provide ARMv5TE-compatible
static libs. The resulting binary is self-contained (musl + LVGL + Xlib).

On the Backflip test image, Xorg was configured for `/dev/fb0` (fbdev, 16 bpp,
320x480) with evdev on `/dev/input/event0` (keypad) and `/dev/input/event1`
(touch). The Backflip keyboard's Alt layer (numbers/symbols, no number row)
uses the custom XKB layout in `tools/backflip-xkb/motus`; install it as
`/usr/share/X11/xkb/symbols/motus` and set `XkbLayout "motus"`. The direct-fb
handoff applies the same layout to its Xvfb automatically and forwards key
press/release pairs so held Shift/Alt modifiers reach X11 apps. Boot cmdline console blanking is controlled by the board DTS
(`consoleblank=0` in `qcom-msm7201a-motorola-motus.dts` and the Dream DTS);
the rebuilt image is `backflip/mainline/out/motus-mainline.img`.
`arch/arm/configs/dream_defconfig` also enables `CONFIG_CHARGER_MOT=m`; the
initramfs loads `mot-charger` and its charger loop announces USB/PC or wall
cable state to the modem through `/sys/devices/platform/charger/cable`.

## Source layout

```
CMakeLists.txt              host/cross build, LVGL fetch, tests, install
cmake/toolchains/           armv6-linux-musleabi toolchain file
config/lv_conf.h            lean LVGL config (RGB565, ARGB8888 assets, line)
config/apps.json            11-app sample catalogue with icon/home/dock keys
src/main.c                  CLI, default paths, app context, theme discovery,
                            deferred theme application, WM/UI wiring
src/theme.[ch]              schema 1 loader: palette, dock, nav_bar, icons,
                            images, widgets
src/apps.[ch]               apps.json + XDG .desktop merge and overrides
src/carousel3d.[ch]         software perspective 3D screen carousel renderer
src/carousel3d_gl.[ch]      OpenGL ES 1.1 (EGL) hardware screen carousel renderer
src/fbdev.[ch]              direct /dev/fb0 LVGL shell + evdev input scaffold
src/xhandoff.[ch]           offscreen X server, app capture + XTest input handoff
src/keymap.[ch]             raw X keycode button map + settings.conf persistence
src/launcher.[ch]           multi-screen layout model + launcher.conf persistence
src/sysui.[ch]              ALSA volume, backlight, Wi-Fi and Bluetooth helpers
src/wm.[ch]                 X11 WM, task manager, thumbnails, key capture/holds,
                            theme retarget/switch queue, LVGL display glue
src/widgets.[ch]            declarative app widget package loader/bindings
src/ui.[ch]                 LVGL shell, widgets, multi-screen launcher + editor,
                            quick settings, Settings, drawer, search, nav bar,
                            recent tasks, Themes carousel
src/jsmn.h                  vendored MIT JSON tokenizer
themes/crazyhome-lite/      default imported Crazy Home Lite 2.16 theme
themes/incoming/            APK drops (git-ignored)
themes/README.md            theme schema and normalization notes
tools/apk_probe.py          APK manifest/resource/asset inspector
tools/theme_import.py       Crazy Home Lite -> schema 1 normalizer
tests/                      theme, apps, keymap/settings, launcher, fbdev and xhandoff tests
docs/                       screenshots
```

## Near-term roadmap

1. Swipe/tilt dismiss and subtle transitions for recent cards and the carousel.
2. More theme normalizers / downloadable theme packages beside Crazy Home Lite.
3. Real-device timing on the original HTC Dream; Debian 13 reflash for the
   Backflip; panel rotation/RandR and bpm packaging for the mainline rootfs.
