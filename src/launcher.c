#include "launcher.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "keymap.h"

static bool fail(char *err, size_t n, const char *fmt, ...)
{
    if (err && n > 0) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err, n, fmt, ap);
        va_end(ap);
    }
    return false;
}

static const char *builtin_widget_id(int type)
{
    if (type == THYME_WIDGET_CLOCK) return "clock";
    if (type == THYME_WIDGET_SEARCH) return "search";
    return NULL;
}

int thyme_layout_app_index(const thyme_apps_t *apps, const char *id)
{
    if (!apps || !id || !id[0]) return -1;
    for (int i = 0; i < apps->count; i++) {
        if (strcmp(apps->apps[i].id, id) == 0) return i;
    }
    return -1;
}

int thyme_layout_app_col(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx)
{
    if (!layout || !s || idx < 0 || idx >= s->app_count) return -1;
    return layout->landscape ? s->app_col_l[idx] : s->app_col[idx];
}

int thyme_layout_app_row(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx)
{
    if (!layout || !s || idx < 0 || idx >= s->app_count) return -1;
    return layout->landscape ? s->app_row_l[idx] : s->app_row[idx];
}

int thyme_layout_widget_col(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx)
{
    if (!layout || !s || idx < 0 || idx >= s->widget_count) return -1;
    return layout->landscape ? s->widget_col_l[idx] : s->widget_col[idx];
}

int thyme_layout_widget_row(const thyme_layout_t *layout, const thyme_layout_screen_t *s, int idx)
{
    if (!layout || !s || idx < 0 || idx >= s->widget_count) return -1;
    return layout->landscape ? s->widget_row_l[idx] : s->widget_row[idx];
}

void thyme_layout_set_app_pos(thyme_layout_t *layout, thyme_layout_screen_t *s, int idx,
                              int col, int row)
{
    if (!layout || !s || idx < 0 || idx >= s->app_count) return;
    if (layout->landscape) {
        s->app_col_l[idx] = col;
        s->app_row_l[idx] = row;
    } else {
        s->app_col[idx] = col;
        s->app_row[idx] = row;
    }
}

void thyme_layout_set_widget_pos(thyme_layout_t *layout, thyme_layout_screen_t *s, int idx,
                                 int col, int row)
{
    if (!layout || !s || idx < 0 || idx >= s->widget_count) return;
    if (layout->landscape) {
        s->widget_col_l[idx] = col;
        s->widget_row_l[idx] = row;
    } else {
        s->widget_col[idx] = col;
        s->widget_row[idx] = row;
    }
}

static bool screen_slot_occupied(const thyme_layout_t *layout, const thyme_layout_screen_t *s,
                                 int col, int row)
{
    for (int i = 0; i < s->app_count; i++) {
        if (thyme_layout_app_col(layout, s, i) == col &&
            thyme_layout_app_row(layout, s, i) == row) return true;
    }
    return false;
}

static bool screen_find_free_slot(const thyme_layout_t *layout, const thyme_layout_screen_t *s,
                                  int cols, int *col, int *row)
{
    if (cols < 1) cols = 4;
    for (int slot = 0; slot < THYME_LAYOUT_APP_MAX * 4; slot++) {
        int c = slot % cols;
        int r = slot / cols;
        if (!screen_slot_occupied(layout, s, c, r)) {
            *col = c;
            *row = r;
            return true;
        }
    }
    return false;
}

static bool screen_append_at(thyme_layout_t *layout, thyme_layout_screen_t *s, const char *id,
                             int cols, int want_col, int want_row)
{
    if (!layout || !s || !id || !id[0]) return false;
    if (strlen(id) >= THYME_APP_ID_MAX) return false;
    if (s->app_count >= THYME_LAYOUT_APP_MAX) return false;
    for (int i = 0; i < s->app_count; i++) {
        if (strcmp(s->app_ids[i], id) == 0) return false;
    }
    if (cols < 1) cols = 4;
    int col = want_col, row = want_row;
    if (col < 0 || col >= cols || row < 0 || screen_slot_occupied(layout, s, col, row)) {
        if (!screen_find_free_slot(layout, s, cols, &col, &row)) return false;
    }
    int idx = s->app_count++;
    snprintf(s->app_ids[idx], THYME_APP_ID_MAX, "%s", id);
    thyme_layout_set_app_pos(layout, s, idx, col, row);
    return true;
}

static bool screen_append(thyme_layout_t *layout, thyme_layout_screen_t *s, const char *id,
                          int cols)
{
    return screen_append_at(layout, s, id, cols, -1, -1);
}

bool thyme_layout_append_app(thyme_layout_t *layout, int screen, const char *id)
{
    if (!layout || screen < 0 || screen >= layout->screen_count) return false;
    return screen_append(layout, &layout->screens[screen], id,
                         layout->grid_cols > 0 ? layout->grid_cols : 4);
}

bool thyme_layout_append_app_at(thyme_layout_t *layout, int screen, const char *id,
                                int col, int row)
{
    if (!layout || screen < 0 || screen >= layout->screen_count) return false;
    return screen_append_at(layout, &layout->screens[screen], id,
                            layout->grid_cols > 0 ? layout->grid_cols : 4, col, row);
}

static void layout_positions_reset(thyme_layout_t *l)
{
    for (int si = 0; si < THYME_LAYOUT_SCREEN_MAX; si++) {
        for (int i = 0; i < THYME_LAYOUT_APP_MAX; i++) {
            l->screens[si].app_col[i] = l->screens[si].app_col_l[i] = -1;
            l->screens[si].app_row[i] = l->screens[si].app_row_l[i] = -1;
        }
        for (int i = 0; i < THYME_LAYOUT_WIDGET_MAX; i++) {
            l->screens[si].widget_col[i] = l->screens[si].widget_col_l[i] = -1;
            l->screens[si].widget_row[i] = l->screens[si].widget_row_l[i] = -1;
        }
    }
}

void thyme_layout_defaults(thyme_layout_t *layout, const thyme_theme_t *theme,
                           const thyme_apps_t *apps)
{
    if (!layout) return;
    memset(layout, 0, sizeof(*layout));
    layout_positions_reset(layout);
    layout->screen_count = 1;
    layout->current = 0;
    int cols = (theme && theme->launcher.columns > 0) ? theme->launcher.columns : 4;
    layout->grid_cols = cols;
    if (theme) {
        for (int i = 0; i < theme->widget_count && i < THYME_LAYOUT_WIDGET_MAX; i++) {
            const char *wid = builtin_widget_id((int)theme->widgets[i].type);
            if (!wid) continue;
            int wi = layout->screens[0].widget_count++;
            snprintf(layout->screens[0].widget_ids[wi], THYME_WIDGET_ID_MAX, "%s", wid);
            layout->screens[0].widget_col[wi] = -1;
            layout->screens[0].widget_row[wi] = -1;
        }
    }
    if (apps) {
        bool icons = theme && theme->launcher.style == THYME_LAUNCHER_ICONS;
        for (int i = 0; i < apps->count; i++) {
            if (icons && !apps->apps[i].home) continue;
            screen_append(layout, &layout->screens[0], apps->apps[i].id, cols);
        }
    }
    if (layout->screens[0].widget_count == 0) {
        int wi = layout->screens[0].widget_count++;
        snprintf(layout->screens[0].widget_ids[wi], THYME_WIDGET_ID_MAX, "clock");
        layout->screens[0].widget_col[wi] = -1;
        layout->screens[0].widget_row[wi] = -1;
    }
}

static bool ensure_parent_dir(const char *path, char *err, size_t err_size)
{
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash || slash == dir) return true;
    *slash = '\0';
    char *p = dir;
    if (*p == '/') p++;
    while ((p = strchr(p, '/')) != NULL) {
        *p = '\0';
        if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
            return fail(err, err_size, "cannot create %s: %s", dir, strerror(errno));
        }
        *p = '/';
        p++;
    }
    if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
        return fail(err, err_size, "cannot create %s: %s", dir, strerror(errno));
    }
    return true;
}

static void parse_id_list(thyme_layout_t *layout, thyme_layout_screen_t *s, int which,
                          char *val, int cols)
{
    char *save = NULL;
    for (char *tok = strtok_r(val, " \t\r\n", &save); tok;
         tok = strtok_r(NULL, " \t\r\n", &save)) {
        if (which == 0) { /* widgets */
            if (s->widget_count >= THYME_LAYOUT_WIDGET_MAX) continue;
            int col = -1, row = -1;
            char *at = strchr(tok, '@');
            if (at) {
                *at = '\0';
                if (sscanf(at + 1, "%d,%d", &col, &row) != 2) { col = -1; row = -1; }
            }
            if (tok[0] && strlen(tok) < THYME_WIDGET_ID_MAX) {
                bool dup = false;
                for (int i = 0; i < s->widget_count; i++) {
                    if (strcmp(s->widget_ids[i], tok) == 0) { dup = true; break; }
                }
                if (!dup) {
                    int wi = s->widget_count++;
                    snprintf(s->widget_ids[wi], THYME_WIDGET_ID_MAX, "%s", tok);
                    thyme_layout_set_widget_pos(layout, s, wi, col, row);
                }
            }
        } else {
            int col = -1, row = -1;
            char *at = strchr(tok, '@');
            if (at) {
                *at = '\0';
                if (sscanf(at + 1, "%d,%d", &col, &row) != 2) { col = -1; row = -1; }
            }
            screen_append_at(layout, s, tok, cols, col, row);
        }
    }
}

/* Second pass for the "_l" lines: positions only, ids already exist from the
 * portrait list. */
static void parse_landscape_positions(thyme_layout_screen_t *s, bool widgets, char *val)
{
    char *save = NULL;
    for (char *tok = strtok_r(val, " \t\r\n", &save); tok;
         tok = strtok_r(NULL, " \t\r\n", &save)) {
        char *at = strchr(tok, '@');
        if (!at) continue;
        *at = '\0';
        int col = -1, row = -1;
        if (sscanf(at + 1, "%d,%d", &col, &row) != 2) continue;
        if (widgets) {
            for (int i = 0; i < s->widget_count; i++) {
                if (strcmp(s->widget_ids[i], tok) == 0) {
                    s->widget_col_l[i] = col;
                    s->widget_row_l[i] = row;
                    break;
                }
            }
        } else {
            for (int i = 0; i < s->app_count; i++) {
                if (strcmp(s->app_ids[i], tok) == 0) {
                    s->app_col_l[i] = col;
                    s->app_row_l[i] = row;
                    break;
                }
            }
        }
    }
}

bool thyme_layout_load(thyme_layout_t *layout, const thyme_theme_t *theme,
                       const thyme_apps_t *apps, bool landscape, char *err, size_t err_size)
{
    if (!layout) return false;
    layout->landscape = landscape;
    thyme_layout_defaults(layout, theme, apps);
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s", thyme_config_path("launcher.conf"));
    FILE *f = fopen(path, "r");
    if (!f) {
        if (errno == ENOENT) return true;
        return fail(err, err_size, "cannot read %s: %s", path, strerror(errno));
    }

    thyme_layout_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    /* Parsing always fills the portrait set from the plain lines; the "_l"
     * pass writes landscape positions directly. The active flag is restored
     * before the result replaces the caller's layout. */
    tmp.landscape = false;
    tmp.grid_cols = (theme && theme->launcher.columns > 0) ? theme->launcher.columns : 4;
    layout_positions_reset(&tmp);
    int cols = tmp.grid_cols;
    bool saw_screen = false;
    int max_screen = -1;
    char line[4096];
    /* Two passes: the second one only fills landscape positions, once the
     * portrait lines have created the app/widget id lists. */
    for (int pass = 0; pass < 2; pass++) {
        rewind(f);
        while (fgets(line, sizeof(line), f)) {
            char *p = line;
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '#' || *p == '\n' || *p == '\0') continue;
            char *eq = strchr(p, '=');
            if (!eq) continue;
            *eq = '\0';
            char *key = p;
            size_t kl = strlen(key);
            while (kl > 0 && (key[kl - 1] == ' ' || key[kl - 1] == '\t')) key[--kl] = '\0';
            char *val = eq + 1;
            while (*val == ' ' || *val == '\t') val++;
            if (pass == 0 && strcmp(key, "screen_count") == 0) {
                int v = atoi(val);
                if (v >= 1 && v <= THYME_LAYOUT_SCREEN_MAX) tmp.screen_count = v;
            } else if (pass == 0 && strcmp(key, "current_screen") == 0) {
                tmp.current = atoi(val);
            } else {
                int idx = -1;
                char field[24] = "";
                if (sscanf(key, "screen%d.%23s", &idx, field) != 2 ||
                    idx < 0 || idx >= THYME_LAYOUT_SCREEN_MAX) continue;
                bool is_land = strstr(field, "_l") != NULL;
                if ((pass == 0 && is_land) || (pass == 1 && !is_land)) continue;
                if (pass == 0) {
                    if (idx > max_screen) max_screen = idx;
                    saw_screen = true;
                    if (strcmp(field, "widgets") == 0) {
                        parse_id_list(&tmp, &tmp.screens[idx], 0, val, cols);
                    } else if (strcmp(field, "apps") == 0) {
                        parse_id_list(&tmp, &tmp.screens[idx], 1, val, cols);
                    }
                } else {
                    if (strcmp(field, "widgets_l") == 0) {
                        parse_landscape_positions(&tmp.screens[idx], true, val);
                    } else if (strcmp(field, "apps_l") == 0) {
                        parse_landscape_positions(&tmp.screens[idx], false, val);
                    }
                }
            }
        }
    }
    fclose(f);

    if (!saw_screen) return true; /* empty file: keep defaults */
    if (tmp.screen_count < max_screen + 1) tmp.screen_count = max_screen + 1;
    if (tmp.screen_count < 1) tmp.screen_count = 1;
    if (tmp.screen_count > THYME_LAYOUT_SCREEN_MAX) tmp.screen_count = THYME_LAYOUT_SCREEN_MAX;
    if (tmp.current < 0 || tmp.current >= tmp.screen_count) tmp.current = 0;

    /* Drop ids that no longer exist in the catalogue. */
    for (int si = 0; si < tmp.screen_count; si++) {
        thyme_layout_screen_t *s = &tmp.screens[si];
        int out = 0;
        for (int i = 0; i < s->app_count; i++) {
            if (apps && thyme_layout_app_index(apps, s->app_ids[i]) < 0) continue;
            if (out != i) {
                memcpy(s->app_ids[out], s->app_ids[i], sizeof(s->app_ids[out]));
                s->app_col[out] = s->app_col[i];
                s->app_row[out] = s->app_row[i];
                s->app_col_l[out] = s->app_col_l[i];
                s->app_row_l[out] = s->app_row_l[i];
            }
            out++;
        }
        s->app_count = out;
    }
    tmp.landscape = landscape;
    *layout = tmp;
    return true;
}

static void save_id_list(FILE *f, const char *key, const thyme_layout_screen_t *s,
                         bool widgets, bool land)
{
    fprintf(f, "%s =", key);
    int count = widgets ? s->widget_count : s->app_count;
    for (int i = 0; i < count; i++) {
        const char *id = widgets ? s->widget_ids[i] : s->app_ids[i];
        if (!id[0]) continue;
        int col, row;
        if (widgets) {
            col = land ? s->widget_col_l[i] : s->widget_col[i];
            row = land ? s->widget_row_l[i] : s->widget_row[i];
        } else {
            col = land ? s->app_col_l[i] : s->app_col[i];
            row = land ? s->app_row_l[i] : s->app_row[i];
        }
        if (col >= 0 && row >= 0) fprintf(f, " %s@%d,%d", id, col, row);
        else fprintf(f, " %s", id);
    }
    fputc('\n', f);
}

bool thyme_layout_save(const thyme_layout_t *layout, char *err, size_t err_size)
{
    if (!layout || layout->screen_count < 1) return false;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s", thyme_config_path("launcher.conf"));
    if (!ensure_parent_dir(path, err, err_size)) return false;
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return fail(err, err_size, "cannot write %s: %s", tmp, strerror(errno));
    int count = layout->screen_count;
    if (count > THYME_LAYOUT_SCREEN_MAX) count = THYME_LAYOUT_SCREEN_MAX;
    fprintf(f, "# ThymeWM launcher screens: widgets and icon order\n");
    fprintf(f, "# _l lines hold the landscape grid positions (portrait when absent)\n");
    fprintf(f, "screen_count = %d\n", count);
    int cur = layout->current;
    if (cur < 0 || cur >= count) cur = 0;
    fprintf(f, "current_screen = %d\n", cur);
    for (int si = 0; si < count; si++) {
        const thyme_layout_screen_t *s = &layout->screens[si];
        char key[32];
        snprintf(key, sizeof(key), "screen%d.widgets", si);
        save_id_list(f, key, s, true, false);
        snprintf(key, sizeof(key), "screen%d.widgets_l", si);
        save_id_list(f, key, s, true, true);
        snprintf(key, sizeof(key), "screen%d.apps", si);
        save_id_list(f, key, s, false, false);
        snprintf(key, sizeof(key), "screen%d.apps_l", si);
        save_id_list(f, key, s, false, true);
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot close %s: %s", tmp, strerror(errno));
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot replace %s: %s", path, strerror(errno));
    }
    return true;
}

int thyme_layout_find_app(const thyme_layout_t *layout, int screen, const char *id)
{
    if (!layout || !id || screen < 0 || screen >= layout->screen_count) return -1;
    const thyme_layout_screen_t *s = &layout->screens[screen];
    for (int i = 0; i < s->app_count; i++) {
        if (strcmp(s->app_ids[i], id) == 0) return i;
    }
    return -1;
}

bool thyme_layout_add_screen(thyme_layout_t *layout, int after)
{
    if (!layout || layout->screen_count >= THYME_LAYOUT_SCREEN_MAX) return false;
    int pos = after + 1;
    if (pos < 0) pos = 0;
    if (pos > layout->screen_count) pos = layout->screen_count;
    for (int i = layout->screen_count; i > pos; i--) {
        layout->screens[i] = layout->screens[i - 1];
    }
    memset(&layout->screens[pos], 0, sizeof(layout->screens[pos]));
    layout->screen_count++;
    layout->current = pos;
    return true;
}

bool thyme_layout_remove_screen(thyme_layout_t *layout, int index)
{
    if (!layout || layout->screen_count <= 1 || index < 0 || index >= layout->screen_count) return false;
    for (int i = index; i < layout->screen_count - 1; i++) {
        layout->screens[i] = layout->screens[i + 1];
    }
    layout->screen_count--;
    memset(&layout->screens[layout->screen_count], 0, sizeof(layout->screens[0]));
    if (layout->current >= layout->screen_count) layout->current = layout->screen_count - 1;
    if (layout->current < 0) layout->current = 0;
    return true;
}

int thyme_layout_find_widget_id(const thyme_layout_t *layout, int screen, const char *id)
{
    if (!layout || !id || screen < 0 || screen >= layout->screen_count) return -1;
    const thyme_layout_screen_t *s = &layout->screens[screen];
    for (int i = 0; i < s->widget_count; i++) {
        if (strcmp(s->widget_ids[i], id) == 0) return i;
    }
    return -1;
}

bool thyme_layout_has_widget_id(const thyme_layout_t *layout, int screen, const char *id)
{
    return thyme_layout_find_widget_id(layout, screen, id) >= 0;
}

bool thyme_layout_add_widget_id(thyme_layout_t *layout, int screen, const char *id)
{
    if (!layout || !id || !id[0] || strlen(id) >= THYME_WIDGET_ID_MAX) return false;
    if (screen < 0 || screen >= layout->screen_count) return false;
    if (thyme_layout_has_widget_id(layout, screen, id)) return false;
    thyme_layout_screen_t *s = &layout->screens[screen];
    if (s->widget_count >= THYME_LAYOUT_WIDGET_MAX) return false;
    int wi = s->widget_count++;
    snprintf(s->widget_ids[wi], THYME_WIDGET_ID_MAX, "%s", id);
    s->widget_col[wi] = s->widget_col_l[wi] = -1;
    s->widget_row[wi] = s->widget_row_l[wi] = -1;
    return true;
}

bool thyme_layout_remove_widget_id(thyme_layout_t *layout, int screen, const char *id)
{
    if (!layout || !id || screen < 0 || screen >= layout->screen_count) return false;
    thyme_layout_screen_t *s = &layout->screens[screen];
    int out = 0;
    for (int i = 0; i < s->widget_count; i++) {
        if (strcmp(s->widget_ids[i], id) != 0) {
            memcpy(s->widget_ids[out], s->widget_ids[i], THYME_WIDGET_ID_MAX);
            s->widget_col[out] = s->widget_col[i];
            s->widget_row[out] = s->widget_row[i];
            s->widget_col_l[out] = s->widget_col_l[i];
            s->widget_row_l[out] = s->widget_row_l[i];
            out++;
        }
    }
    bool changed = out != s->widget_count;
    if (changed) {
        for (int i = out; i < s->widget_count; i++) s->widget_ids[i][0] = '\0';
        s->widget_count = out;
    }
    return changed;
}

bool thyme_layout_has_widget(const thyme_layout_t *layout, int screen, int type)
{
    const char *id = builtin_widget_id(type);
    return id ? thyme_layout_has_widget_id(layout, screen, id) : false;
}

bool thyme_layout_add_widget(thyme_layout_t *layout, int screen, int type)
{
    const char *id = builtin_widget_id(type);
    return id ? thyme_layout_add_widget_id(layout, screen, id) : false;
}

bool thyme_layout_remove_widget(thyme_layout_t *layout, int screen, int type)
{
    const char *id = builtin_widget_id(type);
    return id ? thyme_layout_remove_widget_id(layout, screen, id) : false;
}

bool thyme_layout_move_app(thyme_layout_t *layout, int screen, int from, int to)
{
    if (!layout || screen < 0 || screen >= layout->screen_count) return false;
    thyme_layout_screen_t *s = &layout->screens[screen];
    if (from < 0 || from >= s->app_count || to < 0 || to >= s->app_count || from == to) return false;
    char moved[THYME_APP_ID_MAX];
    memcpy(moved, s->app_ids[from], sizeof(moved));
    if (from < to) {
        for (int i = from; i < to; i++) memcpy(s->app_ids[i], s->app_ids[i + 1], sizeof(moved));
    } else {
        for (int i = from; i > to; i--) memcpy(s->app_ids[i], s->app_ids[i - 1], sizeof(moved));
    }
    memcpy(s->app_ids[to], moved, sizeof(moved));
    return true;
}

bool thyme_layout_move_app_to_screen(thyme_layout_t *layout, int from_screen, int from,
                                     int to_screen)
{
    if (!layout || from_screen < 0 || from_screen >= layout->screen_count ||
        to_screen < 0 || to_screen >= layout->screen_count || from_screen == to_screen) {
        return false;
    }
    thyme_layout_screen_t *src = &layout->screens[from_screen];
    thyme_layout_screen_t *dst = &layout->screens[to_screen];
    if (from < 0 || from >= src->app_count) return false;
    char id[THYME_APP_ID_MAX];
    memcpy(id, src->app_ids[from], sizeof(id));
    if (!screen_append(layout, dst, id, layout->grid_cols > 0 ? layout->grid_cols : 4)) return false;
    for (int i = from; i < src->app_count - 1; i++) {
        memcpy(src->app_ids[i], src->app_ids[i + 1], sizeof(id));
        src->app_col[i] = src->app_col[i + 1];
        src->app_row[i] = src->app_row[i + 1];
        src->app_col_l[i] = src->app_col_l[i + 1];
        src->app_row_l[i] = src->app_row_l[i + 1];
    }
    src->app_count--;
    return true;
}

bool thyme_layout_remove_app(thyme_layout_t *layout, int screen, int index)
{
    if (!layout || screen < 0 || screen >= layout->screen_count) return false;
    thyme_layout_screen_t *s = &layout->screens[screen];
    if (index < 0 || index >= s->app_count) return false;
    for (int i = index; i < s->app_count - 1; i++) {
        memcpy(s->app_ids[i], s->app_ids[i + 1], sizeof(s->app_ids[i]));
        s->app_col[i] = s->app_col[i + 1];
        s->app_row[i] = s->app_row[i + 1];
        s->app_col_l[i] = s->app_col_l[i + 1];
        s->app_row_l[i] = s->app_row_l[i + 1];
    }
    s->app_count--;
    s->app_ids[s->app_count][0] = '\0';
    s->app_col[s->app_count] = -1;
    s->app_row[s->app_count] = -1;
    s->app_col_l[s->app_count] = -1;
    s->app_row_l[s->app_count] = -1;
    return true;
}

bool thyme_layout_move_widget_to_slot(thyme_layout_t *layout, int screen, int index,
                                      int col, int row)
{
    if (!layout || screen < 0 || screen >= layout->screen_count) return false;
    thyme_layout_screen_t *s = &layout->screens[screen];
    if (index < 0 || index >= s->widget_count) return false;
    int cols = layout->grid_cols > 0 ? layout->grid_cols : 4;
    if (col < 0 || col >= cols || row < 0 || row > 63) return false;
    int oc = thyme_layout_widget_col(layout, s, index);
    int orow = thyme_layout_widget_row(layout, s, index);
    if (oc == col && orow == row) return false;
    for (int i = 0; i < s->widget_count; i++) {
        if (i != index && thyme_layout_widget_col(layout, s, i) == col &&
            thyme_layout_widget_row(layout, s, i) == row) {
            thyme_layout_set_widget_pos(layout, s, i, oc, orow);
            break;
        }
    }
    thyme_layout_set_widget_pos(layout, s, index, col, row);
    return true;
}

bool thyme_layout_move_app_to_slot(thyme_layout_t *layout, int screen, int index, int col, int row)
{
    if (!layout || screen < 0 || screen >= layout->screen_count) return false;
    thyme_layout_screen_t *s = &layout->screens[screen];
    if (index < 0 || index >= s->app_count) return false;
    int cols = layout->grid_cols > 0 ? layout->grid_cols : 4;
    if (col < 0 || col >= cols || row < 0 || row > 63) return false;
    int oc = thyme_layout_app_col(layout, s, index);
    int orow = thyme_layout_app_row(layout, s, index);
    if (oc == col && orow == row) return false;
    int other = -1;
    for (int i = 0; i < s->app_count; i++) {
        if (i != index && thyme_layout_app_col(layout, s, i) == col &&
            thyme_layout_app_row(layout, s, i) == row) {
            other = i;
            break;
        }
    }
    thyme_layout_set_app_pos(layout, s, index, col, row);
    if (other >= 0) thyme_layout_set_app_pos(layout, s, other, oc, orow);
    return true;
}
