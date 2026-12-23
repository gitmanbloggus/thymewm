#!/usr/bin/env python3
"""Inspect an Android theme APK without aapt, adb, or installing it.

This is the first step for a new theme drop: it tells us what kind of launcher
theme the APK is (manifest package/intent filters, resources, assets, icons)
before tools/theme_import converts it into thymewm's normalized theme package.

Usage:
    tools/apk_probe.py themes/incoming/some-theme.apk
    tools/apk_probe.py --list themes/incoming/some-theme.apk
    tools/apk_probe.py --json themes/incoming/some-theme.apk
"""
from __future__ import annotations

import argparse
import json
import os
import struct
import sys
import zipfile
from collections import Counter

RES_STRING_POOL_TYPE = 0x0001
RES_XML_TYPE = 0x0003
RES_XML_START_ELEMENT_TYPE = 0x0102
RES_XML_END_ELEMENT_TYPE = 0x0103
RES_XML_RESOURCE_MAP_TYPE = 0x0180
UTF8_FLAG = 0x100

TYPE_REFERENCE = 0x01
TYPE_STRING = 0x03
TYPE_INT_DEC = 0x10
TYPE_INT_HEX = 0x11
TYPE_INT_BOOLEAN = 0x12


def _decode_length8(data: bytes, pos: int) -> tuple[int, int]:
    """Decode an Android UTF-8 string length (1 or 2 bytes)."""
    n = data[pos]
    pos += 1
    if n & 0x80:
        n = ((n & 0x7F) << 8) | data[pos]
        pos += 1
    return n, pos


def _parse_string_pool(data: bytes, chunk_off: int, chunk_size: int) -> list[str]:
    string_count, _style_count, flags, strings_start, _styles_start = struct.unpack_from(
        "<IIIII", data, chunk_off + 8
    )
    utf8 = bool(flags & UTF8_FLAG)
    offsets = struct.unpack_from(f"<{string_count}I", data, chunk_off + 28)
    base = chunk_off + strings_start
    limit = chunk_off + chunk_size
    strings: list[str] = []
    for rel in offsets:
        pos = base + rel
        if pos >= limit:
            strings.append("")
            continue
        try:
            if utf8:
                _utf16_len, pos = _decode_length8(data, pos)
                byte_len, pos = _decode_length8(data, pos)
                raw = data[pos : pos + byte_len]
                strings.append(raw.decode("utf-8", "replace"))
            else:
                n = struct.unpack_from("<H", data, pos)[0]
                pos += 2
                if n & 0x8000:
                    n = ((n & 0x7FFF) << 16) | struct.unpack_from("<H", data, pos)[0]
                    pos += 2
                raw = data[pos : pos + 2 * n]
                strings.append(raw.decode("utf-16-le", "replace"))
        except (IndexError, struct.error):
            strings.append("")
    return strings


def _typed_value(data: bytes, off: int, strings: list[str]):
    _size, _res0, data_type, value = struct.unpack_from("<HBBI", data, off)
    if data_type == TYPE_STRING:
        return strings[value] if value < len(strings) else f"@string/{value}"
    if data_type == TYPE_INT_BOOLEAN:
        return "true" if value else "false"
    if data_type == TYPE_INT_DEC:
        return str(struct.unpack("<i", struct.pack("<I", value))[0])
    if data_type == TYPE_INT_HEX:
        return f"0x{value:x}"
    if data_type == TYPE_REFERENCE:
        return f"@0x{value:08x}"
    return f"0x{value:08x} (type 0x{data_type:02x})"


def parse_axml(data: bytes) -> list[tuple[str, str, dict, int]]:
    """Return ('start'|'end', element_name, attributes, line) for a binary XML."""
    if len(data) < 8:
        raise ValueError("file too short")
    root_type, root_header, root_size = struct.unpack_from("<HHI", data, 0)
    if root_type != RES_XML_TYPE:
        raise ValueError("not Android binary XML")
    pos = root_header
    limit = min(len(data), root_size if root_size else len(data))
    strings: list[str] = []
    events: list[tuple[str, str, dict, int]] = []

    while pos + 8 <= limit:
        chunk_type, header_size, chunk_size = struct.unpack_from("<HHI", data, pos)
        if chunk_size < 8 or pos + chunk_size > limit:
            break
        if chunk_type == RES_STRING_POOL_TYPE:
            strings = _parse_string_pool(data, pos, chunk_size)
        elif chunk_type == RES_XML_START_ELEMENT_TYPE:
            _ns, name_idx = struct.unpack_from("<II", data, pos + 16)
            line = struct.unpack_from("<I", data, pos + 8)[0]
            # ResXMLTree_attrExt starts after the chunk header (8) and the
            # node header's lineNumber/comment (8). attributeStart is relative
            # to that attrExt structure, and is 20 for current aapt output.
            attr_start, attr_size, attr_count = struct.unpack_from("<HHH", data, pos + 24)
            attrs: dict[str, object] = {}
            apos = pos + 16 + attr_start
            for _ in range(attr_count):
                if attr_size < 20 or apos + 20 > pos + chunk_size:
                    break
                _ans, aname, _raw, _vsize, _vres0, _vtype, _vdata = struct.unpack_from(
                    "<IIIHBBI", data, apos
                )
                name = strings[aname] if aname < len(strings) else f"attr{aname}"
                attrs[name] = _typed_value(data, apos + 12, strings)
                apos += attr_size
            elem = strings[name_idx] if name_idx < len(strings) else f"elem{name_idx}"
            events.append(("start", elem, attrs, line))
        elif chunk_type == RES_XML_END_ELEMENT_TYPE:
            _ns, name_idx = struct.unpack_from("<II", data, pos + 16)
            elem = strings[name_idx] if name_idx < len(strings) else f"elem{name_idx}"
            events.append(("end", elem, {}, 0))
        pos += chunk_size
    return events


def summarize_manifest(data: bytes) -> dict:
    info: dict = {
        "package": None,
        "version_code": None,
        "version_name": None,
        "label": None,
        "min_sdk": None,
        "target_sdk": None,
        "actions": [],
        "categories": [],
        "permissions": [],
        "components": [],
        "applications": [],
        "parse_error": None,
    }
    try:
        events = parse_axml(data)
    except (ValueError, struct.error, IndexError) as exc:
        info["parse_error"] = str(exc)
        return info

    stack: list[str] = []
    for kind, name, attrs, _line in events:
        if kind == "end":
            if stack:
                stack.pop()
            continue
        stack.append(name)
        if name == "manifest":
            info["package"] = attrs.get("package")
            info["version_code"] = attrs.get("versionCode")
            info["version_name"] = attrs.get("versionName")
        elif name == "uses-sdk":
            info["min_sdk"] = attrs.get("minSdkVersion")
            info["target_sdk"] = attrs.get("targetSdkVersion")
        elif name == "application":
            app_name = attrs.get("name")
            if app_name:
                info["applications"].append(app_name)
            if info["label"] is None and attrs.get("label") is not None:
                info["label"] = attrs.get("label")
        elif name == "action" and attrs.get("name"):
            info["actions"].append(attrs["name"])
        elif name == "category" and attrs.get("name"):
            info["categories"].append(attrs["name"])
        elif name == "uses-permission" and attrs.get("name"):
            info["permissions"].append(attrs["name"])
        elif name in ("activity", "activity-alias", "service", "receiver", "provider"):
            if attrs.get("name"):
                info["components"].append(f"{name}: {attrs['name']}")
    return info


def probe(path: str) -> tuple[dict, list[str]]:
    with zipfile.ZipFile(path) as zf:
        infos = zf.infolist()
        names = [i.filename for i in infos]
        summary: dict = {
            "apk": os.path.abspath(path),
            "file_bytes": os.path.getsize(path),
            "entries": len(infos),
            "uncompressed_bytes": sum(i.file_size for i in infos),
            "manifest": None,
            "assets": [],
            "theme_asset_manifest": False,
            "top_level": {},
            "images": [],
            "resources_arsc_bytes": 0,
            "interesting_entries": [],
        }

        top = Counter(n.split("/", 1)[0] for n in names)
        summary["top_level"] = dict(sorted(top.items(), key=lambda kv: (-kv[1], kv[0])))
        summary["assets"] = sorted(n for n in names if n.startswith("assets/") and not n.endswith("/"))
        summary["theme_asset_manifest"] = "assets/thymewm/theme.json" in names
        summary["images"] = sorted(
            n
            for n in names
            if n.lower().endswith((".png", ".jpg", ".jpeg", ".webp", ".9.png"))
        )
        if "resources.arsc" in names:
            summary["resources_arsc_bytes"] = zf.getinfo("resources.arsc").file_size
        interesting = [
            n
            for n in names
            if any(
                key in n.lower()
                for key in (
                    "theme",
                    "wallpaper",
                    "dock",
                    "icon",
                    "preview",
                    "template",
                    "config.xml",
                    "manifest",
                )
            )
            and not n.endswith("/")
        ]
        summary["interesting_entries"] = sorted(interesting)[:80]

        if "AndroidManifest.xml" in names:
            try:
                summary["manifest"] = summarize_manifest(zf.read("AndroidManifest.xml"))
            except (KeyError, zipfile.BadZipFile) as exc:
                summary["manifest"] = {"parse_error": str(exc)}
        else:
            summary["manifest"] = {"parse_error": "AndroidManifest.xml missing"}

    return summary, names


def print_human(summary: dict, names: list[str], show_list: bool) -> None:
    m = summary["manifest"] or {}
    print(f"APK: {summary['apk']}")
    print(
        f"  {summary['file_bytes']:,} bytes compressed, {summary['uncompressed_bytes']:,} bytes uncompressed, "
        f"{summary['entries']} entries"
    )
    print("  top-level: " + ", ".join(f"{k} ({v})" for k, v in summary["top_level"].items()))

    print("AndroidManifest.xml:")
    if m.get("parse_error"):
        print(f"  could not parse: {m['parse_error']}")
    else:
        print(f"  package:      {m.get('package')}")
        print(f"  version:      {m.get('version_name')} (code {m.get('version_code')})")
        print(f"  label:        {m.get('label')}")
        print(f"  sdk:          min {m.get('min_sdk')}, target {m.get('target_sdk')}")
        for label, key in (
            ("applications", "applications"),
            ("components", "components"),
            ("actions", "actions"),
            ("categories", "categories"),
            ("permissions", "permissions"),
        ):
            values = m.get(key) or []
            if values:
                print(f"  {label}:")
                for value in values[:20]:
                    print(f"    - {value}")
                if len(values) > 20:
                    print(f"    ... {len(values) - 20} more")

    print("Theme payload:")
    print(f"  assets/thymewm/theme.json: {'yes' if summary['theme_asset_manifest'] else 'no'}")
    print(f"  resources.arsc:            {summary['resources_arsc_bytes']:,} bytes")
    print(f"  image files:               {len(summary['images'])}")
    assets = [a for a in summary["assets"] if not a.endswith("/")]
    print(f"  assets/:                   {len(assets)} files")
    for a in assets[:15]:
        print(f"    - {a}")
    if len(assets) > 15:
        print(f"    ... {len(assets) - 15} more")
    if summary["interesting_entries"]:
        print("  entries mentioning theme/wallpaper/dock/icon/preview/config:")
        for n in summary["interesting_entries"][:25]:
            print(f"    - {n}")
        if len(summary["interesting_entries"]) > 25:
            print(f"    ... {len(summary['interesting_entries']) - 25} more")

    if show_list:
        print("Entries:")
        for n in names:
            print(f"  {n}")

    print(
        "\nNext: if this is a launcher theme APK, keep it in themes/incoming/ and add a\n"
        "normalizer that maps these resources onto themes/<id>/theme.json (schema 1)."
    )


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Inspect an Android theme APK for thymewm")
    ap.add_argument("apk", help="path to the .apk")
    ap.add_argument("--list", action="store_true", help="also list every zip entry")
    ap.add_argument("--json", action="store_true", help="emit machine-readable JSON")
    args = ap.parse_args(argv)

    try:
        summary, names = probe(args.apk)
    except (OSError, zipfile.BadZipFile) as exc:
        print(f"apk_probe: {args.apk}: {exc}", file=sys.stderr)
        return 1

    if args.json:
        print(json.dumps(summary, indent=2, sort_keys=False))
    else:
        print_human(summary, names, args.list)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
