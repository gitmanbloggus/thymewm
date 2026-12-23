#ifndef THYMEWM_FBDEV_H
#define THYMEWM_FBDEV_H

#include <stdbool.h>
#include <stddef.h>

#include "apps.h"
#include "theme.h"
#include "ui.h"

/*
 * Direct Linux framebuffer shell backend (scaffold).
 *
 * This backend owns /dev/fb0 through LVGL's lv_linux_fbdev driver and reads
 * touch/keys straight from evdev, so the launcher does not pay for Xorg while
 * it is visible. X11 apps are meant to be handed off to an offscreen/nested
 * Xorg surface; the handoff boundary lives in this header so that work can
 * land without reshaping the UI.
 */
typedef struct thyme_fbdev thyme_fbdev_t;

#define THYME_FBDEV_PATH_MAX 256

typedef struct {
    const char *fb_path;      /* default /dev/fb0 */
    const char *touch_path;   /* default /dev/input/event1 */
    const char *keypad_path;  /* default /dev/input/event0 */
    int rotation_deg;         /* fixed 0/90/180/270, or <0 = auto via accelerometer */
    bool touch_swap_axes;
    bool touch_invert_x;
    bool touch_invert_y;
    bool claim_console;       /* KDSETMODE + unbind fbcon on the phones */
    /* Offscreen X server used for app handoff. server_cmd supports
     * {display}, {screen}, {width}, {height}; NULL uses the built-in Xvfb
     * template. display_name defaults to ":1". */
    const char *xserver_cmd;
    const char *xdisplay;
} thyme_fbdev_config_t;

void thyme_fbdev_config_defaults(thyme_fbdev_config_t *cfg);

/*
 * Pure touch-coordinate transform shared by the evdev path and host tests.
 * Ranges are the raw ABS_X/ABS_Y ranges; outputs are display pixel coordinates.
 */
static inline void thyme_fbdev_map_touch(int display_w, int display_h,
                                         int raw_min_x, int raw_max_x,
                                         int raw_min_y, int raw_max_y,
                                         bool swap_axes, bool invert_x, bool invert_y,
                                         int raw_x, int raw_y,
                                         int *out_x, int *out_y)
{
    if (display_w < 1) display_w = 1;
    if (display_h < 1) display_h = 1;
    if (swap_axes) {
        int tmp = raw_x;
        raw_x = raw_y;
        raw_y = tmp;
        tmp = raw_min_x;
        raw_min_x = raw_min_y;
        raw_min_y = tmp;
        tmp = raw_max_x;
        raw_max_x = raw_max_y;
        raw_max_y = tmp;
    }
    if (raw_max_x <= raw_min_x) raw_max_x = raw_min_x + 1;
    if (raw_max_y <= raw_min_y) raw_max_y = raw_min_y + 1;
    if (raw_x < raw_min_x) raw_x = raw_min_x;
    if (raw_x > raw_max_x) raw_x = raw_max_x;
    if (raw_y < raw_min_y) raw_y = raw_min_y;
    if (raw_y > raw_max_y) raw_y = raw_max_y;

    int x = (raw_x - raw_min_x) * (display_w - 1) / (raw_max_x - raw_min_x);
    int y = (raw_y - raw_min_y) * (display_h - 1) / (raw_max_y - raw_min_y);
    if (invert_x) x = display_w - 1 - x;
    if (invert_y) y = display_h - 1 - y;
    if (out_x) *out_x = x;
    if (out_y) *out_y = y;
}

/* Opens the framebuffer, initialises LVGL and attaches evdev inputs. */
thyme_fbdev_t *thyme_fbdev_create(const thyme_theme_t *theme,
                                  const thyme_fbdev_config_t *cfg);

/* Must be called once after create() and before run(). */
void thyme_fbdev_attach_ui(thyme_fbdev_t *fb, thyme_ui_t *ui);

/* Run the LVGL + evdev event loop until stop is requested or a signal arrives. */
void thyme_fbdev_run(thyme_fbdev_t *fb);
void thyme_fbdev_request_stop(thyme_fbdev_t *fb);
void thyme_fbdev_destroy(thyme_fbdev_t *fb);

/* Theme switch integration, mirroring the X11 WM API. */
typedef void (*thyme_fbdev_theme_switch_fn)(void *userdata, const char *theme_dir);
void thyme_fbdev_set_theme_switch_handler(thyme_fbdev_t *fb,
                                          thyme_fbdev_theme_switch_fn cb,
                                          void *userdata);
/* Called after the display rotation changes at runtime; the shell must be
 * rebuilt for the new logical resolution. */
typedef void (*thyme_fbdev_rotation_fn)(void *userdata, int rotation_deg);
void thyme_fbdev_set_rotation_handler(thyme_fbdev_t *fb,
                                      thyme_fbdev_rotation_fn cb,
                                      void *userdata);
void thyme_fbdev_queue_theme_switch(thyme_fbdev_t *fb, const char *theme_dir);
void thyme_fbdev_retarget_theme(thyme_fbdev_t *fb, const thyme_theme_t *theme);

/* UI actions. App launching records a handoff request for the loop. */
void thyme_fbdev_open_app(thyme_fbdev_t *fb, const thyme_app_t *app);
void thyme_fbdev_show_home(thyme_fbdev_t *fb);
void thyme_fbdev_back(thyme_fbdev_t *fb);
void thyme_fbdev_note_recent(thyme_fbdev_t *fb, const thyme_app_t *app);
void thyme_fbdev_forget_recent(thyme_fbdev_t *fb, const thyme_app_t *app);
void thyme_fbdev_toggle_recents(thyme_fbdev_t *fb);
void thyme_fbdev_close_recents(thyme_fbdev_t *fb);
void thyme_fbdev_activate_task(thyme_fbdev_t *fb, unsigned long id);
void thyme_fbdev_close_task(thyme_fbdev_t *fb, unsigned long id);
void thyme_fbdev_close_all_tasks(thyme_fbdev_t *fb);

/*
 * Xorg app handoff scaffold. The callback is invoked from the backend loop
 * (never from inside an LVGL event callback) after the shell queues an app.
 * Implementation TODO: park/lock the framebuffer display, start or focus an
 * offscreen/nested Xorg surface sized for statusbar/fullscreen mode, copy the
 * client pixels to /dev/fb0, and restore the LVGL shell when the app exits.
 */
typedef void (*thyme_fbdev_handoff_fn)(void *userdata, const thyme_app_t *app,
                                       bool fullscreen);
void thyme_fbdev_set_handoff_handler(thyme_fbdev_t *fb,
                                     thyme_fbdev_handoff_fn cb, void *userdata);

/* Settings: physical button capture / mapping and virtual navigation bar. */
void thyme_fbdev_begin_key_capture(thyme_fbdev_t *fb, int action);
void thyme_fbdev_cancel_key_capture(thyme_fbdev_t *fb);
void thyme_fbdev_reset_keymap(thyme_fbdev_t *fb);
void thyme_fbdev_keymap_label(const thyme_fbdev_t *fb, int action,
                              char *out, size_t cap);
bool thyme_fbdev_virtual_nav_enabled(const thyme_fbdev_t *fb);
void thyme_fbdev_set_virtual_nav(thyme_fbdev_t *fb, bool enabled);

/* True when the keypad evdev device has a full alphanumeric keyboard, so the
 * on-screen keyboard can stay out of the way. */
bool thyme_fbdev_has_hardware_keyboard(const thyme_fbdev_t *fb);

#endif /* THYMEWM_FBDEV_H */
