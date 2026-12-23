#ifndef THYMEWM_APPS_H
#define THYMEWM_APPS_H

#include <stdbool.h>
#include <stddef.h>

#include "theme.h"

#define THYME_APP_MAX 128
#define THYME_APP_ID_MAX 32
#define THYME_APP_NAME_MAX 40
#define THYME_APP_GLYPH_MAX 12
#define THYME_APP_ICON_MAX 24
#define THYME_APP_EXEC_MAX 8
#define THYME_APP_ARG_MAX 96
#define THYME_APP_ICON_PATH_MAX 512
#define THYME_APP_PATH_MAX 512

typedef struct {
    char id[THYME_APP_ID_MAX];
    char name[THYME_APP_NAME_MAX];
    char glyph[THYME_APP_GLYPH_MAX];
    char icon[THYME_APP_ICON_MAX]; /* icon-pack key or .desktop Icon= name */
    char icon_path[THYME_APP_ICON_PATH_MAX]; /* resolved PNG/XPM file, if any */
    char desktop_path[THYME_APP_PATH_MAX]; /* source/user .desktop path, if any */
    bool has_desktop;   /* backed by a .desktop file */
    bool fullscreen;    /* true = full-screen (status bar hidden), false = with status bar */
    bool has_fullscreen;
    char exec[THYME_APP_EXEC_MAX][THYME_APP_ARG_MAX];
    int argc;
    bool has_color;
    thyme_color_t color;
    bool dock;
    bool home; /* show on an icon-style launcher page (rest live in the drawer) */
    bool has_dock_override; /* runtime dock add/remove persisted in apps.conf */

    /* Presence flags used to merge apps.json overrides onto .desktop entries. */
    bool has_exec;
    bool has_name;
    bool has_glyph;
    bool has_icon;
    bool has_dock;
    bool has_home;
} thyme_app_t;

typedef struct {
    thyme_app_t apps[THYME_APP_MAX];
    int count;
} thyme_apps_t;

/*
 * Load the launcher catalogue from apps.json only (strict; used by tools/tests).
 * Executable commands belong here, not in themes: a theme APK is untrusted
 * look-and-feel data and must never be able to choose what runs on the device.
 */
bool thyme_apps_load(const char *path, thyme_apps_t *out, char *err, size_t err_size);

/* Internal shell apps (About, Themes, Settings, Terminal) do not need exec. */
bool thyme_app_is_internal(const char *id);

/*
 * Full runtime catalogue:
 *   1. visible XDG .desktop applications (drawer-only, sorted by name),
 *   2. apps.json full entries (with exec) first, overriding same-id desktops,
 *   3. apps.json entries without exec act as placement overrides for a matching
 *      .desktop id: {"id":"xterm","home":true,"dock":true,"icon":"terminal"}.
 *
 * THYMEWM_DESKTOP_DIRS (colon-separated application directories) overrides the
 * standard XDG search path, which keeps tests deterministic.
 */
bool thyme_apps_load_full(const char *path, thyme_apps_t *out, char *err, size_t err_size);

/* Per-app window mode overrides (apps.conf next to buttons.conf):
 *   <app-id> = fullscreen | statusbar
 * Load after thyme_apps_load_full(); save writes all explicit overrides. */
void thyme_apps_load_modes(thyme_apps_t *apps);
bool thyme_apps_save_modes(const thyme_apps_t *apps, char *err, size_t err_size);

/* Create a user-level .desktop file for an app that does not have one
 * (under $XDG_DATA_HOME/applications or ~/.local/share/applications) and
 * update app->has_desktop/desktop_path. */
bool thyme_apps_create_desktop(thyme_app_t *app, char *out_path, size_t out_cap,
                               char *err, size_t err_size);

#endif /* THYMEWM_APPS_H */
