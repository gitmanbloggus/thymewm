#!/usr/bin/env python3
"""Normalize a launcher APK into a ThymeWM theme package (schema 1).

The first supported family is Crazy Home Lite (com.cdproductions.apps.crazyhomelite):
its wallpaper, icon pack, dock tray, All Apps button, drawer background and the
Crazy Clock dial are converted to raw LVGL-friendly RGB565/ARGB8888 assets.
Executable commands never come from the APK; they stay in config/apps.json.

Usage:
    tools/theme_import.py crazyhome-lite APK OUTDIR [--wallpaper 1|2|3] [--with-search]

Requires Pillow + numpy on the build/import host (not on the G1).
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import shutil
import sys
import zipfile
from pathlib import Path

try:
    from PIL import Image, ImageDraw, ImageFilter, ImageOps
    import numpy as np
except ImportError as exc:  # pragma: no cover - host tooling check
    print(f"theme_import: needs Pillow and numpy on the import host ({exc})", file=sys.stderr)
    raise SystemExit(2)

IMPORTER_VERSION = "0.1.0"
PANEL_W, PANEL_H = 320, 480
ICON_SIZE = 48
DOCK_W, DOCK_H = 320, 56
STATUS_H = 25
DRAWER_W, DRAWER_H = 320, 399  # 480 - status 25 - dock 56
CLOCK_SIZE = 256

CRAZYHOMELITE_PACKAGE = "com.cdproductions.apps.crazyhomelite"
WALLPAPER_MEMBERS = {
    1: "res/drawable-mdpi/wallpaper.jpg",
    2: "res/drawable-mdpi/wallpaper2.jpg",
    3: "res/drawable-mdpi/wallpaper3.jpg",
}


def open_member(zf: zipfile.ZipFile, name: str) -> Image.Image:
    try:
        return Image.open(io.BytesIO(zf.read(name)))
    except KeyError as exc:
        raise SystemExit(f"theme_import: APK is missing {name}") from exc


def rgb565_bytes(im: Image.Image) -> bytes:
    a = np.asarray(im.convert("RGB"), dtype=np.uint16)
    v = ((a[:, :, 0] >> 3) << 11) | ((a[:, :, 1] >> 2) << 5) | (a[:, :, 2] >> 3)
    return v.astype("<u2").tobytes()


def argb8888_bytes(im: Image.Image) -> bytes:
    """Raw bytes in LVGL little-endian ARGB8888 order: B, G, R, A."""
    rgba = im.convert("RGBA")
    b, g, r, a = rgba.split()
    return Image.merge("RGBA", (b, g, r, a)).tobytes()


def fit_rgba(im: Image.Image, size: tuple[int, int]) -> Image.Image:
    return ImageOps.fit(im.convert("RGBA"), size, method=Image.Resampling.LANCZOS, centering=(0.5, 0.5))


def make_tasks_icon(size: int = ICON_SIZE) -> Image.Image:
    """Generate the virtual Tasks button icon (thymewm chrome, not from APK)."""
    ss = 4
    s = size * ss
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))

    # Soft drop shadow under the rounded-square base.
    shadow = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shadow)
    sd.rounded_rectangle([4 * ss, 6 * ss, 44 * ss, 45 * ss], radius=10 * ss, fill=(0, 0, 0, 150))
    shadow = shadow.filter(ImageFilter.GaussianBlur(1.5 * ss))
    im.alpha_composite(shadow)

    # Glossy dark base with a slight vertical gradient.
    base = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    grad = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    gp = grad.load()
    for y in range(s):
        t = y / max(1, s - 1)
        c = (int(38 + (18 - 38) * t), int(52 + (26 - 52) * t), int(68 + (36 - 68) * t), 255)
        for x in range(s):
            gp[x, y] = c
    mask = Image.new("L", (s, s), 0)
    ImageDraw.Draw(mask).rounded_rectangle([4 * ss, 4 * ss, 44 * ss, 43 * ss], radius=10 * ss, fill=255)
    grad.putalpha(mask)
    im.alpha_composite(grad)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([4 * ss, 4 * ss, 44 * ss, 43 * ss], radius=10 * ss, outline=(78, 102, 126, 255), width=ss)

    # Back card: Holo-blue outline; front card: pale ICS paper.
    d.rounded_rectangle([12 * ss, 11 * ss, 31 * ss, 30 * ss], radius=3 * ss, fill=(22, 46, 64, 255),
                        outline=(51, 181, 229, 255), width=2 * ss)
    d.rounded_rectangle([17 * ss, 18 * ss, 36 * ss, 37 * ss], radius=3 * ss, fill=(232, 242, 249, 255),
                        outline=(160, 194, 214, 255), width=ss)
    d.line([(21 * ss, 24 * ss), (32 * ss, 24 * ss)], fill=(51, 140, 190, 255), width=2 * ss)
    d.line([(21 * ss, 28 * ss), (30 * ss, 28 * ss)], fill=(112, 140, 160, 255), width=ss)
    d.line([(21 * ss, 32 * ss), (27 * ss, 32 * ss)], fill=(112, 140, 160, 255), width=ss)
    return im.resize((size, size), Image.Resampling.LANCZOS)


def make_nav_icon(kind: str, size: int = 32) -> Image.Image:
    """Android 4.x-style virtual navigation icons (dreamwm generated)."""
    ss = 4
    s = size * ss
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    white = (242, 245, 248, 255)

    def p(x: float, y: float) -> tuple[int, int]:
        return (int(round(x * ss)), int(round(y * ss)))

    if kind == "back":
        # Left arrow with a U-turn tail, the Holo back button silhouette.
        pts = [(17.0, 24.0), (22.5, 24.0), (26.5, 20.5), (26.5, 14.0), (22.5, 10.0), (13.5, 10.0)]
        w = int(3.0 * ss)
        for i in range(len(pts) - 1):
            d.line([p(*pts[i]), p(*pts[i + 1])], fill=white, width=w)
        r = 1.5 * ss
        for x, y in pts:
            cx, cy = p(x, y)
            d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=white)
        d.polygon([p(4.5, 10.0), p(13.5, 4.0), p(13.5, 16.0)], fill=white)
    elif kind == "home":
        # Filled house with an open doorway notch.
        d.polygon([p(16, 3.5), p(28.5, 14), p(25, 14), p(25, 28), p(18.5, 28),
                   p(18.5, 19.5), p(13.5, 19.5), p(13.5, 28), p(7, 28), p(7, 14), p(3.5, 14)],
                  fill=white)
    elif kind == "recent":
        # Two overlapping task cards.
        w = int(2.6 * ss)
        d.rounded_rectangle([p(4.5, 6.5), p(21.5, 21)], radius=2 * ss, outline=white, width=w)
        d.rounded_rectangle([p(10.5, 11), p(27.5, 25.5)], radius=2 * ss, outline=white, width=w)
    return im.resize((size, size), Image.Resampling.LANCZOS)


def write_bytes(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def write_image_asset(outdir: Path, relpath: str, form: str, im: Image.Image, size: tuple[int, int]) -> dict:
    if im.size != size:
        raise SystemExit(f"theme_import: asset {relpath} is {im.size}, expected {size}")
    write_bytes(outdir / relpath, rgb565_bytes(im) if form == "rgb565" else argb8888_bytes(im))
    spec = {"image": relpath, "width": size[0], "height": size[1]}
    if form == "rgb565":
        spec["format"] = "rgb565"
    return spec


def import_crazyhome_lite(apk_path: Path, outdir: Path, wallpaper_choice: int,
                          with_search: bool = False) -> dict:
    apk_bytes = apk_path.read_bytes()
    sha = hashlib.sha256(apk_bytes).hexdigest()
    with zipfile.ZipFile(io.BytesIO(apk_bytes)) as zf:
        names = set(zf.namelist())
        if "AndroidManifest.xml" not in names or "resources.arsc" not in names:
            raise SystemExit("theme_import: not an Android APK (manifest/resources missing)")
        if apk_path.name and "crazyhome" not in apk_path.name.lower() and "crazy" not in apk_path.name.lower():
            print("theme_import: warning: filename does not look like Crazy Home; trying anyway", file=sys.stderr)

        assets = outdir / "assets"
        if assets.exists():
            shutil.rmtree(assets)
        (assets / "icons").mkdir(parents=True, exist_ok=True)

        provenance: dict = {
            "importer": f"thymewm theme_import {IMPORTER_VERSION}",
            "family": "crazyhome-lite",
            "apk": {"file": apk_path.name, "sha256": sha, "size": len(apk_bytes),
                    "package": CRAZYHOMELITE_PACKAGE, "version": "2.16"},
            "wallpaper_choice": wallpaper_choice,
            "generated": [],
        }

        # --- wallpaper: centre-crop the 640x480 mdpi photo to 320x480 ----------
        wp_member = WALLPAPER_MEMBERS[wallpaper_choice]
        wp = ImageOps.fit(open_member(zf, wp_member).convert("RGB"), (PANEL_W, PANEL_H),
                          method=Image.Resampling.LANCZOS, centering=(0.5, 0.5))
        write_bytes(assets / "wallpaper.rgb565", rgb565_bytes(wp))
        provenance["generated"].append({"asset": "assets/wallpaper.rgb565", "source": wp_member,
                                        "transform": "crop 320x480 from 640x480, RGB565"})

        # --- icons: mdpi 48x48 pack, ARGB8888 --------------------------------
        icon_specs: dict[str, dict] = {}
        icon_members = sorted(n for n in names if n.startswith("res/drawable-mdpi/icon_") and n.endswith(".png"))
        for member in icon_members:
            key = Path(member).stem[len("icon_"):]
            im = open_member(zf, member).convert("RGBA")
            if im.size != (ICON_SIZE, ICON_SIZE):
                im = fit_rgba(im, (ICON_SIZE, ICON_SIZE))
            rel = f"assets/icons/{key}.argb"
            write_bytes(outdir / rel, argb8888_bytes(im))
            icon_specs[key] = {"image": rel, "width": ICON_SIZE, "height": ICON_SIZE}
            provenance["generated"].append({"asset": rel, "source": member, "transform": "48x48 ARGB8888"})
        if not icon_members:
            raise SystemExit("theme_import: no mdpi icon_*.png resources found")

        images: dict[str, dict] = {}

        # --- dock tray: keep the LA alpha channel so wallpaper shows through --
        tray_member = "res/drawable-port/dock_tray.png"
        tray = open_member(zf, tray_member).convert("RGBA")
        if tray.size != (DOCK_W, DOCK_H):
            tray = fit_rgba(tray, (DOCK_W, DOCK_H))
        images["dock_bg"] = write_image_asset(outdir, "assets/dock_bg.argb", "argb8888",
                                              tray, (DOCK_W, DOCK_H))
        provenance["generated"].append({"asset": "assets/dock_bg.argb", "source": tray_member,
                                        "transform": "LA -> ARGB8888, alpha preserved"})

        # --- dock buttons: All Apps from APK, Home from icon pack, Tasks generated
        apps_member = "res/drawable-port/all_apps_button.png"
        apps_btn = open_member(zf, apps_member).convert("RGBA")
        if apps_btn.size != (ICON_SIZE, ICON_SIZE):
            apps_btn = fit_rgba(apps_btn, (ICON_SIZE, ICON_SIZE))
        images["dock_all_apps"] = write_image_asset(outdir, "assets/dock_all_apps.argb", "argb8888",
                                                    apps_btn, (ICON_SIZE, ICON_SIZE))
        provenance["generated"].append({"asset": "assets/dock_all_apps.argb", "source": apps_member,
                                        "transform": "48x48 ARGB8888"})

        home_member = "res/drawable-mdpi/icon_home.png"
        home_spec = icon_specs.get("home")
        if home_spec is None:
            home_im = fit_rgba(open_member(zf, home_member), (ICON_SIZE, ICON_SIZE))
            home_spec = write_image_asset(outdir, "assets/dock_home.argb", "argb8888",
                                          home_im, (ICON_SIZE, ICON_SIZE))
            provenance["generated"].append({"asset": "assets/dock_home.argb", "source": home_member,
                                            "transform": "48x48 ARGB8888"})
        images["dock_home"] = dict(home_spec)

        tasks_im = make_tasks_icon(ICON_SIZE)
        images["dock_tasks"] = write_image_asset(outdir, "assets/icon_tasks.argb", "argb8888",
                                                 tasks_im, (ICON_SIZE, ICON_SIZE))
        provenance["generated"].append({"asset": "assets/icon_tasks.argb", "source": "thymewm generated",
                                        "transform": "48x48 ARGB8888"})

        # --- Android-style virtual navigation buttons (Back/Home/Recents) -----
        for kind in ("back", "home", "recent"):
            nav_im = make_nav_icon(kind, 32)
            rel = f"assets/nav_{kind}.argb"
            images[f"nav_{kind}"] = write_image_asset(outdir, rel, "argb8888", nav_im, (32, 32))
            provenance["generated"].append({"asset": rel, "source": "thymewm generated",
                                            "transform": "32x32 ARGB8888 Android nav icon"})

        # --- app drawer background: grayscale 480x800 -> 320x399 RGB565 --------
        drawer_member = "res/drawable-hdpi/drawer_bg.png"
        drawer = open_member(zf, drawer_member).convert("L").resize((DRAWER_W, DRAWER_H), Image.Resampling.LANCZOS)
        drawer_rgb = Image.merge("RGB", (drawer, drawer, drawer))
        images["drawer_bg"] = write_image_asset(outdir, "assets/drawer_bg.rgb565", "rgb565",
                                                drawer_rgb, (DRAWER_W, DRAWER_H))
        provenance["generated"].append({"asset": "assets/drawer_bg.rgb565", "source": drawer_member,
                                        "transform": "resize 320x399, RGB565"})

        # --- Crazy Clock dial (hands are LVGL lines) ----------------------------
        dial_member = "res/drawable-hdpi/clock_dial.png"
        dial = fit_rgba(open_member(zf, dial_member), (CLOCK_SIZE, CLOCK_SIZE))
        images["clock_dial"] = write_image_asset(outdir, "assets/clock_dial.argb", "argb8888",
                                                 dial, (CLOCK_SIZE, CLOCK_SIZE))
        provenance["generated"].append({"asset": "assets/clock_dial.argb", "source": dial_member,
                                        "transform": "resize 256x256, ARGB8888"})

        # The reference home screen has the large clock and no search bar. The
        # search widget stays available as an opt-in (--with-search).
        widgets = [
            {"type": "clock", "size": "3,3", "hand_color": "#f4f4f4",
             "second_color": "#b6e33a", "hub_color": "#3a3f46"},
        ]
        if with_search:
            widgets.append({"type": "search", "size": "4,1", "radius": 17})

        theme = {
            "schema": 1,
            "id": "crazyhome-lite",
            "name": "Crazy Home Lite",
            "version": "2.16",
            "author": "CD Productions (imported from APK)",
            "palette": {
                "background": "#0d1014",
                "background_end": "#1b232c",
                "surface": "#11161c",
                "surface_alt": "#1b232c",
                "accent": "#33b5e5",
                "on_background": "#ffffff",
                "on_surface": "#e6edf3",
                "on_accent": "#061019",
                "muted": "#93a4b5",
            },
            "wallpaper": {
                "type": "image",
                "image": "assets/wallpaper.rgb565",
                "width": PANEL_W,
                "height": PANEL_H,
            },
            "images": images,
            "icons": icon_specs,
            "widgets": widgets,
            "status_bar": {
                "visible": True,
                "height": STATUS_H,
                "font_size": 12,
                "show_clock": True,
                "clock_format": "%I:%M %p",
                "clock_align": "right",
                "show_title": False,
                "show_battery": True,
                "background": "#07090c",
                "text": "#f2f2f2",
            },
            "dock": {
                "visible": True,
                "height": DOCK_H,
                "margin": 0,
                "floating": False,
                "radius": 0,
                "capacity": 5,
                "gap": 0,
                "pad_x": 0,
                "home_button": False,
                "tasks_button": False,
                "center_action": "apps",
                "app_slots": 4,
                "icon_size": ICON_SIZE,
                "center_lift": 11,
                "background_image": "dock_bg",
                "home_image": "dock_home",
                "tasks_image": "dock_tasks",
                "center_image": "dock_all_apps",
                "show_labels": False,
                "font_size": 12,
                "background": "#0d1014",
                "accent": "#33b5e5",
                "text": "#ffffff",
            },
            "nav_bar": {
                "visible": True,
                "height": 34,
                "background": "#07090c",
                "back_image": "nav_back",
                "home_image": "nav_home",
                "recent_image": "nav_recent",
            },
            "launcher": {
                "tile_style": "icons",
                "columns": 4,
                "padding": 0,
                "gap": 0,
                "tile_radius": 0,
                "tile_opacity": 0,
                "tile_shadow": False,
                "glyph_font_size": 28,
                "label_font_size": 12,
                "icon_size": ICON_SIZE,
                "cell_height": 76,
                "tile": "#1b232c",
                "tile_pressed": "#26313d",
                "label": "#ffffff",
            },
            "window": {"margin": 0},
            "motion": {"enabled": True, "duration_ms": 120},
        }
    write_bytes(outdir / "theme.json", (json.dumps(theme, indent=2) + "\n").encode("utf-8"))
    write_bytes(outdir / "provenance.json", (json.dumps(provenance, indent=2) + "\n").encode("utf-8"))
    return theme


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Normalize a launcher APK into a thymewm theme")
    ap.add_argument("family", choices=["crazyhome-lite"], help="APK family/importer to use")
    ap.add_argument("apk", type=Path, help="source APK")
    ap.add_argument("outdir", type=Path, help="output theme directory (e.g. themes/crazyhome-lite)")
    ap.add_argument("--wallpaper", type=int, choices=[1, 2, 3], default=1,
                    help="which bundled Lite wallpaper to use (1=NYC mono, 2=NYC blue, 3=harbour gold)")
    ap.add_argument("--with-search", action="store_true",
                    help="also enable the optional Search home widget (not in the reference home screen)")
    args = ap.parse_args(argv)

    if not args.apk.is_file():
        print(f"theme_import: APK not found: {args.apk}", file=sys.stderr)
        return 2

    theme = import_crazyhome_lite(args.apk, args.outdir, args.wallpaper, args.with_search)
    print(f"wrote {args.outdir}/theme.json ({theme['name']})")
    print(f"  icons: {len(theme['icons'])}, images: {len(theme['images'])}, widgets: {len(theme['widgets'])}")
    print(f"  wallpaper choice: {args.wallpaper} ({theme['wallpaper']['image']})")
    print(f"  next: ./build/thymewm --check --theme {args.outdir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
