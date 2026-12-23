#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/reboot.h>

#include "apps.h"
#include "fbdev.h"
#include "log.h"
#include "theme.h"
#include "ui.h"
#include "wm.h"

static void print_usage(FILE *out, const char *argv0)
{
    fprintf(out,
            "Usage: %s [options]\n"
            "\n"
            "A small X11 mobile window manager with an LVGL shell and\n"
            "Android-launcher-style theme packages, built for the HTC Dream.\n"
            "\n"
            "Options:\n"
            "  -t, --theme DIR     Theme package directory (contains theme.json)\n"
            "  -a, --apps FILE     Launcher catalogue (apps.json)\n"
            "  -d, --display NAME  X display to manage (sets DISPLAY too)\n"
            "      --fbdev [DEV]   Run the direct /dev/fb0 shell backend instead of X11\n"
            "      --fb-touch DEV  Touch evdev node (default /dev/input/event1)\n"
            "      --fb-keys DEV   Keypad evdev node (default /dev/input/event0)\n"
            "      --fb-rotate N|auto  Logical rotation: 0, 90, 180, 270, or auto\n"
            "      --fb-touch-swap Swap raw touch X/Y axes\n"
            "      --fb-touch-invert-x  Invert transformed touch X\n"
            "      --fb-touch-invert-y  Invert transformed touch Y\n"
            "      --xserver CMD   Offscreen X server template for app handoff\n"
            "                      (tokens: {display} {screen} {width} {height})\n"
            "      --xdisplay NAME X display for the offscreen app server (default :1)\n"
            "      --check         Validate theme and apps, print a summary, exit\n"
            "      --list-apps     Print merged apps.json + .desktop catalogue and exit\n"
            "  -h, --help          Show this help\n"
            "  -v, --version       Show version\n"
            "\n"
            "Environment:\n"
            "  THYMEWM_THEME       Default theme directory when --theme is absent\n"
            "  THYMEWM_APPS        Default apps.json when --apps is absent\n"
            "  DISPLAY             X display, unless --display is given\n"
            "  THYMEWM_FBDEV       Default framebuffer when --fbdev has no DEV\n"
            "  THYMEWM_FB_TOUCH    Default touch evdev node\n"
            "  THYMEWM_FB_KEYS     Default keypad evdev node\n"
            "  THYMEWM_FB_ROTATE   Default fbdev rotation (0/90/180/270/auto)\n"
            "  THYMEWM_FB_TOUCH_TRANSFORM  Comma list: swap,invert-x,invert-y\n"
            "  THYMEWM_XSERVER     Default offscreen X server command for handoff\n"
            "  THYMEWM_XDISPLAY    Default offscreen app display (default :1)\n"
            "\n"
            "Controls:\n"
            "  Tap Home or press the physical Home key to go to the launcher.\n"
            "  Hold Home (dock or physical key), tap the dock Tasks button, or\n"
            "  press the physical Menu key to open the ICS-style recent tasks.\n"
            "  Back closes the theme picker/tasks/search/drawer; Alt+Tab cycles apps.\n"
            "  All Apps > Themes opens the ThymeWM carousel: tap side cards or use\n"
            "  Left/Right to browse, tap the centre card or Return to apply, Back cancels.\n"
            "  Typing on the Search widget filters apps; Return opens the first match.\n"
            "\n"
            "  apps.json entries run first; visible XDG .desktop apps are merged in\n"
            "  automatically (drawer-only unless placed). An apps.json entry without\n"
            "  \"exec\" places a matching .desktop id: {\"id\":\"xterm\",\"home\":true}.\n"
            "\n"
            "APK themes must be normalized to a theme directory first (see\n"
            "themes/README.md and tools/theme_import.py).\n",
            argv0);
}

static bool path_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool path_is_file(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static const char *first_existing_file(const char *const *candidates, const char *fallback)
{
    for (size_t i = 0; candidates[i]; i++) {
        if (candidates[i][0] && path_is_file(candidates[i])) return candidates[i];
    }
    return fallback;
}

static const char *find_named_theme(const char *name, const char *system_path,
                                    const char *system_local_path, const char *tree_path,
                                    char *buf, size_t cap, char *buf2, size_t cap2)
{
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) snprintf(buf, cap, "%s/thymewm/themes/%s", xdg, name);
    else if (home && home[0]) snprintf(buf, cap, "%s/.local/share/thymewm/themes/%s", home, name);
    else buf[0] = '\0';
    if (home && home[0]) snprintf(buf2, cap2, "%s/.local/share/thymewm/themes/%s", home, name);
    else buf2[0] = '\0';

    if (buf[0] && path_is_dir(buf)) return buf;
    if (buf2[0] && path_is_dir(buf2)) return buf2;
    if (path_is_dir(system_path)) return system_path;
    if (path_is_dir(system_local_path)) return system_local_path;
    if (path_is_dir(tree_path)) return tree_path;
    return NULL;
}

/* Crazy Home Lite is ThymeWM's default (and currently only bundled) theme.
 * Other normalized themes placed beside it are offered by the carousel. */
static const char *resolve_default_theme(char *buf, size_t cap, char *buf2, size_t cap2)
{
    const char *env = getenv("THYMEWM_THEME");
    if (env && env[0]) return env;

    const char *chosen = find_named_theme("crazyhome-lite",
                                          "/usr/share/thymewm/themes/crazyhome-lite",
                                          "/usr/local/share/thymewm/themes/crazyhome-lite",
                                          "themes/crazyhome-lite",
                                          buf, cap, buf2, cap2);
    return chosen ? chosen : "themes/crazyhome-lite";
}

static const char *resolve_default_apps(char *buf, size_t cap, char *buf2, size_t cap2)
{
    const char *env = getenv("THYMEWM_APPS");
    if (env && env[0]) return env;

    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(buf, cap, "%s/thymewm/apps.json", xdg);
    } else if (home && home[0]) {
        snprintf(buf, cap, "%s/.config/thymewm/apps.json", home);
    } else {
        buf[0] = '\0';
    }
    if (home && home[0]) {
        snprintf(buf2, cap2, "%s/.config/thymewm/apps.json", home);
    } else {
        buf2[0] = '\0';
    }

    const char *candidates[] = {
        buf, buf2, "/etc/thymewm/apps.json", "/usr/share/thymewm/apps.json", "config/apps.json", NULL
    };
    return first_existing_file(candidates, "config/apps.json");
}

#define APP_THEME_LIST_MAX 8

typedef struct {
    thyme_theme_t theme;
    thyme_apps_t apps;
    thyme_wm_t *wm;
    thyme_fbdev_t *fb;
    bool fb_mode;
    thyme_ui_t *ui;
    char theme_dir[THYME_THEME_PATH_MAX];
    char apps_path[1024];
    char theme_dirs[APP_THEME_LIST_MAX][THYME_THEME_PATH_MAX];
    int theme_count;
} app_ctx_t;

static void add_theme_dir(app_ctx_t *c, const char *path)
{
    char resolved[PATH_MAX];
    if (!realpath(path, resolved)) return;
    struct stat st;
    if (stat(resolved, &st) != 0 || !S_ISDIR(st.st_mode)) return;
    char manifest[PATH_MAX + 32];
    if (snprintf(manifest, sizeof(manifest), "%s/theme.json", resolved) >= (int)sizeof(manifest)) return;
    if (!path_is_file(manifest)) return;
    for (int i = 0; i < c->theme_count; i++) {
        if (strcmp(c->theme_dirs[i], resolved) == 0) return;
    }
    if (c->theme_count >= APP_THEME_LIST_MAX) return;
    size_t len = strlen(resolved);
    if (len >= sizeof(c->theme_dirs[0])) return;
    memcpy(c->theme_dirs[c->theme_count], resolved, len + 1);
    c->theme_count++;
}

static void scan_theme_root(app_ctx_t *c, const char *root)
{
    DIR *dir = opendir(root);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        char path[PATH_MAX];
        if (snprintf(path, sizeof(path), "%s/%s", root, entry->d_name) >= (int)sizeof(path)) continue;
        add_theme_dir(c, path);
    }
    closedir(dir);
}

/* Current theme first, then every other valid theme package found next to it
 * or in the standard ThymeWM theme directories. */
static void refresh_theme_list(app_ctx_t *c)
{
    c->theme_count = 0;
    add_theme_dir(c, c->theme_dir);

    char current[PATH_MAX];
    if (realpath(c->theme_dir, current)) {
        char *slash = strrchr(current, '/');
        if (slash) {
            if (slash == current) slash[1] = '\0';
            else *slash = '\0';
            scan_theme_root(c, current);
        }
    }
    scan_theme_root(c, "themes");

    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    char root[PATH_MAX];
    if (xdg && xdg[0] && snprintf(root, sizeof(root), "%s/thymewm/themes", xdg) < (int)sizeof(root)) {
        scan_theme_root(c, root);
    }
    if (home && home[0] &&
        snprintf(root, sizeof(root), "%s/.local/share/thymewm/themes", home) < (int)sizeof(root)) {
        scan_theme_root(c, root);
    }
    scan_theme_root(c, "/usr/local/share/thymewm/themes");
    scan_theme_root(c, "/usr/share/thymewm/themes");
}

static void on_open_app(void *userdata, const thyme_app_t *app)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_open_app(c->fb, app);
    else thyme_wm_open_app(c->wm, app);
}

static void on_show_home(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_show_home(c->fb);
    else thyme_wm_show_home(c->wm);
}

static void on_toggle_recents(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_toggle_recents(c->fb);
    else thyme_wm_toggle_recents(c->wm);
}

static void on_close_recents(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_close_recents(c->fb);
    else thyme_wm_close_recents(c->wm);
}

static void on_activate_task(void *userdata, unsigned long id)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_activate_task(c->fb, id);
    else thyme_wm_activate_window(c->wm, id);
}

static void on_close_task(void *userdata, unsigned long id)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_close_task(c->fb, id);
    else thyme_wm_close_window(c->wm, id);
}

static void on_close_all_tasks(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_close_all_tasks(c->fb);
    else thyme_wm_close_all_windows(c->wm);
}

static int on_list_themes(void *userdata, const char **dirs, int max)
{
    app_ctx_t *c = userdata;
    int n = c->theme_count < max ? c->theme_count : max;
    for (int i = 0; i < n; i++) dirs[i] = c->theme_dirs[i];
    return n;
}

static void on_select_theme(void *userdata, const char *dir)
{
    app_ctx_t *c = userdata;
    /* Deferred: the backend loop calls apply_theme_switch() so the picker's
     * LVGL callback has returned before the UI is rebuilt. */
    if (c->fb_mode) thyme_fbdev_queue_theme_switch(c->fb, dir);
    else thyme_wm_queue_theme_switch(c->wm, dir);
}

static void on_back(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_back(c->fb);
    else thyme_wm_back(c->wm);
}

static void on_begin_key_capture(void *userdata, int action)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_begin_key_capture(c->fb, action);
    else thyme_wm_begin_key_capture(c->wm, action);
}

static void on_cancel_key_capture(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_cancel_key_capture(c->fb);
    else thyme_wm_cancel_key_capture(c->wm);
}

static void on_reset_keymap(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_reset_keymap(c->fb);
    else thyme_wm_reset_keymap(c->wm);
}

static void on_keymap_label(void *userdata, int action, char *out, size_t cap)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) thyme_fbdev_keymap_label(c->fb, action, out, cap);
    else thyme_wm_keymap_label(c->wm, action, out, cap);
}

static bool on_virtual_nav_enabled(void *userdata)
{
    app_ctx_t *c = userdata;
    if (c->fb_mode) return thyme_fbdev_virtual_nav_enabled(c->fb);
    return thyme_wm_virtual_nav_enabled(c->wm);
}

static bool on_has_hardware_keyboard(void *userdata)
{
    app_ctx_t *c = userdata;
    if (!c) return false;
    if (c->fb_mode && c->fb) return thyme_fbdev_has_hardware_keyboard(c->fb);
    /* An X11 display always provides a keyboard device. */
    return true;
}

static void on_set_virtual_nav(void *userdata, bool enabled)
{
    app_ctx_t *c = userdata;
    /* Save + re-fit geometry now; rebuild the shell from the backend loop so
     * the Settings callback has returned before the old UI is destroyed. */
    if (c->fb_mode) {
        thyme_fbdev_set_virtual_nav(c->fb, enabled);
        thyme_fbdev_queue_theme_switch(c->fb, c->theme_dir);
    } else {
        thyme_wm_set_virtual_nav(c->wm, enabled);
        thyme_wm_queue_theme_switch(c->wm, c->theme_dir);
    }
}

static bool on_app_set_fullscreen(void *userdata, int app_index, bool fullscreen)
{
    app_ctx_t *c = userdata;
    if (!c || app_index < 0 || app_index >= c->apps.count) return false;
    thyme_app_t *app = &c->apps.apps[app_index];
    app->fullscreen = fullscreen;
    app->has_fullscreen = true;
    char err[160];
    bool ok = thyme_apps_save_modes(&c->apps, err, sizeof(err));
    if (!ok) THYME_LOG_WARN("apps.conf: %s", err);
    return ok;
}

static bool on_app_create_desktop(void *userdata, int app_index, char *path, size_t cap)
{
    app_ctx_t *c = userdata;
    if (!c || app_index < 0 || app_index >= c->apps.count) return false;
    char err[200];
    bool ok = thyme_apps_create_desktop(&c->apps.apps[app_index], path, cap, err, sizeof(err));
    if (!ok) {
        THYME_LOG_WARN("create .desktop: %s", err);
        return false;
    }
    if (!thyme_apps_save_modes(&c->apps, err, sizeof(err))) {
        THYME_LOG_WARN("apps.conf: %s", err);
    }
    return true;
}

static void on_power_off(void *userdata)
{
    (void)userdata;
    THYME_LOG_INFO("power: powering off");
    sync();
    if (reboot(RB_POWER_OFF) != 0) THYME_LOG_ERR("power off failed: %s", strerror(errno));
}

static void on_reboot(void *userdata)
{
    (void)userdata;
    THYME_LOG_INFO("power: rebooting");
    sync();
    if (reboot(RB_AUTOBOOT) != 0) THYME_LOG_ERR("reboot failed: %s", strerror(errno));
}

static void on_record_recent_app(void *userdata, const thyme_app_t *app)
{
    app_ctx_t *c = userdata;
    if (c && c->fb_mode && c->fb) thyme_fbdev_note_recent(c->fb, app);
}

static void on_forget_recent_app(void *userdata, const thyme_app_t *app)
{
    app_ctx_t *c = userdata;
    if (c && c->fb_mode && c->fb) thyme_fbdev_forget_recent(c->fb, app);
}

static void fill_actions(thyme_ui_actions_t *actions, app_ctx_t *c)
{
    memset(actions, 0, sizeof(*actions));
    actions->userdata = c;
    actions->open_app = on_open_app;
    actions->show_home = on_show_home;
    actions->back = on_back;
    actions->toggle_recents = on_toggle_recents;
    actions->close_recents = on_close_recents;
    actions->activate_task = on_activate_task;
    actions->close_task = on_close_task;
    actions->close_all_tasks = on_close_all_tasks;
    actions->list_themes = on_list_themes;
    actions->select_theme = on_select_theme;
    actions->begin_key_capture = on_begin_key_capture;
    actions->cancel_key_capture = on_cancel_key_capture;
    actions->reset_keymap = on_reset_keymap;
    actions->keymap_label = on_keymap_label;
    actions->virtual_nav_enabled = on_virtual_nav_enabled;
    actions->set_virtual_nav = on_set_virtual_nav;
    actions->has_hardware_keyboard = on_has_hardware_keyboard;
    actions->app_set_fullscreen = on_app_set_fullscreen;
    actions->app_create_desktop = on_app_create_desktop;
    actions->power_off = on_power_off;
    actions->reboot = on_reboot;
    actions->record_recent_app = on_record_recent_app;
    actions->forget_recent_app = on_forget_recent_app;
}

static void apply_theme_switch(void *userdata, const char *dir)
{
    app_ctx_t *c = userdata;
    thyme_theme_t next;
    char err[512];
    if (!thyme_theme_load(dir, &next, err, sizeof(err))) {
        THYME_LOG_ERR("cannot switch theme: %s", err);
        return;
    }
    if (!c->ui) return;

    thyme_ui_destroy(c->ui);
    c->ui = NULL;
    c->theme = next;
    snprintf(c->theme_dir, sizeof(c->theme_dir), "%s", next.dir);
    if (c->fb_mode) thyme_fbdev_retarget_theme(c->fb, &c->theme);
    else thyme_wm_retarget_theme(c->wm, &c->theme);
    refresh_theme_list(c);

    thyme_ui_actions_t actions;
    fill_actions(&actions, c);

    c->ui = thyme_ui_create(&c->theme, &c->apps, &actions);
    if (!c->ui) {
        THYME_LOG_ERR("cannot rebuild LVGL shell for theme '%s'", c->theme_dir);
        if (c->fb_mode) thyme_fbdev_request_stop(c->fb);
        else thyme_wm_request_stop(c->wm);
        return;
    }
    if (c->fb_mode) thyme_fbdev_attach_ui(c->fb, c->ui);
    else thyme_wm_attach_ui(c->wm, c->ui);
    THYME_LOG_INFO("applied theme '%s' from %s", c->theme.name, c->theme_dir);
}

static void apply_rotation_update(void *userdata, int rotation_deg)
{
    app_ctx_t *c = userdata;
    if (!c || !c->fb_mode || !c->ui) return;
    thyme_ui_destroy(c->ui);
    c->ui = NULL;
    thyme_ui_actions_t actions;
    fill_actions(&actions, c);
    c->ui = thyme_ui_create(&c->theme, &c->apps, &actions);
    if (!c->ui) {
        THYME_LOG_ERR("cannot rebuild LVGL shell for rotation %d", rotation_deg);
        thyme_fbdev_request_stop(c->fb);
        return;
    }
    thyme_fbdev_attach_ui(c->fb, c->ui);
    THYME_LOG_INFO("rebuilt shell for rotation %d", rotation_deg);
}

int main(int argc, char **argv)
{
    const char *theme_arg = NULL;
    const char *apps_arg = NULL;
    const char *display_arg = NULL;
    bool check_only = false;
    bool list_apps = false;
    bool fb_mode = false;
    const char *fb_device_arg = getenv("THYMEWM_FBDEV");
    const char *fb_touch_arg = getenv("THYMEWM_FB_TOUCH");
    const char *fb_keys_arg = getenv("THYMEWM_FB_KEYS");
    int fb_rotation = -1; /* auto: use accelerometer when available */
    bool fb_touch_swap = false;
    bool fb_touch_invert_x = false;
    bool fb_touch_invert_y = false;
    const char *xserver_arg = getenv("THYMEWM_XSERVER");
    const char *xdisplay_arg = getenv("THYMEWM_XDISPLAY");
    {
        const char *rot = getenv("THYMEWM_FB_ROTATE");
        if (rot && rot[0]) {
            if (strcasecmp(rot, "auto") == 0) fb_rotation = -1;
            else fb_rotation = atoi(rot);
        }
        const char *xf = getenv("THYMEWM_FB_TOUCH_TRANSFORM");
        if (xf) {
            fb_touch_swap = strstr(xf, "swap") != NULL;
            fb_touch_invert_x = strstr(xf, "invert-x") != NULL ||
                                strstr(xf, "invert_x") != NULL;
            fb_touch_invert_y = strstr(xf, "invert-y") != NULL ||
                                strstr(xf, "invert_y") != NULL;
        }
    }

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage(stdout, argv[0]);
            return 0;
        }
        if (strcmp(arg, "-v") == 0 || strcmp(arg, "--version") == 0) {
            printf("ThymeWM 0.1.0\n");
            return 0;
        }
        if (strcmp(arg, "--check") == 0) {
            check_only = true;
            continue;
        }
        if (strcmp(arg, "--list-apps") == 0) {
            list_apps = true;
            continue;
        }
        if ((strcmp(arg, "-t") == 0 || strcmp(arg, "--theme") == 0) && i + 1 < argc) {
            theme_arg = argv[++i];
            continue;
        }
        if ((strcmp(arg, "-a") == 0 || strcmp(arg, "--apps") == 0) && i + 1 < argc) {
            apps_arg = argv[++i];
            continue;
        }
        if ((strcmp(arg, "-d") == 0 || strcmp(arg, "--display") == 0) && i + 1 < argc) {
            display_arg = argv[++i];
            continue;
        }
        if (strcmp(arg, "--fbdev") == 0 || strncmp(arg, "--fbdev=", 8) == 0) {
            fb_mode = true;
            if (arg[7] == '=') {
                if (arg[8]) fb_device_arg = arg + 8;
            } else if (i + 1 < argc && argv[i + 1][0] != '-') {
                fb_device_arg = argv[++i];
            }
            continue;
        }
        if ((strcmp(arg, "--fb-touch") == 0 || strcmp(arg, "--fb-keys") == 0) && i + 1 < argc) {
            if (strcmp(arg, "--fb-touch") == 0) fb_touch_arg = argv[++i];
            else fb_keys_arg = argv[++i];
            continue;
        }
        if (strcmp(arg, "--fb-rotate") == 0 && i + 1 < argc) {
            const char *val = argv[++i];
            if (strcasecmp(val, "auto") == 0) fb_rotation = -1;
            else if (strcmp(val, "portrait") == 0) fb_rotation = 0;
            else fb_rotation = atoi(val);
            continue;
        }
        if ((strcmp(arg, "--xserver") == 0 || strcmp(arg, "--xdisplay") == 0) &&
            i + 1 < argc) {
            if (strcmp(arg, "--xserver") == 0) xserver_arg = argv[++i];
            else xdisplay_arg = argv[++i];
            continue;
        }
        if (strcmp(arg, "--fb-touch-swap") == 0) { fb_touch_swap = true; continue; }
        if (strcmp(arg, "--fb-touch-invert-x") == 0) { fb_touch_invert_x = true; continue; }
        if (strcmp(arg, "--fb-touch-invert-y") == 0) { fb_touch_invert_y = true; continue; }
        if ((strcmp(arg, "-t") == 0 || strcmp(arg, "--theme") == 0 ||
             strcmp(arg, "-a") == 0 || strcmp(arg, "--apps") == 0 ||
             strcmp(arg, "-d") == 0 || strcmp(arg, "--display") == 0 ||
             strcmp(arg, "--fb-touch") == 0 || strcmp(arg, "--fb-keys") == 0 ||
             strcmp(arg, "--fb-rotate") == 0 || strcmp(arg, "--xserver") == 0 ||
             strcmp(arg, "--xdisplay") == 0)) {
            THYME_LOG_ERR("%s needs a value", arg);
            return 2;
        }
        THYME_LOG_ERR("unknown argument '%s' (try --help)", arg);
        return 2;
    }

    char theme_buf[1024], theme_buf2[1024];
    char apps_buf[1024], apps_buf2[1024];
    const char *theme_dir = theme_arg ? theme_arg : resolve_default_theme(theme_buf, sizeof(theme_buf), theme_buf2, sizeof(theme_buf2));
    const char *apps_path = apps_arg ? apps_arg : resolve_default_apps(apps_buf, sizeof(apps_buf), apps_buf2, sizeof(apps_buf2));

    char err[512];
    app_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    snprintf(ctx.theme_dir, sizeof(ctx.theme_dir), "%s", theme_dir);
    snprintf(ctx.apps_path, sizeof(ctx.apps_path), "%s", apps_path);
    if (!thyme_theme_load(theme_dir, &ctx.theme, err, sizeof(err))) {
        THYME_LOG_ERR("%s", err);
        return 1;
    }
    if (!thyme_apps_load_full(apps_path, &ctx.apps, err, sizeof(err))) {
        THYME_LOG_ERR("%s", err);
        return 1;
    }
    thyme_apps_load_modes(&ctx.apps);

    if (check_only) {
        printf("theme: %s (%s %s) from %s\n", ctx.theme.name, ctx.theme.id, ctx.theme.version, ctx.theme.dir);
        printf("apps:  %d from %s (including .desktop entries)\n", ctx.apps.count, ctx.apps_path);
        return 0;
    }
    if (list_apps) {
        printf("theme: %s\n", ctx.theme.name);
        printf("apps:  %d (id | name | icon | placement)\n", ctx.apps.count);
        for (int i = 0; i < ctx.apps.count; i++) {
            const thyme_app_t *a = &ctx.apps.apps[i];
            printf("  %-24s | %-24s | %-14s |%s%s\n", a->id, a->name,
                   a->icon[0] ? a->icon : "-", a->home ? " home" : "", a->dock ? " dock" : "");
        }
        return 0;
    }

    if (fb_mode) {
        if (fb_rotation != -1 && fb_rotation != 0 && fb_rotation != 90 &&
            fb_rotation != 180 && fb_rotation != 270) {
            THYME_LOG_ERR("--fb-rotate must be 0, 90, 180, 270 or auto (got %d)", fb_rotation);
            return 2;
        }
        if (!fb_device_arg || !fb_device_arg[0]) fb_device_arg = "/dev/fb0";
        if (!fb_touch_arg) fb_touch_arg = "/dev/input/event1";
        if (!fb_keys_arg) fb_keys_arg = "/dev/input/event0";
        refresh_theme_list(&ctx);
        thyme_fbdev_config_t fbcfg;
        thyme_fbdev_config_defaults(&fbcfg);
        fbcfg.fb_path = fb_device_arg;
        fbcfg.touch_path = fb_touch_arg;
        fbcfg.keypad_path = fb_keys_arg;
        fbcfg.rotation_deg = fb_rotation;
        fbcfg.touch_swap_axes = fb_touch_swap;
        fbcfg.touch_invert_x = fb_touch_invert_x;
        fbcfg.touch_invert_y = fb_touch_invert_y;
        fbcfg.xserver_cmd = xserver_arg;
        fbcfg.xdisplay = xdisplay_arg ? xdisplay_arg : ":1";
        ctx.fb_mode = true;
        ctx.fb = thyme_fbdev_create(&ctx.theme, &fbcfg);
        if (!ctx.fb) return 1;
        thyme_fbdev_set_theme_switch_handler(ctx.fb, apply_theme_switch, &ctx);
        thyme_fbdev_set_rotation_handler(ctx.fb, apply_rotation_update, &ctx);

        thyme_ui_actions_t actions;
        fill_actions(&actions, &ctx);
        ctx.ui = thyme_ui_create(&ctx.theme, &ctx.apps, &actions);
        if (!ctx.ui) {
            THYME_LOG_ERR("cannot build LVGL shell for fbdev");
            thyme_fbdev_destroy(ctx.fb);
            ctx.fb = NULL;
            return 1;
        }
        thyme_fbdev_attach_ui(ctx.fb, ctx.ui);
        thyme_fbdev_run(ctx.fb);

        THYME_LOG_INFO("shutting down");
        thyme_ui_destroy(ctx.ui);
        ctx.ui = NULL;
        thyme_fbdev_destroy(ctx.fb);
        ctx.fb = NULL;
        return 0;
    }

    if (display_arg) {
        if (setenv("DISPLAY", display_arg, 1) != 0) {
            THYME_LOG_ERR("cannot set DISPLAY: %s", strerror(errno));
            return 1;
        }
    }

    refresh_theme_list(&ctx);
    ctx.wm = thyme_wm_create(&ctx.theme, display_arg);
    if (!ctx.wm) return 1;
    thyme_wm_set_theme_switch_handler(ctx.wm, apply_theme_switch, &ctx);

    thyme_ui_actions_t actions;
    fill_actions(&actions, &ctx);

    ctx.ui = thyme_ui_create(&ctx.theme, &ctx.apps, &actions);
    if (!ctx.ui) {
        THYME_LOG_ERR("cannot build LVGL shell");
        thyme_wm_destroy(ctx.wm);
        return 1;
    }
    thyme_wm_attach_ui(ctx.wm, ctx.ui);
    thyme_wm_run(ctx.wm);

    THYME_LOG_INFO("shutting down");
    thyme_ui_destroy(ctx.ui);
    ctx.ui = NULL;
    thyme_wm_destroy(ctx.wm);
    return 0;
}
