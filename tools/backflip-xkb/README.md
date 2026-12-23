# Motorola Backflip XKB keyboard layout

The Backflip ADP5588 keyboard has no number row. Stock Android and the
console `motus.kmap` put numbers/symbols on an Alt layer (`Alt+Q` = 1,
`Alt+A` = !, `Alt+Shift+A` = |, etc.).

The `motus` layout includes the stock US layout, maps the Alt key(s) to
`ISO_Level3_Shift` (so clients do not treat them as a Meta/Alt shortcut),
and assigns four-level symbols to the Backflip letter keys.

Install on the device:

- copy `motus` to `/usr/share/X11/xkb/symbols/motus`
- set `Option "XkbLayout" "motus"` in the `Keypad` InputDevice of
  `/etc/X11/xorg.conf` (and `xorg.conf.landscape` if present)
- optionally set `XKBLAYOUT="motus"` in `/etc/default/keyboard`

ThymeWM's Xvfb handoff applies the same layout automatically with
`setxkbmap -display <display> -layout motus` before launching the app when
`/usr/share/X11/xkb/symbols/motus` exists.
