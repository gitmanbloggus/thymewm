#include "theme.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define JSMN_STATIC
#include "jsmn.h"

#define THYME_JSON_TOKENS 2048
#define THYME_JSON_FILE_MAX (256 * 1024)
#define THYME_WALLPAPER_PIXELS_MAX (1024 * 1024)
#define THYME_ASSET_PIXELS_MAX (320 * 400)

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

static int clamp_int(int value, int lo, int hi)
{
    if (value < lo) return lo;
    if (value > hi) return hi;
    return value;
}

static thyme_color_t rgb(uint32_t hex)
{
    thyme_color_t c;
    c.r = (uint8_t)((hex >> 16) & 0xff);
    c.g = (uint8_t)((hex >> 8) & 0xff);
    c.b = (uint8_t)(hex & 0xff);
    return c;
}

bool thyme_color_parse(const char *text, thyme_color_t *out)
{
    if (!text || !out) return false;
    size_t len = strlen(text);
    if (text[0] != '#' || (len != 4 && len != 7)) return false;

    char buf[7];
    if (len == 4) {
        buf[0] = text[1];
        buf[1] = text[1];
        buf[2] = text[2];
        buf[3] = text[2];
        buf[4] = text[3];
        buf[5] = text[3];
        buf[6] = '\0';
    } else {
        memcpy(buf, text + 1, 6);
        buf[6] = '\0';
    }

    uint32_t value = 0;
    for (int i = 0; i < 6; i++) {
        char c = buf[i];
        if (!isxdigit((unsigned char)c)) return false;
        value <<= 4;
        if (c >= '0' && c <= '9') value |= (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') value |= (uint32_t)(c - 'a' + 10);
        else value |= (uint32_t)(c - 'A' + 10);
    }
    *out = rgb(value);
    return true;
}

void thyme_theme_defaults(thyme_theme_t *t)
{
    if (!t) return;
    memset(t, 0, sizeof(*t));

    snprintf(t->id, sizeof(t->id), "default");
    snprintf(t->name, sizeof(t->name), "ThymeWM Default");
    snprintf(t->version, sizeof(t->version), "0.1.0");

    t->palette.background = rgb(0x0b1622);
    t->palette.background_end = rgb(0x17384a);
    t->palette.surface = rgb(0x132b3a);
    t->palette.surface_alt = rgb(0x1f3b4d);
    t->palette.accent = rgb(0x5ad1e6);
    t->palette.on_background = rgb(0xf2f7fa);
    t->palette.on_surface = rgb(0xdce8ef);
    t->palette.on_accent = rgb(0x04212b);
    t->palette.muted = rgb(0x8aa4b5);

    t->wallpaper.type = THYME_WALLPAPER_GRADIENT;
    t->wallpaper.top = t->palette.background;
    t->wallpaper.bottom = t->palette.background_end;

    t->status.visible = true;
    t->status.height = 24;
    t->status.font_size = 12;
    t->status.show_clock = true;
    snprintf(t->status.clock_format, sizeof(t->status.clock_format), "%%H:%%M");
    t->status.clock_right = false;
    t->status.show_title = true;
    t->status.show_battery = true;
    t->status.background = rgb(0x0a141e);
    t->status.text = rgb(0xdce8ef);

    t->dock.visible = true;
    t->dock.height = 58;
    t->dock.margin = 8;
    t->dock.floating = true;
    t->dock.radius = 20;
    t->dock.capacity = 4;
    t->dock.gap = 6;
    t->dock.pad_x = 8;
    t->dock.home_button = true;
    t->dock.tasks_button = true;
    snprintf(t->dock.center_action, sizeof(t->dock.center_action), "none");
    t->dock.icon_size = 48;
    t->dock.center_lift = 10;
    t->dock.app_slots = -1;
    t->dock.show_labels = true;
    t->dock.font_size = 12;
    t->dock.background = rgb(0x163243);
    t->dock.accent = t->palette.accent;
    t->dock.text = rgb(0xdce8ef);

    t->nav_bar.visible = false;
    t->nav_bar.height = 34;
    t->nav_bar.background = rgb(0x07090c);

    t->launcher.style = THYME_LAUNCHER_TILE;
    t->launcher.columns = 4;
    t->launcher.padding = 12;
    t->launcher.gap = 10;
    t->launcher.tile_radius = 14;
    t->launcher.tile_opacity = 88;
    t->launcher.tile_shadow = true;
    t->launcher.glyph_font_size = 28;
    t->launcher.label_font_size = 12;
    t->launcher.icon_size = 48;
    t->launcher.cell_height = 84;
    t->launcher.tile = rgb(0x173447);
    t->launcher.tile_pressed = rgb(0x24465c);
    t->launcher.label = rgb(0xf2f7fa);

    t->editor.style = THYME_EDITOR_CAROUSEL;
    t->editor.pullback = true;
    t->editor.orbit = true;
    t->editor.blur_background = true;
    t->editor.panel_pop = true;
    t->editor.wrap = false;
    t->editor.background_dim = 30;

    t->window_margin = 0;
    t->motion_enabled = true;
    t->motion_duration_ms = 120;
}

/* ------------------------------------------------------------------------- */
/* Minimal JSON helpers on top of jsmn                                       */
/* ------------------------------------------------------------------------- */

static int tok_skip(const jdoc_t *d, int idx)
{
    if (idx < 0 || idx >= d->count) return d->count;
    const jsmntok_t *t = &d->tok[idx];
    int next = idx + 1;
    if (t->type == JSMN_OBJECT) {
        for (int i = 0; i < t->size; i++) {
            next = tok_skip(d, next); /* key */
            next = tok_skip(d, next); /* value */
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

static int obj_get_obj(const jdoc_t *d, int obj, const char *key)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return -1;
    return d->tok[idx].type == JSMN_OBJECT ? idx : -2;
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
        return fail(err, err_n, "theme.json: %s must be a string (max %zu chars)", label, cap - 1);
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
    return fail(err, err_n, "theme.json: %s must be true or false", label);
}

static bool get_int(const jdoc_t *d, int obj, const char *key, const char *label,
                    int *dst, char *err, size_t err_n)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    const jsmntok_t *t = &d->tok[idx];
    size_t len = (size_t)(t->end - t->start);
    if (t->type != JSMN_PRIMITIVE || len == 0 || len >= 16) {
        return fail(err, err_n, "theme.json: %s must be an integer", label);
    }
    char buf[16];
    memcpy(buf, d->text + t->start, len);
    buf[len] = '\0';
    char *end = NULL;
    errno = 0;
    long v = strtol(buf, &end, 10);
    if (errno != 0 || !end || *end != '\0' || v < INT_MIN || v > INT_MAX) {
        return fail(err, err_n, "theme.json: %s must be an integer", label);
    }
    *dst = (int)v;
    return true;
}

static bool get_color(const jdoc_t *d, int obj, const char *key, const char *label,
                      thyme_color_t *dst, char *err, size_t err_n)
{
    int idx = obj_get(d, obj, key);
    if (idx < 0) return true;
    char buf[16];
    if (!tok_to_str(d, idx, buf, sizeof(buf)) || !thyme_color_parse(buf, dst)) {
        return fail(err, err_n, "theme.json: %s must be a colour like \"#rrggbb\" (no alpha)", label);
    }
    return true;
}

static bool get_clock_align(const jdoc_t *d, int obj, bool *right, char *err, size_t err_n)
{
    int idx = obj_get(d, obj, "clock_align");
    if (idx < 0) return true;
    char buf[16];
    if (!tok_to_str(d, idx, buf, sizeof(buf)) ||
        (strcmp(buf, "left") != 0 && strcmp(buf, "right") != 0)) {
        return fail(err, err_n, "theme.json: status_bar.clock_align must be \"left\" or \"right\"");
    }
    *right = strcmp(buf, "right") == 0;
    return true;
}

static bool get_wallpaper_type(const jdoc_t *d, int obj, thyme_wallpaper_type_t *out,
                               char *err, size_t err_n)
{
    int idx = obj_get(d, obj, "type");
    if (idx < 0) return true;
    char buf[16];
    if (!tok_to_str(d, idx, buf, sizeof(buf))) {
        return fail(err, err_n, "theme.json: wallpaper.type must be a string");
    }
    if (strcmp(buf, "solid") == 0) *out = THYME_WALLPAPER_SOLID;
    else if (strcmp(buf, "gradient") == 0) *out = THYME_WALLPAPER_GRADIENT;
    else if (strcmp(buf, "image") == 0) *out = THYME_WALLPAPER_IMAGE;
    else return fail(err, err_n, "theme.json: wallpaper.type must be solid, gradient or image");
    return true;
}

static bool get_launcher_style(const jdoc_t *d, int obj, thyme_launcher_style_t *out,
                               char *err, size_t err_n)
{
    int idx = obj_get(d, obj, "tile_style");
    if (idx < 0) return true;
    char buf[16];
    if (!tok_to_str(d, idx, buf, sizeof(buf))) {
        return fail(err, err_n, "theme.json: launcher.tile_style must be a string");
    }
    if (strcmp(buf, "tile") == 0) *out = THYME_LAUNCHER_TILE;
    else if (strcmp(buf, "bare") == 0) *out = THYME_LAUNCHER_BARE;
    else if (strcmp(buf, "icons") == 0) *out = THYME_LAUNCHER_ICONS;
    else return fail(err, err_n, "theme.json: launcher.tile_style must be \"tile\", \"bare\" or \"icons\"");
    return true;
}

static bool get_editor_style(const jdoc_t *d, int obj, thyme_editor_style_t *out,
                             char *err, size_t err_n)
{
    int idx = obj_get(d, obj, "style");
    if (idx < 0) return true;
    char buf[16];
    if (!tok_to_str(d, idx, buf, sizeof(buf))) {
        return fail(err, err_n, "theme.json: editor.style must be a string");
    }
    if (strcmp(buf, "carousel") == 0) *out = THYME_EDITOR_CAROUSEL;
    else if (strcmp(buf, "single") == 0) *out = THYME_EDITOR_SINGLE;
    else if (strcmp(buf, "none") == 0) *out = THYME_EDITOR_NONE;
    else return fail(err, err_n, "theme.json: editor.style must be \"carousel\", \"single\" or \"none\"");
    return true;
}

static bool get_center_action(const jdoc_t *d, int obj, char *dst, size_t cap,
                              char *err, size_t err_n)
{
    int idx = obj_get(d, obj, "center_action");
    if (idx < 0) return true;
    if (!tok_to_str(d, idx, dst, cap) || (strcmp(dst, "none") != 0 && strcmp(dst, "apps") != 0)) {
        snprintf(dst, cap, "none");
        return fail(err, err_n, "theme.json: dock.center_action must be \"none\" or \"apps\"");
    }
    return true;
}

/* Reject absolute paths and ".." components so a theme package cannot point
 * outside its own directory (important once APKs are unpacked). */
static bool safe_relative_path(const char *path)
{
    if (!path || path[0] == '\0' || path[0] == '/') return false;
    const char *p = path;
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (len == 2 && p[0] == '.' && p[1] == '.') return false;
        if (!slash) break;
        p = slash + 1;
    }
    return true;
}

static char *read_file(const char *path, size_t *out_len, char *err, size_t err_n)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fail(err, err_n, "cannot open %s: %s", path, strerror(errno));
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        fail(err, err_n, "cannot seek %s", path);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0 || size > THYME_JSON_FILE_MAX) {
        fclose(f);
        fail(err, err_n, "%s is too large (limit %d bytes)", path, THYME_JSON_FILE_MAX);
        return NULL;
    }
    rewind(f);
    char *buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        fail(err, err_n, "out of memory reading %s", path);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(buf);
        fail(err, err_n, "short read from %s", path);
        return NULL;
    }
    buf[size] = '\0';
    *out_len = (size_t)size;
    return buf;
}

/* ------------------------------------------------------------------------- */
/* Theme loading                                                             */
/* ------------------------------------------------------------------------- */

static void sanitize_theme(thyme_theme_t *t)
{
    if (t->status.height <= 0) t->status.visible = false;
    if (t->dock.height <= 0) t->dock.visible = false;
    t->status.height = clamp_int(t->status.height, 12, 96);
    t->status.font_size = clamp_int(t->status.font_size, 8, 32);
    if (t->status.clock_format[0] == '\0') {
        snprintf(t->status.clock_format, sizeof(t->status.clock_format), "%%H:%%M");
    }

    t->dock.height = clamp_int(t->dock.height, 32, 128);
    t->dock.margin = clamp_int(t->dock.margin, 0, 32);
    t->dock.radius = clamp_int(t->dock.radius, 0, 64);
    t->dock.capacity = clamp_int(t->dock.capacity, 1, 8);
    t->dock.gap = clamp_int(t->dock.gap, 0, 24);
    t->dock.pad_x = clamp_int(t->dock.pad_x, 0, 24);
    t->dock.icon_size = clamp_int(t->dock.icon_size, 16, 96);
    t->dock.center_lift = clamp_int(t->dock.center_lift, 0, 32);
    if (t->dock.app_slots < 0) t->dock.app_slots = -1;
    else t->dock.app_slots = clamp_int(t->dock.app_slots, 0, 8);
    t->dock.font_size = clamp_int(t->dock.font_size, 8, 32);

    if (t->nav_bar.height <= 0) t->nav_bar.visible = false;
    t->nav_bar.height = clamp_int(t->nav_bar.height, 24, 48);

    t->launcher.columns = clamp_int(t->launcher.columns, 2, 6);
    t->launcher.padding = clamp_int(t->launcher.padding, 0, 48);
    t->launcher.gap = clamp_int(t->launcher.gap, 0, 32);
    t->launcher.tile_radius = clamp_int(t->launcher.tile_radius, 0, 64);
    t->launcher.tile_opacity = clamp_int(t->launcher.tile_opacity, 0, 100);
    t->launcher.glyph_font_size = clamp_int(t->launcher.glyph_font_size, 10, 64);
    t->launcher.label_font_size = clamp_int(t->launcher.label_font_size, 8, 24);
    t->launcher.icon_size = clamp_int(t->launcher.icon_size, 16, 96);
    t->launcher.cell_height = clamp_int(t->launcher.cell_height, 40, 160);
    if (t->launcher.style != THYME_LAUNCHER_TILE && t->launcher.style != THYME_LAUNCHER_BARE &&
        t->launcher.style != THYME_LAUNCHER_ICONS) {
        t->launcher.style = THYME_LAUNCHER_TILE;
    }

    if (t->editor.style != THYME_EDITOR_CAROUSEL && t->editor.style != THYME_EDITOR_SINGLE &&
        t->editor.style != THYME_EDITOR_NONE) {
        t->editor.style = THYME_EDITOR_CAROUSEL;
    }
    t->editor.background_dim = clamp_int(t->editor.background_dim, 0, 90);

    t->window_margin = clamp_int(t->window_margin, 0, 64);
    t->motion_duration_ms = clamp_int(t->motion_duration_ms, 0, 2000);
    if (!t->motion_enabled) t->motion_duration_ms = 0;

    /* Reserved texts must always be terminated even if parsed oddly. */
    t->id[sizeof(t->id) - 1] = '\0';
    t->name[sizeof(t->name) - 1] = '\0';
    t->version[sizeof(t->version) - 1] = '\0';
    t->author[sizeof(t->author) - 1] = '\0';
    t->wallpaper.image_path[sizeof(t->wallpaper.image_path) - 1] = '\0';
    t->status.clock_format[sizeof(t->status.clock_format) - 1] = '\0';
}

static bool load_wallpaper(const jdoc_t *d, int root, const char *dir,
                           thyme_theme_t *t, char *err, size_t err_n)
{
    int w = obj_get_obj(d, root, "wallpaper");
    if (w == -2) return fail(err, err_n, "theme.json: wallpaper must be an object");
    if (w < 0) return true;

    if (!get_wallpaper_type(d, w, &t->wallpaper.type, err, err_n)) return false;

    int colors = obj_get(d, w, "colors");
    if (colors >= 0) {
        if (d->tok[colors].type != JSMN_ARRAY || d->tok[colors].size < 1 || d->tok[colors].size > 2) {
            return fail(err, err_n, "theme.json: wallpaper.colors must contain one or two colours");
        }
        int idx = colors + 1;
        char buf[16];
        if (!tok_to_str(d, idx, buf, sizeof(buf)) || !thyme_color_parse(buf, &t->wallpaper.top)) {
            return fail(err, err_n, "theme.json: wallpaper.colors[0] must be a colour like \"#rrggbb\"");
        }
        t->wallpaper.bottom = t->wallpaper.top;
        if (d->tok[colors].size == 2) {
            idx = tok_skip(d, idx);
            if (!tok_to_str(d, idx, buf, sizeof(buf)) || !thyme_color_parse(buf, &t->wallpaper.bottom)) {
                return fail(err, err_n, "theme.json: wallpaper.colors[1] must be a colour like \"#rrggbb\"");
            }
        }
    }

    char image[THYME_THEME_PATH_MAX];
    image[0] = '\0';
    if (!get_str(d, w, "image", "wallpaper.image", image, sizeof(image), err, err_n)) return false;
    if (!get_int(d, w, "width", "wallpaper.width", &t->wallpaper.image_width, err, err_n)) return false;
    if (!get_int(d, w, "height", "wallpaper.height", &t->wallpaper.image_height, err, err_n)) return false;

    if (t->wallpaper.type == THYME_WALLPAPER_IMAGE) {
        if (image[0] == '\0') {
            return fail(err, err_n, "theme.json: wallpaper.type is \"image\" but wallpaper.image is missing");
        }
        if (!safe_relative_path(image)) {
            return fail(err, err_n, "theme.json: wallpaper.image must be a relative path inside the theme");
        }
        int iw = t->wallpaper.image_width;
        int ih = t->wallpaper.image_height;
        if (iw <= 0 || ih <= 0) {
            return fail(err, err_n, "theme.json: wallpaper.width/height must be positive for image wallpapers");
        }
        if ((long long)iw * (long long)ih > THYME_WALLPAPER_PIXELS_MAX) {
            return fail(err, err_n, "theme.json: wallpaper is too large (limit %d pixels)", THYME_WALLPAPER_PIXELS_MAX);
        }
        int n = snprintf(t->wallpaper.image_path, sizeof(t->wallpaper.image_path), "%s/%s", dir, image);
        if (n < 0 || (size_t)n >= sizeof(t->wallpaper.image_path)) {
            return fail(err, err_n, "theme.json: wallpaper path is too long");
        }
        struct stat st;
        if (stat(t->wallpaper.image_path, &st) != 0 || !S_ISREG(st.st_mode)) {
            return fail(err, err_n, "theme.json: wallpaper image not found: %s", image);
        }
        long long expected = (long long)iw * (long long)ih * 2LL;
        if ((long long)st.st_size != expected) {
            return fail(err, err_n, "theme.json: wallpaper %s is %lld bytes, expected %lld (RGB565 %dx%d)",
                        image, (long long)st.st_size, expected, iw, ih);
        }
    } else if (image[0] != '\0') {
        char tmp[THYME_THEME_PATH_MAX];
        if (!safe_relative_path(image) ||
            snprintf(tmp, sizeof(tmp), "%s/%s", dir, image) >= (int)sizeof(tmp)) {
            return fail(err, err_n, "theme.json: invalid wallpaper.image path");
        }
        snprintf(t->wallpaper.image_path, sizeof(t->wallpaper.image_path), "%s", tmp);
    }
    return true;
}

static bool parse_asset_spec(const jdoc_t *d, int obj, const char *dir, const char *prefix,
                             const char *name, thyme_image_asset_t *out, char *err, size_t err_n)
{
    memset(out, 0, sizeof(*out));
    if (name[0] == '\0' || strlen(name) >= sizeof(out->name)) {
        return fail(err, err_n, "theme.json: %s asset names must be 1..%zu chars", prefix, sizeof(out->name) - 1);
    }
    snprintf(out->name, sizeof(out->name), "%s", name);

    char field[128];
    char image[THYME_THEME_PATH_MAX];
    image[0] = '\0';
    snprintf(field, sizeof(field), "%s.%s.image", prefix, name);
    if (!get_str(d, obj, "image", field, image, sizeof(image), err, err_n)) return false;
    if (image[0] == '\0') return fail(err, err_n, "theme.json: %s: missing image", field);

    int w = 0, h = 0;
    snprintf(field, sizeof(field), "%s.%s.width", prefix, name);
    if (!get_int(d, obj, "width", field, &w, err, err_n)) return false;
    snprintf(field, sizeof(field), "%s.%s.height", prefix, name);
    if (!get_int(d, obj, "height", field, &h, err, err_n)) return false;
    if (w <= 0 || h <= 0) {
        return fail(err, err_n, "theme.json: %s.%s needs positive width and height", prefix, name);
    }
    if ((long long)w * (long long)h > THYME_ASSET_PIXELS_MAX) {
        return fail(err, err_n, "theme.json: %s.%s is too large (%dx%d, limit %d pixels)",
                    prefix, name, w, h, THYME_ASSET_PIXELS_MAX);
    }

    char fmt[16];
    snprintf(fmt, sizeof(fmt), "argb8888");
    snprintf(field, sizeof(field), "%s.%s.format", prefix, name);
    if (!get_str(d, obj, "format", field, fmt, sizeof(fmt), err, err_n)) return false;
    if (strcmp(fmt, "argb8888") == 0) out->format = THYME_IMAGE_ARGB8888;
    else if (strcmp(fmt, "rgb565") == 0) out->format = THYME_IMAGE_RGB565;
    else return fail(err, err_n, "theme.json: %s.%s.format must be \"argb8888\" or \"rgb565\"", prefix, name);

    if (!safe_relative_path(image)) {
        return fail(err, err_n, "theme.json: %s.%s.image must be a relative path inside the theme", prefix, name);
    }
    int n = snprintf(out->image_path, sizeof(out->image_path), "%s/%s", dir, image);
    if (n < 0 || (size_t)n >= sizeof(out->image_path)) {
        return fail(err, err_n, "theme.json: %s.%s path is too long", prefix, name);
    }
    struct stat st;
    if (stat(out->image_path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return fail(err, err_n, "theme.json: %s.%s image not found: %s", prefix, name, image);
    }
    long long bpp = (out->format == THYME_IMAGE_ARGB8888) ? 4LL : 2LL;
    long long expected = (long long)w * (long long)h * bpp;
    if ((long long)st.st_size != expected) {
        return fail(err, err_n, "theme.json: %s.%s is %lld bytes, expected %lld (%dx%d %s)",
                    prefix, name, (long long)st.st_size, expected, w, h, fmt);
    }
    out->width = w;
    out->height = h;
    return true;
}

static bool load_asset_map(const jdoc_t *d, int root, const char *dir, const char *map_key,
                           thyme_image_asset_t *arr, int max, int *count, char *err, size_t err_n)
{
    int obj = obj_get_obj(d, root, map_key);
    if (obj == -2) return fail(err, err_n, "theme.json: %s must be an object", map_key);
    if (obj < 0) return true;
    if (d->tok[obj].size > max) {
        return fail(err, err_n, "theme.json: too many %s (max %d)", map_key, max);
    }

    int idx = obj + 1;
    for (int i = 0; i < d->tok[obj].size; i++) {
        int key = idx;
        int val = tok_skip(d, key);
        if (d->tok[key].type != JSMN_STRING || val >= d->count || d->tok[val].type != JSMN_OBJECT) {
            return fail(err, err_n, "theme.json: %s entries must map a name to an object", map_key);
        }
        char name[THYME_ASSET_NAME_MAX];
        if (!tok_to_str(d, key, name, sizeof(name))) {
            return fail(err, err_n, "theme.json: %s asset name is too long", map_key);
        }
        for (int j = 0; j < *count; j++) {
            if (strcmp(arr[j].name, name) == 0) {
                return fail(err, err_n, "theme.json: duplicate %s asset '%s'", map_key, name);
            }
        }
        if (!parse_asset_spec(d, val, dir, map_key, name, &arr[*count], err, err_n)) return false;
        (*count)++;
        idx = tok_skip(d, val);
    }
    return true;
}

static bool parse_widget_span(const char *text, int *w_cells, int *h_cells)
{
    if (!text || !text[0]) return false;
    char *end = NULL;
    long a = strtol(text, &end, 10);
    if (end == text) return false;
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
    *w_cells = (int)a;
    *h_cells = (int)b;
    return true;
}

/* Widgets size themselves in launcher icon cells via "size": "x,y".
 * Legacy pixel sizes remain accepted for older theme packages. */
static bool get_widget_cells(const jdoc_t *d, int obj, thyme_widget_t *w,
                             int def_w, int def_h, char *err, size_t err_n)
{
    w->w_cells = def_w;
    w->h_cells = def_h;
    int idx = obj_get(d, obj, "size");
    if (idx < 0) return true;
    if (d->tok[idx].type == JSMN_STRING) {
        char buf[32];
        if (!tok_to_str(d, idx, buf, sizeof(buf)) ||
            !parse_widget_span(buf, &w->w_cells, &w->h_cells)) {
            return fail(err, err_n,
                        "theme.json: widgets[].size must be \"x,y\" icon cells");
        }
        return true;
    }
    if (d->tok[idx].type == JSMN_PRIMITIVE) {
        int px = 0;
        if (!get_int(d, obj, "size", "widgets[].size", &px, err, err_n)) return false;
        w->size = px;
        w->w_cells = 0;
        w->h_cells = 0;
        return true;
    }
    return fail(err, err_n, "theme.json: widgets[].size must be \"x,y\" icon cells");
}

static bool load_widgets(const jdoc_t *d, int root, thyme_theme_t *t, char *err, size_t err_n)
{
    int arr = obj_get(d, root, "widgets");
    if (arr < 0) return true;
    if (d->tok[arr].type != JSMN_ARRAY) return fail(err, err_n, "theme.json: widgets must be an array");
    if (d->tok[arr].size > THYME_WIDGET_MAX) {
        return fail(err, err_n, "theme.json: too many widgets (max %d)", THYME_WIDGET_MAX);
    }

    int idx = arr + 1;
    for (int i = 0; i < d->tok[arr].size; i++) {
        if (d->tok[idx].type != JSMN_OBJECT) {
            return fail(err, err_n, "theme.json: widgets[%d] must be an object", i);
        }
        char type[16];
        int ti = obj_get(d, idx, "type");
        if (ti < 0 || !tok_to_str(d, ti, type, sizeof(type))) {
            return fail(err, err_n, "theme.json: widgets[%d].type must be a string", i);
        }

        thyme_widget_t *w = &t->widgets[t->widget_count];
        memset(w, 0, sizeof(*w));
        w->hand_color = t->palette.on_background;
        w->second_color = t->palette.accent;
        w->hub_color = t->palette.surface_alt;

        if (strcmp(type, "clock") == 0) {
            for (int j = 0; j < t->widget_count; j++) {
                if (t->widgets[j].type == THYME_WIDGET_CLOCK) {
                    return fail(err, err_n, "theme.json: only one clock widget is supported");
                }
            }
            w->type = THYME_WIDGET_CLOCK;
            w->size = 146;
            if (!get_widget_cells(d, idx, w, 3, 3, err, err_n)) return false;
            if (!get_color(d, idx, "hand_color", "widgets[].hand_color", &w->hand_color, err, err_n)) return false;
            if (!get_color(d, idx, "second_color", "widgets[].second_color", &w->second_color, err, err_n)) return false;
            if (!get_color(d, idx, "hub_color", "widgets[].hub_color", &w->hub_color, err, err_n)) return false;
            if (w->w_cells == 0) w->size = clamp_int(w->size, 64, 320);
        } else if (strcmp(type, "search") == 0) {
            for (int j = 0; j < t->widget_count; j++) {
                if (t->widgets[j].type == THYME_WIDGET_SEARCH) {
                    return fail(err, err_n, "theme.json: only one search widget is supported");
                }
            }
            w->type = THYME_WIDGET_SEARCH;
            w->size = 34;
            w->radius = 17;
            if (!get_widget_cells(d, idx, w, 4, 1, err, err_n)) return false;
            if (!get_int(d, idx, "radius", "widgets[].radius", &w->radius, err, err_n)) return false;
            if (w->w_cells == 0) w->size = clamp_int(w->size, 24, 64);
            w->radius = clamp_int(w->radius, 0, 32);
        } else {
            return fail(err, err_n, "theme.json: unknown widget type '%s' (want clock or search)", type);
        }
        t->widget_count++;
        idx = tok_skip(d, idx);
    }
    return true;
}

static bool validate_image_ref(const thyme_theme_t *t, const char *name, const char *field,
                               char *err, size_t err_n)
{
    if (name[0] == '\0') return true;
    if (!thyme_theme_find_image(t, name)) {
        return fail(err, err_n, "theme.json: %s references unknown image '%s'", field, name);
    }
    return true;
}

static bool apply_theme_json(const jdoc_t *d, const char *dir, thyme_theme_t *t,
                             char *err, size_t err_n)
{
    int root = 0;
    if (d->count < 1 || d->tok[root].type != JSMN_OBJECT) {
        return fail(err, err_n, "theme.json: top-level value must be an object");
    }

    int schema = 0;
    if (!get_int(d, root, "schema", "schema", &schema, err, err_n)) return false;
    if (schema != 1) {
        return fail(err, err_n, "theme.json: unsupported or missing schema (this build understands schema 1)");
    }

    if (!get_str(d, root, "id", "id", t->id, sizeof(t->id), err, err_n)) return false;
    if (!get_str(d, root, "name", "name", t->name, sizeof(t->name), err, err_n)) return false;
    if (!get_str(d, root, "version", "version", t->version, sizeof(t->version), err, err_n)) return false;
    if (!get_str(d, root, "author", "author", t->author, sizeof(t->author), err, err_n)) return false;

    int pal = obj_get_obj(d, root, "palette");
    if (pal == -2) return fail(err, err_n, "theme.json: palette must be an object");
    if (pal >= 0) {
        thyme_palette_t *p = &t->palette;
        if (!get_color(d, pal, "background", "palette.background", &p->background, err, err_n)) return false;
        if (!get_color(d, pal, "background_end", "palette.background_end", &p->background_end, err, err_n)) return false;
        if (!get_color(d, pal, "surface", "palette.surface", &p->surface, err, err_n)) return false;
        if (!get_color(d, pal, "surface_alt", "palette.surface_alt", &p->surface_alt, err, err_n)) return false;
        if (!get_color(d, pal, "accent", "palette.accent", &p->accent, err, err_n)) return false;
        if (!get_color(d, pal, "on_background", "palette.on_background", &p->on_background, err, err_n)) return false;
        if (!get_color(d, pal, "on_surface", "palette.on_surface", &p->on_surface, err, err_n)) return false;
        if (!get_color(d, pal, "on_accent", "palette.on_accent", &p->on_accent, err, err_n)) return false;
        if (!get_color(d, pal, "muted", "palette.muted", &p->muted, err, err_n)) return false;

        /* Component defaults follow the palette unless the component
         * explicitly overrides them below. */
        t->wallpaper.top = p->background;
        t->wallpaper.bottom = p->background_end;
        t->status.background = p->background;
        t->status.text = p->on_surface;
        t->dock.background = p->surface_alt;
        t->dock.accent = p->accent;
        t->dock.text = p->on_surface;
        t->launcher.tile = p->surface;
        t->launcher.tile_pressed = p->surface_alt;
        t->launcher.label = p->on_background;
    }

    if (!load_wallpaper(d, root, dir, t, err, err_n)) return false;
    if (!load_asset_map(d, root, dir, "images", t->images, THYME_THEME_IMAGE_MAX,
                        &t->image_count, err, err_n)) return false;
    if (!load_asset_map(d, root, dir, "icons", t->icons, THYME_THEME_ICON_MAX,
                        &t->icon_count, err, err_n)) return false;

    int st = obj_get_obj(d, root, "status_bar");
    if (st == -2) return fail(err, err_n, "theme.json: status_bar must be an object");
    if (st >= 0) {
        if (!get_bool(d, st, "visible", "status_bar.visible", &t->status.visible, err, err_n)) return false;
        if (!get_int(d, st, "height", "status_bar.height", &t->status.height, err, err_n)) return false;
        if (!get_int(d, st, "font_size", "status_bar.font_size", &t->status.font_size, err, err_n)) return false;
        if (!get_bool(d, st, "show_clock", "status_bar.show_clock", &t->status.show_clock, err, err_n)) return false;
        if (!get_str(d, st, "clock_format", "status_bar.clock_format", t->status.clock_format,
                     sizeof(t->status.clock_format), err, err_n)) return false;
        if (!get_clock_align(d, st, &t->status.clock_right, err, err_n)) return false;
        if (!get_bool(d, st, "show_title", "status_bar.show_title", &t->status.show_title, err, err_n)) return false;
        if (!get_bool(d, st, "show_battery", "status_bar.show_battery", &t->status.show_battery, err, err_n)) return false;
        if (!get_color(d, st, "background", "status_bar.background", &t->status.background, err, err_n)) return false;
        if (!get_color(d, st, "text", "status_bar.text", &t->status.text, err, err_n)) return false;
    }

    int dk = obj_get_obj(d, root, "dock");
    if (dk == -2) return fail(err, err_n, "theme.json: dock must be an object");
    if (dk >= 0) {
        if (!get_bool(d, dk, "visible", "dock.visible", &t->dock.visible, err, err_n)) return false;
        if (!get_int(d, dk, "height", "dock.height", &t->dock.height, err, err_n)) return false;
        if (!get_int(d, dk, "margin", "dock.margin", &t->dock.margin, err, err_n)) return false;
        if (!get_bool(d, dk, "floating", "dock.floating", &t->dock.floating, err, err_n)) return false;
        if (!get_int(d, dk, "radius", "dock.radius", &t->dock.radius, err, err_n)) return false;
        if (!get_int(d, dk, "capacity", "dock.capacity", &t->dock.capacity, err, err_n)) return false;
        if (!get_int(d, dk, "gap", "dock.gap", &t->dock.gap, err, err_n)) return false;
        if (!get_int(d, dk, "pad_x", "dock.pad_x", &t->dock.pad_x, err, err_n)) return false;
        if (!get_bool(d, dk, "home_button", "dock.home_button", &t->dock.home_button, err, err_n)) return false;
        if (!get_bool(d, dk, "tasks_button", "dock.tasks_button", &t->dock.tasks_button, err, err_n)) return false;
        if (!get_center_action(d, dk, t->dock.center_action, sizeof(t->dock.center_action), err, err_n)) return false;
        if (!get_int(d, dk, "app_slots", "dock.app_slots", &t->dock.app_slots, err, err_n)) return false;
        if (!get_int(d, dk, "icon_size", "dock.icon_size", &t->dock.icon_size, err, err_n)) return false;
        if (!get_int(d, dk, "center_lift", "dock.center_lift", &t->dock.center_lift, err, err_n)) return false;
        if (!get_str(d, dk, "background_image", "dock.background_image", t->dock.background_image,
                     sizeof(t->dock.background_image), err, err_n)) return false;
        if (!get_str(d, dk, "home_image", "dock.home_image", t->dock.home_image,
                     sizeof(t->dock.home_image), err, err_n)) return false;
        if (!get_str(d, dk, "tasks_image", "dock.tasks_image", t->dock.tasks_image,
                     sizeof(t->dock.tasks_image), err, err_n)) return false;
        if (!get_str(d, dk, "center_image", "dock.center_image", t->dock.center_image,
                     sizeof(t->dock.center_image), err, err_n)) return false;
        if (!get_bool(d, dk, "show_labels", "dock.show_labels", &t->dock.show_labels, err, err_n)) return false;
        if (!get_int(d, dk, "font_size", "dock.font_size", &t->dock.font_size, err, err_n)) return false;
        if (!get_color(d, dk, "background", "dock.background", &t->dock.background, err, err_n)) return false;
        if (!get_color(d, dk, "accent", "dock.accent", &t->dock.accent, err, err_n)) return false;
        if (!get_color(d, dk, "text", "dock.text", &t->dock.text, err, err_n)) return false;
    }
    if (!validate_image_ref(t, t->dock.background_image, "dock.background_image", err, err_n)) return false;
    if (!validate_image_ref(t, t->dock.home_image, "dock.home_image", err, err_n)) return false;
    if (!validate_image_ref(t, t->dock.tasks_image, "dock.tasks_image", err, err_n)) return false;
    if (!validate_image_ref(t, t->dock.center_image, "dock.center_image", err, err_n)) return false;

    int nb = obj_get_obj(d, root, "nav_bar");
    if (nb == -2) return fail(err, err_n, "theme.json: nav_bar must be an object");
    if (nb >= 0) {
        if (!get_bool(d, nb, "visible", "nav_bar.visible", &t->nav_bar.visible, err, err_n)) return false;
        if (!get_int(d, nb, "height", "nav_bar.height", &t->nav_bar.height, err, err_n)) return false;
        if (!get_color(d, nb, "background", "nav_bar.background", &t->nav_bar.background, err, err_n)) return false;
        if (!get_str(d, nb, "back_image", "nav_bar.back_image", t->nav_bar.back_image,
                     sizeof(t->nav_bar.back_image), err, err_n)) return false;
        if (!get_str(d, nb, "home_image", "nav_bar.home_image", t->nav_bar.home_image,
                     sizeof(t->nav_bar.home_image), err, err_n)) return false;
        if (!get_str(d, nb, "recent_image", "nav_bar.recent_image", t->nav_bar.recent_image,
                     sizeof(t->nav_bar.recent_image), err, err_n)) return false;
    }
    if (!validate_image_ref(t, t->nav_bar.back_image, "nav_bar.back_image", err, err_n)) return false;
    if (!validate_image_ref(t, t->nav_bar.home_image, "nav_bar.home_image", err, err_n)) return false;
    if (!validate_image_ref(t, t->nav_bar.recent_image, "nav_bar.recent_image", err, err_n)) return false;

    int ln = obj_get_obj(d, root, "launcher");
    if (ln == -2) return fail(err, err_n, "theme.json: launcher must be an object");
    if (ln >= 0) {
        if (!get_int(d, ln, "columns", "launcher.columns", &t->launcher.columns, err, err_n)) return false;
        if (!get_int(d, ln, "padding", "launcher.padding", &t->launcher.padding, err, err_n)) return false;
        if (!get_int(d, ln, "gap", "launcher.gap", &t->launcher.gap, err, err_n)) return false;
        if (!get_launcher_style(d, ln, &t->launcher.style, err, err_n)) return false;
        if (!get_int(d, ln, "tile_radius", "launcher.tile_radius", &t->launcher.tile_radius, err, err_n)) return false;
        if (!get_int(d, ln, "tile_opacity", "launcher.tile_opacity", &t->launcher.tile_opacity, err, err_n)) return false;
        if (!get_bool(d, ln, "tile_shadow", "launcher.tile_shadow", &t->launcher.tile_shadow, err, err_n)) return false;
        if (!get_int(d, ln, "glyph_font_size", "launcher.glyph_font_size", &t->launcher.glyph_font_size, err, err_n)) return false;
        if (!get_int(d, ln, "label_font_size", "launcher.label_font_size", &t->launcher.label_font_size, err, err_n)) return false;
        if (!get_int(d, ln, "icon_size", "launcher.icon_size", &t->launcher.icon_size, err, err_n)) return false;
        if (!get_int(d, ln, "cell_height", "launcher.cell_height", &t->launcher.cell_height, err, err_n)) return false;
        if (!get_color(d, ln, "tile", "launcher.tile", &t->launcher.tile, err, err_n)) return false;
        if (!get_color(d, ln, "tile_pressed", "launcher.tile_pressed", &t->launcher.tile_pressed, err, err_n)) return false;
        if (!get_color(d, ln, "label", "launcher.label", &t->launcher.label, err, err_n)) return false;
    }

    if (!load_widgets(d, root, t, err, err_n)) return false;

    int ed = obj_get_obj(d, root, "editor");
    if (ed == -2) return fail(err, err_n, "theme.json: editor must be an object");
    if (ed >= 0) {
        if (!get_editor_style(d, ed, &t->editor.style, err, err_n)) return false;
        if (!get_bool(d, ed, "pullback", "editor.pullback", &t->editor.pullback, err, err_n)) return false;
        if (!get_bool(d, ed, "orbit", "editor.orbit", &t->editor.orbit, err, err_n)) return false;
        if (!get_bool(d, ed, "blur_background", "editor.blur_background", &t->editor.blur_background, err, err_n)) return false;
        if (!get_bool(d, ed, "panel_pop", "editor.panel_pop", &t->editor.panel_pop, err, err_n)) return false;
        if (!get_bool(d, ed, "wrap", "editor.wrap", &t->editor.wrap, err, err_n)) return false;
        if (!get_bool(d, ed, "loop", "editor.loop", &t->editor.wrap, err, err_n)) return false;
        if (!get_int(d, ed, "background_dim", "editor.background_dim", &t->editor.background_dim, err, err_n)) return false;
    }

    int wn = obj_get_obj(d, root, "window");
    if (wn == -2) return fail(err, err_n, "theme.json: window must be an object");
    if (wn >= 0) {
        if (!get_int(d, wn, "margin", "window.margin", &t->window_margin, err, err_n)) return false;
    }

    int mo = obj_get_obj(d, root, "motion");
    if (mo == -2) return fail(err, err_n, "theme.json: motion must be an object");
    if (mo >= 0) {
        if (!get_bool(d, mo, "enabled", "motion.enabled", &t->motion_enabled, err, err_n)) return false;
        if (!get_int(d, mo, "duration_ms", "motion.duration_ms", &t->motion_duration_ms, err, err_n)) return false;
    }

    sanitize_theme(t);
    return true;
}

bool thyme_theme_load(const char *dir_or_apk, thyme_theme_t *out, char *err, size_t err_size)
{
    if (!out) return false;
    thyme_theme_defaults(out);
    if (err && err_size > 0) err[0] = '\0';
    if (!dir_or_apk || dir_or_apk[0] == '\0') {
        return fail(err, err_size, "no theme directory given");
    }

    struct stat st;
    if (stat(dir_or_apk, &st) != 0) {
        return fail(err, err_size, "theme path not found: %s", dir_or_apk);
    }
    if (!S_ISDIR(st.st_mode)) {
        size_t len = strlen(dir_or_apk);
        if (len > 4 && strcmp(dir_or_apk + len - 4, ".apk") == 0) {
            return fail(err, err_size,
                        "theme '%s' is an APK. thymewm loads normalized theme packages; "
                        "probe it with tools/apk_probe.py and see themes/README.md", dir_or_apk);
        }
        return fail(err, err_size, "theme path is not a directory: %s", dir_or_apk);
    }

    int n = snprintf(out->dir, sizeof(out->dir), "%s", dir_or_apk);
    if (n < 0 || (size_t)n >= sizeof(out->dir)) {
        return fail(err, err_size, "theme directory path is too long");
    }
    /* Strip trailing slashes (not the root slash). */
    size_t dl = strlen(out->dir);
    while (dl > 1 && out->dir[dl - 1] == '/') out->dir[--dl] = '\0';

    char manifest[THYME_THEME_PATH_MAX + 32];
    if (snprintf(manifest, sizeof(manifest), "%s/theme.json", out->dir) >= (int)sizeof(manifest)) {
        return fail(err, err_size, "theme manifest path is too long");
    }

    size_t json_len = 0;
    char *json = read_file(manifest, &json_len, err, err_size);
    if (!json) return false;

    jsmntok_t *tokens = malloc(sizeof(*tokens) * THYME_JSON_TOKENS);
    if (!tokens) {
        free(json);
        return fail(err, err_size, "out of memory parsing theme.json");
    }

    jsmn_parser parser;
    jsmn_init(&parser);
    int count = jsmn_parse(&parser, json, json_len, tokens, THYME_JSON_TOKENS);
    if (count < 0) {
        const char *why = count == JSMN_ERROR_NOMEM ? "too many JSON tokens" :
                          count == JSMN_ERROR_PART ? "unexpected end of JSON" :
                          count == JSMN_ERROR_INVAL ? "invalid JSON" : "invalid JSON string";
        free(tokens);
        free(json);
        return fail(err, err_size, "theme.json: %s", why);
    }

    jdoc_t doc = {.text = json, .tok = tokens, .count = count};
    bool ok = apply_theme_json(&doc, out->dir, out, err, err_size);
    free(tokens);
    free(json);
    if (!ok) {
        /* Do not leave half-parsed data behind for a caller that ignores ok. */
        thyme_theme_defaults(out);
    }
    return ok;
}

const thyme_image_asset_t *thyme_theme_find_image(const thyme_theme_t *theme, const char *name)
{
    if (!theme || !name || name[0] == '\0') return NULL;
    for (int i = 0; i < theme->image_count; i++) {
        if (strcmp(theme->images[i].name, name) == 0) return &theme->images[i];
    }
    return NULL;
}

const thyme_image_asset_t *thyme_theme_find_icon(const thyme_theme_t *theme, const char *name)
{
    if (!theme || !name || name[0] == '\0') return NULL;
    for (int i = 0; i < theme->icon_count; i++) {
        if (strcmp(theme->icons[i].name, name) == 0) return &theme->icons[i];
    }
    return NULL;
}
