#ifndef THYMEWM_UI_H
#define THYMEWM_UI_H

#include "apps.h"
#include "keymap.h"
#include "theme.h"

typedef struct thyme_ui thyme_ui_t;

#define THYME_TASK_MAX 24

typedef struct {
    unsigned long id;
    const char *title;
    const thyme_app_t *app;       /* NULL for adopted/unmatched windows */
    const uint8_t *thumb;       /* RGB565 thumbnail owned by the WM, may be NULL */
    int thumb_w;
    int thumb_h;
} thyme_task_t;

typedef enum {
    THYME_UI_KEY_TEXT = 0, /* text contains printable characters */
    THYME_UI_KEY_BACKSPACE,
    THYME_UI_KEY_ENTER,
    THYME_UI_KEY_ESCAPE,
    THYME_UI_KEY_LEFT,
    THYME_UI_KEY_RIGHT
} thyme_ui_key_t;

typedef struct {
    void *userdata;
    void (*open_app)(void *userdata, const thyme_app_t *app);
    void (*show_home)(void *userdata);
    void (*back)(void *userdata);
    void (*toggle_recents)(void *userdata);
    void (*close_recents)(void *userdata);
    void (*activate_task)(void *userdata, unsigned long id);
    void (*close_task)(void *userdata, unsigned long id);
    void (*close_all_tasks)(void *userdata);
    /* Theme carousel: list available package directories (current first). */
    int (*list_themes)(void *userdata, const char **dirs, int max);
    /* Queue applying the selected theme directory (deferred by the WM). */
    void (*select_theme)(void *userdata, const char *dir);
    /* Hardware button mapping for the Settings app. */
    void (*begin_key_capture)(void *userdata, int action);
    void (*cancel_key_capture)(void *userdata);
    void (*reset_keymap)(void *userdata);
    void (*keymap_label)(void *userdata, int action, char *out, size_t cap);
    /* Settings: virtual Android navigation bar toggle (default off). */
    bool (*virtual_nav_enabled)(void *userdata);
    void (*set_virtual_nav)(void *userdata, bool enabled);
    /* Settings app: per-app window mode and .desktop generation. */
    bool (*app_set_fullscreen)(void *userdata, int app_index, bool fullscreen);
    bool (*app_create_desktop)(void *userdata, int app_index, char *path, size_t cap);
    /* Power menu actions (system poweroff / reboot). */
    void (*power_off)(void *userdata);
    void (*reboot)(void *userdata);
    /* Feedback for task manager: note an internal app launch (fbdev recents). */
    void (*record_recent_app)(void *userdata, const thyme_app_t *app);
    void (*forget_recent_app)(void *userdata, const thyme_app_t *app);
    /* True when a hardware keyboard is present: the on-screen keyboard then
     * stays hidden until the user asks for it explicitly. */
    bool (*has_hardware_keyboard)(void *userdata);
} thyme_ui_actions_t;

/*
 * Build the LVGL shell (status bar, launcher grid, widgets, drawer, dock) on
 * the active display. The caller must have initialised LVGL and created the
 * display first.
 */
thyme_ui_t *thyme_ui_create(const thyme_theme_t *theme, const thyme_apps_t *apps,
                        const thyme_ui_actions_t *actions);

/* title == NULL means "show the launcher/home screen". */
void thyme_ui_set_active(thyme_ui_t *ui, const char *title);
/* Activate an external app surface; full screen apps also cover status + nav bars. */
void thyme_ui_set_active_fullscreen(thyme_ui_t *ui, const char *title, bool fullscreen);

/* Show the ICS-style task manager over the launcher. */
void thyme_ui_show_recents(thyme_ui_t *ui, const thyme_task_t *tasks, int count);

/* Forward desktop keyboard input (Search overlay and Themes carousel). */
bool thyme_ui_handle_key(thyme_ui_t *ui, thyme_ui_key_t key, const char *text);

/* Settings app: refresh hardware-button labels / report a captured key. */
void thyme_ui_settings_refresh(thyme_ui_t *ui);
void thyme_ui_key_capture_result(thyme_ui_t *ui, int action, const char *key_name, bool ok);

/* Returns true when Back closed settings, the theme picker, search or drawer. */
bool thyme_ui_handle_back(thyme_ui_t *ui);

/* Hardware system keys: volume +/- and mute show a transient volume HUD;
 * the power key opens/closes the power menu (Power off / Reboot / Cancel). */
void thyme_ui_volume_step(thyme_ui_t *ui, int delta);
void thyme_ui_toggle_mute(thyme_ui_t *ui);
void thyme_ui_power_key(thyme_ui_t *ui);
/* Rect of the transient volume HUD when visible (for X11 overlay shaping). */
bool thyme_ui_volume_hud_rect(const thyme_ui_t *ui, int *x, int *y, int *w, int *h);

/* Direct-fb app handoff placeholder: shown while Xorg starts, and kept with an
 * error message if the handoff fails (Back/Home still returns to the shell). */
void thyme_ui_show_app_placeholder(thyme_ui_t *ui, const thyme_app_t *app, const char *message,
                                   int x, int y, int w, int h);
void thyme_ui_update_app_placeholder(thyme_ui_t *ui, const char *message, bool error);
void thyme_ui_hide_app_placeholder(thyme_ui_t *ui);
/* Open one of the in-shell apps (About/Themes/Settings/Terminal) by app entry.
 * Returns false if the id is not an internal app. */
bool thyme_ui_open_internal_app(thyme_ui_t *ui, const thyme_app_t *app);

/* Delete LVGL objects and timers owned by the shell. */
void thyme_ui_destroy(thyme_ui_t *ui);

/* Runtime density scale for phone/tablet sized panels (1.0 on 320x480 phones,
 * 2.0 on a 1280x800 tablet). Exposed so fbdev/X11 geometry matches the bars. */
float thyme_ui_scale_for_size(int screen_w, int screen_h);
float thyme_ui_get_scale(const thyme_ui_t *ui);

#endif /* THYMEWM_UI_H */
