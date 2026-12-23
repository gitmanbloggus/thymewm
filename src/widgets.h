#ifndef THYMEWM_WIDGETS_H
#define THYMEWM_WIDGETS_H

#include <stdbool.h>
#include <stddef.h>

#include "apps.h"
#include "theme.h"

/*
 * ThymeWM Widget Package format (.thwg directory, manifest widget.json).
 *
 * A package is installed in one of the widget roots (for example
 * ~/.local/share/thymewm/widgets/<name>/widget.json or
 * /usr/share/thymewm/widgets/<name>/widget.json).  Like theme packages it is
 * declarative and data-only: no code is executed.  The launcher renders the
 * manifest's percentage-positioned elements natively in LVGL.
 */
#define THYME_WIDGET_PKG_MAX 16
#define THYME_WIDGET_ELEMENT_MAX 24
#define THYME_WIDGET_PATH_MAX 512
#define THYME_WIDGET_TEXT_MAX 96
#define THYME_WIDGET_NAME_MAX 64
#define THYME_WIDGET_VERSION_MAX 24
#define THYME_WIDGET_AUTHOR_MAX 48

typedef enum {
    THYME_WIDGET_EL_RECT = 1,
    THYME_WIDGET_EL_TEXT,
    THYME_WIDGET_EL_IMAGE,
    THYME_WIDGET_EL_BAR
} thyme_widget_el_type_t;

typedef enum {
    THYME_WIDGET_BIND_NONE = 0,
    THYME_WIDGET_BIND_BATTERY,
    THYME_WIDGET_BIND_VOLUME
} thyme_widget_bind_t;

typedef struct {
    thyme_widget_el_type_t type;
    int x_pct, y_pct, w_pct, h_pct; /* 0..100 of the widget box */
    thyme_color_t color;
    thyme_color_t border_color;
    thyme_color_t track_color;
    int radius;
    int border_width;
    int opacity;       /* 0..100 */
    int font_size;     /* logical px */
    int align;         /* 0 left, 1 center, 2 right */
    bool wrap;
    char text[THYME_WIDGET_TEXT_MAX];
    char src[THYME_WIDGET_PATH_MAX]; /* relative path inside package */
    char image_format[16];           /* png, argb8888, rgb565 */
    int img_w, img_h;                /* raw ARGB/RGB565 dimensions */
    thyme_widget_bind_t binding;     /* bar: battery or volume */
    int value;                       /* bar: static 0..100 fallback */
} thyme_widget_element_t;

typedef struct {
    char id[THYME_WIDGET_ID_MAX];
    char name[THYME_WIDGET_NAME_MAX];
    char version[THYME_WIDGET_VERSION_MAX];
    char author[THYME_WIDGET_AUTHOR_MAX];
    char dir[THYME_WIDGET_PATH_MAX];
    int w_cells, h_cells;
    int update_ms;
    thyme_color_t background;
    int background_opacity; /* 0..100 */
    thyme_color_t border_color;
    int border_width;
    int radius;
    char open_app[THYME_APP_ID_MAX];
    thyme_widget_element_t elements[THYME_WIDGET_ELEMENT_MAX];
    int element_count;
} thyme_widget_pkg_t;

typedef struct {
    thyme_widget_pkg_t pkgs[THYME_WIDGET_PKG_MAX];
    int count;
} thyme_widget_registry_t;

typedef struct {
    int battery_percent;
    bool battery_present;
    bool charging;
    int volume;
    bool wifi;
    bool bluetooth;
    bool wifi_available;
    bool bluetooth_available;
} thyme_widget_state_t;

void thyme_widget_registry_init(thyme_widget_registry_t *reg);
/* Scan $THYMEWM_WIDGET_DIRS (colon-separated) or the standard widget roots. */
int thyme_widget_registry_scan(thyme_widget_registry_t *reg);
const thyme_widget_pkg_t *thyme_widget_find(const thyme_widget_registry_t *reg,
                                            const char *id);
bool thyme_widget_load_package(const char *dir, thyme_widget_pkg_t *out,
                               char *err, size_t err_size);
bool thyme_widget_is_builtin_id(const char *id);
void thyme_widget_format_text(const thyme_widget_element_t *el,
                              const thyme_widget_state_t *state,
                              char *out, size_t cap);
int thyme_widget_bar_value(const thyme_widget_element_t *el,
                           const thyme_widget_state_t *state);

#endif /* THYMEWM_WIDGETS_H */
