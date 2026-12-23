#ifndef THYMEWM_THEME_H
#define THYMEWM_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define THYME_THEME_ID_MAX 48
#define THYME_THEME_NAME_MAX 64
#define THYME_THEME_VERSION_MAX 24
#define THYME_THEME_AUTHOR_MAX 48
#define THYME_THEME_CLOCK_MAX 32
#define THYME_THEME_PATH_MAX 512

#define THYME_ASSET_NAME_MAX 32
#define THYME_THEME_IMAGE_MAX 16
#define THYME_THEME_ICON_MAX 48
#define THYME_WIDGET_MAX 4
#define THYME_WIDGET_ID_MAX 48

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} thyme_color_t;

typedef struct {
    thyme_color_t background;
    thyme_color_t background_end;
    thyme_color_t surface;
    thyme_color_t surface_alt;
    thyme_color_t accent;
    thyme_color_t on_background;
    thyme_color_t on_surface;
    thyme_color_t on_accent;
    thyme_color_t muted;
} thyme_palette_t;

typedef enum {
    THYME_WALLPAPER_SOLID = 0,
    THYME_WALLPAPER_GRADIENT,
    THYME_WALLPAPER_IMAGE
} thyme_wallpaper_type_t;

typedef struct {
    thyme_wallpaper_type_t type;
    thyme_color_t top;
    thyme_color_t bottom;
    /* Resolved absolute path to a raw little-endian RGB565 file. */
    char image_path[THYME_THEME_PATH_MAX];
    int image_width;
    int image_height;
} thyme_wallpaper_t;

/* A raw image asset shipped with the theme (dock art, buttons, clock dial...).
 * ARGB8888 files are bytes in B,G,R,A order (LVGL's little-endian layout).
 * RGB565 files are little-endian 16-bit pixels. */
typedef enum {
    THYME_IMAGE_NONE = 0,
    THYME_IMAGE_ARGB8888,
    THYME_IMAGE_RGB565
} thyme_image_format_t;

typedef struct {
    char name[THYME_ASSET_NAME_MAX];
    char image_path[THYME_THEME_PATH_MAX];
    int width;
    int height;
    thyme_image_format_t format;
} thyme_image_asset_t;

typedef enum {
    THYME_WIDGET_CLOCK = 1,
    THYME_WIDGET_SEARCH
} thyme_widget_type_t;

typedef struct {
    thyme_widget_type_t type;
    int w_cells;   /* preferred size in launcher icon cells ("x,y") */
    int h_cells;
    int size;      /* legacy pixel size for themes without cell spans */
    int radius;    /* search: corner radius */
    thyme_color_t hand_color;
    thyme_color_t second_color;
    thyme_color_t hub_color;
} thyme_widget_t;

typedef struct {
    bool visible;
    int height;
    int font_size;
    bool show_clock;
    char clock_format[THYME_THEME_CLOCK_MAX];
    bool clock_right;
    bool show_title;
    bool show_battery;
    thyme_color_t background;
    thyme_color_t text;
} thyme_status_theme_t;

typedef struct {
    bool visible;
    int height;
    int margin;
    bool floating;
    int radius;
    int capacity;
    int gap;
    int pad_x;
    bool home_button;
    bool tasks_button;
    char center_action[16]; /* "none" or "apps" */
    char background_image[THYME_ASSET_NAME_MAX];
    char home_image[THYME_ASSET_NAME_MAX];
    char tasks_image[THYME_ASSET_NAME_MAX];
    char center_image[THYME_ASSET_NAME_MAX];
    int icon_size;
    int center_lift;
    int app_slots; /* -1 = derive from capacity minus special buttons */
    bool show_labels;
    int font_size;
    thyme_color_t background;
    thyme_color_t accent;
    thyme_color_t text;
} thyme_dock_theme_t;

typedef struct {
    bool visible;
    int height;
    char back_image[THYME_ASSET_NAME_MAX];
    char home_image[THYME_ASSET_NAME_MAX];
    char recent_image[THYME_ASSET_NAME_MAX];
    thyme_color_t background;
} thyme_navbar_theme_t;

typedef enum {
    THYME_LAUNCHER_TILE = 1,
    THYME_LAUNCHER_BARE,
    THYME_LAUNCHER_ICONS
} thyme_launcher_style_t;

typedef struct {
    thyme_launcher_style_t style;
    int columns;
    int padding;
    int gap;
    int tile_radius;
    int tile_opacity;
    bool tile_shadow;
    int glyph_font_size;
    int label_font_size;
    int icon_size;
    int cell_height;
    thyme_color_t tile;
    thyme_color_t tile_pressed;
    thyme_color_t label;
} thyme_launcher_theme_t;

typedef enum {
    THYME_EDITOR_CAROUSEL = 0, /* 3D screen organizer (SPB-style) */
    THYME_EDITOR_SINGLE,       /* edit one page at a time, flat */
    THYME_EDITOR_NONE          /* no edit mode on long-press */
} thyme_editor_style_t;

typedef struct {
    thyme_editor_style_t style;
    bool pullback;      /* drag dollies camera back to show the whole chain */
    bool orbit;         /* drag rotates the camera freely (yaw + pitch) */
    bool blur_background; /* blur the current wallpaper behind the editor */
    bool panel_pop;     /* pop-out panel shadows while pulled back */
    bool wrap;          /* carousel loops first <-> last instead of stopping */
    int background_dim; /* 0-90 darkening of the blurred backdrop */
} thyme_editor_theme_t;

typedef struct {
    char dir[THYME_THEME_PATH_MAX];
    char id[THYME_THEME_ID_MAX];
    char name[THYME_THEME_NAME_MAX];
    char version[THYME_THEME_VERSION_MAX];
    char author[THYME_THEME_AUTHOR_MAX];

    thyme_palette_t palette;
    thyme_wallpaper_t wallpaper;
    thyme_status_theme_t status;
    thyme_dock_theme_t dock;
    thyme_navbar_theme_t nav_bar;
    thyme_launcher_theme_t launcher;
    thyme_editor_theme_t editor;

    thyme_image_asset_t images[THYME_THEME_IMAGE_MAX];
    int image_count;
    thyme_image_asset_t icons[THYME_THEME_ICON_MAX];
    int icon_count;
    thyme_widget_t widgets[THYME_WIDGET_MAX];
    int widget_count;

    int window_margin;
    bool motion_enabled;
    int motion_duration_ms;
} thyme_theme_t;

/* Fill a theme with the built-in defaults (schema version 1). */
void thyme_theme_defaults(thyme_theme_t *theme);

/*
 * Load a normalized theme package from a directory containing theme.json.
 * Missing optional values inherit defaults; malformed values are errors.
 * Android .apk files are rejected with a hint until normalized by the
 * importer (see themes/README.md).
 */
bool thyme_theme_load(const char *dir_or_apk, thyme_theme_t *out, char *err, size_t err_size);

/* Parse "#rgb" or "#rrggbb". No alpha channel. */
bool thyme_color_parse(const char *text, thyme_color_t *out);

/* Look up named assets parsed from theme.json's images/icons maps. */
const thyme_image_asset_t *thyme_theme_find_image(const thyme_theme_t *theme, const char *name);
const thyme_image_asset_t *thyme_theme_find_icon(const thyme_theme_t *theme, const char *name);

#endif /* THYMEWM_THEME_H */
