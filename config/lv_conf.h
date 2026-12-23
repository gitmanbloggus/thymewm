/**
 * @file lv_conf.h
 * Minimal LVGL 9.6 configuration for thymewm.
 *
 * Dream target: 320x480 RGB565 panel, ~96 MB usable RAM, ARMv6 soft-float.
 * Memory budget: LVGL heap 768 KB + partial draw buffer ~30 KB + X11 frame
 * buffer (owned by wm.c, 300 KB at 16 bpp). Keep this file lean.
 */
#ifndef THYMEWM_LV_CONF_H
#define THYMEWM_LV_CONF_H

/* --- Memory ------------------------------------------------------------- */
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (4096U * 1024U)
#define LV_USE_STDLIB_STRING LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN

/* --- Core --------------------------------------------------------------- */
/* 16-bit RGB565 everywhere: LVGL draw buffers, raw wallpapers, target panel.
 * (LVGL 9.6 replaced the old LV_COLOR_DEPTH knob with this format selector.) */
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565
#define LV_USE_OS LV_OS_NONE
#define LV_DEF_REFR_PERIOD 33
#define LV_DPI_DEF 130

/* --- Logging (route to stderr; useful when bringing up Xorg on the G1) --- */
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 0
#define LV_LOG_USE_TIMESTAMP 1
#define LV_LOG_USE_FILE_LINE 0

/* --- Drawing: software only, 16-bit target panel ------------------------ */
#define LV_USE_DRAW_SW 1
#define LV_DRAW_SW_SUPPORT_RGB565 1
#define LV_DRAW_SW_SUPPORT_RGB565A8 0
#define LV_DRAW_SW_SUPPORT_RGB888 0
/* Theme icon packs and dock art are raw ARGB8888. */
#define LV_DRAW_SW_SUPPORT_ARGB8888 1
#define LV_DRAW_SW_SUPPORT_ARGB8888_PREMULTIPLIED 0
#define LV_DRAW_SW_SUPPORT_XRGB8888 1

/* --- Layouts ------------------------------------------------------------ */
#define LV_USE_FLEX 1
#define LV_USE_GRID 0

/* --- Widgets: labels, raw image icons, and clock hands only ------------- */
#define LV_USE_ANIMIMG 0
#define LV_USE_ARC 0
#define LV_USE_ARCLABEL 0
#define LV_USE_BAR 0
#define LV_USE_BUTTON 0
#define LV_USE_BUTTONMATRIX 0
#define LV_USE_CALENDAR 0
#define LV_USE_CANVAS 0
#define LV_USE_CHART 0
#define LV_USE_CHECKBOX 0
#define LV_USE_DROPDOWN 0
#define LV_USE_IMAGE 1
#define LV_USE_IMAGEBUTTON 0
#define LV_USE_KEYBOARD 0
#define LV_USE_LABEL 1
#define LV_USE_LED 0
#define LV_USE_LINE 1
#define LV_USE_LIST 0
#define LV_USE_LOTTIE 0
#define LV_USE_MENU 0
#define LV_USE_MSGBOX 0
#define LV_USE_ROLLER 0
#define LV_USE_SCALE 0
#define LV_USE_SLIDER 0
#define LV_USE_SPAN 0
#define LV_USE_SPINBOX 0
#define LV_USE_SPINNER 0
#define LV_USE_SWITCH 0
#define LV_USE_TABLE 0
#define LV_USE_TABVIEW 0
#define LV_USE_TEXTAREA 0
#define LV_USE_TILEVIEW 0
#define LV_USE_WIN 0
#define LV_USE_3DTEXTURE 0

/* --- Themes: none; thymewm applies the loaded theme directly ------------ */
#define LV_USE_THEME_DEFAULT 0
#define LV_USE_THEME_SIMPLE 0
#define LV_USE_THEME_MONO 0

/* --- Fonts: built-in Montserrat subsets only (no external font files) ---- */
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_40 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14

/* --- Image decoders: theme importer converts PNGs to raw RGB565 --------- */
#define LV_USE_LODEPNG 1
#define LV_USE_LIBPNG 0
#define LV_USE_BMP 0
#define LV_USE_TJPGD 0
#define LV_USE_GIF 0
#define LV_USE_QRCODE 0
#define LV_USE_BARCODE 0

/* --- Direct /dev/fb0 backend (thyme_fbdev) ------------------------------- */
/* Direct fbdev shell uses LVGL's mmap framebuffer driver; input is handled by
 * src/fbdev.c via evdev so raw keycodes and landscape touch transforms stay
 * under ThymeWM's control. */
#define LV_USE_LINUX_FBDEV 1
#define LV_LINUX_FBDEV_BSD 0
#define LV_LINUX_FBDEV_RENDER_MODE LV_DISPLAY_RENDER_MODE_PARTIAL
#define LV_LINUX_FBDEV_BUFFER_COUNT 1
#if LV_LINUX_FBDEV_BUFFER_COUNT == 0
#define LV_LINUX_FBDEV_BUFFER_SIZE 60
#endif
#define LV_LINUX_FBDEV_MMAP 1
#define LV_LINUX_FBDEV_VSYNC 0
#define LV_USE_EVDEV 1

/* --- Misc --------------------------------------------------------------- */
#define LV_USE_OBSERVER 0
#define LV_USE_SYSMON 0
#define LV_USE_PERF_MONITOR 0
#define LV_USE_MEM_MONITOR 0
#define LV_USE_PROFILER 0
#define LV_USE_SNAPSHOT 1
#define LV_USE_FLOAT 0

/* --- Assertions: keep off in release, enable for bring-up if needed ----- */
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1
#define LV_USE_ASSERT_STYLE 0
#define LV_USE_ASSERT_MEM_INTEGRITY 0
#define LV_USE_ASSERT_OBJ 0

#endif /* THYMEWM_LV_CONF_H */
