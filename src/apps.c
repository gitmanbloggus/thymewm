#include "apps.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define JSMN_STATIC
#include "jsmn.h"

#define THYME_APPS_JSON_TOKENS 1024
#define THYME_APPS_JSON_FILE_MAX (128 * 1024)
#define THYME_DESKTOP_DIRS_MAX 8

typedef struct {
    char *text;
    jsmntok_t *tok;
    int count;
} jdoc_t;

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

static void copy_str(char *dst, size_t cap, const char *src)
{
    if (cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = 0;
    while (n + 1 < cap && src[n] != '\0') n++;
    memmove(dst, src, n);
    dst[n] = '\0';
}

static int find_app(const thyme_apps_t *apps, const char *id)
{
    for (int i = 0; i < apps->count; i++) {
        if (strcmp(apps->apps[i].id, id) == 0) return i;
    }
    return -1;
}

/* ------------------------------------------------------------------------- */
/* apps.json                                                                 */
/* ------------------------------------------------------------------------- */

static int tok_skip(const jdoc_t *d, int idx)
{
    if (idx < 0 || idx >= d->count) return d->count;
    const jsmntok_t *t = &d->tok[idx];
    int next = idx + 1;
    if (t->type == JSMN_OBJECT) {
        for (int i = 0; i < t->size; i++) {
            next = tok_skip(d, next);
            next = tok_skip(d, next);
        }
    } else if (t->type == JSMN_ARRAY) {
        for (int i = 0; i < t->size; i++) next = tok_skip(d, next);
    }
    return next;
}

static bool tok_eq(const jdoc_t *d, int idx, const char *s)
{
    if (idx < 0 || idx >= d->count) return false;
    const jsmntok_t *t = &d->tok[idx];
    if (t->type != JSMN_STRING) return false;
    size_t len = (size_t)(t->end - t->start);
    return len == strlen(s) && memcmp(d->text + t->start, s, len) == 0;
}

static int obj_get(const jdoc_t *d, int obj, const char *key)
{
    if (obj < 0 || obj >= d->count || d->tok[obj].type != JSMN_OBJECT) return -1;
    int idx = obj + 1;
    for (int i = 0; i < d->tok[obj].size; i++) {
        int k = idx;
        int v = tok_skip(d, k);
        if (tok_eq(d, k, key)) return v;
        idx = tok_skip(d, v);
    }
    return -1;
}

static bool tok_to_str(const jdoc_t *d, int idx, char *dst, size_t cap)
{
    if (idx < 0 || idx >= d->count || d->tok[idx].type != JSMN_STRING) return false;
    size_t len = (size_t)(d->tok[idx].end - d->tok[idx].start);
    if (len >= cap) return false;
    memcpy(dst, d->text + d->tok[idx].start, len);
    dst[len] = '\0';
    return true;
}

static bool get_str(const jdoc_t *d, int obj, const char *key, const char *label,
                    char *dst, size_t cap, char *err, size_t err_n)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    if (!tok_to_str(d, idx, dst, cap)) {
        return fail(err, err_n, "apps.json: %s must be a string (max %zu chars)", label, cap - 1);
    }
    return true;
}

static bool get_bool(const jdoc_t *d, int obj, const char *key, const char *label,
                     bool *dst, char *err, size_t err_n)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    const jsmntok_t *t = &d->tok[idx];
    size_t len = (size_t)(t->end - t->start);
    const char *p = d->text + t->start;
    if (t->type == JSMN_PRIMITIVE && len == 4 && memcmp(p, "true", 4) == 0) {
        *dst = true;
        return true;
    }
    if (t->type == JSMN_PRIMITIVE && len == 5 && memcmp(p, "false", 5) == 0) {
        *dst = false;
        return true;
    }
    return fail(err, err_n, "apps.json: %s must be true or false", label);
}

bool thyme_app_is_internal(const char *id)
{
    if (!id) return false;
    return strcmp(id, "about") == 0 || strcmp(id, "themes") == 0 ||
           strcmp(id, "settings") == 0 || strcmp(id, "terminal") == 0;
}

static void glyph_from_name(thyme_app_t *app)
{
    for (const char *p = app->name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (isalpha(c) || isdigit(c)) {
            app->glyph[0] = (char)toupper(c);
            app->glyph[1] = '\0';
            return;
        }
    }
    app->glyph[0] = '?';
    app->glyph[1] = '\0';
}

/* allow_override: an entry without "exec" is a placement override for a
 * .desktop app; unspecified fields are left unset instead of taking defaults. */
static bool parse_app(const jdoc_t *d, int obj, thyme_app_t *app, bool allow_override,
                      char *err, size_t err_n)
{
    memset(app, 0, sizeof(*app));

    if (!get_str(d, obj, "id", "apps[].id", app->id, sizeof(app->id), err, err_n)) return false;
    if (app->id[0] == '\0') return fail(err, err_n, "apps.json: every app needs a non-empty id");

    app->has_name = obj_get(d, obj, "name") >= 0;
    if (!get_str(d, obj, "name", "apps[].name", app->name, sizeof(app->name), err, err_n)) return false;
    if (app->name[0] == '\0') app->has_name = false;

    app->has_glyph = obj_get(d, obj, "glyph") >= 0;
    if (!get_str(d, obj, "glyph", "apps[].glyph", app->glyph, sizeof(app->glyph), err, err_n)) return false;
    if (app->glyph[0] == '\0') app->has_glyph = false;

    app->has_icon = obj_get(d, obj, "icon") >= 0;
    if (!get_str(d, obj, "icon", "apps[].icon", app->icon, sizeof(app->icon), err, err_n)) return false;

    int idx = obj_get(d, obj, "color");
    if (idx >= 0) {
        char buf[16];
        if (!tok_to_str(d, idx, buf, sizeof(buf)) || !thyme_color_parse(buf, &app->color)) {
            return fail(err, err_n, "apps.json: apps[].color must be a colour like \"#rrggbb\" (id '%s')", app->id);
        }
        app->has_color = true;
    }

    app->has_dock = obj_get(d, obj, "dock") >= 0;
    if (!get_bool(d, obj, "dock", "apps[].dock", &app->dock, err, err_n)) return false;
    app->has_home = obj_get(d, obj, "home") >= 0;
    if (!get_bool(d, obj, "home", "apps[].home", &app->home, err, err_n)) return false;
    app->has_fullscreen = obj_get(d, obj, "fullscreen") >= 0;
    if (!get_bool(d, obj, "fullscreen", "apps[].fullscreen", &app->fullscreen, err, err_n)) return false;

    idx = obj_get(d, obj, "exec");
    if (idx < 0 && (allow_override || thyme_app_is_internal(app->id))) {
        app->has_exec = false;
        if (!allow_override || thyme_app_is_internal(app->id)) {
            if (!app->has_name) copy_str(app->name, sizeof(app->name), app->id);
            if (!app->has_glyph) glyph_from_name(app);
            if (!app->has_home) app->home = true;
            if (!app->has_dock) app->dock = false;
        }
        return true;
    }
    if (idx < 0 || d->tok[idx].type != JSMN_ARRAY || d->tok[idx].size < 1) {
        return fail(err, err_n, "apps.json: app '%s' needs an exec array with at least one argument "
                    "(or omit exec to place a matching .desktop app)", app->id);
    }
    if (d->tok[idx].size >= THYME_APP_EXEC_MAX) {
        return fail(err, err_n, "apps.json: app '%s' has too many exec arguments (max %d)",
                    app->id, THYME_APP_EXEC_MAX - 1);
    }
    int arg = idx + 1;
    for (int i = 0; i < d->tok[idx].size; i++) {
        if (!tok_to_str(d, arg, app->exec[i], sizeof(app->exec[i]))) {
            return fail(err, err_n, "apps.json: app '%s' exec[%d] must be a string (max %d chars)",
                        app->id, i, THYME_APP_ARG_MAX - 1);
        }
        app->argc++;
        arg = tok_skip(d, arg);
    }
    app->exec[app->argc][0] = '\0';
    app->has_exec = true;

    if (!allow_override) {
        if (!app->has_name) copy_str(app->name, sizeof(app->name), app->id);
        if (!app->has_glyph) glyph_from_name(app);
        if (!app->has_home) app->home = true;
        if (!app->has_dock) app->dock = false;
    }
    return true;
}

static bool apply_apps_json(const jdoc_t *d, thyme_apps_t *out, bool allow_override,
                            char *err, size_t err_n)
{
    if (d->count < 1 || d->tok[0].type != JSMN_OBJECT) {
        return fail(err, err_n, "apps.json: top-level value must be an object");
    }
    int idx = obj_get(d, 0, "apps");
    if (idx < 0 || d->tok[idx].type != JSMN_ARRAY) {
        return fail(err, err_n, "apps.json: missing \"apps\" array");
    }
    if (d->tok[idx].size > THYME_APP_MAX) {
        return fail(err, err_n, "apps.json: too many apps (%d, max %d)", d->tok[idx].size, THYME_APP_MAX);
    }

    int child = idx + 1;
    for (int i = 0; i < d->tok[idx].size; i++) {
        if (d->tok[child].type != JSMN_OBJECT) {
            return fail(err, err_n, "apps.json: apps[%d] must be an object", i);
        }
        if (!parse_app(d, child, &out->apps[out->count], allow_override, err, err_n)) return false;
        out->count++;
        child = tok_skip(d, child);
    }
    return true;
}

static bool load_config_file(const char *path, bool allow_override, thyme_apps_t *out,
                             char *err, size_t err_size)
{
    memset(out, 0, sizeof(*out));
    if (err && err_size > 0) err[0] = '\0';
    if (!path || path[0] == '\0') return fail(err, err_size, "no apps file given");

    FILE *f = fopen(path, "rb");
    if (!f) return fail(err, err_size, "cannot open %s: %s", path, strerror(errno));

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return fail(err, err_size, "cannot seek %s", path);
    }
    long size = ftell(f);
    if (size < 0 || size > THYME_APPS_JSON_FILE_MAX) {
        fclose(f);
        return fail(err, err_size, "%s is too large (limit %d bytes)", path, THYME_APPS_JSON_FILE_MAX);
    }
    rewind(f);
    char *json = malloc((size_t)size + 1);
    if (!json) {
        fclose(f);
        return fail(err, err_size, "out of memory reading %s", path);
    }
    size_t got = fread(json, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(json);
        return fail(err, err_size, "short read from %s", path);
    }
    json[size] = '\0';

    jsmntok_t *tokens = malloc(sizeof(*tokens) * THYME_APPS_JSON_TOKENS);
    if (!tokens) {
        free(json);
        return fail(err, err_size, "out of memory parsing %s", path);
    }
    jsmn_parser parser;
    jsmn_init(&parser);
    int count = jsmn_parse(&parser, json, (size_t)size, tokens, THYME_APPS_JSON_TOKENS);
    if (count < 0) {
        const char *why = count == JSMN_ERROR_NOMEM ? "too many JSON tokens" :
                          count == JSMN_ERROR_PART ? "unexpected end of JSON" :
                          count == JSMN_ERROR_INVAL ? "invalid JSON" : "invalid JSON string";
        free(tokens);
        free(json);
        return fail(err, err_size, "%s: %s", path, why);
    }

    jdoc_t doc = {.text = json, .tok = tokens, .count = count};
    bool ok = apply_apps_json(&doc, out, allow_override, err, err_size);
    free(tokens);
    free(json);
    if (!ok) memset(out, 0, sizeof(*out));
    return ok;
}

bool thyme_apps_load(const char *path, thyme_apps_t *out, char *err, size_t err_size)
{
    if (!out) return false;
    return load_config_file(path, false, out, err, err_size);
}

/* ------------------------------------------------------------------------- */
/* XDG .desktop applications                                                 */
/* ------------------------------------------------------------------------- */

static char *trim(char *s)
{
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static void append_arg(thyme_app_t *app, const char *arg)
{
    if (arg[0] == '\0' || app->argc >= THYME_APP_EXEC_MAX - 1) return;
    copy_str(app->exec[app->argc], sizeof(app->exec[0]), arg);
    app->argc++;
    app->exec[app->argc][0] = '\0';
}

/* Strip Desktop Entry field codes (%f, %U, %i, ...; %% becomes %). */
static void append_exec_token(thyme_app_t *app, const char *raw)
{
    char out[THYME_APP_ARG_MAX];
    size_t o = 0;
    for (size_t i = 0; raw[i] && o + 1 < sizeof(out); i++) {
        if (raw[i] == '%' && raw[i + 1] != '\0') {
            char c = raw[i + 1];
            if (c == '%') {
                out[o++] = '%';
                i++;
            } else if (strchr("fFuUiIcdDnNvkKm", c)) {
                i++;
            } else {
                out[o++] = '%';
            }
        } else {
            out[o++] = raw[i];
        }
    }
    out[o] = '\0';
    if (o > 0) append_arg(app, out);
}

static void parse_exec_line(const char *line, bool terminal, thyme_app_t *app)
{
    memset(app->exec, 0, sizeof(app->exec));
    app->argc = 0;
    if (terminal) {
        append_arg(app, "xterm");
        append_arg(app, "-e");
    }

    char tok[THYME_APP_ARG_MAX];
    size_t ti = 0;
    bool in_quote = false;
    bool has_token = false;
    for (const char *p = line;; p++) {
        char ch = *p;
        if (in_quote) {
            if (ch == '\0') break;
            if (ch == '"') {
                in_quote = false;
                continue;
            }
            if (ch == '\\' && p[1]) ch = *++p;
            if (ti + 1 < sizeof(tok)) tok[ti++] = ch;
            has_token = true;
            continue;
        }
        if (ch == '"') {
            in_quote = true;
            has_token = true;
            continue;
        }
        if (ch == '\\' && p[1]) {
            ch = *++p;
            if (ti + 1 < sizeof(tok)) tok[ti++] = ch;
            has_token = true;
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\0') {
            if (has_token) {
                tok[ti] = '\0';
                append_exec_token(app, tok);
                ti = 0;
                has_token = false;
            }
            if (ch == '\0') break;
            continue;
        }
        if (ti + 1 < sizeof(tok)) tok[ti++] = ch;
        has_token = true;
    }
    app->exec[app->argc][0] = '\0';
}

/* Parse one .desktop file into an app. Returns false for hidden/non-app/malformed
 * entries (normal and silently skipped during directory scans). */
static bool file_exists(const char *path)
{
    struct stat st;
    return path && path[0] && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool try_icon_candidate(const char *base, const char *fmt, const char *icon,
                               char *out, size_t cap)
{
    char path[PATH_MAX];
    int n = snprintf(path, sizeof(path), fmt, base, icon);
    if (n < 0 || (size_t)n >= sizeof(path)) return false;
    if (!file_exists(path)) return false;
    copy_str(out, cap, path);
    return true;
}

/* Look through the common icon-theme layouts for <icon>.png/.xpm:
 *   hicolor-style  <theme>/<size>x<size>/<category>/<icon>
 *   breeze-style   <theme>/apps/<size>/<icon>
 *   oxygen-style   <theme>/base/<size>x<size>/apps/<icon>
 * Only raster formats are considered (there is no SVG decoder). */
static bool try_theme_layouts(const char *icons_dir, const char *icon, char *out, size_t cap)
{
    static const char *const sizes[] = {
        "48x48", "64x64", "32x32", "128x128", "256x256", "96x96", "72x72",
        "22x22", "24x24", "16x16",
    };
    static const char *const sizes1[] = { "48", "64", "32", "128", "256", "96", "72", "22", "24", "16" };
    static const char *const cats[] = {
        "apps", "places", "devices", "categories", "mimetypes", "status", "actions",
    };
    DIR *d = opendir(icons_dir);
    if (!d) return false;
    struct dirent *de;
    bool found = false;
    while (!found && (de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char base[PATH_MAX];
        int n = snprintf(base, sizeof(base), "%s/%s", icons_dir, de->d_name);
        if (n < 0 || (size_t)n >= sizeof(base)) continue;
        struct stat st;
        if (stat(base, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]) && !found; s++) {
            for (size_t c = 0; c < sizeof(cats) / sizeof(cats[0]) && !found; c++) {
                char fmt[PATH_MAX / 2];
                snprintf(fmt, sizeof(fmt), "%%s/%s/%s/%%s.png", sizes[s], cats[c]);
                found = try_icon_candidate(base, fmt, icon, out, cap);
                if (!found) {
                    snprintf(fmt, sizeof(fmt), "%%s/%s/%s/%%s.xpm", sizes[s], cats[c]);
                    found = try_icon_candidate(base, fmt, icon, out, cap);
                }
            }
            if (!found) {
                char fmt[PATH_MAX / 2];
                snprintf(fmt, sizeof(fmt), "%%s/base/%s/apps/%%s.png", sizes[s]);
                found = try_icon_candidate(base, fmt, icon, out, cap);
            }
        }
        for (size_t s = 0; s < sizeof(sizes1) / sizeof(sizes1[0]) && !found; s++) {
            char fmt[PATH_MAX / 2];
            snprintf(fmt, sizeof(fmt), "%%s/apps/%s/%%s.png", sizes1[s]);
            found = try_icon_candidate(base, fmt, icon, out, cap);
            if (!found) {
                snprintf(fmt, sizeof(fmt), "%%s/apps/%s/%%s.xpm", sizes1[s]);
                found = try_icon_candidate(base, fmt, icon, out, cap);
            }
        }
    }
    closedir(d);
    return found;
}

/* Resolve a freedesktop Icon= value to a PNG or XPM file we can decode.
 * Theme icon-pack keys still take precedence when no file exists. */
static bool resolve_desktop_icon(const char *icon, char *out, size_t cap)
{
    if (!icon || !icon[0] || !out || cap == 0) return false;
    out[0] = '\0';
    if (icon[0] == '/') {
        if (file_exists(icon)) {
            copy_str(out, cap, icon);
            return true;
        }
        return false;
    }
    const char *xdg_data_home = getenv("XDG_DATA_HOME");
    const char *xdg_data_dirs = getenv("XDG_DATA_DIRS");
    const char *home = getenv("HOME");
    char dirs[10][PATH_MAX];
    int dc = 0;
    if (xdg_data_home && xdg_data_home[0]) {
        snprintf(dirs[dc], sizeof(dirs[dc]), "%s/icons", xdg_data_home);
        dc++;
    } else if (home && home[0]) {
        snprintf(dirs[dc], sizeof(dirs[dc]), "%s/.local/share/icons", home);
        dc++;
    }
    if (home && home[0] && dc < 10) {
        snprintf(dirs[dc], sizeof(dirs[dc]), "%s/.icons", home);
        dc++;
    }
    char data_copy[1024];
    snprintf(data_copy, sizeof(data_copy), "%s", xdg_data_dirs && xdg_data_dirs[0]
             ? xdg_data_dirs : "/usr/local/share:/usr/share");
    char *save = NULL;
    for (char *p = strtok_r(data_copy, ":", &save); p && dc < 10; p = strtok_r(NULL, ":", &save)) {
        snprintf(dirs[dc], sizeof(dirs[dc]), "%s/icons", p);
        dc++;
    }
    for (int i = 0; i < dc; i++) {
        static const char *const hicolor_fmts[] = {
            "%s/hicolor/48x48/apps/%s.png",
            "%s/hicolor/64x64/apps/%s.png",
            "%s/hicolor/32x32/apps/%s.png",
            "%s/hicolor/128x128/apps/%s.png",
        };
        for (size_t k = 0; k < sizeof(hicolor_fmts) / sizeof(hicolor_fmts[0]); k++) {
            if (try_icon_candidate(dirs[i], hicolor_fmts[k], icon, out, cap)) return true;
        }
        static const char *const base_fmts[] = {
            "%s/%s.png",
            "%s/%s_48x48.xpm",
            "%s/%s_32x32.xpm",
            "%s/%s.xpm",
        };
        for (size_t k = 0; k < sizeof(base_fmts) / sizeof(base_fmts[0]); k++) {
            if (try_icon_candidate(dirs[i], base_fmts[k], icon, out, cap)) return true;
        }
    }
    if (dc < 10) {
        snprintf(dirs[dc], sizeof(dirs[dc]), "/usr/share/pixmaps");
        dc++;
    }
    for (int i = 0; i < dc; i++) {
        static const char *const pix_fmts[] = {
            "%s/%s.png",
            "%s/%s_48x48.xpm",
            "%s/%s_32x32.xpm",
            "%s/%s.xpm",
        };
        for (size_t k = 0; k < sizeof(pix_fmts) / sizeof(pix_fmts[0]); k++) {
            if (try_icon_candidate(dirs[i], pix_fmts[k], icon, out, cap)) return true;
        }
    }
    /* Last resort: look through the other installed icon themes. */
    for (int i = 0; i < dc; i++) {
        if (try_theme_layouts(dirs[i], icon, out, cap)) return true;
    }
    return false;
}

static bool load_desktop_file(const char *path, const char *id, thyme_app_t *app)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;

    char type[32] = "";
    char name[THYME_APP_NAME_MAX] = "";
    char exec_line[512] = "";
    char icon[64] = "";
    char terminal_s[8] = "false";
    char nodisplay_s[8] = "false";
    char hidden_s[8] = "false";
    char fullscreen_s[8] = "false";
    bool has_fullscreen_key = false;

    char line[1024];
    bool in_entry = false;
    while (fgets(line, sizeof(line), f)) {
        char *s = trim(line);
        if (s[0] == '\0' || s[0] == '#') continue;
        if (s[0] == '[') {
            in_entry = strcmp(s, "[Desktop Entry]") == 0;
            continue;
        }
        if (!in_entry) continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim(s);
        char *val = trim(eq + 1);
        if (strcmp(key, "Type") == 0) copy_str(type, sizeof(type), val);
        else if (strcmp(key, "Name") == 0) copy_str(name, sizeof(name), val);
        else if (strcmp(key, "Exec") == 0) copy_str(exec_line, sizeof(exec_line), val);
        else if (strcmp(key, "Icon") == 0) copy_str(icon, sizeof(icon), val);
        else if (strcmp(key, "Terminal") == 0) copy_str(terminal_s, sizeof(terminal_s), val);
        else if (strcmp(key, "NoDisplay") == 0) copy_str(nodisplay_s, sizeof(nodisplay_s), val);
        else if (strcmp(key, "Hidden") == 0) copy_str(hidden_s, sizeof(hidden_s), val);
        else if (strcmp(key, "X-ThymeWM-Fullscreen") == 0) {
            copy_str(fullscreen_s, sizeof(fullscreen_s), val);
            has_fullscreen_key = true;
        }
    }
    fclose(f);

    if (strcmp(type, "Application") != 0) return false;
    if (strcasecmp(nodisplay_s, "true") == 0 || strcasecmp(hidden_s, "true") == 0) return false;
    if (name[0] == '\0' || exec_line[0] == '\0') return false;

    memset(app, 0, sizeof(*app));
    copy_str(app->id, sizeof(app->id), id);
    copy_str(app->name, sizeof(app->name), name);
    glyph_from_name(app);
    app->has_name = true;
    app->has_glyph = true;
    if (icon[0] != '\0' && strlen(icon) < sizeof(app->icon)) {
        copy_str(app->icon, sizeof(app->icon), icon);
        app->has_icon = true;
        resolve_desktop_icon(icon, app->icon_path, sizeof(app->icon_path));
    }

    bool terminal = strcasecmp(terminal_s, "true") == 0;
    parse_exec_line(exec_line, terminal, app);
    if (app->argc < 1) return false;
    app->has_exec = true;
    app->dock = false;
    app->home = false;
    copy_str(app->desktop_path, sizeof(app->desktop_path), path);
    app->has_desktop = true;
    app->has_fullscreen = has_fullscreen_key;
    app->fullscreen = has_fullscreen_key && strcasecmp(fullscreen_s, "true") == 0;
    return true;
}

static void add_unique_dir(char dirs[][PATH_MAX], int *count, int max, const char *dir)
{
    if (!dir || dir[0] == '\0' || *count >= max) return;
    char resolved[PATH_MAX];
    const char *use = dir;
    if (realpath(dir, resolved)) use = resolved;
    for (int i = 0; i < *count; i++) {
        if (strcmp(dirs[i], use) == 0) return;
    }
    copy_str(dirs[*count], PATH_MAX, use);
    (*count)++;
}

static int desktop_dirs(char dirs[][PATH_MAX], int max)
{
    int n = 0;
    const char *override = getenv("THYMEWM_DESKTOP_DIRS");
    if (override) {
        char buf[PATH_MAX * 2];
        copy_str(buf, sizeof(buf), override);
        char *save = NULL;
        for (char *p = strtok_r(buf, ":", &save); p; p = strtok_r(NULL, ":", &save)) {
            add_unique_dir(dirs, &n, max, p);
        }
        return n;
    }

    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    char path[PATH_MAX];
    if (xdg && xdg[0]) {
        snprintf(path, sizeof(path), "%s/applications", xdg);
        add_unique_dir(dirs, &n, max, path);
    } else if (home && home[0]) {
        snprintf(path, sizeof(path), "%s/.local/share/applications", home);
        add_unique_dir(dirs, &n, max, path);
    }

    const char *data_dirs = getenv("XDG_DATA_DIRS");
    if (!data_dirs || !data_dirs[0]) data_dirs = "/usr/local/share:/usr/share";
    char buf[PATH_MAX * 2];
    copy_str(buf, sizeof(buf), data_dirs);
    char *save = NULL;
    for (char *p = strtok_r(buf, ":", &save); p; p = strtok_r(NULL, ":", &save)) {
        snprintf(path, sizeof(path), "%s/applications", p);
        add_unique_dir(dirs, &n, max, path);
    }
    add_unique_dir(dirs, &n, max, "/usr/local/share/applications");
    add_unique_dir(dirs, &n, max, "/usr/share/applications");
    return n;
}

static void scan_desktop_dir(thyme_apps_t *apps, const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        const char *name = entry->d_name;
        size_t len = strlen(name);
        if (len <= 8 || strcmp(name + len - 8, ".desktop") != 0) continue;
        if (len - 8 >= THYME_APP_ID_MAX) continue;
        char id[THYME_APP_ID_MAX];
        memcpy(id, name, len - 8);
        id[len - 8] = '\0';
        if (find_app(apps, id) >= 0) continue; /* higher-priority file/app wins */

        char path[PATH_MAX];
        if (snprintf(path, sizeof(path), "%s/%s", dir, name) >= (int)sizeof(path)) continue;
        thyme_app_t app;
        if (!load_desktop_file(path, id, &app)) continue;
        if (apps->count >= THYME_APP_MAX) break;
        apps->apps[apps->count++] = app;
    }
    closedir(d);
}

static int app_name_cmp(const void *pa, const void *pb)
{
    const thyme_app_t *a = pa;
    const thyme_app_t *b = pb;
    int c = strcasecmp(a->name, b->name);
    return c != 0 ? c : strcasecmp(a->id, b->id);
}

static void apply_override(thyme_app_t *dst, const thyme_app_t *ov)
{
    if (ov->has_name) {
        copy_str(dst->name, sizeof(dst->name), ov->name);
        dst->has_name = true;
        if (!ov->has_glyph) glyph_from_name(dst);
    }
    if (ov->has_glyph) {
        copy_str(dst->glyph, sizeof(dst->glyph), ov->glyph);
        dst->has_glyph = true;
    }
    if (ov->has_icon) {
        copy_str(dst->icon, sizeof(dst->icon), ov->icon);
        dst->has_icon = ov->icon[0] != '\0';
        dst->icon_path[0] = '\0';
        if (dst->has_icon) resolve_desktop_icon(dst->icon, dst->icon_path, sizeof(dst->icon_path));
    }
    if (ov->has_color) {
        dst->color = ov->color;
        dst->has_color = true;
    }
    if (ov->has_dock) dst->dock = ov->dock;
    if (ov->has_home) dst->home = ov->home;
}

bool thyme_apps_load_full(const char *path, thyme_apps_t *out, char *err, size_t err_size)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (err && err_size > 0) err[0] = '\0';

    thyme_apps_t cfg;
    if (!load_config_file(path, true, &cfg, err, err_size)) return false;

    thyme_apps_t desk;
    memset(&desk, 0, sizeof(desk));
    char dirs[THYME_DESKTOP_DIRS_MAX][PATH_MAX];
    int ndirs = desktop_dirs(dirs, THYME_DESKTOP_DIRS_MAX);
    for (int i = 0; i < ndirs; i++) scan_desktop_dir(&desk, dirs[i]);
    if (desk.count > 1) qsort(desk.apps, (size_t)desk.count, sizeof(desk.apps[0]), app_name_cmp);

    /* 1. Full config entries (with exec, or internal shell apps) come first. */
    for (int i = 0; i < cfg.count; i++) {
        if (!cfg.apps[i].has_exec && !thyme_app_is_internal(cfg.apps[i].id)) continue;
        if (out->count >= THYME_APP_MAX) {
            return fail(err, err_size, "apps.json: too many apps after merging .desktop entries (max %d)", THYME_APP_MAX);
        }
        thyme_app_t merged = cfg.apps[i];
        int di = find_app(&desk, merged.id);
        if (di >= 0) {
            copy_str(merged.desktop_path, sizeof(merged.desktop_path), desk.apps[di].desktop_path);
            merged.has_desktop = desk.apps[di].has_desktop;
            if (!merged.has_fullscreen) {
                merged.fullscreen = desk.apps[di].fullscreen;
                merged.has_fullscreen = desk.apps[di].has_fullscreen;
            }
        }
        out->apps[out->count++] = merged;
    }

    /* 2. Desktop applications, with optional placement/name/icon overrides. */
    for (int i = 0; i < desk.count; i++) {
        thyme_app_t app = desk.apps[i];
        for (int j = 0; j < cfg.count; j++) {
            if (!cfg.apps[j].has_exec && strcmp(cfg.apps[j].id, app.id) == 0) {
                apply_override(&app, &cfg.apps[j]);
            }
        }
        if (find_app(out, app.id) >= 0) continue; /* explicit full entry wins */
        if (out->count >= THYME_APP_MAX) break;   /* catalogue is full; ignore extras */
        out->apps[out->count++] = app;
    }

    /* 3. Every exec-less config entry must be internal or match a .desktop app. */
    for (int j = 0; j < cfg.count; j++) {
        if (cfg.apps[j].has_exec || thyme_app_is_internal(cfg.apps[j].id)) continue;
        if (find_app(&desk, cfg.apps[j].id) < 0) {
            memset(out, 0, sizeof(*out));
            return fail(err, err_size, "apps.json: '%s' has no exec and no matching .desktop application", cfg.apps[j].id);
        }
    }
    return true;
}


/* ------------------------------------------------------------------------- */
/* Per-app window modes + generated .desktop files                           */
/* ------------------------------------------------------------------------- */

static const char *apps_config_path(const char *leaf)
{
    static char path[PATH_MAX];
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) snprintf(path, sizeof(path), "%s/thymewm/%s", xdg, leaf);
    else if (home && home[0]) snprintf(path, sizeof(path), "%s/.config/thymewm/%s", home, leaf);
    else snprintf(path, sizeof(path), "thymewm-%s", leaf);
    return path;
}

static bool ensure_parent_dir(const char *path, char *err, size_t err_n)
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
            return fail(err, err_n, "cannot create %s: %s", dir, strerror(errno));
        }
        *p = '/';
        p++;
    }
    if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
        return fail(err, err_n, "cannot create %s: %s", dir, strerror(errno));
    }
    return true;
}

void thyme_apps_load_modes(thyme_apps_t *apps)
{
    if (!apps) return;
    const char *path = apps_config_path("apps.conf");
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\0') continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        char *id = p;
        size_t il = strlen(id);
        while (il > 0 && (id[il - 1] == ' ' || id[il - 1] == '\t' || id[il - 1] == '\r')) id[--il] = '\0';
        char *mode = eq + 1;
        while (*mode == ' ' || *mode == '\t') mode++;
        size_t ml = strlen(mode);
        while (ml > 0 && (mode[ml - 1] == '\n' || mode[ml - 1] == '\r' || mode[ml - 1] == ' ' ||
                          mode[ml - 1] == '\t')) mode[--ml] = '\0';
        int idx = find_app(apps, id);
        if (idx < 0) continue;
        char *save = NULL;
        for (char *tok = strtok_r(mode, " \t", &save); tok; tok = strtok_r(NULL, " \t", &save)) {
            if (strcasecmp(tok, "fullscreen") == 0) {
                apps->apps[idx].has_fullscreen = true;
                apps->apps[idx].fullscreen = true;
            } else if (strcasecmp(tok, "statusbar") == 0 || strcasecmp(tok, "status_bar") == 0) {
                apps->apps[idx].has_fullscreen = true;
                apps->apps[idx].fullscreen = false;
            } else if (strcasecmp(tok, "dock") == 0) {
                apps->apps[idx].dock = true;
                apps->apps[idx].has_dock_override = true;
            } else if (strcasecmp(tok, "nodock") == 0 || strcasecmp(tok, "no_dock") == 0) {
                apps->apps[idx].dock = false;
                apps->apps[idx].has_dock_override = true;
            }
        }
    }
    fclose(f);
}

bool thyme_apps_save_modes(const thyme_apps_t *apps, char *err, size_t err_size)
{
    if (!apps) return false;
    const char *path = apps_config_path("apps.conf");
    if (!ensure_parent_dir(path, err, err_size)) return false;
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return fail(err, err_size, "cannot write %s: %s", tmp, strerror(errno));
    fputs("# ThymeWM per-app settings: fullscreen/statusbar and dock/nodock\n", f);
    for (int i = 0; i < apps->count; i++) {
        const thyme_app_t *a = &apps->apps[i];
        if (!a->has_fullscreen && !a->has_dock_override) continue;
        fprintf(f, "%s =", a->id);
        if (a->has_fullscreen) fprintf(f, " %s", a->fullscreen ? "fullscreen" : "statusbar");
        else fputs(" -", f);
        if (a->has_dock_override) fprintf(f, " %s", a->dock ? "dock" : "nodock");
        fputc('\n', f);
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

static const char *user_applications_dir(void)
{
    static char dir[PATH_MAX];
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) snprintf(dir, sizeof(dir), "%s/applications", xdg);
    else if (home && home[0]) snprintf(dir, sizeof(dir), "%s/.local/share/applications", home);
    else snprintf(dir, sizeof(dir), "/tmp/thymewm-applications");
    return dir;
}

static void write_exec_arg(FILE *f, const char *arg, bool *first)
{
    if (!*first) fputc(' ', f);
    *first = false;
    bool quote = arg[0] == '\0';
    for (const char *p = arg; *p; p++) {
        if (isspace((unsigned char)*p) || *p == '"' || *p == '\\' || *p == '$' || *p == '`' ||
            *p == '\'' || *p == '%') {
            quote = true;
            break;
        }
    }
    if (!quote) {
        fputs(arg, f);
        return;
    }
    fputc('"', f);
    for (const char *p = arg; *p; p++) {
        if (*p == '"' || *p == '\\' || *p == '$' || *p == '`') fputc('\\', f);
        if (*p == '%') fputc('%', f);
        fputc(*p, f);
    }
    fputc('"', f);
}

bool thyme_apps_create_desktop(thyme_app_t *app, char *out_path, size_t out_cap,
                               char *err, size_t err_size)
{
    if (!app || !app->id[0] || app->argc < 1) return fail(err, err_size, "app has no executable command");
    const char *dir = user_applications_dir();
    char tmp[PATH_MAX], final[PATH_MAX];
    if (snprintf(tmp, sizeof(tmp), "%s/.thymewm-%s.desktop.tmp", dir, app->id) >= (int)sizeof(tmp) ||
        snprintf(final, sizeof(final), "%s/%s.desktop", dir, app->id) >= (int)sizeof(final)) {
        return fail(err, err_size, "application path is too long");
    }
    if (!ensure_parent_dir(final, err, err_size)) return false;
    FILE *f = fopen(tmp, "w");
    if (!f) return fail(err, err_size, "cannot write %s: %s", tmp, strerror(errno));
    fprintf(f, "[Desktop Entry]\nType=Application\nName=%s\n", app->name[0] ? app->name : app->id);
    fputs("Exec=", f);
    bool first = true;
    for (int i = 0; i < app->argc; i++) write_exec_arg(f, app->exec[i], &first);
    fputc('\n', f);
    if (app->icon[0]) fprintf(f, "Icon=%s\n", app->icon);
    fputs("Terminal=false\n", f);
    fprintf(f, "X-ThymeWM-Fullscreen=%s\n", app->fullscreen ? "true" : "false");
    if (fclose(f) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot close %s: %s", tmp, strerror(errno));
    }
    chmod(tmp, 0644);
    if (rename(tmp, final) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot replace %s: %s", final, strerror(errno));
    }
    copy_str(app->desktop_path, sizeof(app->desktop_path), final);
    app->has_desktop = true;
    if (out_path && out_cap) copy_str(out_path, out_cap, final);
    return true;
}
