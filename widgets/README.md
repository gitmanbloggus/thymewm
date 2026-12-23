# ThymeWM widget packages (`.thwg`)

Apps can ship home-screen widgets using **ThymeWM Widget Packages**, a small
declarative format in the same spirit as Samsung `.wgt` or Windows gadgets but
rendered natively by LVGL. A package is a directory (conventionally named
`<id>.thwg/`) containing `widget.json` plus optional image assets. It is
data-only: no JavaScript, HTML or executable code runs inside the shell.

Install packages in one of these roots (first match wins by id):

- `$XDG_DATA_HOME/thymewm/widgets/` (or `~/.local/share/thymewm/widgets/`)
- `/usr/local/share/thymewm/widgets/`
- `/usr/share/thymewm/widgets/`
- `./widgets/`

`$THYMEWM_WIDGET_DIRS` overrides the list with colon-separated directories.
After restart, custom widgets appear in the **+ Widget** panel in Edit mode
alongside Clock and Search; they can be added, dragged across the icon grid,
and removed with the red x badge just like built-in widgets.

## Manifest: `widget.json`

```json
{
  "schema": 1,
  "id": "org.example.weather",
  "name": "Weather",
  "version": "1.0",
  "author": "Example App",
  "size": "2,2",
  "update_ms": 1000,
  "background": "#0d1822",
  "background_opacity": 82,
  "border_color": "#5ad1e6",
  "border_width": 1,
  "radius": 12,
  "open_app": "clock",
  "elements": [
    { "type": "text", "x": 5, "y": 8, "w": 90, "h": 34,
      "text": "{time:%H:%M}", "font_size": 24, "align": "center", "color": "#f2f7fa" },
    { "type": "text", "x": 8, "y": 56, "w": 84, "h": 16,
      "text": "{battery} {charging}", "font_size": 12, "align": "center" },
    { "type": "bar", "x": 10, "y": 76, "w": 80, "h": 10,
      "radius": 5, "binding": "battery", "color": "#5ad1e6", "track_color": "#263747" }
  ]
}
```

| Top-level key | Notes |
|---|---|
| `schema` | required, `1` |
| `id` | required; letters, digits, `.`, `_`, `-`; max 47 chars; `clock`/`search` reserved |
| `name`, `version`, `author` | strings, shown in the widget picker |
| `size` | required `"x,y"` in launcher icon cells (1–16 each); dragged as an x by y block |
| `update_ms` | optional refresh cadence hint (250–60000 ms) |
| `background`, `background_opacity` | box colour and 0–100 opacity |
| `border_color`, `border_width`, `radius` | rounded box styling |
| `open_app` | optional app id from `apps.json` / `.desktop`; tapping the widget launches it |
| `elements` | up to 24 declarative elements, positioned in **percent** of the widget box |

### Elements

All coordinates (`x`, `y`, `w`, `h`) are integer percentages of the widget
box, so a widget adapts to phone and tablet grid cells.

- **`rect`**: `color`, `opacity` (0–100), `radius`, `border_width`, `border_color`.
- **`text`**: `text` template, `font_size` (8–40), `color`, `align`
  (`left`/`center`/`right`), `wrap` (bool). Tokens are expanded on update:
  - `{time}` (default `%H:%M`) or `{time:%H:%M:%S}`
  - `{date}` (default `%a %d %b`) or `{date:%Y-%m-%d}`
  - `{battery}` (`76%` or `--`), `{battery_pct}` (`76` or `--`), `{charging}` (`Charging` or empty)
  - `{volume}` (`70%`), `{wifi}` (`On`/`Off`), `{bluetooth}` (`On`/`Off`)
- **`image`**: `src` (relative path inside the package, no `..` or leading `/`),
  `format` (`png`, `argb8888` or `rgb565`). Raw formats require `width` and
  `height` (max 1,048,576 pixels). ARGB files use little-endian B,G,R,A order
  like theme assets.
- **`bar`**: `binding` (`battery`, `volume` or `static`), `value` (0–100 for
  static), `radius`, `color`, `track_color`, `opacity`.

See [system-monitor/widget.json](../widgets/system-monitor/widget.json) for a
complete working package.
