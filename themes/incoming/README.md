# Incoming theme APKs

Drop new theme APKs here. This directory is git-ignored except for this README,
so third-party binaries stay out of history.

```sh
tools/apk_probe.py themes/incoming/<name>.apk
```

`apk_probe.py` is read-only and uses only the Python standard library. It prints
the package name, version, label, SDK levels, components, intent actions,
permissions, asset files, image counts, relevant `res/` entries, and whether
`assets/dreamwm/theme.json` is present. Add `--list` for every zip entry or
`--json` for scripted use.

## Processed so far

- **Crazy Home Lite 2.16** (`Crazy_Home_Lite-2.16.apk`, package
  `com.cdproductions.apps.crazyhomelite`) was imported into
  `themes/crazyhome-lite/` with:

  ```sh
  python3 tools/theme_import.py crazyhome-lite \
      themes/incoming/Crazy_Home_Lite-2.16.apk themes/crazyhome-lite --wallpaper 1
  ```

  `--wallpaper` picks 1 (NYC mono), 2 (NYC blue) or 3 (harbour gold). Add
  `--with-search` to enable the optional Search home widget (the reference
  home screen uses only the clock). The importer also generates the 32x32
  ARGB navigation icons (`nav_back`, `nav_home`, `nav_recent`) and enables the
  theme's `nav_bar` block; the runtime virtual nav bar remains opt-in via
  Settings. Crazy Home Lite is ThymeWM's default theme. `provenance.json`
  records the APK hash and source resource for each asset.

The earlier full Crazy Home 1.0.6 APK is kept in this ignored folder only for
reference; it is not the active theme.
