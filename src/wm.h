#ifndef THYMEWM_WM_H
#define THYMEWM_WM_H

#include "apps.h"
#include "theme.h"
#include "ui.h"

typedef struct thyme_wm thyme_wm_t;

/*
 * Open the X display, become its window manager, and create the LVGL display
 * backed by our X11 surface. Returns NULL on failure. Call thyme_wm_destroy()
 * even after a successful create.
 */
thyme_wm_t *thyme_wm_create(const thyme_theme_t *theme, const char *display_name);

/* Must be called once after thyme_wm_create() and before thyme_wm_run(). */
void thyme_wm_attach_ui(thyme_wm_t *wm, thyme_ui_t *ui);

/* Run the X11 + LVGL event loop until SIGINT/SIGTERM or request_stop(). */
void thyme_wm_run(thyme_wm_t *wm);

/*
 * Restore hidden clients, drop WM state, close X11 and LVGL resources.
 * Destroy the thyme_ui_t attached to the WM first: LVGL tears down the display's
 * objects here.
 */
void thyme_wm_destroy(thyme_wm_t *wm);

/* Actions invoked by the LVGL shell. */
void thyme_wm_open_app(thyme_wm_t *wm, const thyme_app_t *app);
void thyme_wm_show_home(thyme_wm_t *wm);
void thyme_wm_request_stop(thyme_wm_t *wm);
/* Theme carousel switching: the UI queues a directory; the WM calls the
 * handler from its own loop (never from inside an LVGL event callback). */
typedef void (*thyme_theme_switch_fn)(void *userdata, const char *theme_dir);
void thyme_wm_set_theme_switch_handler(thyme_wm_t *wm, thyme_theme_switch_fn cb, void *userdata);
void thyme_wm_queue_theme_switch(thyme_wm_t *wm, const char *theme_dir);
/* Point the WM at the new theme and re-fit clients/overlay/EWMH. The caller
 * owns the storage and must keep it alive until the next retarget. */
void thyme_wm_retarget_theme(thyme_wm_t *wm, const thyme_theme_t *theme);

void thyme_wm_toggle_recents(thyme_wm_t *wm);
void thyme_wm_close_recents(thyme_wm_t *wm);
void thyme_wm_back(thyme_wm_t *wm);

/* Settings app: raw X keycode capture for physical buttons. */
void thyme_wm_begin_key_capture(thyme_wm_t *wm, int action);
void thyme_wm_cancel_key_capture(thyme_wm_t *wm);
void thyme_wm_reset_keymap(thyme_wm_t *wm);
void thyme_wm_keymap_label(const thyme_wm_t *wm, int action, char *out, size_t cap);

/* Settings app: virtual Android Back/Home/Recents bar (off by default). */
bool thyme_wm_virtual_nav_enabled(const thyme_wm_t *wm);
void thyme_wm_set_virtual_nav(thyme_wm_t *wm, bool enabled);
void thyme_wm_activate_window(thyme_wm_t *wm, unsigned long id);
void thyme_wm_close_window(thyme_wm_t *wm, unsigned long id);
void thyme_wm_close_all_windows(thyme_wm_t *wm);

#endif /* THYMEWM_WM_H */
