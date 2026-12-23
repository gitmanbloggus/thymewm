#ifndef THYMEWM_LAUNCHER_H
#define THYMEWM_LAUNCHER_H

#include <stdbool.h>
#include <stddef.h>

#include "apps.h"
#include "theme.h"

#define THYME_LAYOUT_SCREEN_MAX 8
#define THYME_LAYOUT_APP_MAX 128
#define THYME_LAYOUT_WIDGET_MAX 8

typedef struct {
    char app_ids[THYME_LAYOUT_APP_MAX][THYME_APP_ID_MAX];
    int app_col[THYME_LAYOUT_APP_MAX];
    int app_row[THYME_LAYOUT_APP_MAX];
    int app_col_l[THYME_LAYOUT_APP_MAX]; /* landscape grid */
    int app_row_l[THYME_LAYOUT_APP_MAX];
    int app_count;
    char widget_ids[THYME_LAYOUT_WIDGET_MAX][THYME_WIDGET_ID_MAX];
    int widget_col[THYME_LAYOUT_WIDGET_MAX]; /* -1 = auto-place */
    int widget_row[THYME_LAYOUT_WIDGET_MAX];
    int widget_col_l[THYME_LAYOUT_WIDGET_MAX]; /* landscape grid */
    int widget_row_l[THYME_LAYOUT_WIDGET_MAX];
    int widget_count;
} thyme_layout_screen_t;

typedef struct {
    thyme_layout_screen_t screens[THYME_LAYOUT_SCREEN_MAX];
    int screen_count;
    int current;
    int grid_cols; /* columns used to assign free grid slots (theme launcher.columns) */
    bool landscape; /* icon positions read/written from the landscape set */
} thyme_layout_t;

/* Seed a layout from the theme's home widgets and the carousel apps marked
 * "home" (icons style) or all catalogue apps (tile/bare styles). */
void thyme_layout_defaults(thyme_layout_t *layout, const thyme_theme_t *theme,
                           const thyme_apps_t *apps);

/* Load $XDG_CONFIG_HOME/thymewm/launcher.conf, falling back to defaults.
 * Portrait and landscape icon positions are stored separately. */
bool thyme_layout_load(thyme_layout_t *layout, const thyme_theme_t *theme,
                       const thyme_apps_t *apps, bool landscape, char *err, size_t err_size);

bool thyme_layout_save(const thyme_layout_t *layout, char *err, size_t err_size);

/* Active-orientation icon positions (col/row of app or widget index). */
int thyme_layout_app_col(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx);
int thyme_layout_app_row(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx);
int thyme_layout_widget_col(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx);
int thyme_layout_widget_row(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx);
void thyme_layout_set_app_pos(thyme_layout_t *layout, thyme_layout_screen_t *s, int idx,
                              int col, int row);
void thyme_layout_set_widget_pos(thyme_layout_t *layout, thyme_layout_screen_t *s, int idx,
                                 int col, int row);

int thyme_layout_find_app(const thyme_layout_t *layout, int screen, const char *id);
int thyme_layout_app_index(const thyme_apps_t *apps, const char *id);

bool thyme_layout_add_screen(thyme_layout_t *layout, int after);
bool thyme_layout_remove_screen(thyme_layout_t *layout, int index);
bool thyme_layout_add_widget(thyme_layout_t *layout, int screen, int type);
bool thyme_layout_remove_widget(thyme_layout_t *layout, int screen, int type);
bool thyme_layout_has_widget(const thyme_layout_t *layout, int screen, int type);
bool thyme_layout_has_widget_id(const thyme_layout_t *layout, int screen, const char *id);
bool thyme_layout_add_widget_id(thyme_layout_t *layout, int screen, const char *id);
bool thyme_layout_remove_widget_id(thyme_layout_t *layout, int screen, const char *id);
int thyme_layout_find_widget_id(const thyme_layout_t *layout, int screen, const char *id);
bool thyme_layout_move_app(thyme_layout_t *layout, int screen, int from, int to);
bool thyme_layout_move_app_to_screen(thyme_layout_t *layout, int from_screen, int from,
                                     int to_screen);
/* Place an existing app at any grid cell; occupied cells swap, empty cells
 * leave a gap where the app came from. */
bool thyme_layout_move_app_to_slot(thyme_layout_t *layout, int screen, int index, int col, int row);
/* Move a widget to a grid cell (its span comes from the theme). */
bool thyme_layout_move_widget_to_slot(thyme_layout_t *layout, int screen, int index,
                                      int col, int row);
bool thyme_layout_remove_app(thyme_layout_t *layout, int screen, int index);
bool thyme_layout_append_app(thyme_layout_t *layout, int screen, const char *id);
/* Add an app at a specific grid cell (falls back to the first free slot). */
bool thyme_layout_append_app_at(thyme_layout_t *layout, int screen, const char *id,
                                int col, int row);

#endif /* THYMEWM_LAUNCHER_H */
