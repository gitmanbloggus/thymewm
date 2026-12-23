#include "widgets.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "jsmn.h"
#include "log.h"

typedef struct {
    const char *text;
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

static int tok_skip(const jdoc_t *d, int idx)
{
    if (idx < 0 || idx >= d->count) return d->count;
    jsmntok_t *t = &d->tok[idx];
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

static bool tok_to_int(const jdoc_t *d, int idx, int *out)
{
    if (idx < 0 || idx >= d->count || d->tok[idx].type != JSMN_PRIMITIVE) return false;
    size_t len = (size_t)(d->tok[idx].end - d->tok[idx].start);
    if (len == 0 || len >= 16) return false;
    char buf[16];
    memcpy(buf, d->text + d->tok[idx].start, len);
    buf[len] = '\0';
    char *end = NULL;
    errno = 0;
    long v = strtol(buf, &end, 10);
    if (errno != 0 || !end || *end != '\0' || v < INT_MIN || v > INT_MAX) return false;
    *out = (int)v;
    return true;
}

static bool tok_to_bool(const jdoc_t *d, int idx, bool *out)
{
    if (idx < 0 || idx >= d->count || d->tok[idx].type != JSMN_PRIMITIVE) return false;
    size_t len = (size_t)(d->tok[idx].end - d->tok[idx].start);
    const char *p = d->text + d->tok[idx].start;
    if (len == 4 && memcmp(p, "true", 4) == 0) { *out = true; return true; }
    if (len == 5 && memcmp(p, "false", 5) == 0) { *out = false; return true; }
    return false;
}

static bool get_str(const jdoc_t *d, int obj, const char *key, char *dst, size_t cap,
                    char *err, size_t err_n, const char *what)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    if (!tok_to_str(d, idx, dst, cap)) {
        return fail(err, err_n, "widget.json: %s must be a string (max %zu chars)", what, cap - 1);
    }
    return true;
}

static bool get_int(const jdoc_t *d, int obj, const char *key, int *dst,
                    char *err, size_t err_n, const char *what)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    if (!tok_to_int(d, idx, dst)) {
        return fail(err, err_n, "widget.json: %s must be an integer", what);
    }
    return true;
}

static bool get_bool(const jdoc_t *d, int obj, const char *key, bool *dst,
                     char *err, size_t err_n, const char *what)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    if (!tok_to_bool(d, idx, dst)) {
        return fail(err, err_n, "widget.json: %s must be true or false", what);
    }
    return true;
}

static bool get_color(const jdoc_t *d, int obj, const char *key, thyme_color_t *dst,
                      char *err, size_t err_n, const char *what)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    char buf[16];
    if (!tok_to_str(d, idx, buf, sizeof(buf)) || !thyme_color_parse(buf, dst)) {
        return fail(err, err_n, "widget.json: %s must be a colour like \"#rrggbb\"", what);
    }
    return true;
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static bool safe_rel_path(const char *path)
{
    if (!path || !path[0] || path[0] == '/') return false;
    const char *p = path;
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (len == 0) return false;
        if (len == 2 && p[0] == '.' && p[1] == '.') return false;
        if (!slash) break;
        p = slash + 1;
    }
    return true;
}

static bool valid_id(const char *id)
{
    if (!id || !id[0]) return false;
    size_t len = strlen(id);
    if (len >= THYME_WIDGET_ID_MAX) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)id[i];
        if (!(isalnum(c) || c == '.' || c == '-' || c == '_')) return false;
    }
    return true;
}

static bool parse_size(const char *s, int *w, int *h)
{
    char *end = NULL;
    long a = strtol(s, &end, 10);
    if (end == s) return false;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != ',' && *end != 'x' && *end != 'X') return false;
    end++;
    while (*end == ' ' || *end == '\t') end++;
    char *end2 = NULL;
    long b = strtol(end, &end2, 10);
    if (end2 == end) return false;
    while (*end2 == ' ' || *end2 == '\t') end2++;
    if (*end2 != '\0') return false;
    if (a < 1 || b < 1 || a > 16 || b > 16) return false;
    *w = (int)a;
    *h = (int)b;
    return true;
}

bool thyme_widget_is_builtin_id(const char *id)
{
    return id && (strcmp(id, "clock") == 0 || strcmp(id, "search") == 0);
}

static bool read_file(const char *path, char **out, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    long sz = ftell(f);
    if (sz < 0 || sz > 256 * 1024) { fclose(f); return false; }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return false; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); return false; }
    buf[got] = '\0';
    *out = buf;
    if (out_len) *out_len = got;
    return true;
}

static bool parse_element(const jdoc_t *d, int obj, thyme_widget_element_t *el,
                          int index, char *err, size_t err_n)
{
    memset(el, 0, sizeof(*el));
    char type[16] = "";
    int ti = obj_get(d, obj, "type");
    if (ti < 0 || !tok_to_str(d, ti, type, sizeof(type))) {
        return fail(err, err_n, "widget.json: elements[%d].type must be a string", index);
    }
    if (strcmp(type, "rect") == 0) el->type = THYME_WIDGET_EL_RECT;
    else if (strcmp(type, "text") == 0) el->type = THYME_WIDGET_EL_TEXT;
    else if (strcmp(type, "image") == 0) el->type = THYME_WIDGET_EL_IMAGE;
    else if (strcmp(type, "bar") == 0) el->type = THYME_WIDGET_EL_BAR;
    else return fail(err, err_n, "widget.json: elements[%d].type must be rect/text/image/bar", index);

    el->x_pct = 0;
    el->y_pct = 0;
    el->w_pct = 100;
    el->h_pct = 100;
    el->font_size = 14;
    el->align = 0;
    el->opacity = 100;
    el->color = (thyme_color_t){0xff, 0xff, 0xff};
    el->border_color = (thyme_color_t){0x33, 0xb5, 0xe5};
    el->track_color = (thyme_color_t){0x26, 0x37, 0x47};
    if (!get_int(d, obj, "x", &el->x_pct, err, err_n, "elements[].x") ||
        !get_int(d, obj, "y", &el->y_pct, err, err_n, "elements[].y") ||
        !get_int(d, obj, "w", &el->w_pct, err, err_n, "elements[].w") ||
        !get_int(d, obj, "h", &el->h_pct, err, err_n, "elements[].h") ||
        !get_int(d, obj, "font_size", &el->font_size, err, err_n, "elements[].font_size") ||
        !get_int(d, obj, "radius", &el->radius, err, err_n, "elements[].radius") ||
        !get_int(d, obj, "border_width", &el->border_width, err, err_n, "elements[].border_width") ||
        !get_int(d, obj, "opacity", &el->opacity, err, err_n, "elements[].opacity") ||
        !get_int(d, obj, "value", &el->value, err, err_n, "elements[].value") ||
        !get_color(d, obj, "color", &el->color, err, err_n, "elements[].color") ||
        !get_color(d, obj, "border_color", &el->border_color, err, err_n, "elements[].border_color") ||
        !get_color(d, obj, "track_color", &el->track_color, err, err_n, "elements[].track_color")) {
        return false;
    }
    el->x_pct = clamp_int(el->x_pct, 0, 100);
    el->y_pct = clamp_int(el->y_pct, 0, 100);
    el->w_pct = clamp_int(el->w_pct, 1, 100);
    el->h_pct = clamp_int(el->h_pct, 1, 100);
    el->font_size = clamp_int(el->font_size, 8, 40);
    el->radius = clamp_int(el->radius, 0, 64);
    el->border_width = clamp_int(el->border_width, 0, 16);
    el->opacity = clamp_int(el->opacity, 0, 100);
    el->value = clamp_int(el->value, 0, 100);

    if (el->type == THYME_WIDGET_EL_RECT) {
        el->color = (thyme_color_t){0x33, 0xb5, 0xe5};
        if (!get_color(d, obj, "color", &el->color, err, err_n, "elements[].color")) return false;
    } else if (el->type == THYME_WIDGET_EL_TEXT) {
        if (!get_str(d, obj, "text", el->text, sizeof(el->text), err, err_n, "elements[].text")) return false;
        char align[16] = "left";
        if (!get_str(d, obj, "align", align, sizeof(align), err, err_n, "elements[].align")) return false;
        if (strcmp(align, "center") == 0) el->align = 1;
        else if (strcmp(align, "right") == 0) el->align = 2;
        else if (strcmp(align, "left") != 0) {
            return fail(err, err_n, "widget.json: elements[].align must be left/center/right");
        }
        if (!get_bool(d, obj, "wrap", &el->wrap, err, err_n, "elements[].wrap")) return false;
    } else if (el->type == THYME_WIDGET_EL_IMAGE) {
        int si = obj_get(d, obj, "src");
        if (si < 0 || !tok_to_str(d, si, el->src, sizeof(el->src)) || !safe_rel_path(el->src)) {
            return fail(err, err_n, "widget.json: elements[%d].src must be a safe relative path", index);
        }
        if (!get_str(d, obj, "format", el->image_format, sizeof(el->image_format),
                     err, err_n, "elements[].format") ||
            !get_int(d, obj, "width", &el->img_w, err, err_n, "elements[].width") ||
            !get_int(d, obj, "height", &el->img_h, err, err_n, "elements[].height")) return false;
        if (el->image_format[0] == '\0') {
            size_t l = strlen(el->src);
            if (l >= 4 && strcmp(el->src + l - 4, ".png") == 0) snprintf(el->image_format, sizeof(el->image_format), "png");
            else if (l >= 9 && strcmp(el->src + l - 9, ".argb8888") == 0) snprintf(el->image_format, sizeof(el->image_format), "argb8888");
            else if (l >= 5 && strcmp(el->src + l - 5, ".argb") == 0) snprintf(el->image_format, sizeof(el->image_format), "argb8888");
            else if (l >= 7 && strcmp(el->src + l - 7, ".rgb565") == 0) snprintf(el->image_format, sizeof(el->image_format), "rgb565");
        }
        if (strcmp(el->image_format, "png") != 0 &&
            strcmp(el->image_format, "argb8888") != 0 &&
            strcmp(el->image_format, "rgb565") != 0) {
            return fail(err, err_n, "widget.json: elements[%d].format must be png/argb8888/rgb565", index);
        }
        if (strcmp(el->image_format, "png") != 0) {
            if (el->img_w <= 0 || el->img_h <= 0 || el->img_w > 2048 || el->img_h > 2048 ||
                (long)el->img_w * el->img_h > 1048576L) {
                return fail(err, err_n, "widget.json: raw image elements need valid width/height");
            }
        }
    } else if (el->type == THYME_WIDGET_EL_BAR) {
        char bind[24] = "";
        if (!get_str(d, obj, "binding", bind, sizeof(bind), err, err_n, "elements[].binding")) return false;
        if (strcmp(bind, "battery") == 0) el->binding = THYME_WIDGET_BIND_BATTERY;
        else if (strcmp(bind, "volume") == 0) el->binding = THYME_WIDGET_BIND_VOLUME;
        else if (bind[0] != '\0' && strcmp(bind, "static") != 0) {
            return fail(err, err_n, "widget.json: elements[].binding must be battery/volume/static");
        }
    }
    return true;
}

bool thyme_widget_load_package(const char *dir, thyme_widget_pkg_t *out,
                               char *err, size_t err_size)
{
    if (!dir || !out) return false;
    memset(out, 0, sizeof(*out));
    char manifest[THYME_WIDGET_PATH_MAX + 32];
    if (snprintf(manifest, sizeof(manifest), "%s/widget.json", dir) >= (int)sizeof(manifest)) {
        return fail(err, err_size, "widget path too long");
    }
    char *text = NULL;
    if (!read_file(manifest, &text, NULL)) {
        return fail(err, err_size, "cannot read %s", manifest);
    }
    jsmntok_t tokens[1024];
    jsmn_parser parser;
    jsmn_init(&parser);
    int n = jsmn_parse(&parser, text, strlen(text), tokens, 1024);
    if (n <= 0 || tokens[0].type != JSMN_OBJECT) {
        free(text);
        return fail(err, err_size, "widget.json: malformed JSON");
    }
    jdoc_t d = { text, tokens, n };
    int schema = 0;
    if (!get_int(&d, 0, "schema", &schema, err, err_size, "schema")) { free(text); return false; }
    if (schema != 1) { free(text); return fail(err, err_size, "widget.json: schema must be 1"); }
    if (!get_str(&d, 0, "id", out->id, sizeof(out->id), err, err_size, "id") ||
        !valid_id(out->id)) {
        free(text);
        return fail(err, err_size, "widget.json: id is required (letters, digits, . _ -, max %d)", THYME_WIDGET_ID_MAX - 1);
    }
    if (thyme_widget_is_builtin_id(out->id)) {
        free(text);
        return fail(err, err_size, "widget.json: id '%s' is reserved", out->id);
    }
    snprintf(out->name, sizeof(out->name), "%s", out->id);
    if (!get_str(&d, 0, "name", out->name, sizeof(out->name), err, err_size, "name")) { free(text); return false; }
    if (!get_str(&d, 0, "version", out->version, sizeof(out->version), err, err_size, "version") ||
        !get_str(&d, 0, "author", out->author, sizeof(out->author), err, err_size, "author") ||
        !get_str(&d, 0, "open_app", out->open_app, sizeof(out->open_app), err, err_size, "open_app")) {
        free(text);
        return false;
    }
    char size[32] = "";
    int si = obj_get(&d, 0, "size");
    if (si < 0 || !tok_to_str(&d, si, size, sizeof(size)) ||
        !parse_size(size, &out->w_cells, &out->h_cells)) {
        free(text);
        return fail(err, err_size, "widget.json: size must be \"x,y\" in launcher icon cells");
    }
    out->update_ms = 1000;
    if (!get_int(&d, 0, "update_ms", &out->update_ms, err, err_size, "update_ms")) { free(text); return false; }
    out->update_ms = clamp_int(out->update_ms, 250, 60000);
    out->background = (thyme_color_t){0x10, 0x18, 0x20};
    out->background_opacity = 0;
    out->border_color = (thyme_color_t){0x33, 0xb5, 0xe5};
    out->border_width = 0;
    out->radius = 10;
    if (!get_color(&d, 0, "background", &out->background, err, err_size, "background") ||
        !get_int(&d, 0, "background_opacity", &out->background_opacity, err, err_size, "background_opacity") ||
        !get_color(&d, 0, "border_color", &out->border_color, err, err_size, "border_color") ||
        !get_int(&d, 0, "border_width", &out->border_width, err, err_size, "border_width") ||
        !get_int(&d, 0, "radius", &out->radius, err, err_size, "radius")) {
        free(text);
        return false;
    }
    out->background_opacity = clamp_int(out->background_opacity, 0, 100);
    out->border_width = clamp_int(out->border_width, 0, 16);
    out->radius = clamp_int(out->radius, 0, 64);

    int arr = obj_get(&d, 0, "elements");
    if (arr >= 0) {
        if (tokens[arr].type != JSMN_ARRAY) { free(text); return fail(err, err_size, "widget.json: elements must be an array"); }
        if (tokens[arr].size > THYME_WIDGET_ELEMENT_MAX) {
            free(text);
            return fail(err, err_size, "widget.json: too many elements (max %d)", THYME_WIDGET_ELEMENT_MAX);
        }
        int idx = arr + 1;
        for (int i = 0; i < tokens[arr].size; i++) {
            if (tokens[idx].type != JSMN_OBJECT) {
                free(text);
                return fail(err, err_size, "widget.json: elements[%d] must be an object", i);
            }
            if (!parse_element(&d, idx, &out->elements[out->element_count], i, err, err_size)) {
                free(text);
                return false;
            }
            out->element_count++;
            idx = tok_skip(&d, idx);
        }
    }
    snprintf(out->dir, sizeof(out->dir), "%s", dir);
    free(text);
    return true;
}

void thyme_widget_registry_init(thyme_widget_registry_t *reg)
{
    if (reg) memset(reg, 0, sizeof(*reg));
}

static void scan_widget_root(thyme_widget_registry_t *reg, const char *root)
{
    if (!reg || !root || !root[0]) return;
    DIR *dir = opendir(root);
    if (!dir) return;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (reg->count >= THYME_WIDGET_PKG_MAX) break;
        char path[THYME_WIDGET_PATH_MAX];
        if (snprintf(path, sizeof(path), "%s/%s", root, ent->d_name) >= (int)sizeof(path)) continue;
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        thyme_widget_pkg_t pkg;
        char err[160];
        if (!thyme_widget_load_package(path, &pkg, err, sizeof(err))) {
            THYME_LOG_WARN("widget '%s': %s", path, err);
            continue;
        }
        bool dup = false;
        for (int i = 0; i < reg->count; i++) {
            if (strcmp(reg->pkgs[i].id, pkg.id) == 0) { dup = true; break; }
        }
        if (dup) continue;
        reg->pkgs[reg->count++] = pkg;
    }
    closedir(dir);
}

int thyme_widget_registry_scan(thyme_widget_registry_t *reg)
{
    if (!reg) return 0;
    thyme_widget_registry_init(reg);
    const char *env = getenv("THYMEWM_WIDGET_DIRS");
    if (env && env[0]) {
        char *copy = strdup(env);
        if (!copy) return 0;
        char *save = NULL;
        for (char *tok = strtok_r(copy, ":", &save); tok; tok = strtok_r(NULL, ":", &save)) {
            scan_widget_root(reg, tok);
        }
        free(copy);
        return reg->count;
    }
    char path[THYME_WIDGET_PATH_MAX];
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(path, sizeof(path), "%s/thymewm/widgets", xdg);
        scan_widget_root(reg, path);
    } else if (home && home[0]) {
        snprintf(path, sizeof(path), "%s/.local/share/thymewm/widgets", home);
        scan_widget_root(reg, path);
    }
    if (home && home[0]) {
        snprintf(path, sizeof(path), "%s/.local/share/thymewm/widgets", home);
        scan_widget_root(reg, path);
    }
    scan_widget_root(reg, "/usr/local/share/thymewm/widgets");
    scan_widget_root(reg, "/usr/share/thymewm/widgets");
    scan_widget_root(reg, "widgets");
    return reg->count;
}

const thyme_widget_pkg_t *thyme_widget_find(const thyme_widget_registry_t *reg, const char *id)
{
    if (!reg || !id) return NULL;
    for (int i = 0; i < reg->count; i++) {
        if (strcmp(reg->pkgs[i].id, id) == 0) return &reg->pkgs[i];
    }
    return NULL;
}

static void append_binding(char *out, size_t cap, size_t *used, const char *text)
{
    if (!out || cap == 0) return;
    int n = snprintf(out + *used, cap - *used, "%s", text);
    if (n < 0) return;
    if ((size_t)n >= cap - *used) *used = cap - 1;
    else *used += (size_t)n;
}

void thyme_widget_format_text(const thyme_widget_element_t *el,
                              const thyme_widget_state_t *state,
                              char *out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!el || !state) return;
    size_t used = 0;
    const char *p = el->text;
    while (*p && used + 1 < cap) {
        if (*p != '{') {
            out[used++] = *p++;
            out[used] = '\0';
            continue;
        }
        const char *end = strchr(p + 1, '}');
        if (!end) {
            out[used++] = *p++;
            out[used] = '\0';
            continue;
        }
        char token[64];
        size_t len = (size_t)(end - (p + 1));
        if (len >= sizeof(token)) len = sizeof(token) - 1;
        memcpy(token, p + 1, len);
        token[len] = '\0';
        char *colon = strchr(token, ':');
        const char *fmt = NULL;
        if (colon) { *colon = '\0'; fmt = colon + 1; }
        char buf[96] = "";
        if (strcmp(token, "time") == 0 || strcmp(token, "date") == 0) {
            time_t now = time(NULL);
            struct tm tm_now;
            localtime_r(&now, &tm_now);
            const char *def = strcmp(token, "time") == 0 ? "%H:%M" : "%a %d %b";
            strftime(buf, sizeof(buf), (fmt && fmt[0]) ? fmt : def, &tm_now);
        } else if (strcmp(token, "battery") == 0) {
            if (state->battery_present) snprintf(buf, sizeof(buf), "%d%%", state->battery_percent);
            else snprintf(buf, sizeof(buf), "--");
        } else if (strcmp(token, "battery_pct") == 0) {
            if (state->battery_present) snprintf(buf, sizeof(buf), "%d", state->battery_percent);
            else snprintf(buf, sizeof(buf), "--");
        } else if (strcmp(token, "charging") == 0) {
            snprintf(buf, sizeof(buf), "%s", state->charging ? "Charging" : "");
        } else if (strcmp(token, "volume") == 0) {
            snprintf(buf, sizeof(buf), "%d%%", state->volume);
        } else if (strcmp(token, "wifi") == 0) {
            snprintf(buf, sizeof(buf), "%s", state->wifi ? "On" : "Off");
        } else if (strcmp(token, "bluetooth") == 0) {
            snprintf(buf, sizeof(buf), "%s", state->bluetooth ? "On" : "Off");
        } else {
            snprintf(buf, sizeof(buf), "{%s}", token);
        }
        append_binding(out, cap, &used, buf);
        p = end + 1;
    }
    if (used < cap) out[used] = '\0';
}

int thyme_widget_bar_value(const thyme_widget_element_t *el,
                           const thyme_widget_state_t *state)
{
    if (!el || !state) return 0;
    int v = el->value;
    if (el->binding == THYME_WIDGET_BIND_BATTERY) {
        v = state->battery_present ? state->battery_percent : 0;
    } else if (el->binding == THYME_WIDGET_BIND_VOLUME) {
        v = state->volume;
    }
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    return v;
}
