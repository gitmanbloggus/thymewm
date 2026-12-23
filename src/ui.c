#include "ui.h"

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "carousel3d.h"
#include "carousel3d_gl.h"
#include "launcher.h"
#include "log.h"
#include "lvgl.h"
#include "sysui.h"
#include "widgets.h"
#if LV_USE_LODEPNG
#include "src/libs/lodepng/lodepng.h"
#endif

#define THYME_PI 3.14159265358979323846
#define THYME_WIDGET_TOP_PAD 14
#define THYME_WIDGET_GAP 6
#define THYME_RECENTS_CARD_H 104
#define THYME_SEARCH_QUERY_MAX 40
#define THYME_PICKER_MAX 8
#define THYME_PICKER_PREVIEWS 3
#define THYME_EDIT_CARD_W 224
#define THYME_EDIT_CARD_H 336
#define THYME_NOTIFY_MAX 8
#define THYME_SLIDER_INST 4
#define THYME_TOGGLE_INST 4

#define THYME_EDIT_ACT_ADD_SCREEN 0
#define THYME_EDIT_ACT_REM_SCREEN 1
#define THYME_EDIT_ACT_CLOCK 2
#define THYME_EDIT_ACT_SEARCH 3

#define THYME_SLIDER_VOLUME 0
#define THYME_SLIDER_BRIGHTNESS 1

#define THYME_TOGGLE_WIFI 0
#define THYME_TOGGLE_BLUETOOTH 1

#define THYME_SETTINGS_PAGE_COUNT 7
enum {
    THYME_SETTINGS_PAGE_ROOT = 0,
    THYME_SETTINGS_PAGE_WIRELESS,
    THYME_SETTINGS_PAGE_SOUND,
    THYME_SETTINGS_PAGE_BUTTONS,
    THYME_SETTINGS_PAGE_NAVIGATION,
    THYME_SETTINGS_PAGE_APPS,
    THYME_SETTINGS_PAGE_DEVICE,
};

/* One display/UI per process; pick_font() and layout helpers use this. */
static float g_ui_scale = 1.0f;

static int S(int v)
{
    return (int)lroundf((float)v * g_ui_scale);
}

float thyme_ui_scale_for_size(int screen_w, int screen_h)
{
    /* Keep chrome at the theme's native pixel scale on every device. Large
     * screens gain space through the dynamic square launcher grid instead of
     * a global 2x UI scale. */
    (void)screen_w;
    (void)screen_h;
    return 1.0f;
}

float thyme_ui_get_scale(const thyme_ui_t *ui)
{
    (void)ui;
    return g_ui_scale > 0.0f ? g_ui_scale : 1.0f;
}

typedef struct {
    thyme_ui_t *ui;
    const thyme_app_t *app;
} tile_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int app_idx;
} dock_remove_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    char id[THYME_WIDGET_ID_MAX];
} drawer_widget_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    unsigned long id;
} card_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int action;
} settings_btn_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int app_index;
} settings_app_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int delta;
} picker_side_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int screen;
    int pos;
    int app_idx;
    bool dragging;
    int press_x;
    int press_y;
} edit_cell_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    lv_obj_t *visual;
    int screen;
    char widget_id[THYME_WIDGET_ID_MAX];
    int index;
    bool dragging;
    int press_x;
    int press_y;
    int obj_x;
    int obj_y;
    int grid_gx;
    int grid_gy;
    int pitch_x;
    int pitch_y;
    int cols;
    int cell_span_w;
    int cell_span_h;
    int cell_off_x;
    int cell_off_y;
    int cur_col;
    int cur_row;
} edit_widget_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int screen;
    char id[THYME_WIDGET_ID_MAX];
} widget_remove_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    const thyme_widget_pkg_t *pkg;
    lv_obj_t *box;
    lv_obj_t *elems[THYME_WIDGET_ELEMENT_MAX];
    int elem_max_w[THYME_WIDGET_ELEMENT_MAX];
    int elem_count;
} custom_widget_inst_t;

typedef struct {
    thyme_ui_t *ui;
    char id[THYME_WIDGET_ID_MAX];
    lv_obj_t *label;
} widget_pick_ctx_t;

typedef struct {
    char path[THYME_WIDGET_PATH_MAX];
    uint8_t *data;
    lv_image_dsc_t dsc;
} widget_image_t;

enum {
    OSK_KEY = 0,
    OSK_SHIFT,
    OSK_BACKSPACE,
    OSK_PAGE_SYM,
    OSK_PAGE_ABC,
    OSK_ENTER
};

typedef struct {
    const char *label;
    const char *text;
    int special;
    float weight;
} osk_key_t;

typedef struct {
    thyme_ui_t *ui;
    int index;
    bool add;
} edit_card_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int action;
} edit_action_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int kind;
    lv_obj_t *track;
    lv_obj_t *fill;
    lv_obj_t *knob;
    lv_obj_t *label;
    int width;
    bool dragging;
} slider_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int kind;
    lv_obj_t *box;
    lv_obj_t *label;
    lv_obj_t *sub;
    lv_obj_t *sw_track;
    lv_obj_t *sw_knob;
} toggle_ctx_t;

typedef struct {
    thyme_ui_t *ui;
    int index;
    bool dragging;
    int press_x;
    int press_y;
    int row_w;
} notify_ctx_t;

typedef struct {
    char title[40];
    char body[96];
    char time[8];
} thyme_notify_t;

typedef struct {
    int grid_x;
    int grid_y;
    int cell_w;
    int cell_h;
    int gap_x;
    int gap_y;
    int cols;
    int max_slots;
} edit_tex_grid_t;

typedef struct {
    bool has_clock, has_search;
    int clock_x, clock_y, clock_size;
    int search_x, search_y, search_w, search_size;
    int grid_x, grid_y, grid_w, grid_h;
    int cols, cell_w, cell_h;
    int widget_count;
    char widget_ids[THYME_LAYOUT_WIDGET_MAX][THYME_WIDGET_ID_MAX];
    int widget_x[THYME_LAYOUT_WIDGET_MAX];
    int widget_y[THYME_LAYOUT_WIDGET_MAX];
    int widget_w[THYME_LAYOUT_WIDGET_MAX];
    int widget_h[THYME_LAYOUT_WIDGET_MAX];
} home_layout_t;

typedef struct {
    const thyme_image_asset_t *asset;
    uint8_t *data;
    lv_image_dsc_t dsc;
} loaded_image_t;

typedef struct {
    const thyme_app_t *app;
    uint8_t *data;
    lv_image_dsc_t dsc;
} custom_icon_t;

/* Semantic colours for the system UI, derived from the theme palette so the
 * overlays share the launcher's look instead of a second hard-coded palette. */
typedef struct {
    lv_color_t surface;         /* card / row background */
    lv_color_t raised;          /* pressed or emphasised surface */
    lv_color_t outline;         /* hairline borders */
    lv_color_t text;            /* primary text */
    lv_color_t muted;           /* secondary text */
    lv_color_t accent;
    lv_color_t on_accent;
    lv_color_t accent_pressed;
    lv_color_t rail;            /* slider track */
} ui_palette_t;

struct thyme_ui {
    const thyme_theme_t *theme;
    thyme_theme_t scaled_theme;
    float scale;
    ui_palette_t pal;
    const thyme_apps_t *apps;
    thyme_ui_actions_t actions;

    lv_obj_t *screen;
    lv_obj_t *wallpaper_img;
    lv_obj_t *home_layer;   /* multi-screen launcher viewport */
    lv_obj_t *home_pages;   /* horizontal strip of screen pages */
    lv_obj_t *home;         /* grid of the current screen (legacy pointer) */
    lv_obj_t *home_page[THYME_LAYOUT_SCREEN_MAX];
    lv_obj_t *page_dot_box;
    lv_obj_t *page_dots[THYME_LAYOUT_SCREEN_MAX];
    int page_dot_count;
    thyme_layout_t layout;
    bool home_dragging;
    int home_press_x;
    int home_drag_base_x;
    bool suppress_tile_click;

    /* Hold-to-edit screen carousel */
    lv_obj_t *edit_overlay;
    lv_obj_t *edit_content;
    lv_obj_t *edit_stage;
    lv_obj_t *edit_carousel_img;
    lv_obj_t *edit_touch_layer;
    lv_obj_t *page_edit_overlay;
    lv_obj_t *page_edit_bar;
    lv_obj_t *page_edit_touch_layer;
    lv_obj_t *edit_title;
    lv_obj_t *edit_hint;
    lv_obj_t *edit_clock_label;
    lv_obj_t *edit_search_label;
    lv_obj_t *edit_remove_label;
    lv_obj_t *edit_widget_panel;
    bool edit_widgets_open;
    uint8_t *edit_tex_data[THYME_LAYOUT_SCREEN_MAX];
    int edit_tex_w;
    int edit_tex_h;
    edit_tex_grid_t edit_tex_grid[THYME_LAYOUT_SCREEN_MAX];
    uint8_t *edit_carousel_pixels;
    lv_image_dsc_t edit_carousel_dsc;
    thyme_carousel_gl_t *edit_gl;
    bool edit_gl_tried;
    int edit_view_x;
    int edit_view_y;
    int edit_view_w;
    int edit_view_h;
    float edit_scroll;
    float edit_pullback;
    float edit_yaw;
    float edit_pitch;
    bool edit_carousel_dragging;
    bool edit_carousel_moved;
    int edit_carousel_press_x;
    int edit_carousel_press_y;
    float edit_carousel_start_scroll;
    float edit_carousel_start_yaw;
    float edit_carousel_start_pitch;
    uint8_t *edit_bg_pixels;
    int edit_bg_w;
    int edit_bg_h;
    bool edit_open;
    bool page_edit_open;
    int page_edit_screen;
    bool suppress_home_long_press;
    int edit_index;
    edit_card_ctx_t edit_card_ctx[THYME_LAYOUT_SCREEN_MAX + 1];
    edit_cell_ctx_t edit_cell_ctx[THYME_LAYOUT_APP_MAX];
    edit_action_ctx_t edit_action_ctx[THYME_LAYOUT_SCREEN_MAX + 8];
    edit_action_ctx_t page_widget_ctx[2];
    edit_action_ctx_t page_widget_add_ctx[2];
    edit_widget_ctx_t page_widget_drag_ctx[THYME_LAYOUT_WIDGET_MAX];
    lv_obj_t *page_widget_panel;
    lv_obj_t *page_widget_clock_label;
    lv_obj_t *page_widget_search_label;
    bool page_widgets_open;
    widget_pick_ctx_t page_widget_items[2 + THYME_WIDGET_PKG_MAX];
    int page_widget_item_count;
    widget_remove_ctx_t page_widget_remove_ctx[THYME_LAYOUT_WIDGET_MAX];
    thyme_widget_registry_t widget_reg;
    thyme_widget_state_t widget_state;
    lv_timer_t *custom_widget_timer;
    custom_widget_inst_t custom_inst[THYME_LAYOUT_SCREEN_MAX * THYME_LAYOUT_WIDGET_MAX];
    int custom_inst_count;
    lv_obj_t *widget_visuals[THYME_LAYOUT_SCREEN_MAX][THYME_LAYOUT_WIDGET_MAX];
    widget_image_t widget_images[64];
    int widget_image_count;
    lv_point_precise_t edit_clock_pts[THYME_LAYOUT_SCREEN_MAX][3][2];
    int edit_card_x;
    int edit_card_y;
    int edit_grid_x;
    int edit_grid_y;
    int edit_cell_w;
    int edit_cell_h;
    int edit_cell_gap_x;
    int edit_cell_gap_y;
    int edit_cols;

    /* Status-bar quick panel and system controls */
    lv_obj_t *quick_panel;
    lv_obj_t *quick_content;
    lv_obj_t *quick_notif_box;
    bool quick_open;
    bool quick_animating;
    bool quick_pull_active;
    bool suppress_status_click;
    int quick_pull_start_y;
    lv_obj_t *settings_body;
    thyme_settings_t sys_settings;
    int volume;
    int brightness;
    bool wifi_on;
    bool bluetooth_on;
    bool wifi_avail;
    bool bluetooth_avail;
    slider_ctx_t volume_sliders[THYME_SLIDER_INST];
    int volume_slider_count;
    slider_ctx_t brightness_sliders[THYME_SLIDER_INST];
    int brightness_slider_count;
    toggle_ctx_t wifi_toggles[THYME_TOGGLE_INST];
    int wifi_toggle_count;
    toggle_ctx_t bt_toggles[THYME_TOGGLE_INST];
    int bt_toggle_count;
    thyme_notify_t notifications[THYME_NOTIFY_MAX];
    int notification_count;
    notify_ctx_t notify_ctx[THYME_NOTIFY_MAX];

    lv_obj_t *drawer;       /* All Apps drawer */
    lv_obj_t *drawer_bg;    /* dim scrim behind drawer/home animation */
    lv_obj_t *drawer_pages; /* horizontal app pages + widget picker */
    lv_obj_t *drawer_tabs;  /* APPS / WIDGETS tab header */
    lv_obj_t *drawer_tab_label_apps;
    lv_obj_t *drawer_tab_label_widgets;
    lv_obj_t *drawer_tab_line_apps;
    lv_obj_t *drawer_tab_line_widgets;
    lv_obj_t *drawer_dots;  /* app page indicator dots */
    lv_obj_t *drawer_dot_objs[THYME_APP_MAX];
    int drawer_app_pages;
    int drawer_page_count;
    int drawer_page;
    bool drawer_swiping;
    int drawer_press_x;
    int drawer_press_y;
    int drawer_slide_base_x;
    bool drawer_drag_is_widget;
    char drawer_drag_widget_id[THYME_WIDGET_ID_MAX];
    int drawer_widget_press_x;
    int drawer_widget_press_y;
    drawer_widget_ctx_t drawer_widget_ctx[2 + THYME_WIDGET_PKG_MAX];
    lv_obj_t *recents;      /* ICS recent tasks */
    lv_obj_t *recents_cards;
    lv_obj_t *recents_clear;
    lv_obj_t *search;       /* quick app search */
    lv_obj_t *search_field;
    lv_obj_t *search_results;
    lv_obj_t *theme_picker; /* ThymeWM Themes carousel */
    lv_obj_t *picker_brand;
    bool picker_fullscreen;
    lv_obj_t *picker_stage;
    lv_obj_t *picker_name;
    lv_obj_t *picker_indicator;
    lv_obj_t *picker_hint;
    lv_obj_t *settings;     /* built-in Settings app (hardware buttons) */
    bool settings_fullscreen;
    lv_obj_t *settings_title;
    lv_obj_t *settings_back;
    lv_obj_t *settings_pages[THYME_SETTINGS_PAGE_COUNT];
    int settings_page;
    int settings_page_prev;
    lv_obj_t *settings_key_labels[THYME_ACTION_COUNT];
    lv_obj_t *settings_btn_labels[THYME_ACTION_COUNT];
    lv_obj_t *settings_nav_track;
    lv_obj_t *settings_nav_knob;
    lv_obj_t *settings_status;    /* "Captured Back (166) ..." / cancel text */
    settings_btn_ctx_t settings_ctx[THYME_ACTION_COUNT];
    lv_obj_t *settings_apps_box;
    lv_obj_t *settings_app_mode_labels[THYME_APP_MAX];
    lv_obj_t *settings_app_desc_labels[THYME_APP_MAX];
    lv_obj_t *settings_app_create_btns[THYME_APP_MAX];
    settings_app_ctx_t settings_app_ctx[THYME_APP_MAX];
    bool virtual_nav;       /* runtime Settings preference */
    lv_obj_t *nav_bar;      /* Android-style Back/Home/Recents bar */
    lv_obj_t *status_bar;
    lv_obj_t *status_clock;
    lv_obj_t *status_title;
    lv_obj_t *status_battery;
    lv_obj_t *status_battery_box;
    lv_obj_t *status_battery_icon;
    lv_obj_t *status_battery_fill;
    int battery_fill_max;
    bool battery_charging;
    lv_obj_t *dock;
    lv_timer_t *clock_timer;
    lv_timer_t *battery_timer;

    lv_obj_t *volume_hud;
    lv_obj_t *volume_hud_fill;
    lv_obj_t *volume_hud_label;
    lv_timer_t *volume_hud_timer;
    bool volume_hud_visible;
    int last_nonzero_volume;
    lv_obj_t *power_overlay;
    bool power_open;
    lv_obj_t *about_overlay;
    lv_obj_t *about_body;
    bool about_open;
    bool about_fullscreen;
    lv_obj_t *terminal_overlay;
    lv_obj_t *terminal_output_box;
    lv_obj_t *terminal_output;
    lv_obj_t *terminal_input_line;
    lv_obj_t *terminal_input_bar;
    char terminal_log[4096];
    char terminal_cmd[160];
    bool terminal_open;
    bool terminal_fullscreen;
    lv_obj_t *keyboard;
    bool keyboard_open;
    bool hw_keyboard;      /* a real keyboard is available */
    bool keyboard_forced;  /* user asked for the on-screen keyboard anyway */
    int keyboard_page; /* 0 letters, 1 symbols */
    bool keyboard_shift;
    lv_obj_t *app_placeholder;
    lv_obj_t *app_placeholder_status;
    bool placeholder_active;

    char clock_text[THYME_THEME_CLOCK_MAX + 16];
    char battery_text[16];

    uint8_t *wallpaper_data;
    lv_image_dsc_t wallpaper_dsc;
    uint8_t *drawer_bg_pixels;
    lv_image_dsc_t drawer_bg_dsc;
    uint8_t *edit_wall_data;
    lv_image_dsc_t edit_wall_dsc;

    loaded_image_t loaded[THYME_APP_MAX + 16];
    int loaded_count;
    custom_icon_t custom_icons[THYME_APP_MAX];
    int custom_icon_count;

    tile_ctx_t tile_ctx[THYME_APP_MAX];
    tile_ctx_t drawer_tile_ctx[THYME_APP_MAX];
    dock_remove_ctx_t dock_remove_ctx[THYME_APP_MAX];
    lv_obj_t *dock_app_btns[THYME_APP_MAX];
    lv_obj_t *drawer_ghost;
    bool drawer_drag_active;
    int drawer_drag_app;
    bool suppress_recent_forget;
    card_ctx_t card_ctx[THYME_TASK_MAX];
    lv_image_dsc_t card_thumbs[THYME_TASK_MAX];
    uint8_t *card_thumbs_data[THYME_TASK_MAX];

    /* Crazy Clock widgets (one per launcher screen) */
    lv_obj_t *clock_widgets[THYME_LAYOUT_SCREEN_MAX];
    lv_obj_t *search_widgets[THYME_LAYOUT_SCREEN_MAX];
    lv_obj_t *clock_lines_arr[THYME_LAYOUT_SCREEN_MAX][3];
    lv_point_precise_t clock_pts_arr[THYME_LAYOUT_SCREEN_MAX][3][2];
    int clock_sizes_arr[THYME_LAYOUT_SCREEN_MAX];
    bool has_clock_widget;
    int build_screen_idx;

    bool app_active;
    bool drawer_open;
    bool search_open;
    bool recents_open;
    bool suppress_home_click;

    char search_query[THYME_SEARCH_QUERY_MAX];
    int search_hits[THYME_APP_MAX];
    int search_hit_count;

    bool picker_open;
    int picker_dir; /* last browse direction, for the stage slide */
    bool settings_open;
    int settings_capturing; /* action being captured, -1 = none */
    char picker_dirs[THYME_PICKER_MAX][THYME_THEME_PATH_MAX];
    int picker_count;
    int picker_index;
    uint8_t *picker_wall_data[THYME_PICKER_PREVIEWS];
    lv_image_dsc_t picker_wall_dsc[THYME_PICKER_PREVIEWS];
    lv_point_precise_t picker_hand_pts[THYME_PICKER_PREVIEWS][2][2];
    picker_side_ctx_t picker_side[2];

    int screen_w;
    int screen_h;
    bool landscape;
    int edit_card_w, edit_card_h;
    float edit_plane_w, edit_plane_h;
};

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------- */

static lv_color_t to_lv_color(thyme_color_t c)
{
    return lv_color_hex(((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b);
}

static lv_opa_t pct_opa(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    return (lv_opa_t)((percent * 255 + 50) / 100);
}

/* Theme sizes are pixels; snap them to the built-in fonts so the G1 never has
 * to load font files from a theme APK. */
static const lv_font_t *pick_font_abs(int px)
{
    if (px <= 12) return &lv_font_montserrat_12;
    if (px <= 14) return &lv_font_montserrat_14;
    if (px <= 16) return &lv_font_montserrat_16;
    if (px <= 20) return &lv_font_montserrat_20;
    if (px <= 24) return &lv_font_montserrat_24;
    if (px <= 32) return &lv_font_montserrat_28;
    return &lv_font_montserrat_40;
}

static const lv_font_t *pick_font(int px)
{
    return pick_font_abs((int)lroundf((float)px * g_ui_scale));
}

static lv_obj_t *plain_obj(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    return obj;
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                            thyme_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text ? text : "");
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, to_lv_color(color), 0);
    return label;
}

static lv_obj_t *make_label_hex(lv_obj_t *parent, const char *text, const lv_font_t *font,
                                uint32_t hex)
{
    return make_label(parent, text, font,
                      (thyme_color_t){(uint8_t)(hex >> 16), (uint8_t)(hex >> 8), (uint8_t)hex});
}

static void show_if(lv_obj_t *obj, bool show)
{
    if (obj) lv_obj_set_hidden(obj, !show);
}

/* ------------------------------------------------------------------------- */
/* Design tokens and shared chrome                                           */
/* ------------------------------------------------------------------------- */

static int motion_ms(const thyme_ui_t *ui, int fallback);

/* Mix two colours: pct 0 keeps a, pct 100 returns b. */
static thyme_color_t color_mix(thyme_color_t a, thyme_color_t b, int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return (thyme_color_t){
        .r = (uint8_t)(a.r + ((int)b.r - a.r) * pct / 100),
        .g = (uint8_t)(a.g + ((int)b.g - a.g) * pct / 100),
        .b = (uint8_t)(a.b + ((int)b.b - a.b) * pct / 100),
    };
}

static void ui_palette_init(thyme_ui_t *ui)
{
    const thyme_palette_t *p = &ui->theme->palette;
    thyme_color_t bg = p->background;
    thyme_color_t surface = color_mix(p->surface, bg, 25);
    thyme_color_t text = p->on_surface;
    ui->pal.surface = to_lv_color(surface);
    ui->pal.raised = to_lv_color(color_mix(surface, text, 7));
    ui->pal.outline = to_lv_color(color_mix(surface, text, 16));
    ui->pal.text = to_lv_color(text);
    ui->pal.muted = to_lv_color(p->muted);
    ui->pal.accent = to_lv_color(p->accent);
    ui->pal.on_accent = to_lv_color(p->on_accent);
    ui->pal.accent_pressed = to_lv_color(color_mix(p->accent, (thyme_color_t){0, 0, 0}, 18));
    ui->pal.rail = to_lv_color(color_mix(surface, text, 14));
}

/* Smooth style changes (state colours, tab underlines...) instead of snaps. */
static void add_ui_transition(thyme_ui_t *ui, lv_obj_t *obj)
{
    static lv_style_transition_dsc_t trans;
    static lv_style_prop_t props[] = {
        LV_STYLE_BG_COLOR, LV_STYLE_BG_OPA, LV_STYLE_BORDER_COLOR,
        LV_STYLE_TEXT_COLOR, LV_STYLE_OPA,
    };
    if (!ui || !obj) return;
    int ms = motion_ms(ui, 160);
    if (ms <= 0) return;
    lv_style_transition_dsc_init(&trans, props, lv_anim_path_ease_out, (uint32_t)ms, 0, NULL);
    lv_obj_set_style_transition(obj, &trans, 0);
}

static lv_obj_t *make_label_lv(lv_obj_t *parent, const char *text, const lv_font_t *font,
                              lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text ? text : "");
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    return label;
}

static lv_obj_t *make_section_header(thyme_ui_t *ui, lv_obj_t *parent, const char *text,
                                    int x, int y)
{
    lv_obj_t *lbl = make_label_lv(parent, text, pick_font(11), ui->pal.muted);
    lv_obj_set_style_text_letter_space(lbl, S(1), 0);
    lv_obj_set_pos(lbl, x, y);
    return lbl;
}

static lv_obj_t *make_card(thyme_ui_t *ui, lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *card = plain_obj(parent);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_bg_color(card, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, S(8), 0);
    lv_obj_set_style_border_width(card, S(1), 0);
    lv_obj_set_style_border_color(card, ui->pal.outline, 0);
    return card;
}

typedef enum {
    UI_BTN_PRIMARY = 0,
    UI_BTN_SECONDARY,
    UI_BTN_GHOST
} ui_btn_kind_t;

static lv_obj_t *make_button(thyme_ui_t *ui, lv_obj_t *parent, const char *text,
                             ui_btn_kind_t kind, int x, int y, int w, int h,
                             lv_event_cb_t cb, void *userdata)
{
    lv_obj_t *btn = plain_obj(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_style_radius(btn, S(6), 0);
    if (kind == UI_BTN_PRIMARY) {
        lv_obj_set_style_bg_color(btn, ui->pal.accent, 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(btn, ui->pal.accent_pressed, LV_STATE_PRESSED);
    } else if (kind == UI_BTN_SECONDARY) {
        lv_obj_set_style_bg_color(btn, ui->pal.raised, 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn, S(1), 0);
        lv_obj_set_style_border_color(btn, ui->pal.outline, 0);
        lv_obj_set_style_bg_color(btn, ui->pal.outline, LV_STATE_PRESSED);
    } else {
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(btn, ui->pal.raised, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_PRESSED);
    }
    add_ui_transition(ui, btn);
    lv_obj_t *lbl = make_label_lv(btn, text, pick_font(12),
                                 kind == UI_BTN_PRIMARY ? ui->pal.on_accent : ui->pal.text);
    lv_obj_center(lbl);
    if (cb) lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, userdata);
    return btn;
}

/* ------------------------------------------------------------------------- */
/* Motion, notifications and persisted system settings                       */
/* ------------------------------------------------------------------------- */

static void anim_set_x_cb(void *var, int32_t value)
{
    lv_obj_set_x((lv_obj_t *)var, value);
}

static void anim_set_y_cb(void *var, int32_t value)
{
    lv_obj_set_y((lv_obj_t *)var, value);
}

static int motion_ms(const thyme_ui_t *ui, int fallback)
{
    if (!ui || !ui->theme->motion_enabled) return 0;
    int d = ui->theme->motion_duration_ms;
    if (d <= 0) d = fallback;
    if (d < fallback) d += fallback / 2;
    return d;
}

static void animate_x(lv_obj_t *obj, int from, int to, int duration)
{
    if (!obj) return;
    if (duration <= 0) {
        lv_obj_set_x(obj, to);
        return;
    }
    lv_anim_delete(obj, anim_set_x_cb);
    lv_obj_set_x(obj, from);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_set_x_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void anim_set_translate_y_cb(void *var, int32_t value)
{
    lv_obj_set_style_translate_y((lv_obj_t *)var, value, 0);
}

static void anim_set_translate_x_cb(void *var, int32_t value)
{
    lv_obj_set_style_translate_x((lv_obj_t *)var, value, 0);
}

static void animate_translate_y_ex(lv_obj_t *obj, int from, int to, int duration,
                                   lv_anim_completed_cb_t completed, void *user_data)
{
    if (!obj) return;
    lv_anim_delete(obj, anim_set_translate_y_cb);
    lv_obj_set_style_translate_y(obj, from, 0);
    if (duration <= 0 || from == to) {
        lv_obj_set_style_translate_y(obj, to, 0);
        if (completed) {
            lv_anim_t tmp;
            lv_anim_init(&tmp);
            lv_anim_set_user_data(&tmp, user_data);
            completed(&tmp);
        }
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_set_translate_y_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (completed) lv_anim_set_completed_cb(&a, completed);
    lv_anim_set_user_data(&a, user_data);
    lv_anim_start(&a);
}

static void animate_translate_x_ex(lv_obj_t *obj, int from, int to, int duration,
                                   lv_anim_completed_cb_t completed, void *user_data)
{
    if (!obj) return;
    lv_anim_delete(obj, anim_set_translate_x_cb);
    lv_obj_set_style_translate_x(obj, from, 0);
    if (duration <= 0 || from == to) {
        lv_obj_set_style_translate_x(obj, to, 0);
        if (completed) {
            lv_anim_t tmp;
            lv_anim_init(&tmp);
            lv_anim_set_user_data(&tmp, user_data);
            completed(&tmp);
        }
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_set_translate_x_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (completed) lv_anim_set_completed_cb(&a, completed);
    lv_anim_set_user_data(&a, user_data);
    lv_anim_start(&a);
}

static void anim_set_opa_cb(void *var, int32_t value)
{
    if (value < 0) value = 0;
    if (value > 255) value = 255;
    lv_obj_set_style_opa((lv_obj_t *)var, (lv_opa_t)value, 0);
}

static void animate_opa_ex(lv_obj_t *obj, int from, int to, int duration,
                           lv_anim_completed_cb_t completed, void *user_data)
{
    if (!obj) return;
    lv_anim_delete(obj, anim_set_opa_cb);
    if (from < 0) from = 0;
    if (from > 255) from = 255;
    if (to < 0) to = 0;
    if (to > 255) to = 255;
    lv_obj_set_style_opa(obj, (lv_opa_t)from, 0);
    if (duration <= 0 || from == to) {
        lv_obj_set_style_opa(obj, (lv_opa_t)to, 0);
        if (completed) {
            lv_anim_t tmp;
            lv_anim_init(&tmp);
            lv_anim_set_user_data(&tmp, user_data);
            completed(&tmp);
        }
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_set_opa_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (completed) lv_anim_set_completed_cb(&a, completed);
    lv_anim_set_user_data(&a, user_data);
    lv_anim_start(&a);
}

static void animate_y(lv_obj_t *obj, int from, int to, int duration)
{
    if (!obj) return;
    if (duration <= 0) {
        lv_obj_set_y(obj, to);
        return;
    }
    lv_anim_delete(obj, anim_set_y_cb);
    lv_obj_set_y(obj, from);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_set_y_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void hide_after_fade_cb(lv_anim_t *a)
{
    lv_obj_t *obj = lv_anim_get_user_data(a);
    if (!obj) return;
    /* A reopen cancels the fade and restores opacity, so only hide when the
     * object is really fully transparent. */
    if (lv_obj_get_style_opa(obj, 0) == 0) lv_obj_set_hidden(obj, true);
}

/* Fade/slide an overlay in. Overlays stay plain objects; only their rendered
 * position and opacity are animated, so layout is untouched. */
static void ui_overlay_open(thyme_ui_t *ui, lv_obj_t *obj, int from_dy)
{
    if (!obj) return;
    lv_obj_set_hidden(obj, false);
    int dur = motion_ms(ui, 180);
    if (dur <= 0) {
        lv_obj_set_style_translate_y(obj, 0, 0);
        lv_obj_set_style_opa(obj, LV_OPA_COVER, 0);
        return;
    }
    animate_translate_y_ex(obj, from_dy, 0, dur, NULL, NULL);
    animate_opa_ex(obj, 0, 255, dur, NULL, NULL);
}

static void ui_overlay_close(thyme_ui_t *ui, lv_obj_t *obj)
{
    if (!obj || lv_obj_is_hidden(obj)) return;
    int dur = motion_ms(ui, 160);
    if (dur <= 0) {
        lv_obj_set_hidden(obj, true);
        lv_obj_set_style_opa(obj, LV_OPA_COVER, 0);
        lv_obj_set_style_translate_y(obj, 0, 0);
        return;
    }
    animate_translate_y_ex(obj, lv_obj_get_style_translate_y(obj, 0), S(8), dur, NULL, NULL);
    animate_opa_ex(obj, lv_obj_get_style_opa(obj, 0), 0, dur, hide_after_fade_cb, obj);
}

static void anim_set_dot_cb(void *var, int32_t value)
{
    lv_obj_t *dot = var;
    if (!dot) return;
    int size = S(7) + (S(9) - S(7)) * value / 100;
    lv_obj_set_size(dot, size, size);
    lv_obj_set_style_bg_opa(dot, (lv_opa_t)(LV_OPA_60 + (LV_OPA_COVER - LV_OPA_60) * value / 100), 0);
}

static void animate_page_dot(thyme_ui_t *ui, lv_obj_t *dot, bool active)
{
    if (!dot) return;
    int dur = motion_ms(ui, 160);
    int target = active ? 100 : 0;
    if (dur <= 0) {
        anim_set_dot_cb(dot, target);
        return;
    }
    lv_anim_delete(dot, anim_set_dot_cb);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, dot);
    lv_anim_set_exec_cb(&a, anim_set_dot_cb);
    int cur = active ? 0 : 100;
    lv_anim_set_values(&a, cur, target);
    lv_anim_set_duration(&a, (uint32_t)dur);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* Staggered entrance for list rows/cards. */
static void animate_row_in(lv_obj_t *obj, int delay, int duration)
{
    if (!obj || duration <= 0) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_set_translate_y_cb);
    lv_anim_set_values(&a, S(14), 0);
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_delay(&a, (uint32_t)delay);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);

    lv_anim_t b;
    lv_anim_init(&b);
    lv_anim_set_var(&b, obj);
    lv_anim_set_exec_cb(&b, anim_set_opa_cb);
    lv_anim_set_values(&b, 0, 255);
    lv_anim_set_duration(&b, (uint32_t)duration);
    lv_anim_set_delay(&b, (uint32_t)delay);
    lv_anim_set_path_cb(&b, lv_anim_path_ease_out);
    lv_anim_start(&b);
}

static void ui_save_system_settings(thyme_ui_t *ui)
{
    thyme_settings_t s;
    thyme_settings_load(&s);
    s.virtual_nav = ui->virtual_nav;
    s.wifi = ui->wifi_on;
    s.bluetooth = ui->bluetooth_on;
    s.volume = ui->volume;
    s.brightness = ui->brightness;
    char err[160];
    if (!thyme_settings_save(&s, err, sizeof(err))) {
        THYME_LOG_WARN("settings: %s", err);
    }
}

static void rebuild_notifications(thyme_ui_t *ui);

static void add_notification(thyme_ui_t *ui, const char *title, const char *body)
{
    if (!ui) return;
    int count = ui->notification_count;
    if (count >= THYME_NOTIFY_MAX) count = THYME_NOTIFY_MAX - 1;
    for (int i = count; i > 0; i--) ui->notifications[i] = ui->notifications[i - 1];
    thyme_notify_t *n = &ui->notifications[0];
    snprintf(n->title, sizeof(n->title), "%s", title ? title : "ThymeWM");
    snprintf(n->body, sizeof(n->body), "%s", body ? body : "");
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(n->time, sizeof(n->time), "%H:%M", &tmv);
    if (ui->notification_count < THYME_NOTIFY_MAX) ui->notification_count++;
    rebuild_notifications(ui);
}

static void slider_refresh_kind(thyme_ui_t *ui, int kind);
static void toggle_refresh_kind(thyme_ui_t *ui, int kind);
static void close_quick_panel(thyme_ui_t *ui, bool animate);
static void rebuild_home_pages(thyme_ui_t *ui);
static void close_edit(thyme_ui_t *ui);
static void open_page_edit(thyme_ui_t *ui, int screen);
static void close_page_edit(thyme_ui_t *ui);
static void page_edit_rebuild(thyme_ui_t *ui);
static void edit_rebuild(thyme_ui_t *ui);
static void edit_render_carousel(thyme_ui_t *ui);
static void edit_pullback_anim_cb(void *var, int32_t value);
static void edit_yaw_anim_cb(void *var, int32_t value);
static void edit_pitch_anim_cb(void *var, int32_t value);
static void edit_update_touch_overlay(thyme_ui_t *ui);
static void edit_try_show_touch_overlay(thyme_ui_t *ui);
static void edit_select_screen(thyme_ui_t *ui, int index, bool animate);
static void open_edit(thyme_ui_t *ui);

/* ------------------------------------------------------------------------- */
/* Image asset cache (raw ARGB8888 / RGB565 files)                           */
/* ------------------------------------------------------------------------- */

static lv_image_dsc_t *get_asset_image(thyme_ui_t *ui, const thyme_image_asset_t *asset)
{
    if (!ui || !asset) return NULL;
    for (int i = 0; i < ui->loaded_count; i++) {
        if (ui->loaded[i].asset == asset) return &ui->loaded[i].dsc;
    }
    if (ui->loaded_count >= (int)(sizeof(ui->loaded) / sizeof(ui->loaded[0]))) {
        THYME_LOG_WARN("image cache full; cannot load %s", asset->image_path);
        return NULL;
    }

    size_t bpp = (asset->format == THYME_IMAGE_ARGB8888) ? 4U : 2U;
    size_t size = (size_t)asset->width * (size_t)asset->height * bpp;
    FILE *f = fopen(asset->image_path, "rb");
    if (!f) {
        THYME_LOG_WARN("cannot open theme image '%s'", asset->image_path);
        return NULL;
    }
    uint8_t *data = malloc(size);
    if (!data) {
        fclose(f);
        THYME_LOG_WARN("out of memory loading theme image '%s'", asset->image_path);
        return NULL;
    }
    size_t got = fread(data, 1, size, f);
    fclose(f);
    if (got != size) {
        free(data);
        THYME_LOG_WARN("short read on theme image '%s'", asset->image_path);
        return NULL;
    }

    loaded_image_t *slot = &ui->loaded[ui->loaded_count++];
    slot->asset = asset;
    slot->data = data;
    memset(&slot->dsc, 0, sizeof(slot->dsc));
    slot->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    slot->dsc.header.cf = (asset->format == THYME_IMAGE_ARGB8888) ? LV_COLOR_FORMAT_ARGB8888
                                                                : LV_COLOR_FORMAT_RGB565;
    slot->dsc.header.w = (uint32_t)asset->width;
    slot->dsc.header.h = (uint32_t)asset->height;
    slot->dsc.header.stride = (uint32_t)((size_t)asset->width * bpp);
    slot->dsc.data_size = (uint32_t)size;
    slot->dsc.data = data;
    return &slot->dsc;
}

static lv_obj_t *make_asset_image(thyme_ui_t *ui, lv_obj_t *parent, const char *image_name)
{
    const thyme_image_asset_t *asset = thyme_theme_find_image(ui->theme, image_name);
    if (!asset) return NULL;
    lv_image_dsc_t *dsc = get_asset_image(ui, asset);
    if (!dsc) return NULL;
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, dsc);
    lv_obj_set_size(img, S(asset->width), S(asset->height));
    lv_obj_set_scrollable(img, false);
    return img;
}

/* ------------------------------------------------------------------------- */
/* Clock / battery                                                           */
/* ------------------------------------------------------------------------- */

static void clock_widget_update_slot(thyme_ui_t *ui, int slot)
{
    for (int i = 0; i < 3; i++) {
        if (ui->clock_lines_arr[slot][i]) {
            lv_line_set_points(ui->clock_lines_arr[slot][i], ui->clock_pts_arr[slot][i], 2);
        }
    }
}

static void refresh_clock_widget(thyme_ui_t *ui)
{
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    double hours = (double)(tm_now.tm_hour % 12) + (double)tm_now.tm_min / 60.0;
    double minutes = (double)tm_now.tm_min + (double)tm_now.tm_sec / 60.0;
    double seconds = (double)tm_now.tm_sec;
    double angles[3] = {hours * 30.0, minutes * 6.0, seconds * 6.0};
    /* Proportions match the APK's 441 px hand strips (centre -> tip). */
    double lengths[3] = {0.2325, 0.332, 0.353};
    for (int slot = 0; slot < THYME_LAYOUT_SCREEN_MAX; slot++) {
        if (!ui->clock_widgets[slot]) continue;
        int size = ui->clock_sizes_arr[slot];
        double c = (double)size / 2.0;
        for (int i = 0; i < 3; i++) {
            double rad = angles[i] * THYME_PI / 180.0;
            double len = lengths[i] * (double)size;
            ui->clock_pts_arr[slot][i][0].x = (lv_value_precise_t)(c + 0.5);
            ui->clock_pts_arr[slot][i][0].y = (lv_value_precise_t)(c + 0.5);
            ui->clock_pts_arr[slot][i][1].x = (lv_value_precise_t)(c + 0.5 + sin(rad) * len);
            ui->clock_pts_arr[slot][i][1].y = (lv_value_precise_t)(c + 0.5 - cos(rad) * len);
            if (ui->clock_lines_arr[slot][i]) lv_obj_invalidate(ui->clock_lines_arr[slot][i]);
        }
    }
}

static void refresh_clock(thyme_ui_t *ui)
{
    if (ui->status_clock) {
        time_t now = time(NULL);
        struct tm tm_now;
        localtime_r(&now, &tm_now);
        char buf[sizeof(ui->clock_text)];
        size_t n = strftime(buf, sizeof(buf), ui->theme->status.clock_format, &tm_now);
        if (n == 0) snprintf(buf, sizeof(buf), "%02d:%02d", tm_now.tm_hour, tm_now.tm_min);
        if (strcmp(buf, ui->clock_text) != 0) {
            snprintf(ui->clock_text, sizeof(ui->clock_text), "%s", buf);
            lv_label_set_text(ui->status_clock, ui->clock_text);
        }
    }
    refresh_clock_widget(ui);
}

static void clock_timer_cb(lv_timer_t *timer)
{
    refresh_clock(lv_timer_get_user_data(timer));
}

static void refresh_battery(thyme_ui_t *ui)
{
    if (!ui || !ui->status_battery) return;
    int pct = 0;
    bool charging = false;
    bool present = thyme_sys_battery(&pct, &charging);
    ui->battery_charging = charging;
    char buf[sizeof(ui->battery_text)];
    if (present) snprintf(buf, sizeof(buf), "%d%%", pct);
    else buf[0] = '\0';
    if (strcmp(buf, ui->battery_text) != 0) {
        snprintf(ui->battery_text, sizeof(ui->battery_text), "%s", buf);
        lv_label_set_text(ui->status_battery, ui->battery_text);
    }
    if (ui->status_battery_icon) {
        show_if(ui->status_battery_icon, present);
        if (present && ui->status_battery_fill) {
            int max_w = ui->battery_fill_max > 0 ? ui->battery_fill_max : 1;
            int fw = (max_w * pct + 50) / 100;
            if (fw < 1 && pct > 0) fw = 1;
            if (fw > max_w) fw = max_w;
            lv_obj_set_width(ui->status_battery_fill, fw);
            lv_obj_set_style_bg_color(ui->status_battery_fill,
                to_lv_color(charging ? ui->theme->palette.accent : ui->theme->status.text), 0);
        }
    }
}

static void battery_timer_cb(lv_timer_t *timer)
{
    refresh_battery(lv_timer_get_user_data(timer));
}

/* ------------------------------------------------------------------------- */
/* Forward declarations                                                      */
/* ------------------------------------------------------------------------- */

static void open_search(thyme_ui_t *ui);
static void close_search(thyme_ui_t *ui);
static void show_home_layer(thyme_ui_t *ui);
static void rebuild_recents(thyme_ui_t *ui, const thyme_task_t *tasks, int count);
static void rebuild_search_results(thyme_ui_t *ui);
static void open_picker(thyme_ui_t *ui);
static void close_picker(thyme_ui_t *ui);
static void picker_rebuild(thyme_ui_t *ui);
static void open_settings(thyme_ui_t *ui);
static void close_settings(thyme_ui_t *ui);
static void update_settings_labels(thyme_ui_t *ui);
static void status_bar_clicked_cb(lv_event_t *e);
static void status_bar_pressed_cb(lv_event_t *e);
static void status_bar_pressing_cb(lv_event_t *e);
static void status_bar_released_cb(lv_event_t *e);
static void status_bar_press_lost_cb(lv_event_t *e);
static void close_power_menu(thyme_ui_t *ui);
static void open_about(thyme_ui_t *ui);
static void close_about(thyme_ui_t *ui);
static void open_terminal(thyme_ui_t *ui);
static void close_terminal(thyme_ui_t *ui);
static void build_dock(thyme_ui_t *ui);
static void dock_remove_cb(lv_event_t *e);
static void keyboard_show(thyme_ui_t *ui);
static void keyboard_hide(thyme_ui_t *ui);
static void keyboard_rebuild(thyme_ui_t *ui);
static void layout_terminal_overlay(thyme_ui_t *ui);
static void layout_settings_overlay(thyme_ui_t *ui, bool fullscreen);
static void layout_theme_picker(thyme_ui_t *ui, bool fullscreen);
static void layout_about_overlay(thyme_ui_t *ui, bool fullscreen);

/* Route app tiles/search/widget taps: internal shell apps stay in-process,
 * everything else goes through the backend (X11 WM or fbdev handoff). */
bool thyme_ui_open_internal_app(thyme_ui_t *ui, const thyme_app_t *app)
{
    if (!ui || !app) return false;
    bool handled = true;
    if (strcmp(app->id, "about") == 0) open_about(ui);
    else if (strcmp(app->id, "themes") == 0) open_picker(ui);
    else if (strcmp(app->id, "settings") == 0) open_settings(ui);
    else if (strcmp(app->id, "terminal") == 0) open_terminal(ui);
    else handled = false;
    if (handled && ui->actions.record_recent_app) {
        ui->actions.record_recent_app(ui->actions.userdata, app);
    }
    return handled;
}

static void ui_open_app(thyme_ui_t *ui, const thyme_app_t *app)
{
    if (!ui || !app) return;
    if (thyme_ui_open_internal_app(ui, app)) return;
    add_notification(ui, "Opened", app->name);
    if (ui->actions.open_app) ui->actions.open_app(ui->actions.userdata, app);
}

static void ui_forget_internal_recent(thyme_ui_t *ui, const char *id)
{
    if (!ui || ui->suppress_recent_forget || !ui->actions.forget_recent_app) return;
    int idx = thyme_layout_app_index(ui->apps, id);
    if (idx >= 0) ui->actions.forget_recent_app(ui->actions.userdata, &ui->apps->apps[idx]);
}

/* Android-style virtual navigation bar sits above every overlay and below
 * nothing else: overlays reserve nav_h at the bottom for it. */
static int nav_height(const thyme_ui_t *ui)
{
    if (!ui->virtual_nav || !ui->theme->nav_bar.visible) return 0;
    return ui->theme->nav_bar.height;
}

static int dock_reserve_height(const thyme_ui_t *ui)
{
    const thyme_dock_theme_t *dk = &ui->theme->dock;
    int reserve = nav_height(ui);
    if (dk->visible) reserve += dk->height + (dk->floating ? 2 * dk->margin : 0);
    return reserve;
}

/* Internal apps follow the same per-app window contract as Xorg apps:
 * windowed apps sit below the status bar and above the virtual nav bar;
 * apps marked full screen cover both. */
static bool internal_app_fullscreen(const thyme_ui_t *ui, const char *id)
{
    if (!ui || !ui->apps || !id) return false;
    int idx = thyme_layout_app_index(ui->apps, id);
    if (idx < 0 || idx >= ui->apps->count) return false;
    return ui->apps->apps[idx].fullscreen;
}

static void layout_internal_app_overlay(thyme_ui_t *ui, lv_obj_t *overlay, bool fullscreen)
{
    if (!ui || !overlay) return;
    int top = 0;
    if (!fullscreen && ui->theme->status.visible) top = ui->theme->status.height;
    int bottom = fullscreen ? 0 : nav_height(ui);
    int h = ui->screen_h - top - bottom;
    if (h < S(60)) h = S(60);
    lv_obj_set_pos(overlay, 0, top);
    lv_obj_set_size(overlay, ui->screen_w, h);
    lv_obj_update_layout(overlay);
}

static void ui_apply_internal_app_chrome(thyme_ui_t *ui, bool fullscreen, bool nav_foreground)
{
    if (!ui) return;
    show_if(ui->home_layer, false);
    show_if(ui->dock, false);
    show_if(ui->status_bar, !fullscreen && ui->theme->status.visible);
    if (ui->nav_bar) {
        show_if(ui->nav_bar, !fullscreen);
        if (!fullscreen && nav_foreground) lv_obj_move_foreground(ui->nav_bar);
    }
}

static void ui_restore_shell_chrome(thyme_ui_t *ui)
{
    if (!ui) return;
    show_if(ui->home_layer, true);
    show_if(ui->status_bar, ui->theme->status.visible);
    if (ui->nav_bar) show_if(ui->nav_bar, true);
    show_if(ui->dock, ui->theme->dock.visible && !ui->app_active);
}

/* ------------------------------------------------------------------------- */
/* Widgets                                                                   */
/* ------------------------------------------------------------------------- */

static lv_obj_t *make_clock_widget(thyme_ui_t *ui, lv_obj_t *parent, const thyme_widget_t *w,
                                   int x, int y, int slot)
{
    if (slot < 0 || slot >= THYME_LAYOUT_SCREEN_MAX) slot = 0;
    lv_obj_t *box = plain_obj(parent);
    lv_obj_set_clickable(box, false);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w->size, w->size);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);

    lv_obj_t *dial = make_asset_image(ui, box, "clock_dial");
    if (dial) {
        const thyme_image_asset_t *a = thyme_theme_find_image(ui->theme, "clock_dial");
        if (a && a->width != w->size) {
            /* Scale the dial if the theme asks for a different diameter. */
            lv_obj_set_size(dial, w->size, w->size);
            lv_image_set_inner_align(dial, LV_IMAGE_ALIGN_STRETCH);
        }
        lv_obj_center(dial);
    } else {
        /* Fallback dial if the theme has no clock_dial image. */
        lv_obj_set_style_bg_color(box, to_lv_color(ui->theme->palette.surface_alt), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(box, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(box, S(3), 0);
        lv_obj_set_style_border_color(box, to_lv_color(ui->theme->palette.muted), 0);
    }

    int widths[3] = {
        w->size / 34 > 2 ? w->size / 34 : 2,
        w->size / 48 > 2 ? w->size / 48 : 2,
        w->size / 100 > 1 ? w->size / 100 : 1,
    };
    thyme_color_t colors[3] = {w->hand_color, w->hand_color, w->second_color};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *line = lv_line_create(box);
        lv_obj_remove_style_all(line);
        lv_obj_set_size(line, w->size, w->size);
        lv_obj_set_pos(line, 0, 0);
        lv_obj_set_style_line_width(line, widths[i], 0);
        lv_obj_set_style_line_color(line, to_lv_color(colors[i]), 0);
        lv_obj_set_style_line_rounded(line, true, 0);
        lv_obj_set_scrollable(line, false);
        ui->clock_lines_arr[slot][i] = line;
    }
    /* Hub cap */
    lv_obj_t *hub = plain_obj(box);
    int hub_sz = S(8);
    if (hub_sz < 3) hub_sz = 3;
    lv_obj_set_size(hub, hub_sz, hub_sz);
    lv_obj_align(hub, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hub, to_lv_color(w->hub_color), 0);
    lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);

    ui->clock_widgets[slot] = box;
    ui->clock_sizes_arr[slot] = w->size;
    ui->has_clock_widget = true;
    refresh_clock_widget(ui);
    clock_widget_update_slot(ui, slot);
    return box;
}

static void search_widget_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    if (ui->suppress_tile_click) {
        ui->suppress_tile_click = false;
        return;
    }
    open_search(ui);
}

static int make_search_widget(thyme_ui_t *ui, lv_obj_t *parent, const thyme_widget_t *w,
                              int x, int y, int width, int slot)
{
    if (slot < 0 || slot >= THYME_LAYOUT_SCREEN_MAX) slot = 0;
    lv_obj_t *bar = plain_obj(parent);
    ui->search_widgets[slot] = bar;
    lv_obj_set_pos(bar, x, y);
    lv_obj_set_size(bar, width, w->size);
    lv_obj_set_style_radius(bar, w->radius, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x080b0f), 0);
    lv_obj_set_style_bg_opa(bar, pct_opa(72), 0);
    lv_obj_set_style_border_width(bar, S(1), 0);
    lv_obj_set_style_border_color(bar, to_lv_color(ui->theme->palette.muted), 0);
    lv_obj_set_style_border_opa(bar, LV_OPA_40, 0);
    lv_obj_set_style_pad_left(bar, S(12), 0);
    lv_obj_set_style_pad_right(bar, S(10), 0);
    lv_obj_set_clickable(bar, true);
    lv_obj_set_event_bubble(bar, true);

    int icon_px = S((w->size >= S(30)) ? 26 : 20);
    const thyme_image_asset_t *icon = thyme_theme_find_icon(ui->theme, "search");
    if (icon) {
        lv_image_dsc_t *dsc = get_asset_image(ui, icon);
        if (dsc) {
            lv_obj_t *img = lv_image_create(bar);
            lv_image_set_src(img, dsc);
            lv_obj_set_size(img, icon_px, icon_px);
            lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
            lv_obj_align(img, LV_ALIGN_LEFT_MID, 0, 0);
        }
    }
    lv_obj_t *label = make_label(bar, "Search apps", pick_font(12), ui->theme->palette.on_surface);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, icon ? icon_px + S(8) : 0, 0);
    lv_obj_add_event_cb(bar, search_widget_cb, LV_EVENT_CLICKED, ui);
    return w->size;
}

/* ------------------------------------------------------------------------- */
/* Launcher cells                                                            */
/* ------------------------------------------------------------------------- */

static void tile_clicked_cb(lv_event_t *e)
{
    tile_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    if (ctx->ui->suppress_tile_click) {
        ctx->ui->suppress_tile_click = false;
        return;
    }
    if (ctx->app) ui_open_app(ctx->ui, ctx->app);
}

static void tile_long_pressed_cb(lv_event_t *e)
{
    tile_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    ui->suppress_tile_click = true;
    ui->suppress_home_long_press = true;
    open_page_edit(ui, ui->layout.current);
}

static uint8_t *decode_xpm_rgba_file(const char *path, int *out_w, int *out_h)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || sz > 512 * 1024) { fclose(f); return NULL; }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';

    char *strings[1024];
    int ns = 0;
    const char *p = strchr(buf, '{');
    if (!p) { free(buf); return NULL; }
    p++;
    while (*p && ns < 1024) {
        while (*p && *p != '"' && *p != '}') p++;
        if (*p != '"') break;
        p++;
        const char *start = p;
        while (*p && *p != '"') p++;
        if (*p != '"') break;
        size_t len = (size_t)(p - start);
        char *s = malloc(len + 1);
        if (!s) break;
        memcpy(s, start, len);
        s[len] = '\0';
        strings[ns++] = s;
        p++;
    }
    if (ns < 1) { for (int i = 0; i < ns; i++) free(strings[i]); free(buf); return NULL; }
    int w = 0, h = 0, ncolors = 0, cpp = 0;
    if (sscanf(strings[0], "%d %d %d %d", &w, &h, &ncolors, &cpp) != 4 ||
        w <= 0 || h <= 0 || w > 256 || h > 256 || ncolors <= 0 || ncolors > 512 ||
        cpp < 1 || cpp > 4 || ns < 1 + ncolors + h) {
        for (int i = 0; i < ns; i++) free(strings[i]);
        free(buf);
        return NULL;
    }
    typedef struct { unsigned char key[8]; uint8_t rgba[4]; } xpm_color_t;
    xpm_color_t *colors = calloc((size_t)ncolors, sizeof(xpm_color_t));
    uint8_t *rgba = calloc((size_t)w * (size_t)h * 4U, 1);
    if (!colors || !rgba) {
        free(colors); free(rgba);
        for (int i = 0; i < ns; i++) free(strings[i]);
        free(buf);
        return NULL;
    }
    for (int i = 0; i < ncolors; i++) {
        const char *s = strings[1 + i];
        for (int k = 0; k < cpp && k < 8; k++) colors[i].key[k] = (unsigned char)s[k];
        const char *c = s + cpp;
        while (*c && *c != 'c') c++;
        if (*c == 'c') c++;
        while (*c == ' ' || *c == '\t') c++;
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (strncasecmp(c, "none", 4) == 0) {
            a = 0;
        } else if (c[0] == '#') {
            char hex[16];
            size_t n = 0;
            c++;
            while (*c && !isspace((unsigned char)*c) && n + 1 < sizeof(hex)) hex[n++] = *c++;
            hex[n] = '\0';
            unsigned long long v = strtoull(hex, NULL, 16);
            if (n == 6) { r = (uint8_t)((v >> 16) & 0xff); g = (uint8_t)((v >> 8) & 0xff); b = (uint8_t)(v & 0xff); }
            else if (n == 12) { r = (uint8_t)((v >> 40) & 0xff); g = (uint8_t)((v >> 20) & 0xff); b = (uint8_t)((v >> 8) & 0xff); }
            else if (n == 3) { r = (uint8_t)(((v >> 8) & 15) * 17); g = (uint8_t)(((v >> 4) & 15) * 17); b = (uint8_t)((v & 15) * 17); }
        } else if (strncasecmp(c, "white", 5) == 0) { r = g = b = 255; }
        else if (strncasecmp(c, "black", 5) == 0) { r = g = b = 0; }
        else if (strncasecmp(c, "gray", 4) == 0 || strncasecmp(c, "grey", 4) == 0) { r = g = b = 128; }
        colors[i].rgba[0] = r; colors[i].rgba[1] = g; colors[i].rgba[2] = b; colors[i].rgba[3] = a;
    }
    for (int y = 0; y < h; y++) {
        const char *s = strings[1 + ncolors + y];
        for (int x = 0; x < w; x++) {
            const unsigned char *key = (const unsigned char *)(s + (size_t)x * (size_t)cpp);
            int ci = -1;
            for (int i = 0; i < ncolors; i++) {
                bool match = true;
                for (int k = 0; k < cpp; k++) {
                    if (colors[i].key[k] != key[k]) { match = false; break; }
                }
                if (match) { ci = i; break; }
            }
            if (ci >= 0) memcpy(rgba + ((size_t)y * (size_t)w + (size_t)x) * 4U, colors[ci].rgba, 4);
        }
    }
    free(colors);
    for (int i = 0; i < ns; i++) free(strings[i]);
    free(buf);
    *out_w = w;
    *out_h = h;
    return rgba;
}

static lv_obj_t *make_palette_tile(thyme_ui_t *ui, lv_obj_t *parent, int size)
{
    const thyme_palette_t *pal = &ui->theme->palette;
    lv_obj_t *tile = plain_obj(parent);
    lv_obj_set_clickable(tile, false);
    lv_obj_set_size(tile, size, size);
    lv_obj_set_style_radius(tile, size / 5 > 2 ? size / 5 : 2, 0);
    lv_obj_set_style_bg_color(tile, to_lv_color(pal->surface_alt), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(tile, S(1), 0);
    lv_obj_set_style_border_color(tile, to_lv_color(pal->accent), 0);
    lv_obj_set_style_border_opa(tile, LV_OPA_50, 0);
    lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return tile;
}

static lv_image_dsc_t *get_custom_app_icon(thyme_ui_t *ui, const thyme_app_t *app)
{
    if (!ui || !app || !app->icon_path[0]) return NULL;
    for (int i = 0; i < ui->custom_icon_count; i++) {
        if (ui->custom_icons[i].app == app) return &ui->custom_icons[i].dsc;
    }
    if (ui->custom_icon_count >= THYME_APP_MAX) return NULL;
    int w = 0, h = 0;
    uint8_t *rgba = NULL;
    bool rgba_from_lv = false;
    size_t plen = strlen(app->icon_path);
    if (plen >= 4 && strcasecmp(app->icon_path + plen - 4, ".xpm") == 0) {
        rgba = decode_xpm_rgba_file(app->icon_path, &w, &h);
    }
#if LV_USE_LODEPNG
    else if (plen >= 4 && strcasecmp(app->icon_path + plen - 4, ".png") == 0) {
        /* LVGL's lodepng file helpers go through lv_fs, which has no driver
         * in this app; read the PNG ourselves and decode from memory. */
        FILE *f = fopen(app->icon_path, "rb");
        if (f) {
            long sz = -1;
            if (fseek(f, 0, SEEK_END) == 0) {
                sz = ftell(f);
                rewind(f);
            }
            if (sz > 0 && sz < 4 * 1024 * 1024) {
                unsigned char *buf = malloc((size_t)sz);
                if (buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
                    unsigned uw = 0, uh = 0;
                    unsigned char *png = NULL;
                    if (lodepng_decode32(&png, &uw, &uh, buf, (size_t)sz) == 0 && png) {
                        rgba = (uint8_t *)png;
                        rgba_from_lv = true;
                        w = (int)uw;
                        h = (int)uh;
                    }
                }
                free(buf);
            }
            fclose(f);
        }
    }
#endif
    if (!rgba || w <= 0 || h <= 0) return NULL;
    const int target = S(36);
    float sc = (float)target / (float)(w > h ? w : h);
    int dw = (int)((float)w * sc + 0.5f);
    int dh = (int)((float)h * sc + 0.5f);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    int ox = (target - dw) / 2;
    int oy = (target - dh) / 2;
    uint8_t *argb = calloc((size_t)target * (size_t)target * 4U, 1);
    if (!argb) {
        if (rgba_from_lv) lv_free(rgba); else free(rgba);
        return NULL;
    }
    for (int y = 0; y < dh; y++) {
        int sy = (int)((float)y / sc);
        if (sy >= h) sy = h - 1;
        for (int x = 0; x < dw; x++) {
            int sx = (int)((float)x / sc);
            if (sx >= w) sx = w - 1;
            const uint8_t *sp = rgba + ((size_t)sy * (size_t)w + (size_t)sx) * 4U;
            uint8_t *dp = argb + ((size_t)(oy + y) * (size_t)target + (size_t)(ox + x)) * 4U;
            dp[0] = sp[2]; /* B */
            dp[1] = sp[1]; /* G */
            dp[2] = sp[0]; /* R */
            dp[3] = sp[3]; /* A */
        }
    }
    if (rgba_from_lv) lv_free(rgba); else free(rgba);
    custom_icon_t *slot = &ui->custom_icons[ui->custom_icon_count++];
    slot->app = app;
    slot->data = argb;
    memset(&slot->dsc, 0, sizeof(slot->dsc));
    slot->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    slot->dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
    slot->dsc.header.w = target;
    slot->dsc.header.h = target;
    slot->dsc.header.stride = target * 4;
    slot->dsc.data_size = target * target * 4;
    slot->dsc.data = argb;
    return &slot->dsc;
}

static lv_obj_t *make_icon_or_glyph(thyme_ui_t *ui, lv_obj_t *parent, const thyme_app_t *app,
                                    int font_size, thyme_color_t glyph_color, bool color_from_app)
{
    /* .desktop-supplied PNG/XPM icon sits in front of a palette-derived
     * rounded box with an accent border. */
    lv_image_dsc_t *custom = get_custom_app_icon(ui, app);
    if (custom) {
        lv_obj_t *tile = make_palette_tile(ui, parent, S(48));
        lv_obj_t *img = lv_image_create(tile);
        lv_image_set_src(img, custom);
        lv_obj_set_scrollable(img, false);
        lv_obj_set_clickable(img, false);
        lv_obj_center(img);
        return tile;
    }
    const thyme_image_asset_t *icon = thyme_theme_find_icon(ui->theme, app->icon);
    if (icon) {
        lv_image_dsc_t *dsc = get_asset_image(ui, icon);
        if (dsc) {
            lv_obj_t *img = lv_image_create(parent);
            lv_image_set_src(img, dsc);
            lv_obj_set_size(img, S(icon->width), S(icon->height));
            lv_obj_set_scrollable(img, false);
            return img;
        }
    }
    lv_obj_t *tile = make_palette_tile(ui, parent, S(48));
    thyme_color_t c = glyph_color;
    if (color_from_app && app->has_color) c = app->color;
    lv_obj_t *glyph = make_label(tile, app->glyph, pick_font(font_size), c);
    lv_obj_set_style_text_align(glyph, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(glyph);
    return tile;
}

static void drawer_drag_long_cb(lv_event_t *e);
static void drawer_drag_event_cb(lv_event_t *e);

static lv_obj_t *make_app_cell(thyme_ui_t *ui, lv_obj_t *parent, int app_idx, int cell_w,
                               int cell_h, bool drawer)
{
    const thyme_theme_t *t = ui->theme;
    const thyme_launcher_theme_t *ln = &t->launcher;
    const thyme_app_t *app = &ui->apps->apps[app_idx];
    tile_ctx_t *ctx = drawer ? &ui->drawer_tile_ctx[app_idx] : &ui->tile_ctx[app_idx];
    ctx->ui = ui;
    ctx->app = app;

    lv_obj_t *obj = plain_obj(parent);
    lv_obj_set_clickable(obj, true);
    lv_obj_set_event_bubble(obj, true);
    lv_obj_set_style_pad_all(obj, S(2), 0);
    lv_obj_set_style_pad_row(obj, S(2), 0);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    if (ln->style == THYME_LAUNCHER_ICONS) {
        lv_obj_set_size(obj, cell_w, cell_h);
        lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
        lv_obj_set_style_radius(obj, ln->tile_radius, 0);
        lv_obj_set_style_bg_color(obj, to_lv_color(ln->tile_pressed), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(obj, LV_OPA_50, LV_STATE_PRESSED);

        make_icon_or_glyph(ui, obj, app, ln->glyph_font_size, ln->label, false);
        lv_obj_t *name = make_label(obj, app->name, pick_font(ln->label_font_size), ln->label);
        lv_obj_set_width(name, cell_w - S(4));
        lv_obj_set_height(name, S(16));
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        if (drawer) {
            lv_obj_add_event_cb(obj, tile_clicked_cb, LV_EVENT_CLICKED, ctx);
            lv_obj_add_event_cb(obj, drawer_drag_long_cb, LV_EVENT_LONG_PRESSED, ctx);
            lv_obj_add_event_cb(obj, drawer_drag_event_cb, LV_EVENT_PRESSING, ctx);
            lv_obj_add_event_cb(obj, drawer_drag_event_cb, LV_EVENT_RELEASED, ctx);
            lv_obj_add_event_cb(obj, drawer_drag_event_cb, LV_EVENT_PRESS_LOST, ctx);
        } else {
            if (ui->actions.open_app) lv_obj_add_event_cb(obj, tile_clicked_cb, LV_EVENT_CLICKED, ctx);
            lv_obj_add_event_cb(obj, tile_long_pressed_cb, LV_EVENT_LONG_PRESSED, ctx);
        }
        return obj;
    }

    lv_obj_set_size(obj, cell_w, cell_w);
    bool tiled = ln->style == THYME_LAUNCHER_TILE;
    lv_obj_set_style_bg_color(obj, to_lv_color(app->has_color ? app->color : ln->tile), 0);
    lv_obj_set_style_bg_opa(obj, tiled ? pct_opa(ln->tile_opacity) : LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(obj, ln->tile_radius, 0);
    if (tiled && ln->tile_shadow) {
        lv_obj_set_style_shadow_width(obj, S(8), 0);
        lv_obj_set_style_shadow_offset_x(obj, 0, 0);
        lv_obj_set_style_shadow_offset_y(obj, S(3), 0);
        lv_obj_set_style_shadow_color(obj, lv_color_black(), 0);
        lv_obj_set_style_shadow_opa(obj, LV_OPA_30, 0);
    }
    lv_obj_set_style_bg_color(obj, to_lv_color(ln->tile_pressed), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(obj, tiled ? LV_OPA_COVER : pct_opa(25), LV_STATE_PRESSED);

    thyme_color_t glyph_color = ln->label;
    if (!tiled) glyph_color = app->has_color ? app->color : t->palette.accent;
    lv_obj_t *glyph = make_label(obj, app->glyph, pick_font(ln->glyph_font_size), glyph_color);
    lv_obj_set_style_text_align(glyph, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *name = make_label(obj, app->name, pick_font(ln->label_font_size), ln->label);
    lv_obj_set_width(name, cell_w - S(8));
    lv_obj_set_height(name, S(16));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);

    if (drawer) {
        lv_obj_add_event_cb(obj, tile_clicked_cb, LV_EVENT_CLICKED, ctx);
        lv_obj_add_event_cb(obj, drawer_drag_long_cb, LV_EVENT_LONG_PRESSED, ctx);
        lv_obj_add_event_cb(obj, drawer_drag_event_cb, LV_EVENT_PRESSING, ctx);
        lv_obj_add_event_cb(obj, drawer_drag_event_cb, LV_EVENT_RELEASED, ctx);
        lv_obj_add_event_cb(obj, drawer_drag_event_cb, LV_EVENT_PRESS_LOST, ctx);
    } else {
        if (ui->actions.open_app) lv_obj_add_event_cb(obj, tile_clicked_cb, LV_EVENT_CLICKED, ctx);
        lv_obj_add_event_cb(obj, tile_long_pressed_cb, LV_EVENT_LONG_PRESSED, ctx);
    }
    return obj;
}

static int dynamic_grid_cols(const thyme_ui_t *ui, int width)
{
    const thyme_launcher_theme_t *ln = &ui->theme->launcher;
    int base_cols = ln->columns > 0 ? ln->columns : 4;
    if (width <= 0) return base_cols;
    /* Square cells: use the theme's cell/icon height as the minimum cell side
     * so a phone keeps its familiar 4 columns while a tablet fills its width
     * with as many icons as fit. */
    int min_side = ln->cell_height > 0 ? ln->cell_height : 76;
    int icon_side = S(ln->icon_size > 0 ? ln->icon_size : 48) + S(24);
    if (icon_side > min_side) min_side = icon_side;
    if (min_side < S(48)) min_side = S(48);
    int inner = width - 2 * ln->padding;
    int cols = (inner + ln->gap) / (min_side + ln->gap);
    if (cols < base_cols) cols = base_cols;
    if (cols < 1) cols = 1;
    if (cols > THYME_LAYOUT_APP_MAX) cols = THYME_LAYOUT_APP_MAX;
    return cols;
}

static int launcher_columns(const thyme_ui_t *ui)
{
    return dynamic_grid_cols(ui, ui->screen_w);
}

static int grid_cell_width_cols(const thyme_ui_t *ui, int screen_w, int cols)
{
    const thyme_launcher_theme_t *ln = &ui->theme->launcher;
    if (cols < 1) cols = 1;
    int inner = screen_w - 2 * ln->padding;
    int cw = (inner - ln->gap * (cols - 1)) / cols;
    return cw < 24 ? 24 : cw;
}

static int grid_cell_width(const thyme_ui_t *ui, int screen_w)
{
    return grid_cell_width_cols(ui, screen_w, launcher_columns(ui));
}

static void themes_cell_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    if (ui->suppress_tile_click) {
        ui->suppress_tile_click = false;
        return;
    }
    open_picker(ui);
}

static void settings_cell_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    if (ui->suppress_tile_click) {
        ui->suppress_tile_click = false;
        return;
    }
    open_settings(ui);
}

/* Built-in drawer/home cells: Themes and Settings (not entries in apps.json). */
static lv_obj_t *make_builtin_cell(thyme_ui_t *ui, lv_obj_t *parent, int cell_w, int cell_h,
                                   const char *icon_key, const char *fallback_glyph, const char *label,
                                   lv_event_cb_t cb)
{
    const thyme_launcher_theme_t *ln = &ui->theme->launcher;
    lv_obj_t *obj = plain_obj(parent);
    lv_obj_set_size(obj, cell_w, cell_h);
    lv_obj_set_clickable(obj, true);
    lv_obj_set_event_bubble(obj, true);
    lv_obj_set_style_pad_all(obj, S(2), 0);
    lv_obj_set_style_pad_row(obj, S(2), 0);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (ln->style == THYME_LAUNCHER_TILE) {
        lv_obj_set_style_bg_color(obj, to_lv_color(ln->tile), 0);
        lv_obj_set_style_bg_opa(obj, pct_opa(ln->tile_opacity), 0);
        lv_obj_set_style_radius(obj, ln->tile_radius, 0);
        if (ln->tile_shadow) {
            lv_obj_set_style_shadow_width(obj, S(8), 0);
            lv_obj_set_style_shadow_offset_x(obj, 0, 0);
            lv_obj_set_style_shadow_offset_y(obj, S(3), 0);
            lv_obj_set_style_shadow_color(obj, lv_color_black(), 0);
            lv_obj_set_style_shadow_opa(obj, LV_OPA_30, 0);
        }
        lv_obj_set_style_bg_color(obj, to_lv_color(ln->tile_pressed), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_STATE_PRESSED);
    } else {
        lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
        lv_obj_set_style_radius(obj, ln->tile_radius, 0);
        lv_obj_set_style_bg_color(obj, to_lv_color(ln->tile_pressed), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(obj, LV_OPA_50, LV_STATE_PRESSED);
    }

    bool has_icon = false;
    const thyme_image_asset_t *icon = thyme_theme_find_icon(ui->theme, icon_key);
    if (icon) {
        lv_image_dsc_t *dsc = get_asset_image(ui, icon);
        if (dsc) {
            lv_obj_t *img = lv_image_create(obj);
            lv_image_set_src(img, dsc);
            lv_obj_set_size(img, S(icon->width), S(icon->height));
            lv_obj_set_clickable(img, false);
            has_icon = true;
        }
    }
    if (!has_icon) {
        lv_obj_t *gl = make_label(obj, fallback_glyph, pick_font(ln->glyph_font_size), ln->label);
        lv_obj_set_style_text_align(gl, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_t *name = make_label(obj, label, pick_font(ln->label_font_size), ln->label);
    lv_obj_set_width(name, cell_w - S(4));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, ui);
    return obj;
}


/* ------------------------------------------------------------------------- */
/* Launcher, widgets, drawer                                                 */
/* ------------------------------------------------------------------------- */

static uint8_t *wallpaper_cover_fit(const uint8_t *src, int sw, int sh, int dw, int dh)
{
    if (!src || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return NULL;
    int crop_x = 0, crop_y = 0, crop_w = sw, crop_h = sh;
    if ((int64_t)sw * dh > (int64_t)dw * sh) {
        crop_w = (int)((int64_t)sh * dw / dh);
        if (crop_w < 1) crop_w = 1;
        if (crop_w > sw) crop_w = sw;
        crop_x = (sw - crop_w) / 2;
    } else if ((int64_t)sw * dh < (int64_t)dw * sh) {
        crop_h = (int)((int64_t)sw * dh / dw);
        if (crop_h < 1) crop_h = 1;
        if (crop_h > sh) crop_h = sh;
        crop_y = (sh - crop_h) / 2;
    }
    int *xmap = malloc((size_t)dw * sizeof(int));
    int *ymap = malloc((size_t)dh * sizeof(int));
    uint16_t *out = malloc((size_t)dw * (size_t)dh * 2U);
    if (!xmap || !ymap || !out) {
        free(xmap); free(ymap); free(out);
        return NULL;
    }
    for (int x = 0; x < dw; x++) {
        int sx = crop_x + (int)(((int64_t)(2 * x + 1) * crop_w) / (2 * dw));
        if (sx < crop_x) sx = crop_x;
        if (sx >= crop_x + crop_w) sx = crop_x + crop_w - 1;
        xmap[x] = sx;
    }
    for (int y = 0; y < dh; y++) {
        int sy = crop_y + (int)(((int64_t)(2 * y + 1) * crop_h) / (2 * dh));
        if (sy < crop_y) sy = crop_y;
        if (sy >= crop_y + crop_h) sy = crop_y + crop_h - 1;
        ymap[y] = sy;
    }
    const uint16_t *sp = (const uint16_t *)src;
    uint16_t *dp = out;
    for (int y = 0; y < dh; y++) {
        const uint16_t *srow = sp + (size_t)ymap[y] * (size_t)sw;
        uint16_t *drow = dp + (size_t)y * (size_t)dw;
        for (int x = 0; x < dw; x++) drow[x] = srow[xmap[x]];
    }
    free(xmap);
    free(ymap);
    return (uint8_t *)out;
}

static void load_wallpaper(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *scr = ui->screen;

    lv_obj_set_style_bg_color(scr, to_lv_color(t->wallpaper.top), 0);
    lv_obj_set_style_bg_grad_color(scr, to_lv_color(t->wallpaper.bottom), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    if (t->wallpaper.type == THYME_WALLPAPER_GRADIENT) {
        lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    } else if (t->wallpaper.type == THYME_WALLPAPER_IMAGE) {
        lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
        int w = t->wallpaper.image_width;
        int h = t->wallpaper.image_height;
        size_t size = (size_t)w * (size_t)h * 2U;
        FILE *f = fopen(t->wallpaper.image_path, "rb");
        if (!f) {
            THYME_LOG_WARN("cannot open wallpaper '%s'; using gradient", t->wallpaper.image_path);
            return;
        }
        uint8_t *data = malloc(size);
        if (!data) {
            fclose(f);
            THYME_LOG_WARN("out of memory loading wallpaper; using gradient");
            return;
        }
        size_t got = fread(data, 1, size, f);
        fclose(f);
        if (got != size) {
            free(data);
            THYME_LOG_WARN("short read on wallpaper '%s'; using gradient", t->wallpaper.image_path);
            return;
        }
        if (w != ui->screen_w || h != ui->screen_h) {
            uint8_t *scaled = wallpaper_cover_fit(data, w, h, ui->screen_w, ui->screen_h);
            if (scaled) {
                free(data);
                data = scaled;
                w = ui->screen_w;
                h = ui->screen_h;
                size = (size_t)w * (size_t)h * 2U;
            }
        }
        ui->wallpaper_data = data;
        memset(&ui->wallpaper_dsc, 0, sizeof(ui->wallpaper_dsc));
        ui->wallpaper_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        ui->wallpaper_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        ui->wallpaper_dsc.header.w = (uint32_t)w;
        ui->wallpaper_dsc.header.h = (uint32_t)h;
        ui->wallpaper_dsc.header.stride = (uint32_t)(w * 2);
        ui->wallpaper_dsc.data_size = (uint32_t)size;
        ui->wallpaper_dsc.data = data;

        ui->wallpaper_img = lv_image_create(scr);
        lv_image_set_src(ui->wallpaper_img, &ui->wallpaper_dsc);
        lv_obj_set_size(ui->wallpaper_img, w, h);
        lv_obj_align(ui->wallpaper_img, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_scrollable(ui->wallpaper_img, false);
    }
}

static void ensure_edit_wallpaper(thyme_ui_t *ui)
{
    if (!ui || ui->edit_wall_data || !ui->wallpaper_data) return;
    int sw = (int)ui->wallpaper_dsc.header.w;
    int sh = (int)ui->wallpaper_dsc.header.h;
    int cw = ui->edit_card_w;
    int ch = ui->edit_card_h;
    if (sw <= 0 || sh <= 0) return;
    uint16_t *src = (uint16_t *)ui->wallpaper_data;
    uint16_t *dst = malloc((size_t)cw * (size_t)ch * 2U);
    if (!dst) return;
    for (int y = 0; y < ch; y++) {
        int sy = y * sh / ch;
        for (int x = 0; x < cw; x++) {
            int sx = x * sw / cw;
            dst[y * cw + x] = src[sy * sw + sx];
        }
    }
    memset(&ui->edit_wall_dsc, 0, sizeof(ui->edit_wall_dsc));
    ui->edit_wall_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    ui->edit_wall_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    ui->edit_wall_dsc.header.w = (uint32_t)cw;
    ui->edit_wall_dsc.header.h = (uint32_t)ch;
    ui->edit_wall_dsc.header.stride = (uint32_t)(cw * 2);
    ui->edit_wall_dsc.data_size = (uint32_t)(cw * ch * 2);
    ui->edit_wall_dsc.data = (uint8_t *)dst;
    ui->edit_wall_data = (uint8_t *)dst;
}

static void edit_free_background(thyme_ui_t *ui)
{
    free(ui->edit_bg_pixels);
    ui->edit_bg_pixels = NULL;
    ui->edit_bg_w = 0;
    ui->edit_bg_h = 0;
}

static void edit_build_background(thyme_ui_t *ui)
{
    edit_free_background(ui);
    thyme_carousel_gl_invalidate(ui ? ui->edit_gl : NULL);
    if (!ui || !ui->theme->editor.blur_background || !ui->wallpaper_data) return;
    int dw = ui->edit_view_w, dh = ui->edit_view_h;
    if (dw <= 0 || dh <= 0) return;
    int sw = (int)ui->wallpaper_dsc.header.w;
    int sh = (int)ui->wallpaper_dsc.header.h;
    if (sw <= 0 || sh <= 0) return;
    enum { GW = 32, GH = 32 };
    int gr = GH * dw / dh;
    if (gr < 8) gr = 8;
    if (gr > 64) gr = 64;
    int gw = GW, gh = gr;
    int *sum_r = calloc((size_t)gw * (size_t)gh, sizeof(int));
    int *sum_g = calloc((size_t)gw * (size_t)gh, sizeof(int));
    int *sum_b = calloc((size_t)gw * (size_t)gh, sizeof(int));
    int *cnt = calloc((size_t)gw * (size_t)gh, sizeof(int));
    if (!sum_r || !sum_g || !sum_b || !cnt) {
        free(sum_r); free(sum_g); free(sum_b); free(cnt);
        return;
    }
    const uint16_t *src = (const uint16_t *)ui->wallpaper_data;
    for (int y = 0; y < sh; y++) {
        int gy = y * gh / sh;
        for (int x = 0; x < sw; x++) {
            int gx = x * gw / sw;
            uint16_t p = src[y * sw + x];
            int idx = gy * gw + gx;
            sum_r[idx] += (p >> 11) & 31;
            sum_g[idx] += (p >> 5) & 63;
            sum_b[idx] += p & 31;
            cnt[idx]++;
        }
    }
    float *fr = calloc((size_t)gw * gh, sizeof(float));
    float *fg = calloc((size_t)gw * gh, sizeof(float));
    float *fb = calloc((size_t)gw * gh, sizeof(float));
    float *tr = calloc((size_t)gw * gh, sizeof(float));
    float *tg = calloc((size_t)gw * gh, sizeof(float));
    float *tb = calloc((size_t)gw * gh, sizeof(float));
    if (!fr || !fg || !fb || !tr || !tg || !tb) {
        free(sum_r); free(sum_g); free(sum_b); free(cnt);
        free(fr); free(fg); free(fb); free(tr); free(tg); free(tb);
        return;
    }
    for (int i = 0; i < gw * gh; i++) {
        int c = cnt[i] > 0 ? cnt[i] : 1;
        fr[i] = (float)sum_r[i] / (float)c;
        fg[i] = (float)sum_g[i] / (float)c;
        fb[i] = (float)sum_b[i] / (float)c;
    }
    free(sum_r); free(sum_g); free(sum_b); free(cnt);
    /* Two separable box-blur passes on the tiny wallpaper grid. */
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < gh; y++) {
            for (int x = 0; x < gw; x++) {
                float ar = 0, ag = 0, ab = 0;
                int n = 0;
                for (int d = -2; d <= 2; d++) {
                    int xx = x + d;
                    if (xx < 0) xx = 0;
                    if (xx >= gw) xx = gw - 1;
                    int i = y * gw + xx;
                    ar += fr[i]; ag += fg[i]; ab += fb[i]; n++;
                }
                int i = y * gw + x;
                tr[i] = ar / n; tg[i] = ag / n; tb[i] = ab / n;
            }
        }
        for (int y = 0; y < gh; y++) {
            for (int x = 0; x < gw; x++) {
                float ar = 0, ag = 0, ab = 0;
                int n = 0;
                for (int d = -2; d <= 2; d++) {
                    int yy = y + d;
                    if (yy < 0) yy = 0;
                    if (yy >= gh) yy = gh - 1;
                    int i = yy * gw + x;
                    ar += tr[i]; ag += tg[i]; ab += tb[i]; n++;
                }
                int i = y * gw + x;
                fr[i] = ar / n; fg[i] = ag / n; fb[i] = ab / n;
            }
        }
    }
    free(tr); free(tg); free(tb);

    uint16_t *out = malloc((size_t)dw * (size_t)dh * 2U);
    if (!out) {
        free(fr); free(fg); free(fb);
        return;
    }
    int dim = ui->theme->editor.background_dim;
    if (dim < 0) dim = 0;
    if (dim > 90) dim = 90;
    int bright = 100 - dim;
    for (int y = 0; y < dh; y++) {
        float fy = (float)y * (float)(gh - 1) / (float)(dh > 1 ? dh - 1 : 1);
        int y0 = (int)fy;
        int y1 = y0 + 1 < gh ? y0 + 1 : gh - 1;
        float wy = fy - (float)y0;
        for (int x = 0; x < dw; x++) {
            float fx = (float)x * (float)(gw - 1) / (float)(dw > 1 ? dw - 1 : 1);
            int x0 = (int)fx;
            int x1 = x0 + 1 < gw ? x0 + 1 : gw - 1;
            float wx = fx - (float)x0;
            int i00 = y0 * gw + x0, i10 = y0 * gw + x1;
            int i01 = y1 * gw + x0, i11 = y1 * gw + x1;
            float r = (fr[i00] * (1 - wx) + fr[i10] * wx) * (1 - wy) +
                      (fr[i01] * (1 - wx) + fr[i11] * wx) * wy;
            float g = (fg[i00] * (1 - wx) + fg[i10] * wx) * (1 - wy) +
                      (fg[i01] * (1 - wx) + fg[i11] * wx) * wy;
            float b = (fb[i00] * (1 - wx) + fb[i10] * wx) * (1 - wy) +
                      (fb[i01] * (1 - wx) + fb[i11] * wx) * wy;
            int ri = (int)(r * (float)bright / 100.0f);
            int gi = (int)(g * (float)bright / 100.0f);
            int bi = (int)(b * (float)bright / 100.0f);
            if (ri < 0) ri = 0;
            if (ri > 31) ri = 31;
            if (gi < 0) gi = 0;
            if (gi > 63) gi = 63;
            if (bi < 0) bi = 0;
            if (bi > 31) bi = 31;
            out[y * dw + x] = (uint16_t)((ri << 11) | (gi << 5) | bi);
        }
    }
    free(fr); free(fg); free(fb);
    ui->edit_bg_pixels = (uint8_t *)out;
    ui->edit_bg_w = dw;
    ui->edit_bg_h = dh;
}

static void widget_def_for(thyme_ui_t *ui, int type, thyme_widget_t *out)
{
    memset(out, 0, sizeof(*out));
    out->type = (thyme_widget_type_t)type;
    for (int i = 0; i < ui->theme->widget_count; i++) {
        if ((int)ui->theme->widgets[i].type == type) {
            *out = ui->theme->widgets[i];
            return;
        }
    }
    const thyme_palette_t *pal = &ui->theme->palette;
    if (type == THYME_WIDGET_CLOCK) {
        out->w_cells = 3;
        out->h_cells = 3;
        out->size = 180;
        out->hand_color = pal->on_background;
        out->second_color = pal->accent;
        out->hub_color = pal->surface_alt;
    } else {
        out->w_cells = 4;
        out->h_cells = 1;
        out->size = 34;
        out->radius = 17;
    }
}

static void fill_widget_state(thyme_ui_t *ui, thyme_widget_state_t *st)
{
    memset(st, 0, sizeof(*st));
    if (!ui) return;
    st->volume = ui->volume;
    st->wifi = ui->wifi_on;
    st->bluetooth = ui->bluetooth_on;
    st->wifi_available = ui->wifi_avail;
    st->bluetooth_available = ui->bluetooth_avail;
    int pct = 0;
    bool charging = false;
    st->battery_present = thyme_sys_battery(&pct, &charging);
    st->battery_percent = pct;
    st->charging = charging;
}

static int builtin_type_for_widget_id(const char *id)
{
    if (!id) return 0;
    if (strcmp(id, "clock") == 0) return THYME_WIDGET_CLOCK;
    if (strcmp(id, "search") == 0) return THYME_WIDGET_SEARCH;
    return 0;
}

static const char *widget_display_name(thyme_ui_t *ui, const char *id)
{
    if (!id) return "Widget";
    if (strcmp(id, "clock") == 0) return "Clock";
    if (strcmp(id, "search") == 0) return "Search";
    const thyme_widget_pkg_t *pkg = thyme_widget_find(&ui->widget_reg, id);
    return pkg ? pkg->name : id;
}

static void search_radius_for_height(thyme_widget_t *w, int height)
{
    if (!w || w->w_cells <= 0) return;
    int r = (w->radius * height + 17) / 34;
    int max_r = height / 2;
    if (r > max_r) r = max_r;
    if (r < 0) r = 0;
    w->radius = r;
}

static void widget_cell_span_id(thyme_ui_t *ui, const char *id, int cell_px,
                                int *span_w, int *span_h)
{
    int type = builtin_type_for_widget_id(id);
    if (type) {
        thyme_widget_t w;
        widget_def_for(ui, type, &w);
        if (w.w_cells > 0 && w.h_cells > 0) {
            *span_w = w.w_cells;
            *span_h = w.h_cells;
            return;
        }
        if (type == THYME_WIDGET_CLOCK) {
            int c = (w.size + cell_px - 1) / (cell_px > 0 ? cell_px : 1);
            if (c < 1) c = 1;
            *span_w = c;
            *span_h = c;
        } else {
            *span_w = 4;
            int r = (w.size + cell_px - 1) / (cell_px > 0 ? cell_px : 1);
            if (r < 1) r = 1;
            *span_h = r;
        }
        return;
    }
    const thyme_widget_pkg_t *pkg = thyme_widget_find(&ui->widget_reg, id);
    if (pkg) {
        *span_w = pkg->w_cells;
        *span_h = pkg->h_cells;
        return;
    }
    *span_w = 1;
    *span_h = 1;
}

static lv_image_dsc_t *widget_load_image(thyme_ui_t *ui, const thyme_widget_pkg_t *pkg,
                                         const thyme_widget_element_t *el)
{
    if (!ui || !pkg || !el || !el->src[0]) return NULL;
    char path[THYME_WIDGET_PATH_MAX];
    size_t dl = strlen(pkg->dir), sl = strlen(el->src);
    if (dl + 1 + sl >= sizeof(path)) return NULL;
    memcpy(path, pkg->dir, dl);
    path[dl] = '/';
    memcpy(path + dl + 1, el->src, sl + 1);
    for (int i = 0; i < ui->widget_image_count; i++) {
        if (strcmp(ui->widget_images[i].path, path) == 0) {
            return ui->widget_images[i].data ? &ui->widget_images[i].dsc : NULL;
        }
    }
    if (ui->widget_image_count >= 64) return NULL;
    widget_image_t *slot = &ui->widget_images[ui->widget_image_count];
    memset(slot, 0, sizeof(*slot));
    snprintf(slot->path, sizeof(slot->path), "%s", path);

    uint8_t *data = NULL;
    int w = 0, h = 0;
    lv_color_format_t cf = LV_COLOR_FORMAT_ARGB8888;
    int bpp = 4;
    if (strcmp(el->image_format, "png") == 0) {
#if LV_USE_LODEPNG
        unsigned uw = 0, uh = 0;
        unsigned char *rgba = NULL;
        if (lodepng_decode32_file(&rgba, &uw, &uh, path) == 0 && rgba && uw > 0 && uh > 0) {
            w = (int)uw; h = (int)uh;
            size_t npix = (size_t)w * (size_t)h;
            data = malloc(npix * 4U);
            if (data) {
                for (size_t i = 0; i < npix; i++) {
                    data[i * 4 + 0] = rgba[i * 4 + 2];
                    data[i * 4 + 1] = rgba[i * 4 + 1];
                    data[i * 4 + 2] = rgba[i * 4 + 0];
                    data[i * 4 + 3] = rgba[i * 4 + 3];
                }
            }
            free(rgba);
        }
#else
        (void)bpp;
#endif
    } else {
        w = el->img_w; h = el->img_h;
        cf = strcmp(el->image_format, "rgb565") == 0 ?
             LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_ARGB8888;
        bpp = cf == LV_COLOR_FORMAT_RGB565 ? 2 : 4;
        size_t want = (size_t)w * (size_t)h * (size_t)bpp;
        FILE *f = fopen(path, "rb");
        if (f) {
            if (fseek(f, 0, SEEK_END) == 0 && (size_t)ftell(f) >= want) {
                rewind(f);
                data = malloc(want);
                if (data && fread(data, 1, want, f) != want) {
                    free(data);
                    data = NULL;
                }
            }
            fclose(f);
        }
    }
    if (!data || w <= 0 || h <= 0) return NULL;
    slot->data = data;
    slot->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    slot->dsc.header.cf = cf;
    slot->dsc.header.w = (uint32_t)w;
    slot->dsc.header.h = (uint32_t)h;
    slot->dsc.header.stride = (uint32_t)(w * bpp);
    slot->dsc.data_size = (uint32_t)((size_t)w * (size_t)h * (size_t)bpp);
    slot->dsc.data = data;
    ui->widget_image_count++;
    return &slot->dsc;
}

static void custom_widget_update_instance(thyme_ui_t *ui, custom_widget_inst_t *inst)
{
    if (!ui || !inst || !inst->pkg) return;
    thyme_widget_state_t st;
    fill_widget_state(ui, &st);
    ui->widget_state = st;
    const thyme_widget_pkg_t *pkg = inst->pkg;
    for (int i = 0; i < pkg->element_count && i < inst->elem_count; i++) {
        const thyme_widget_element_t *el = &pkg->elements[i];
        lv_obj_t *obj = inst->elems[i];
        if (!obj) continue;
        if (el->type == THYME_WIDGET_EL_TEXT) {
            char buf[THYME_WIDGET_TEXT_MAX];
            thyme_widget_format_text(el, &st, buf, sizeof(buf));
            lv_label_set_text(obj, buf);
        } else if (el->type == THYME_WIDGET_EL_BAR) {
            int max_w = inst->elem_max_w[i] > 0 ? inst->elem_max_w[i] : 1;
            int val = thyme_widget_bar_value(el, &st);
            int fw = (max_w * val + 50) / 100;
            if (val > 0 && fw < 1) fw = 1;
            if (fw > max_w) fw = max_w;
            lv_obj_set_width(obj, fw);
        }
    }
}

static void custom_widget_tap_cb(lv_event_t *e)
{
    custom_widget_inst_t *inst = lv_event_get_user_data(e);
    if (!inst || !inst->ui || !inst->pkg) return;
    thyme_ui_t *ui = inst->ui;
    const char *app_id = inst->pkg->open_app;
    if (!app_id[0]) return;
    int idx = thyme_layout_app_index(ui->apps, app_id);
    if (idx < 0) {
        add_notification(ui, inst->pkg->name, "Linked app not found");
        return;
    }
    const thyme_app_t *app = &ui->apps->apps[idx];
    ui_open_app(ui, app);
}

/* Render a declarative widget package into parent at x,y,w,h. When preview is
 * true no live-update registration or tap handler is installed (for editor
 * snapshots). Returns the outer box; *out_inst is filled for live instances. */
static lv_obj_t *custom_widget_render(thyme_ui_t *ui, lv_obj_t *parent,
                                      const thyme_widget_pkg_t *pkg,
                                      int x, int y, int w, int h,
                                      int screen, int widget_index,
                                      bool preview, float scale,
                                      custom_widget_inst_t **out_inst)
{
    if (!ui || !parent || !pkg) return NULL;
    if (scale <= 0.0f) scale = 1.0f;
    int rad = (int)lroundf((float)pkg->radius * scale);
    int bw = (int)lroundf((float)pkg->border_width * scale);
    lv_obj_t *box = plain_obj(parent);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_radius(box, rad, 0);
    lv_obj_set_style_bg_color(box, to_lv_color(pkg->background), 0);
    lv_obj_set_style_bg_opa(box, pct_opa(pkg->background_opacity), 0);
    lv_obj_set_style_border_width(box, bw, 0);
    lv_obj_set_style_border_color(box, to_lv_color(pkg->border_color), 0);
    lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_clip_corner(box, true, 0);
    lv_obj_set_scrollable(box, false);

    custom_widget_inst_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    custom_widget_inst_t *inst = &tmp;
    if (!preview) {
        if (ui->custom_inst_count >= THYME_LAYOUT_SCREEN_MAX * THYME_LAYOUT_WIDGET_MAX) return box;
        inst = &ui->custom_inst[ui->custom_inst_count++];
        memset(inst, 0, sizeof(*inst));
        inst->ui = ui;
        inst->pkg = pkg;
        inst->box = box;
        inst->elem_count = pkg->element_count;
        if (screen >= 0 && screen < THYME_LAYOUT_SCREEN_MAX &&
            widget_index >= 0 && widget_index < THYME_LAYOUT_WIDGET_MAX) {
            ui->widget_visuals[screen][widget_index] = box;
        }
    }

    thyme_widget_state_t st;
    fill_widget_state(ui, &st);
    for (int i = 0; i < pkg->element_count && i < THYME_WIDGET_ELEMENT_MAX; i++) {
        const thyme_widget_element_t *el = &pkg->elements[i];
        int ex = (w * el->x_pct) / 100;
        int ey = (h * el->y_pct) / 100;
        int ew = (w * el->w_pct) / 100;
        int eh = (h * el->h_pct) / 100;
        if (ew < 1) ew = 1;
        if (eh < 1) eh = 1;
        if (ex > w - 1) ex = w - 1;
        if (ey > h - 1) ey = h - 1;
        if (ex + ew > w) ew = w - ex;
        if (ey + eh > h) eh = h - ey;
        if (ew < 1) ew = 1;
        if (eh < 1) eh = 1;

        if (el->type == THYME_WIDGET_EL_RECT) {
            lv_obj_t *r = plain_obj(box);
            lv_obj_set_pos(r, ex, ey);
            lv_obj_set_size(r, ew, eh);
            lv_obj_set_style_radius(r, (int)lroundf((float)el->radius * scale), 0);
            lv_obj_set_style_bg_color(r, to_lv_color(el->color), 0);
            lv_obj_set_style_bg_opa(r, pct_opa(el->opacity), 0);
            lv_obj_set_style_border_width(r, (int)lroundf((float)el->border_width * scale), 0);
            lv_obj_set_style_border_color(r, to_lv_color(el->border_color), 0);
            if (!preview && i < THYME_WIDGET_ELEMENT_MAX) inst->elems[i] = NULL;
        } else if (el->type == THYME_WIDGET_EL_TEXT) {
            int fpx = (int)lroundf((float)el->font_size * scale);
            if (fpx < 8) fpx = 8;
            const lv_font_t *font = preview ? pick_font_abs(fpx) : pick_font(el->font_size);
            char buf[THYME_WIDGET_TEXT_MAX];
            thyme_widget_format_text(el, &st, buf, sizeof(buf));
            lv_obj_t *lbl = make_label(box, buf, font, el->color);
            lv_obj_set_pos(lbl, ex, ey);
            lv_obj_set_size(lbl, ew, eh);
            lv_obj_set_style_text_align(lbl,
                el->align == 1 ? LV_TEXT_ALIGN_CENTER :
                (el->align == 2 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT), 0);
            lv_label_set_long_mode(lbl, el->wrap ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_clickable(lbl, false);
            if (!preview && i < THYME_WIDGET_ELEMENT_MAX) inst->elems[i] = lbl;
        } else if (el->type == THYME_WIDGET_EL_IMAGE) {
            lv_image_dsc_t *dsc = widget_load_image(ui, pkg, el);
            if (dsc) {
                lv_obj_t *img = lv_image_create(box);
                lv_image_set_src(img, dsc);
                lv_obj_set_pos(img, ex, ey);
                lv_obj_set_size(img, ew, eh);
                lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
                lv_obj_set_clickable(img, false);
                lv_obj_set_scrollable(img, false);
            }
            if (!preview && i < THYME_WIDGET_ELEMENT_MAX) inst->elems[i] = NULL;
        } else if (el->type == THYME_WIDGET_EL_BAR) {
            lv_obj_t *track = plain_obj(box);
            lv_obj_set_pos(track, ex, ey);
            lv_obj_set_size(track, ew, eh);
            lv_obj_set_style_radius(track, (int)lroundf((float)el->radius * scale), 0);
            lv_obj_set_style_bg_color(track, to_lv_color(el->track_color), 0);
            lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(track, 0, 0);
            lv_obj_t *fill = plain_obj(track);
            int val = thyme_widget_bar_value(el, &st);
            int fw = (ew * val + 50) / 100;
            if (val > 0 && fw < 1) fw = 1;
            lv_obj_set_pos(fill, 0, 0);
            lv_obj_set_size(fill, fw, eh);
            lv_obj_set_style_radius(fill, (int)lroundf((float)el->radius * scale), 0);
            lv_obj_set_style_bg_color(fill, to_lv_color(el->color), 0);
            lv_obj_set_style_bg_opa(fill, pct_opa(el->opacity), 0);
            if (!preview && i < THYME_WIDGET_ELEMENT_MAX) {
                inst->elems[i] = fill;
                inst->elem_max_w[i] = ew;
            }
        }
    }
    if (!preview && pkg->open_app[0]) {
        lv_obj_set_clickable(box, true);
        lv_obj_set_event_bubble(box, false);
        lv_obj_add_event_cb(box, custom_widget_tap_cb, LV_EVENT_CLICKED, inst);
    }
    if (out_inst && !preview) *out_inst = inst;
    return box;
}

static void custom_widgets_refresh(thyme_ui_t *ui)
{
    if (!ui) return;
    for (int i = 0; i < ui->custom_inst_count; i++) {
        custom_widget_update_instance(ui, &ui->custom_inst[i]);
    }
}

static void custom_widget_timer_cb(lv_timer_t *timer)
{
    thyme_ui_t *ui = lv_timer_get_user_data(timer);
    if (ui) custom_widgets_refresh(ui);
}

static void custom_widget_placeholder(thyme_ui_t *ui, lv_obj_t *parent, const char *id,
                                      int x, int y, int w, int h)
{
    (void)ui;
    lv_obj_t *box = plain_obj(parent);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1a1214), 0);
    lv_obj_set_style_bg_opa(box, pct_opa(85), 0);
    lv_obj_set_style_radius(box, S(8), 0);
    lv_obj_set_style_border_width(box, S(1), 0);
    lv_obj_set_style_border_color(box, lv_color_hex(0xa05050), 0);
    lv_obj_t *lbl = make_label_hex(box, id, pick_font(12), 0xd0a0a0);
    lv_obj_set_width(lbl, w - S(8));
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_center(lbl);
}

/* Unified dynamic launcher grid: apps are 1x1 cells, widgets span x,y cells
 * from the theme/builtin definition or widget package manifest. */
static void compute_home_layout(thyme_ui_t *ui, int si, int home_h, home_layout_t *lo)
{
    const thyme_layout_screen_t *ls = &ui->layout.screens[si];
    const thyme_launcher_theme_t *ln = &ui->theme->launcher;
    memset(lo, 0, sizeof(*lo));
    int cols = dynamic_grid_cols(ui, ui->screen_w);
    if (cols < 1) cols = 1;
    int cell_px = grid_cell_width_cols(ui, ui->screen_w, cols);
    int gap = ln->gap;
    int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(2) : ln->padding;
    int gx = ln->padding;
    int gy = pad_top;
    int pitch = cell_px + gap;
    lo->cols = cols;
    lo->cell_w = cell_px;
    lo->cell_h = cell_px;
    lo->grid_x = 0;
    lo->grid_y = 0;
    lo->grid_w = ui->screen_w;
    lo->grid_h = home_h;

    enum { MAX_ROWS = 64, MAX_COLS = 128 };
    if (cols > MAX_COLS) cols = MAX_COLS;
    uint8_t occ[MAX_ROWS * MAX_COLS];
    memset(occ, 0, sizeof(occ));
#define CELL_OCC(c, r) occ[(r) * MAX_COLS + (c)]
    for (int i = 0; i < ls->app_count; i++) {
        int c = thyme_layout_app_col(&ui->layout, ls, i), r = thyme_layout_app_row(&ui->layout, ls, i);
        if (c < 0 || c >= cols || r < 0 || r >= MAX_ROWS) {
            c = i % cols;
            r = i / cols;
        }
        if (c >= 0 && c < cols && r >= 0 && r < MAX_ROWS) CELL_OCC(c, r) = 1;
    }

    for (int wi = 0; wi < ls->widget_count && wi < THYME_LAYOUT_WIDGET_MAX; wi++) {
        const char *wid = ls->widget_ids[wi];
        if (!wid[0]) continue;
        int cw = 1, ch = 1;
        widget_cell_span_id(ui, wid, cell_px, &cw, &ch);
        if (cw > cols) cw = cols;
        if (cw < 1) cw = 1;
        if (ch < 1) ch = 1;
        if (ch > MAX_ROWS) ch = MAX_ROWS;
        int col = thyme_layout_widget_col(&ui->layout, ls, wi), row = thyme_layout_widget_row(&ui->layout, ls, wi);
        if (col < 0 || col >= cols || row < 0 || row >= MAX_ROWS) {
            col = -1;
            row = -1;
            for (int r = 0; r < MAX_ROWS && col < 0; r++) {
                for (int c = cols - cw; c >= 0; c--) {
                    bool free = true;
                    for (int dy = 0; dy < ch && free; dy++) {
                        if (r + dy >= MAX_ROWS) { free = false; break; }
                        for (int dx = 0; dx < cw; dx++) {
                            if (CELL_OCC(c + dx, r + dy)) { free = false; break; }
                        }
                    }
                    if (free) { col = c; row = r; break; }
                }
            }
            if (col < 0) { col = 0; row = 0; }
        }
        if (col + cw > cols) col = cols - cw;
        if (col < 0) col = 0;
        if (row < 0) row = 0;
        for (int dy = 0; dy < ch && row + dy < MAX_ROWS; dy++) {
            for (int dx = 0; dx < cw && col + dx < cols; dx++) {
                CELL_OCC(col + dx, row + dy) = 1;
            }
        }
        int rx = gx + col * pitch;
        int ry = gy + row * pitch;
        int rw = cw * cell_px + (cw - 1) * gap;
        int rh = ch * cell_px + (ch - 1) * gap;
        int out_i = lo->widget_count++;
        snprintf(lo->widget_ids[out_i], THYME_WIDGET_ID_MAX, "%s", wid);
        lo->widget_x[out_i] = rx;
        lo->widget_y[out_i] = ry;
        lo->widget_w[out_i] = rw;
        lo->widget_h[out_i] = rh;
        if (strcmp(wid, "clock") == 0) {
            int sz = rw < rh ? rw : rh;
            if (sz < S(48)) sz = S(48);
            lo->has_clock = true;
            lo->clock_size = sz;
            lo->clock_x = rx + (rw - sz) / 2;
            lo->clock_y = ry + (rh - sz) / 2;
        } else if (strcmp(wid, "search") == 0) {
            lo->has_search = true;
            lo->search_w = rw;
            lo->search_size = rh;
            lo->search_x = rx;
            lo->search_y = ry;
        }
    }
#undef CELL_OCC
}

static void save_layout_ui(thyme_ui_t *ui)
{
    char err[160];
    if (!thyme_layout_save(&ui->layout, err, sizeof(err))) {
        THYME_LOG_WARN("launcher layout: %s", err);
    }
}

static void save_app_modes_ui(thyme_ui_t *ui)
{
    if (!ui || !ui->apps) return;
    char err[160];
    if (!thyme_apps_save_modes(ui->apps, err, sizeof(err))) {
        THYME_LOG_WARN("apps.conf: %s", err);
    }
}

static void update_page_dots(thyme_ui_t *ui)
{
    int cur = ui->layout.current;
    for (int i = 0; i < ui->page_dot_count && i < THYME_LAYOUT_SCREEN_MAX; i++) {
        lv_obj_t *dot = ui->page_dots[i];
        if (!dot) continue;
        bool active = i == cur;
        lv_obj_set_style_bg_color(dot, active ? ui->pal.accent : ui->pal.muted, 0);
        animate_page_dot(ui, dot, active);
    }
}

static void go_to_screen(thyme_ui_t *ui, int target, bool animate)
{
    if (!ui || !ui->home_pages) return;
    if (target < 0) target = 0;
    if (target >= ui->layout.screen_count) target = ui->layout.screen_count - 1;
    bool changed = target != ui->layout.current;
    ui->layout.current = target;
    if (changed) save_layout_ui(ui);
    int from_x = lv_obj_get_x(ui->home_pages);
    int to_x = -target * ui->screen_w;
    if (animate) animate_x(ui->home_pages, from_x, to_x, motion_ms(ui, 220));
    else {
        lv_anim_delete(ui->home_pages, anim_set_x_cb);
        lv_obj_set_x(ui->home_pages, to_x);
    }
    update_page_dots(ui);
}

static void home_gesture_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || ui->edit_open || ui->page_edit_open) return;
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        ui->home_dragging = false;
        ui->suppress_tile_click = false;
        ui->suppress_home_long_press = false;
        lv_indev_t *indev = lv_indev_active();
        if (indev) {
            lv_point_t p;
            lv_indev_get_point(indev, &p);
            ui->home_press_x = p.x;
        }
        ui->home_drag_base_x = -ui->layout.current * ui->screen_w;
    } else if (code == LV_EVENT_PRESSING) {
        if (!ui->home_pages) return;
        lv_indev_t *indev = lv_indev_active();
        if (!indev) return;
        lv_point_t p;
        lv_indev_get_point(indev, &p);
        int dx = p.x - ui->home_press_x;
        if (!ui->home_dragging && (dx > 16 || dx < -16)) {
            ui->home_dragging = true;
            lv_anim_delete(ui->home_pages, anim_set_x_cb);
        }
        if (ui->home_dragging) {
            int x = ui->home_drag_base_x + dx;
            bool at_edge = (ui->layout.current == 0 && dx > 0) ||
                           (ui->layout.current == ui->layout.screen_count - 1 && dx < 0);
            if (at_edge) x = ui->home_drag_base_x + dx / 3;
            lv_obj_set_x(ui->home_pages, x);
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!ui->home_dragging) return;
        ui->home_dragging = false;
        ui->suppress_tile_click = true;
        int dx = 0;
        lv_indev_t *indev = lv_indev_active();
        if (indev) {
            lv_point_t p;
            lv_indev_get_point(indev, &p);
            dx = p.x - ui->home_press_x;
        }
        int target = ui->layout.current;
        if (code != LV_EVENT_PRESS_LOST) {
            if (dx < -ui->screen_w / 5 && target < ui->layout.screen_count - 1) target++;
            else if (dx > ui->screen_w / 5 && target > 0) target--;
        }
        go_to_screen(ui, target, true);
    } else if (code == LV_EVENT_LONG_PRESSED) {
        if (ui->suppress_home_long_press) {
            ui->suppress_home_long_press = false;
            return;
        }
        ui->suppress_tile_click = true;
        ui->home_dragging = false;
        go_to_screen(ui, ui->layout.current, false);
        open_edit(ui);
    }
}

static void build_home_page(thyme_ui_t *ui, int si, int home_h)
{
    if (si < 0 || si >= ui->layout.screen_count) return;
    const thyme_theme_t *t = ui->theme;
    const thyme_launcher_theme_t *ln = &t->launcher;
    const thyme_layout_screen_t *ls = &ui->layout.screens[si];

    lv_obj_t *page = plain_obj(ui->home_pages);
    ui->home_page[si] = page;
    lv_obj_set_event_bubble(page, true);
    lv_obj_set_pos(page, si * ui->screen_w, 0);
    lv_obj_set_size(page, ui->screen_w, home_h);
    lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, 0);

    for (int wi = 0; wi < THYME_LAYOUT_WIDGET_MAX; wi++) ui->widget_visuals[si][wi] = NULL;
    home_layout_t lo;
    compute_home_layout(ui, si, home_h, &lo);
    bool had_widget = lo.widget_count > 0;
    int app_count = ls->app_count;
    bool add_builtins = (si == 0 && ln->style != THYME_LAUNCHER_ICONS);
    if (app_count == 0 && !add_builtins && !had_widget) {
        lv_obj_t *hint = make_label_lv(page, "Empty screen\nLong-press home to add widgets",
                                        pick_font(14), ui->pal.muted);
        lv_obj_set_width(hint, ui->screen_w - S(40));
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(hint, S(20), home_h / 2 - S(30));
        ui->home = NULL;
        return;
    }

    lv_obj_t *grid = plain_obj(page);
    ui->home = grid;
    lv_obj_set_event_bubble(grid, true);
    lv_obj_set_pos(grid, lo.grid_x, lo.grid_y);
    lv_obj_set_size(grid, lo.grid_w, lo.grid_h);
    lv_obj_set_scrollable(grid, true);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);

    for (int wi = 0; wi < lo.widget_count && wi < THYME_LAYOUT_WIDGET_MAX; wi++) {
        const char *wid = lo.widget_ids[wi];
        int wx = lo.widget_x[wi] - lo.grid_x;
        int wy = lo.widget_y[wi] - lo.grid_y;
        if (strcmp(wid, "clock") == 0) {
            thyme_widget_t w;
            widget_def_for(ui, THYME_WIDGET_CLOCK, &w);
            w.size = lo.clock_size;
            lv_obj_t *box = make_clock_widget(ui, grid, &w,
                lo.clock_x - lo.grid_x, lo.clock_y - lo.grid_y, si);
            ui->widget_visuals[si][wi] = box;
        } else if (strcmp(wid, "search") == 0) {
            thyme_widget_t w;
            widget_def_for(ui, THYME_WIDGET_SEARCH, &w);
            w.size = lo.search_size;
            search_radius_for_height(&w, lo.search_size);
            make_search_widget(ui, grid, &w, lo.search_x - lo.grid_x,
                               lo.search_y - lo.grid_y, lo.search_w, si);
            ui->widget_visuals[si][wi] = ui->search_widgets[si];
        } else {
            const thyme_widget_pkg_t *pkg = thyme_widget_find(&ui->widget_reg, wid);
            if (pkg) {
                custom_widget_render(ui, grid, pkg, wx, wy, lo.widget_w[wi], lo.widget_h[wi],
                                     si, wi, false, 1.0f, NULL);
            } else {
                custom_widget_placeholder(ui, grid, wid, wx, wy, lo.widget_w[wi], lo.widget_h[wi]);
            }
        }
    }

    int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(2) : ln->padding;
    for (int i = 0; i < ls->app_count; i++) {
        int app_idx = thyme_layout_app_index(ui->apps, ls->app_ids[i]);
        if (app_idx < 0) continue;
        int col = thyme_layout_app_col(&ui->layout, ls, i), row = thyme_layout_app_row(&ui->layout, ls, i);
        if (col < 0 || col >= lo.cols || row < 0) {
            col = i % lo.cols;
            row = i / lo.cols;
        }
        int px = ln->padding + col * (lo.cell_w + ln->gap);
        int py = pad_top + row * (lo.cell_h + ln->gap);
        lv_obj_t *obj = make_app_cell(ui, grid, app_idx, lo.cell_w, lo.cell_h, false);
        lv_obj_set_pos(obj, px, py);
    }
    if (add_builtins) {
        int slot = 0;
        for (int bi = 0; bi < 2; bi++) {
            const char *bid = bi == 0 ? "themes" : "settings";
            if (thyme_layout_app_index(ui->apps, bid) >= 0) continue;
            for (;; slot++) {
                int c = slot % lo.cols, r = slot / lo.cols;
                bool used = false;
                for (int i = 0; i < ls->app_count; i++) {
                    if (thyme_layout_app_col(&ui->layout, ls, i) == c &&
                        thyme_layout_app_row(&ui->layout, ls, i) == r) { used = true; break; }
                }
                if (!used) break;
            }
            int col = slot % lo.cols, row = slot / lo.cols;
            slot++;
            int px = ln->padding + col * (lo.cell_w + ln->gap);
            int py = pad_top + row * (lo.cell_h + ln->gap);
            lv_obj_t *obj = bi == 0
                ? make_builtin_cell(ui, grid, lo.cell_w, lo.cell_h, "themes", "T", "Themes", themes_cell_cb)
                : make_builtin_cell(ui, grid, lo.cell_w, lo.cell_h, "settings", "S", "Settings", settings_cell_cb);
            lv_obj_set_pos(obj, px, py);
        }
    }
}

static void rebuild_home_pages(thyme_ui_t *ui)
{
    if (!ui || !ui->home_pages) return;
    lv_anim_delete(ui->home_pages, anim_set_x_cb);
    lv_obj_clean(ui->home_pages);
    ui->custom_inst_count = 0;
    memset(ui->widget_visuals, 0, sizeof(ui->widget_visuals));
    for (int i = 0; i < THYME_LAYOUT_SCREEN_MAX; i++) {
        ui->home_page[i] = NULL;
        ui->clock_widgets[i] = NULL;
        ui->search_widgets[i] = NULL;
        for (int k = 0; k < 3; k++) ui->clock_lines_arr[i][k] = NULL;
        ui->clock_sizes_arr[i] = 0;
    }
    ui->has_clock_widget = false;
    if (ui->layout.screen_count < 1) ui->layout.screen_count = 1;
    if (ui->layout.screen_count > THYME_LAYOUT_SCREEN_MAX) {
        ui->layout.screen_count = THYME_LAYOUT_SCREEN_MAX;
    }
    if (ui->layout.current < 0) ui->layout.current = 0;
    if (ui->layout.current >= ui->layout.screen_count) {
        ui->layout.current = ui->layout.screen_count - 1;
    }

    int top = ui->theme->status.visible ? ui->theme->status.height : 0;
    int home_h = ui->screen_h - top - dock_reserve_height(ui);
    if (home_h < 40) home_h = 40;
    lv_obj_set_size(ui->home_pages, ui->screen_w * ui->layout.screen_count, home_h);
    for (int si = 0; si < ui->layout.screen_count; si++) {
        build_home_page(ui, si, home_h);
    }
    if (ui->custom_inst_count > 0 && !ui->custom_widget_timer) {
        ui->custom_widget_timer = lv_timer_create(custom_widget_timer_cb, 1000, ui);
    }
    lv_obj_set_x(ui->home_pages, -ui->layout.current * ui->screen_w);

    if (ui->home_layer) {
        int dot_y = home_h - S(12);
        if (dot_y < S(8)) dot_y = S(8);
        lv_obj_set_pos(ui->page_dot_box, 0, dot_y);
        lv_obj_set_size(ui->page_dot_box, ui->screen_w, S(10));
    }
    if (ui->page_dot_box) {
        lv_obj_clean(ui->page_dot_box);
        ui->page_dot_count = ui->layout.screen_count;
        for (int i = 0; i < ui->page_dot_count; i++) {
            lv_obj_t *dot = plain_obj(ui->page_dot_box);
            lv_obj_set_size(dot, S(7), S(7));
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
            ui->page_dots[i] = dot;
        }
        lv_obj_set_flex_flow(ui->page_dot_box, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(ui->page_dot_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(ui->page_dot_box, S(6), 0);
        update_page_dots(ui);
    }
}

static void build_home_layer(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    int top = t->status.visible ? t->status.height : 0;
    int dock_reserve = dock_reserve_height(ui);
    int home_h = ui->screen_h - top - dock_reserve;
    if (home_h < 40) home_h = 40;

    lv_obj_t *layer = plain_obj(ui->screen);
    ui->home_layer = layer;
    lv_obj_set_clickable(layer, true);
    lv_obj_set_pos(layer, 0, top);
    lv_obj_set_size(layer, ui->screen_w, home_h);
    lv_obj_set_style_bg_opa(layer, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(layer, home_gesture_cb, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(layer, home_gesture_cb, LV_EVENT_PRESSING, ui);
    lv_obj_add_event_cb(layer, home_gesture_cb, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(layer, home_gesture_cb, LV_EVENT_PRESS_LOST, ui);
    lv_obj_add_event_cb(layer, home_gesture_cb, LV_EVENT_LONG_PRESSED, ui);

    lv_obj_t *pages = plain_obj(layer);
    ui->home_pages = pages;
    lv_obj_set_event_bubble(pages, true);
    lv_obj_set_pos(pages, 0, 0);
    lv_obj_set_size(pages, ui->screen_w, home_h);
    lv_obj_set_style_bg_opa(pages, LV_OPA_TRANSP, 0);

    lv_obj_t *dots = plain_obj(layer);
    ui->page_dot_box = dots;
    lv_obj_set_pos(dots, 0, home_h - S(12));
    lv_obj_set_size(dots, ui->screen_w, S(10));
    lv_obj_set_style_bg_opa(dots, LV_OPA_TRANSP, 0);

    rebuild_home_pages(ui);
}

/* ------------------------------------------------------------------------- */
/* Hold-to-edit launcher screen carousel                                     */
/* ------------------------------------------------------------------------- */

static void edit_rebuild(thyme_ui_t *ui);

static void edit_action_cb(lv_event_t *e)
{
    edit_action_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int screen = ui->edit_index;
    bool changed = false;
    switch (ctx->action) {
    case THYME_EDIT_ACT_ADD_SCREEN:
        if (thyme_layout_add_screen(&ui->layout, screen)) {
            ui->edit_index = ui->layout.current;
            changed = true;
            add_notification(ui, "Screen added", "Launcher screen created");
        }
        break;
    case THYME_EDIT_ACT_REM_SCREEN:
        if (thyme_layout_remove_screen(&ui->layout, screen)) {
            if (ui->edit_index >= ui->layout.screen_count) ui->edit_index = ui->layout.screen_count - 1;
            changed = true;
            add_notification(ui, "Screen removed", "Launcher screen deleted");
        }
        break;
    case THYME_EDIT_ACT_CLOCK:
        if (thyme_layout_has_widget(&ui->layout, screen, THYME_WIDGET_CLOCK)) {
            thyme_layout_remove_widget(&ui->layout, screen, THYME_WIDGET_CLOCK);
        } else {
            thyme_layout_add_widget(&ui->layout, screen, THYME_WIDGET_CLOCK);
        }
        changed = true;
        break;
    case THYME_EDIT_ACT_SEARCH:
        if (thyme_layout_has_widget(&ui->layout, screen, THYME_WIDGET_SEARCH)) {
            thyme_layout_remove_widget(&ui->layout, screen, THYME_WIDGET_SEARCH);
        } else {
            thyme_layout_add_widget(&ui->layout, screen, THYME_WIDGET_SEARCH);
        }
        changed = true;
        break;
    default:
        break;
    }
    if (changed) {
        save_layout_ui(ui);
        rebuild_home_pages(ui);
        edit_rebuild(ui);
    }
}

static void edit_done_cb(lv_event_t *e)
{
    close_edit(lv_event_get_user_data(e));
}

static lv_obj_t *make_edit_chip(thyme_ui_t *ui, lv_obj_t *parent, int x, int y, int w, int h,
                                const char *text, lv_event_cb_t cb, void *ctx)
{
    lv_obj_t *btn = plain_obj(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_style_bg_color(btn, ui->pal.raised, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn, S(5), 0);
    lv_obj_set_style_border_width(btn, S(1), 0);
    lv_obj_set_style_border_color(btn, ui->pal.outline, 0);
    lv_obj_set_style_bg_color(btn, ui->pal.outline, LV_STATE_PRESSED);
    lv_obj_t *label = make_label(btn, text, pick_font(12), ui->theme->palette.on_surface);
    lv_obj_center(label);
    if (cb) lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, ctx);
    return label;
}

static lv_obj_t *make_edit_icon(thyme_ui_t *ui, lv_obj_t *parent, const thyme_app_t *app,
                                float scale, int glyph_px, thyme_color_t glyph_color)
{
    /* Both tile and glyph are expressed in physical pixels here so the same
     * helper can draw the full-size page editor and the miniature previews. */
    lv_image_dsc_t *custom = get_custom_app_icon(ui, app);
    if (custom) {
        int tile_sz = (int)(48.0f * scale + 0.5f);
        if (tile_sz < 8) tile_sz = 8;
        lv_obj_t *tile = make_palette_tile(ui, parent, tile_sz);
        lv_obj_t *img = lv_image_create(tile);
        lv_image_set_src(img, custom);
        int icon_sz = (int)(36.0f * scale + 0.5f);
        if (icon_sz < 4) icon_sz = 4;
        lv_obj_set_size(img, icon_sz, icon_sz);
        lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
        lv_obj_set_clickable(img, false);
        lv_obj_set_scrollable(img, false);
        lv_obj_center(img);
        return tile;
    }
    const thyme_image_asset_t *icon = thyme_theme_find_icon(ui->theme, app->icon);
    if (icon) {
        lv_image_dsc_t *dsc = get_asset_image(ui, icon);
        if (dsc) {
            int w = (int)((float)icon->width * scale + 0.5f);
            int h = (int)((float)icon->height * scale + 0.5f);
            if (w < 1) w = 1;
            if (h < 1) h = 1;
            lv_obj_t *img = lv_image_create(parent);
            lv_image_set_src(img, dsc);
            lv_obj_set_size(img, w, h);
            lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
            lv_obj_set_scrollable(img, false);
            lv_obj_set_clickable(img, false);
            return img;
        }
    }
    lv_obj_t *glyph = make_label(parent, app->glyph, pick_font_abs(glyph_px), glyph_color);
    lv_obj_set_style_text_align(glyph, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_clickable(glyph, false);
    return glyph;
}

static void edit_add_clock_preview(thyme_ui_t *ui, lv_obj_t *card, int si,
                                   const thyme_widget_t *w, float s,
                                   int x_actual, int y_actual, int size_actual)
{
    const thyme_theme_t *t = ui->theme;
    int sz = (int)((float)size_actual * s + 0.5f);
    if (sz < 16) sz = 16;
    int x = (int)((float)x_actual * s + 0.5f);
    int y = (int)((float)y_actual * s + 0.5f);
    lv_obj_t *box = plain_obj(card);
    lv_obj_set_clickable(box, false);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, sz, sz);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);

    const thyme_image_asset_t *dial_asset = thyme_theme_find_image(t, "clock_dial");
    lv_image_dsc_t *dial_dsc = dial_asset ? get_asset_image(ui, dial_asset) : NULL;
    if (dial_dsc) {
        lv_obj_t *dial = lv_image_create(box);
        lv_image_set_src(dial, dial_dsc);
        lv_obj_set_size(dial, sz, sz);
        lv_image_set_inner_align(dial, LV_IMAGE_ALIGN_STRETCH);
        lv_obj_set_clickable(dial, false);
        lv_obj_set_scrollable(dial, false);
        lv_obj_center(dial);
    } else {
        lv_obj_set_style_bg_color(box, to_lv_color(t->palette.surface_alt), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(box, LV_RADIUS_CIRCLE, 0);
        int bw = (int)lroundf((float)S(2) * s);
        lv_obj_set_style_border_width(box, bw > 0 ? bw : 1, 0);
        lv_obj_set_style_border_color(box, to_lv_color(t->palette.muted), 0);
    }

    /* Static hands at the current time, scaled with the widget. */
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    double hours = (double)(tm_now.tm_hour % 12) + (double)tm_now.tm_min / 60.0;
    double minutes = (double)tm_now.tm_min + (double)tm_now.tm_sec / 60.0;
    double seconds = (double)tm_now.tm_sec;
    double angles[3] = {hours * 30.0, minutes * 6.0, seconds * 6.0};
    double lengths[3] = {0.2325, 0.332, 0.353};
    int widths[3] = {
        sz / 34 > 2 ? sz / 34 : 2,
        sz / 48 > 2 ? sz / 48 : 2,
        sz / 100 > 1 ? sz / 100 : 1,
    };
    thyme_color_t colors[3] = {w->hand_color, w->hand_color, w->second_color};
    double c = (double)sz / 2.0;
    for (int i = 0; i < 3; i++) {
        double rad = angles[i] * THYME_PI / 180.0;
        double len = lengths[i] * (double)sz;
        ui->edit_clock_pts[si][i][0].x = (lv_value_precise_t)(c + 0.5);
        ui->edit_clock_pts[si][i][0].y = (lv_value_precise_t)(c + 0.5);
        ui->edit_clock_pts[si][i][1].x = (lv_value_precise_t)(c + 0.5 + sin(rad) * len);
        ui->edit_clock_pts[si][i][1].y = (lv_value_precise_t)(c + 0.5 - cos(rad) * len);
        lv_obj_t *line = lv_line_create(box);
        lv_obj_remove_style_all(line);
        lv_obj_set_clickable(line, false);
        lv_obj_set_size(line, sz, sz);
        lv_obj_set_pos(line, 0, 0);
        lv_line_set_points(line, ui->edit_clock_pts[si][i], 2);
        lv_obj_set_style_line_width(line, widths[i], 0);
        lv_obj_set_style_line_color(line, to_lv_color(colors[i]), 0);
        lv_obj_set_style_line_rounded(line, true, 0);
    }
    int hub = sz / 32 > 4 ? sz / 32 : 4;
    lv_obj_t *hc = plain_obj(box);
    lv_obj_set_clickable(hc, false);
    lv_obj_set_size(hc, hub, hub);
    lv_obj_center(hc);
    lv_obj_set_style_radius(hc, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hc, to_lv_color(w->hub_color), 0);
    lv_obj_set_style_bg_opa(hc, LV_OPA_COVER, 0);
}

static void edit_add_search_preview(thyme_ui_t *ui, lv_obj_t *card,
                                    const thyme_widget_t *w, float s,
                                    int x_actual, int y_actual, int width_actual)
{
    const thyme_theme_t *t = ui->theme;
    int x = (int)((float)x_actual * s + 0.5f);
    int width = (int)((float)width_actual * s + 0.5f);
    int sz = (int)((float)w->size * s + 0.5f);
    if (sz < 14) sz = 14;
    int radius = (int)((float)w->radius * s + 0.5f);
    if (radius > sz / 2) radius = sz / 2;
    int y = (int)((float)y_actual * s + 0.5f);
    lv_obj_t *bar = plain_obj(card);
    lv_obj_set_clickable(bar, false);
    lv_obj_set_pos(bar, x, y);
    lv_obj_set_size(bar, width, sz);
    lv_obj_set_style_radius(bar, radius, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x080b0f), 0);
    lv_obj_set_style_bg_opa(bar, pct_opa(72), 0);
    int k = (int)lroundf((float)S(1) * s);
    if (k < 1) k = 1;
    lv_obj_set_style_border_width(bar, k, 0);
    lv_obj_set_style_border_color(bar, to_lv_color(t->palette.muted), 0);
    lv_obj_set_style_border_opa(bar, LV_OPA_40, 0);
    lv_obj_set_style_pad_left(bar, S(8) * s > 1 ? (int)lroundf((float)S(8) * s) : 1, 0);
    int icon_px = (int)lroundf((float)S((w->size / (ui->scale > 0 ? ui->scale : 1) >= 30) ? 26 : 20) * s);
    if (icon_px < 4) icon_px = 4;
    const thyme_image_asset_t *icon = thyme_theme_find_icon(t, "search");
    lv_image_dsc_t *dsc = icon ? get_asset_image(ui, icon) : NULL;
    if (dsc) {
        lv_obj_t *img = lv_image_create(bar);
        lv_image_set_src(img, dsc);
        lv_obj_set_size(img, icon_px, icon_px);
        lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
        lv_obj_set_clickable(img, false);
        lv_obj_align(img, LV_ALIGN_LEFT_MID, 0, 0);
    }
    int font_px = (int)lroundf(12.0f * ui->scale * s);
    if (font_px < 8) font_px = 8;
    lv_obj_t *label = make_label(bar, "Search apps", pick_font_abs(font_px), t->palette.on_surface);
    if (dsc) lv_obj_align(label, LV_ALIGN_LEFT_MID, icon_px + (int)lroundf((float)S(5) * s), 0);
    else lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
}

static lv_obj_t *build_edit_preview_lv(thyme_ui_t *ui, int si, lv_obj_t *parent, int x, int y)
{
    const thyme_theme_t *t = ui->theme;
    const thyme_launcher_theme_t *ln = &t->launcher;
    const thyme_layout_screen_t *ls = &ui->layout.screens[si];
    int card_w = ui->edit_card_w, card_h = ui->edit_card_h;
    float s = (float)card_w / (float)ui->screen_w;
    int status_h = t->status.visible ? t->status.height : 0;
    int home_h = ui->screen_h - status_h - dock_reserve_height(ui);
    if (home_h < 40) home_h = 40;
    home_layout_t lo;
    compute_home_layout(ui, si, home_h, &lo);

    lv_obj_t *card = plain_obj(parent);
    lv_obj_set_clickable(card, false);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, card_w, card_h);
    lv_obj_set_style_bg_color(card, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(card, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_clip_corner(card, true, 0);

    if (ui->edit_wall_data) {
        lv_obj_t *wp = lv_image_create(card);
        lv_image_set_src(wp, &ui->edit_wall_dsc);
        lv_obj_set_pos(wp, 0, 0);
        lv_obj_set_size(wp, card_w, card_h);
        lv_obj_set_scrollable(wp, false);
        lv_obj_set_clickable(wp, false);
    }

    for (int wi = 0; wi < lo.widget_count && wi < THYME_LAYOUT_WIDGET_MAX; wi++) {
        const char *wid = lo.widget_ids[wi];
        if (strcmp(wid, "clock") == 0) {
            thyme_widget_t w;
            widget_def_for(ui, THYME_WIDGET_CLOCK, &w);
            edit_add_clock_preview(ui, card, si, &w, s, lo.clock_x, status_h + lo.clock_y,
                                   lo.clock_size);
        } else if (strcmp(wid, "search") == 0) {
            thyme_widget_t w;
            widget_def_for(ui, THYME_WIDGET_SEARCH, &w);
            w.size = lo.search_size;
            search_radius_for_height(&w, lo.search_size);
            edit_add_search_preview(ui, card, &w, s, lo.search_x, status_h + lo.search_y,
                                    lo.search_w);
        } else {
            const thyme_widget_pkg_t *pkg = thyme_widget_find(&ui->widget_reg, wid);
            if (pkg) {
                int px = (int)lroundf((float)lo.widget_x[wi] * s);
                int py = (int)lroundf((float)(status_h + lo.widget_y[wi]) * s);
                int pw = (int)lroundf((float)lo.widget_w[wi] * s);
                int ph = (int)lroundf((float)lo.widget_h[wi] * s);
                if (pw < 4) pw = 4;
                if (ph < 4) ph = 4;
                custom_widget_render(ui, card, pkg, px, py, pw, ph, si, wi, true,
                                     s * ui->scale, NULL);
            }
        }
    }

    int grid_x = (int)((float)lo.grid_x * s + 0.5f);
    int grid_y = (int)((float)(status_h + lo.grid_y) * s + 0.5f);
    int grid_w = (int)((float)lo.grid_w * s + 0.5f);
    int grid_h = (int)((float)lo.grid_h * s + 0.5f);
    if (grid_y + grid_h > card_h - 2) grid_h = card_h - grid_y - 2;
    if (grid_h < 8) grid_h = 8;
    if (grid_x + grid_w > card_w) grid_w = card_w - grid_x;
    if (grid_w < 8) grid_w = 8;

    int cols = lo.cols;
    int gap_x = (int)((float)ln->gap * s + 0.5f);
    if (gap_x < 0) gap_x = 0;
    int gap_y = gap_x;
    int pad_lr = (int)((float)ln->padding * s + 0.5f);
    if (pad_lr < 0) pad_lr = 0;
    int cell_w = (int)((float)lo.cell_w * s + 0.5f);
    if (cell_w < 12) cell_w = 12;
    int cell_h = (int)((float)lo.cell_h * s + 0.5f);
    if (cell_h < 16) cell_h = 16;
    int pad_top_actual = (ln->style == THYME_LAUNCHER_ICONS) ? 2 : ln->padding;
    int pad_top = (int)((float)pad_top_actual * s + 0.5f);
    if (pad_top < 0) pad_top = 0;

    lv_obj_t *grid = plain_obj(card);
    lv_obj_set_clickable(grid, false);
    lv_obj_set_pos(grid, grid_x, grid_y);
    lv_obj_set_size(grid, grid_w, grid_h);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);

    int usable_h = grid_h - pad_top - 2;
    int rows = usable_h / (cell_h + gap_y);
    if (rows < 1) rows = 1;
    int max_slots = rows * cols;
    edit_tex_grid_t *tg = &ui->edit_tex_grid[si];
    memset(tg, 0, sizeof(*tg));
    tg->grid_x = grid_x + pad_lr;
    tg->grid_y = grid_y + pad_top;
    tg->cell_w = cell_w;
    tg->cell_h = cell_h;
    tg->gap_x = gap_x;
    tg->gap_y = gap_y;
    tg->cols = cols;
    tg->max_slots = max_slots;

    int glyph_px = (int)((float)ln->glyph_font_size * ui->scale * s + 0.5f);
    if (glyph_px < 6) glyph_px = 6;
    int label_px = (int)((float)ln->label_font_size * ui->scale * s + 0.5f);
    if (label_px < 8) label_px = 8;
    int preview_tile_scale = ui->scale * s;
    thyme_color_t glyph_color = (ln->style == THYME_LAUNCHER_ICONS) ? ln->label : t->palette.accent;

    int shown = 0;
    for (int i = 0; i < ls->app_count; i++) {
        int app_idx = thyme_layout_app_index(ui->apps, ls->app_ids[i]);
        if (app_idx < 0) continue;
        int col = thyme_layout_app_col(&ui->layout, ls, i), row = thyme_layout_app_row(&ui->layout, ls, i);
        if (col < 0 || col >= cols || row < 0) continue;
        int slot = row * cols + col;
        if (slot >= max_slots) continue;
        const thyme_app_t *app = &ui->apps->apps[app_idx];
        lv_obj_t *cell = plain_obj(grid);
        lv_obj_set_clickable(cell, false);
        lv_obj_set_pos(cell, pad_lr + col * (cell_w + gap_x), pad_top + row * (cell_h + gap_y));
        lv_obj_set_size(cell, cell_w, cell_h);
        lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_all(cell, 0, 0);
        lv_obj_set_style_pad_row(cell, 0, 0);
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        lv_obj_t *icon = make_edit_icon(ui, cell, app, (float)preview_tile_scale, glyph_px,
                                        ln->style == THYME_LAUNCHER_ICONS ? glyph_color :
                                        (app->has_color ? app->color : glyph_color));
        lv_obj_center(icon);
        lv_obj_t *name = make_label(cell, app->name, pick_font_abs(label_px), ln->label);
        lv_obj_set_width(name, cell_w - (int)lroundf((float)S(2) * s));
        lv_obj_set_height(name, (int)lroundf((float)S(16) * s));
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_clickable(name, false);
        shown++;
    }
    int small_px = (int)lroundf(12.0f * ui->scale * s);
    if (small_px < 8) small_px = 8;
    if (ls->app_count == 0 && lo.widget_count == 0) {
        lv_obj_t *empty = make_label_lv(card, "Empty screen\nAdd widgets below",
                                         pick_font_abs(small_px), ui->pal.muted);
        lv_obj_set_width(empty, ui->edit_card_w - (int)lroundf((float)S(30) * s));
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(empty, (int)lroundf((float)S(15) * s),
                       ui->edit_card_h / 2 - (int)lroundf((float)S(12) * s));
        lv_obj_set_clickable(empty, false);
    } else if (ls->app_count > shown) {
        char more[32];
        snprintf(more, sizeof(more), "+%d more", ls->app_count - shown);
        lv_obj_t *ml = make_label_lv(card, more, pick_font_abs(small_px), ui->pal.muted);
        lv_obj_align(ml, LV_ALIGN_BOTTOM_RIGHT,
                     -(int)lroundf((float)S(8) * s), -(int)lroundf((float)S(4) * s));
        lv_obj_set_clickable(ml, false);
    }
    return card;
}

static void edit_free_textures(thyme_ui_t *ui)
{
    if (!ui) return;
    for (int i = 0; i < THYME_LAYOUT_SCREEN_MAX; i++) {
        free(ui->edit_tex_data[i]);
        ui->edit_tex_data[i] = NULL;
    }
}

static void edit_capture_textures(thyme_ui_t *ui)
{
    if (!ui || !ui->edit_stage) return;
    edit_free_textures(ui);
    thyme_carousel_gl_invalidate(ui->edit_gl);
    ensure_edit_wallpaper(ui);
    ui->edit_tex_w = ui->edit_card_w;
    ui->edit_tex_h = ui->edit_card_h;
    for (int si = 0; si < ui->layout.screen_count && si < THYME_LAYOUT_SCREEN_MAX; si++) {
        lv_obj_t *obj = build_edit_preview_lv(ui, si, ui->edit_stage, 0, 0);
        lv_obj_update_layout(obj);
        lv_draw_buf_t *db = lv_snapshot_take(obj, LV_COLOR_FORMAT_RGB565);
        if (db && db->header.w > 0 && db->header.h > 0) {
            int tw = (int)db->header.w;
            int th = (int)db->header.h;
            uint32_t stride = db->header.stride;
            uint8_t *pixels = malloc((size_t)tw * (size_t)th * 2U);
            if (pixels) {
                for (int y = 0; y < th; y++) {
                    memcpy(pixels + (size_t)y * (size_t)tw * 2U,
                           db->data + (size_t)y * (size_t)stride, (size_t)tw * 2U);
                }
                ui->edit_tex_data[si] = pixels;
                ui->edit_tex_w = tw;
                ui->edit_tex_h = th;
            }
        }
        if (db) lv_draw_buf_destroy(db);
        lv_obj_delete(obj);
        if (!ui->edit_tex_data[si]) {
            int tw = ui->edit_card_w;
            int th = ui->edit_card_h;
            uint16_t *pixels = malloc((size_t)tw * (size_t)th * 2U);
            if (pixels) {
                for (int y = 0; y < th; y++)
                    for (int x = 0; x < tw; x++) pixels[y * tw + x] = 0x10a3;
                ui->edit_tex_data[si] = (uint8_t *)pixels;
            }
        }
    }
}

static uint16_t rgb565_of(thyme_color_t c)
{
    return (uint16_t)(((uint16_t)(c.r >> 3) << 11) |
                      ((uint16_t)(c.g >> 2) << 5) |
                      (uint16_t)(c.b >> 3));
}

static void edit_render_carousel(thyme_ui_t *ui)
{
    if (!ui || !ui->edit_carousel_img || !ui->edit_carousel_pixels) return;
    thyme_carousel_texture_t tex[THYME_LAYOUT_SCREEN_MAX];
    for (int i = 0; i < THYME_LAYOUT_SCREEN_MAX; i++) {
        tex[i].pixels = (const uint16_t *)ui->edit_tex_data[i];
        tex[i].width = ui->edit_tex_w;
        tex[i].height = ui->edit_tex_h;
    }
    thyme_carousel_colors_t colors;
    colors.bg_top = rgb565_of(ui->theme->palette.background);
    colors.bg_bottom = rgb565_of(ui->theme->palette.background_end);
    colors.border_active = rgb565_of(ui->theme->palette.accent);
    colors.border_side = rgb565_of(ui->theme->palette.muted);
    thyme_carousel_texture_t bg;
    const thyme_carousel_texture_t *bg_ptr = NULL;
    if (ui->edit_bg_pixels && ui->edit_bg_w == ui->edit_view_w && ui->edit_bg_h == ui->edit_view_h) {
        bg.pixels = (const uint16_t *)ui->edit_bg_pixels;
        bg.width = ui->edit_bg_w;
        bg.height = ui->edit_bg_h;
        bg_ptr = &bg;
    }
    thyme_carousel_view_t view;
    memset(&view, 0, sizeof(view));
    view.width = ui->edit_view_w;
    view.height = ui->edit_view_h;
    view.textures = tex;
    view.count = ui->layout.screen_count;
    view.background = bg_ptr;
    view.scroll = ui->edit_scroll;
    view.pullback = ui->edit_pullback;
    view.yaw = ui->edit_yaw;
    view.pitch = ui->edit_pitch;
    view.panel_pop = ui->theme->editor.panel_pop;
    view.plane_w = ui->edit_plane_w;
    view.plane_h = ui->edit_plane_h;
    view.wrap = ui->theme->editor.wrap;
    view.colors = &colors;
    if (ui->theme->editor.style == THYME_EDITOR_SINGLE) {
        int si = ui->edit_index;
        if (si < 0) si = 0;
        if (si >= THYME_LAYOUT_SCREEN_MAX) si = THYME_LAYOUT_SCREEN_MAX - 1;
        view.textures = &tex[si];
        view.count = 1;
        view.scroll = 0.0f;
        view.pullback = 0.0f;
        view.yaw = 0.0f;
        view.pitch = 0.0f;
    }
    if (!ui->edit_gl && !ui->edit_gl_tried) {
        ui->edit_gl_tried = true;
        ui->edit_gl = thyme_carousel_gl_create(ui->edit_view_w, ui->edit_view_h);
    }
    if (ui->edit_gl &&
        thyme_carousel_gl_render(ui->edit_gl, (uint16_t *)ui->edit_carousel_pixels, &view)) {
        lv_obj_invalidate(ui->edit_carousel_img);
        return;
    }
    thyme_carousel_render((uint16_t *)ui->edit_carousel_pixels, &view);
    lv_obj_invalidate(ui->edit_carousel_img);
}

static int edit_wrap_index(const thyme_ui_t *ui, int index)
{
    int count = ui->layout.screen_count > 0 ? ui->layout.screen_count : 1;
    if (ui->theme->editor.wrap) {
        index %= count;
        if (index < 0) index += count;
    } else {
        if (index < 0) index = 0;
        if (index >= count) index = count - 1;
    }
    return index;
}

static int edit_nearest_screen(const thyme_ui_t *ui, float scroll, float yaw)
{
    int count = ui->layout.screen_count;
    if (count <= 1) return 0;
    float delta = 2.0f * THYME_PI / (float)count;
    int nearest = (int)lroundf(scroll - yaw / delta);
    nearest %= count;
    if (nearest < 0) nearest += count;
    return nearest;
}

static bool edit_scroll_matches_index(const thyme_ui_t *ui)
{
    if (!ui) return false;
    float d = ui->edit_scroll - (float)ui->edit_index;
    int count = ui->layout.screen_count;
    if (ui->theme->editor.wrap && count > 0) {
        d -= roundf(d / (float)count) * (float)count;
    }
    return fabsf(d) <= 0.015f;
}

static void edit_update_title_labels(thyme_ui_t *ui)
{
    if (!ui || !ui->edit_overlay) return;
    if (ui->layout.screen_count < 1) ui->layout.screen_count = 1;
    if (ui->edit_index < 0) ui->edit_index = 0;
    if (ui->edit_index >= ui->layout.screen_count) ui->edit_index = ui->layout.screen_count - 1;
    ui->layout.current = ui->edit_index;
    if (ui->edit_title) lv_label_set_text(ui->edit_title, "Edit Screens");
    bool has_clock = thyme_layout_has_widget(&ui->layout, ui->edit_index, THYME_WIDGET_CLOCK);
    bool has_search = thyme_layout_has_widget(&ui->layout, ui->edit_index, THYME_WIDGET_SEARCH);
    if (ui->edit_clock_label) {
        lv_label_set_text(ui->edit_clock_label, has_clock ? "Clock  -" : "Clock  +");
        lv_obj_set_style_text_color(ui->edit_clock_label,
            to_lv_color(has_clock ? ui->theme->palette.accent : ui->theme->palette.on_surface), 0);
    }
    if (ui->edit_search_label) {
        lv_label_set_text(ui->edit_search_label, has_search ? "Search  -" : "Search  +");
        lv_obj_set_style_text_color(ui->edit_search_label,
            to_lv_color(has_search ? ui->theme->palette.on_accent : ui->theme->palette.on_surface), 0);
    }
    if (ui->edit_remove_label) {
        bool can_remove = ui->layout.screen_count > 1;
        lv_label_set_text(ui->edit_remove_label, can_remove ? "Remove screen" : "Only screen");
        lv_obj_set_style_text_color(ui->edit_remove_label,
            to_lv_color(can_remove ? ui->theme->palette.on_surface : ui->theme->palette.muted), 0);
    }
}

static void edit_update_touch_overlay(thyme_ui_t *ui)
{
    /* Icon editing lives in the single-screen Edit mode overlay; the
     * multi-screen 3D screen editor only manages screens and widgets. */
    if (!ui || !ui->edit_touch_layer) return;
    lv_obj_clean(ui->edit_touch_layer);
    show_if(ui->edit_touch_layer, false);
}

static void edit_scroll_anim_cb(void *var, int32_t value)
{
    thyme_ui_t *ui = var;
    if (!ui) return;
    ui->edit_scroll = (float)value / 1000.0f;
    edit_render_carousel(ui);
}

static void edit_pullback_anim_cb(void *var, int32_t value)
{
    thyme_ui_t *ui = var;
    if (!ui) return;
    ui->edit_pullback = (float)value / 1000.0f;
    edit_render_carousel(ui);
}

static void edit_yaw_anim_cb(void *var, int32_t value)
{
    thyme_ui_t *ui = var;
    if (!ui) return;
    ui->edit_yaw = (float)value / 1000.0f;
    edit_render_carousel(ui);
}

static void edit_pitch_anim_cb(void *var, int32_t value)
{
    thyme_ui_t *ui = var;
    if (!ui) return;
    ui->edit_pitch = (float)value / 1000.0f;
    edit_render_carousel(ui);
}

static void edit_orbit_completed_cb(lv_anim_t *a)
{
    thyme_ui_t *ui = lv_anim_get_user_data(a);
    if (!ui || !ui->edit_open) return;
    edit_try_show_touch_overlay(ui);
}

static void edit_try_show_touch_overlay(thyme_ui_t *ui)
{
    if (!ui || !ui->edit_open || ui->edit_carousel_dragging) return;
    if (!edit_scroll_matches_index(ui)) return;
    if (ui->edit_pullback > 0.02f) return;
    if (fabsf(ui->edit_yaw) > 0.01f || fabsf(ui->edit_pitch) > 0.01f) return;
    edit_update_touch_overlay(ui);
}

static void edit_animate_one_axis(thyme_ui_t *ui, float *field, lv_anim_exec_xcb_t cb,
                                  float target, int duration)
{
    lv_anim_delete(ui, cb);
    if (duration <= 0) {
        *field = target;
        return;
    }
    if (fabsf(*field - target) < 1e-4f) {
        *field = target;
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ui);
    lv_anim_set_exec_cb(&a, cb);
    lv_anim_set_values(&a, (int32_t)(*field * 1000.0f), (int32_t)(target * 1000.0f));
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, edit_orbit_completed_cb);
    lv_anim_set_user_data(&a, ui);
    lv_anim_start(&a);
}

static void edit_animate_orbit(thyme_ui_t *ui, float yaw, float pitch, int duration)
{
    if (!ui) return;
    edit_animate_one_axis(ui, &ui->edit_yaw, edit_yaw_anim_cb, yaw, duration);
    edit_animate_one_axis(ui, &ui->edit_pitch, edit_pitch_anim_cb, pitch, duration);
    if (duration <= 0) {
        edit_render_carousel(ui);
        edit_try_show_touch_overlay(ui);
    }
}

static void edit_scroll_completed_cb(lv_anim_t *a)
{
    thyme_ui_t *ui = lv_anim_get_user_data(a);
    if (!ui || !ui->edit_open) return;
    ui->edit_scroll = (float)ui->edit_index;
    edit_render_carousel(ui);
    edit_try_show_touch_overlay(ui);
}

static void edit_pullback_completed_cb(lv_anim_t *a)
{
    thyme_ui_t *ui = lv_anim_get_user_data(a);
    if (!ui || !ui->edit_open) return;
    edit_try_show_touch_overlay(ui);
}

static void edit_animate_pullback(thyme_ui_t *ui, float target, int duration)
{
    if (!ui) return;
    lv_anim_delete(ui, edit_pullback_anim_cb);
    if (duration <= 0) {
        ui->edit_pullback = target;
        edit_render_carousel(ui);
        edit_try_show_touch_overlay(ui);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ui);
    lv_anim_set_exec_cb(&a, edit_pullback_anim_cb);
    lv_anim_set_values(&a, (int32_t)(ui->edit_pullback * 1000.0f), (int32_t)(target * 1000.0f));
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    lv_anim_set_completed_cb(&a, edit_pullback_completed_cb);
    lv_anim_set_user_data(&a, ui);
    lv_anim_start(&a);
}

static void edit_animate_scroll(thyme_ui_t *ui, float target, int duration)
{
    if (!ui) return;
    lv_anim_delete(ui, edit_scroll_anim_cb);
    show_if(ui->edit_touch_layer, false);
    if (duration <= 0) {
        ui->edit_scroll = (float)ui->edit_index;
        edit_render_carousel(ui);
        edit_update_touch_overlay(ui);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ui);
    lv_anim_set_exec_cb(&a, edit_scroll_anim_cb);
    lv_anim_set_values(&a, (int32_t)(ui->edit_scroll * 1000.0f), (int32_t)(target * 1000.0f));
    lv_anim_set_duration(&a, (uint32_t)duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, edit_scroll_completed_cb);
    lv_anim_set_user_data(&a, ui);
    lv_anim_start(&a);
}

static void edit_select_screen(thyme_ui_t *ui, int index, bool animate)
{
    if (!ui) return;
    index = edit_wrap_index(ui, index);
    ui->edit_index = index;
    edit_update_title_labels(ui);
    if (ui->theme->editor.style == THYME_EDITOR_SINGLE) {
        lv_anim_delete(ui, edit_scroll_anim_cb);
        ui->edit_scroll = (float)index;
        edit_render_carousel(ui);
        edit_update_touch_overlay(ui);
        return;
    }
    int dur = animate ? motion_ms(ui, 320) : 0;
    float target_scroll = (float)index;
    if (ui->theme->editor.wrap && ui->layout.screen_count > 0) {
        float countf = (float)ui->layout.screen_count;
        target_scroll = (float)index +
                        roundf((ui->edit_scroll - (float)index) / countf) * countf;
    }
    edit_animate_scroll(ui, target_scroll, dur);
}

static void edit_carousel_gesture_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || !ui->edit_carousel_img) return;
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev) lv_indev_get_point(indev, &p);
    const thyme_editor_theme_t *ed = &ui->theme->editor;
    bool single = ed->style == THYME_EDITOR_SINGLE;

    if (code == LV_EVENT_PRESSED) {
        lv_anim_delete(ui, edit_scroll_anim_cb);
        lv_anim_delete(ui, edit_pullback_anim_cb);
        lv_anim_delete(ui, edit_yaw_anim_cb);
        lv_anim_delete(ui, edit_pitch_anim_cb);
        ui->edit_carousel_dragging = true;
        ui->edit_carousel_moved = false;
        ui->edit_carousel_press_x = p.x;
        ui->edit_carousel_press_y = p.y;
        ui->edit_carousel_start_scroll = ui->edit_scroll;
        ui->edit_carousel_start_yaw = ui->edit_yaw;
        ui->edit_carousel_start_pitch = ui->edit_pitch;
        show_if(ui->edit_touch_layer, false);
    } else if (code == LV_EVENT_PRESSING) {
        if (!ui->edit_carousel_dragging || single) return;
        float dx = (float)(p.x - ui->edit_carousel_press_x);
        float dy = (float)(p.y - ui->edit_carousel_press_y);
        if (!ui->edit_carousel_moved && (fabsf(dx) > 5.0f || fabsf(dy) > 5.0f)) {
            ui->edit_carousel_moved = true;
            if (ed->pullback) edit_animate_pullback(ui, 1.0f, motion_ms(ui, 180));
        }
        if (!ui->edit_carousel_moved) return;
        if (ed->orbit) {
            ui->edit_yaw = ui->edit_carousel_start_yaw + dx * 0.012f;
            float np = ui->edit_carousel_start_pitch - dy * 0.010f;
            if (np > 1.35f) np = 1.35f;
            if (np < -1.35f) np = -1.35f;
            ui->edit_pitch = np;
            if (ed->style == THYME_EDITOR_CAROUSEL && ui->layout.screen_count > 2) {
                int near = edit_nearest_screen(ui, ui->edit_scroll, ui->edit_yaw);
                if (near != ui->edit_index) {
                    ui->edit_index = near;
                    edit_update_title_labels(ui);
                }
            }
        } else {
            float sc = ui->edit_carousel_start_scroll - dx / 135.0f;
            if (!ed->wrap) {
                float max = (float)(ui->layout.screen_count - 1);
                if (sc < 0.0f) sc *= 0.35f;
                else if (sc > max) sc = max + (sc - max) * 0.35f;
            }
            ui->edit_scroll = sc;
        }
        edit_render_carousel(ui);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!ui->edit_carousel_dragging) return;
        ui->edit_carousel_dragging = false;
        if (code == LV_EVENT_RELEASED && !ui->edit_carousel_moved) {
            int cx = ui->edit_view_w / 2;
            int edge = (int)(ui->edit_plane_w * THYME_CAROUSEL_CENTER_SCALE * 0.5f + 0.5f);
            int target = ui->edit_index;
            if (p.x < cx - edge) target--;
            else if (p.x > cx + edge) target++;
            edit_select_screen(ui, target, true);
        } else if (ui->edit_carousel_moved) {
            int dur = motion_ms(ui, 260);
            if (single) {
                edit_render_carousel(ui);
                edit_update_touch_overlay(ui);
            } else if (ed->orbit) {
                if (ed->style == THYME_EDITOR_CAROUSEL && ui->layout.screen_count > 2) {
                    int target = edit_nearest_screen(ui, ui->edit_scroll, ui->edit_yaw);
                    ui->edit_index = target;
                    edit_update_title_labels(ui);
                    float target_scroll = (float)target;
                    if (ed->wrap) {
                        float countf = (float)ui->layout.screen_count;
                        target_scroll = (float)target +
                            roundf((ui->edit_scroll - (float)target) / countf) * countf;
                    }
                    if (fabsf(target_scroll - ui->edit_scroll) > 1e-4f) {
                        edit_animate_scroll(ui, target_scroll, dur);
                    } else {
                        ui->edit_scroll = target_scroll;
                    }
                }
                if (ed->pullback) edit_animate_pullback(ui, 0.0f, dur);
                edit_animate_orbit(ui, 0.0f, 0.0f, dur);
            } else {
                int target = (int)floorf(ui->edit_scroll + 0.5f);
                edit_select_screen(ui, target, true);
                if (ed->pullback) edit_animate_pullback(ui, 0.0f, dur);
            }
        }
    }
}

static void edit_rebuild(thyme_ui_t *ui)
{
    if (!ui || !ui->edit_overlay) return;
    if (ui->layout.screen_count < 1) ui->layout.screen_count = 1;
    if (ui->edit_index < 0) ui->edit_index = 0;
    if (ui->edit_index >= ui->layout.screen_count) ui->edit_index = ui->layout.screen_count - 1;
    edit_update_title_labels(ui);
    lv_anim_delete(ui, edit_scroll_anim_cb);
    lv_anim_delete(ui, edit_pullback_anim_cb);
    lv_anim_delete(ui, edit_yaw_anim_cb);
    lv_anim_delete(ui, edit_pitch_anim_cb);
    ui->edit_scroll = (float)ui->edit_index;
    ui->edit_pullback = 0.0f;
    ui->edit_yaw = 0.0f;
    ui->edit_pitch = 0.0f;
    edit_capture_textures(ui);
    edit_render_carousel(ui);
    edit_update_touch_overlay(ui);
}

static void open_edit(thyme_ui_t *ui)
{
    if (!ui || ui->edit_open || ui->page_edit_open || ui->recents_open || ui->picker_open ||
        ui->settings_open || ui->search_open || ui->quick_open) {
        return;
    }
    if (ui->theme->editor.style == THYME_EDITOR_NONE) return;
    ensure_edit_wallpaper(ui);
    edit_build_background(ui);
    ui->edit_open = true;
    ui->edit_widgets_open = false;
    show_if(ui->edit_widget_panel, false);
    ui->edit_index = ui->layout.current;
    show_if(ui->home_layer, false);
    show_if(ui->status_bar, false);
    show_if(ui->dock, false);
    show_if(ui->drawer, false);
    lv_obj_set_hidden(ui->edit_overlay, false);
    edit_rebuild(ui);
    int dur = motion_ms(ui, 260);
    if (dur > 0) {
        animate_y(ui->edit_content, 36, 0, dur);
        if (ui->theme->editor.style == THYME_EDITOR_CAROUSEL) {
            ui->edit_scroll = (float)ui->edit_index + 0.55f;
            edit_animate_scroll(ui, (float)ui->edit_index, dur + 80);
        }
    } else {
        lv_obj_set_y(ui->edit_content, 0);
    }
}

static void close_edit(thyme_ui_t *ui)
{
    if (!ui || !ui->edit_open) return;
    ui->edit_open = false;
    ui->edit_widgets_open = false;
    show_if(ui->edit_widget_panel, false);
    ui->suppress_tile_click = false;
    ui->layout.current = ui->edit_index;
    save_layout_ui(ui);
    lv_anim_delete(ui->edit_content, anim_set_y_cb);
    lv_obj_set_y(ui->edit_content, 0);
    lv_anim_delete(ui, edit_scroll_anim_cb);
    lv_anim_delete(ui, edit_pullback_anim_cb);
    lv_anim_delete(ui, edit_yaw_anim_cb);
    lv_anim_delete(ui, edit_pitch_anim_cb);
    ui->edit_pullback = 0.0f;
    ui->edit_yaw = 0.0f;
    ui->edit_pitch = 0.0f;
    if (ui->edit_touch_layer) lv_obj_clean(ui->edit_touch_layer);
    edit_free_textures(ui);
    edit_free_background(ui);
    show_if(ui->edit_overlay, false);
    show_if(ui->home_layer, true);
    show_if(ui->status_bar, ui->theme->status.visible);
    show_if(ui->dock, ui->theme->dock.visible);
    go_to_screen(ui, ui->layout.current, false);
}

static void edit_gear_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || !ui->edit_widget_panel) return;
    ui->edit_widgets_open = !ui->edit_widgets_open;
    show_if(ui->edit_widget_panel, ui->edit_widgets_open);
}

static void edit_action_cb(lv_event_t *e);

static void edit_add_page_cb(lv_event_t *e)
{
    edit_action_cb(e);
}

static void edit_remove_page_cb(lv_event_t *e)
{
    edit_action_cb(e);
}

static lv_obj_t *make_edit_round_button(thyme_ui_t *ui, lv_obj_t *parent, int x, int y,
                                        int w, int h, int radius, const char *icon_key,
                                        const char *fallback, bool primary)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *btn = plain_obj(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_style_radius(btn, radius, 0);
    lv_obj_set_style_bg_color(btn, primary ? ui->pal.raised : ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(btn, pct_opa(primary ? 95 : 85), 0);
    lv_obj_set_style_border_width(btn, primary ? S(2) : S(1), 0);
    lv_obj_set_style_border_color(btn,
        to_lv_color(primary ? t->palette.accent : t->palette.muted), 0);
    lv_obj_set_style_bg_color(btn, to_lv_color(t->palette.accent), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_40, LV_STATE_PRESSED);

    int icon_px = primary ? S(26) : S(28);
    const thyme_image_asset_t *icon = thyme_theme_find_icon(t, icon_key);
    lv_image_dsc_t *dsc = icon ? get_asset_image(ui, icon) : NULL;
    if (dsc) {
        lv_obj_t *img = lv_image_create(btn);
        lv_image_set_src(img, dsc);
        lv_obj_set_size(img, icon_px, icon_px);
        lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
        lv_obj_set_clickable(img, false);
        /* Render the theme's button art as a clean monochrome mask so dark
         * icon-pack motifs stay legible on the dark organizer bar. */
        lv_obj_set_style_image_recolor(img, to_lv_color(t->palette.on_background), 0);
        lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
        lv_obj_center(img);
    } else {
        lv_obj_t *gl = make_label(btn, fallback, pick_font(primary ? 16 : 20),
                                  primary ? t->palette.on_background : t->palette.on_surface);
        lv_obj_center(gl);
    }
    return btn;
}

static void build_edit_overlay(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->edit_overlay = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(overlay, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    lv_obj_set_clickable(overlay, true);

    lv_obj_t *content = plain_obj(overlay);
    ui->edit_content = content;
    lv_obj_set_clickable(content, false);
    lv_obj_set_pos(content, 0, 0);
    lv_obj_set_size(content, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);

    /* Offscreen-ish staging container used only for preview snapshots. */
    lv_obj_t *stage = plain_obj(content);
    ui->edit_stage = stage;
    lv_obj_set_clickable(stage, false);
    lv_obj_set_pos(stage, 0, 0);
    lv_obj_set_size(stage, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_opa(stage, LV_OPA_TRANSP, 0);

    ui->edit_title = make_label(content, "Edit Screens", pick_font(20), t->palette.on_background);
    lv_obj_set_pos(ui->edit_title, S(14), S(4));

    int nav = nav_height(ui);
    int bar_h = S(58);
    int bar_y = ui->screen_h - nav - bar_h;
    if (bar_y < S(120)) bar_y = S(120);
    int view_y = S(34);
    int view_h = bar_y - view_y - S(8);
    if (view_h < S(100)) view_h = S(100);
    ui->edit_view_x = 0;
    ui->edit_view_y = view_y;
    ui->edit_view_w = ui->screen_w;
    ui->edit_view_h = view_h;

    size_t buf_size = (size_t)ui->screen_w * (size_t)view_h * 2U;
    ui->edit_carousel_pixels = malloc(buf_size);
    if (ui->edit_carousel_pixels) {
        memset(ui->edit_carousel_pixels, 0, buf_size);
        memset(&ui->edit_carousel_dsc, 0, sizeof(ui->edit_carousel_dsc));
        ui->edit_carousel_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        ui->edit_carousel_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        ui->edit_carousel_dsc.header.w = (uint32_t)ui->screen_w;
        ui->edit_carousel_dsc.header.h = (uint32_t)view_h;
        ui->edit_carousel_dsc.header.stride = (uint32_t)(ui->screen_w * 2);
        ui->edit_carousel_dsc.data_size = (uint32_t)buf_size;
        ui->edit_carousel_dsc.data = ui->edit_carousel_pixels;
    }
    lv_obj_t *cimg = lv_image_create(content);
    ui->edit_carousel_img = cimg;
    lv_obj_set_pos(cimg, 0, view_y);
    lv_obj_set_size(cimg, ui->screen_w, view_h);
    if (ui->edit_carousel_pixels) lv_image_set_src(cimg, &ui->edit_carousel_dsc);
    lv_obj_set_scrollable(cimg, false);
    lv_obj_set_clickable(cimg, true);
    lv_obj_add_event_cb(cimg, edit_carousel_gesture_cb, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(cimg, edit_carousel_gesture_cb, LV_EVENT_PRESSING, ui);
    lv_obj_add_event_cb(cimg, edit_carousel_gesture_cb, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(cimg, edit_carousel_gesture_cb, LV_EVENT_PRESS_LOST, ui);

    lv_obj_t *touch = plain_obj(content);
    ui->edit_touch_layer = touch;
    lv_obj_set_clickable(touch, false);
    lv_obj_set_pos(touch, 0, 0);
    lv_obj_set_size(touch, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_opa(touch, LV_OPA_TRANSP, 0);

    lv_obj_t *bar = plain_obj(content);
    lv_obj_set_clickable(bar, true);
    lv_obj_set_pos(bar, 0, bar_y);
    lv_obj_set_size(bar, ui->screen_w, bar_h);
    lv_obj_set_style_bg_color(bar, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(bar, pct_opa(90), 0);
    lv_obj_set_style_border_width(bar, S(1), 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(bar, ui->pal.outline, 0);
    lv_obj_set_style_border_opa(bar, LV_OPA_50, 0);

    int btn_size = S(46);
    int by = (bar_h - btn_size) / 2;
    lv_obj_t *gear = make_edit_round_button(ui, bar, S(14), by, btn_size, btn_size, btn_size / 2,
                                            "gear", "G", false);
    lv_obj_add_event_cb(gear, edit_gear_cb, LV_EVENT_CLICKED, ui);

    int center_w = S(92);
    int center_x = (ui->screen_w - center_w) / 2;
    lv_obj_t *center = make_edit_round_button(ui, bar, center_x, by, center_w, btn_size,
                                              btn_size / 2, "home", "OK", true);
    lv_obj_add_event_cb(center, edit_done_cb, LV_EVENT_CLICKED, ui);

    ui->edit_action_ctx[4].ui = ui;
    ui->edit_action_ctx[4].action = THYME_EDIT_ACT_ADD_SCREEN;
    lv_obj_t *side = make_edit_round_button(ui, bar, ui->screen_w - S(14) - btn_size, by,
                                            btn_size, btn_size, btn_size / 2, "add", "+", false);
    lv_obj_add_event_cb(side, edit_add_page_cb, LV_EVENT_CLICKED, &ui->edit_action_ctx[4]);
    ui->edit_action_ctx[5].ui = ui;
    ui->edit_action_ctx[5].action = THYME_EDIT_ACT_REM_SCREEN;
    lv_obj_add_event_cb(side, edit_remove_page_cb, LV_EVENT_LONG_PRESSED,
                        &ui->edit_action_ctx[5]);

    /* Gear popup: add/remove Clock and Search widgets for the selected screen. */
    lv_obj_t *panel = plain_obj(content);
    ui->edit_widget_panel = panel;
    lv_obj_set_clickable(panel, true);
    int pw = S(156);
    int ph = S(148);
    int px = S(10);
    int py = bar_y - ph - S(8);
    if (py < S(30)) py = S(30);
    lv_obj_set_pos(panel, px, py);
    lv_obj_set_size(panel, pw, ph);
    lv_obj_set_style_bg_color(panel, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(panel, pct_opa(96), 0);
    lv_obj_set_style_radius(panel, S(6), 0);
    lv_obj_set_style_border_width(panel, S(1), 0);
    lv_obj_set_style_border_color(panel, to_lv_color(t->palette.accent), 0);
    lv_obj_t *pt = make_label(panel, "SCREEN & WIDGETS", pick_font(12), t->palette.accent);
    lv_obj_set_style_text_letter_space(pt, S(1), 0);
    lv_obj_set_pos(pt, S(10), S(6));

    ui->edit_action_ctx[2].ui = ui;
    ui->edit_action_ctx[2].action = THYME_EDIT_ACT_CLOCK;
    ui->edit_clock_label = make_edit_chip(ui, panel, S(8), S(24), pw - S(16), S(34), "Clock +",
                                          edit_action_cb, &ui->edit_action_ctx[2]);
    ui->edit_action_ctx[3].ui = ui;
    ui->edit_action_ctx[3].action = THYME_EDIT_ACT_SEARCH;
    ui->edit_search_label = make_edit_chip(ui, panel, S(8), S(64), pw - S(16), S(34), "Search +",
                                           edit_action_cb, &ui->edit_action_ctx[3]);
    ui->edit_action_ctx[6].ui = ui;
    ui->edit_action_ctx[6].action = THYME_EDIT_ACT_REM_SCREEN;
    ui->edit_remove_label = make_edit_chip(ui, panel, S(8), S(104), pw - S(16), S(34), "Remove screen",
                                           edit_action_cb, &ui->edit_action_ctx[6]);
    lv_obj_set_hidden(panel, true);

    lv_obj_set_hidden(overlay, true);
}

static lv_obj_t *page_edit_make_badge(lv_obj_t *parent, int x, int y,
                                       lv_event_cb_t cb, void *ctx)
{
    lv_obj_t *rm = plain_obj(parent);
    lv_obj_set_clickable(rm, true);
    lv_obj_set_pos(rm, x, y);
    lv_obj_set_size(rm, S(18), S(18));
    lv_obj_set_style_radius(rm, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(rm, lv_color_hex(0x7a2530), 0);
    lv_obj_set_style_bg_opa(rm, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(rm, S(1), 0);
    lv_obj_set_style_border_color(rm, lv_color_hex(0xff8a95), 0);
    lv_obj_t *xl = make_label_hex(rm, "x", pick_font(12), 0xffffff);
    lv_obj_center(xl);
    lv_obj_set_clickable(xl, false);
    lv_obj_add_event_cb(rm, cb, LV_EVENT_CLICKED, ctx);
    return rm;
}

static void page_edit_remove_icon_cb(lv_event_t *e)
{
    edit_cell_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int screen = ctx->screen;
    int pos = ctx->pos;
    if (screen < 0 || screen >= ui->layout.screen_count) return;
    if (pos < 0 || pos >= ui->layout.screens[screen].app_count) return;
    const char *id = ui->layout.screens[screen].app_ids[pos];
    int app_idx = thyme_layout_app_index(ui->apps, id);
    char name[THYME_APP_NAME_MAX];
    snprintf(name, sizeof(name), "%s", app_idx >= 0 ? ui->apps->apps[app_idx].name : id);
    if (!thyme_layout_remove_app(&ui->layout, screen, pos)) return;
    save_layout_ui(ui);
    rebuild_home_pages(ui);
    page_edit_rebuild(ui);
    add_notification(ui, "Icon removed", name);
}

static void page_edit_remove_widget_cb(lv_event_t *e)
{
    widget_remove_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int screen = ui->page_edit_screen;
    if (screen < 0 || screen >= ui->layout.screen_count) return;
    char name[THYME_WIDGET_NAME_MAX];
    snprintf(name, sizeof(name), "%s", widget_display_name(ui, ctx->id));
    if (!thyme_layout_remove_widget_id(&ui->layout, screen, ctx->id)) return;
    save_layout_ui(ui);
    rebuild_home_pages(ui);
    page_edit_rebuild(ui);
    add_notification(ui, "Widget removed", name);
}

static void page_edit_cell_event_cb(lv_event_t *e)
{
    edit_cell_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    lv_obj_t *cell = lv_event_get_target_obj(e);
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev) lv_indev_get_point(indev, &p);

    if (code == LV_EVENT_PRESSED) {
        ctx->dragging = false;
        ctx->press_x = p.x;
        ctx->press_y = p.y;
        lv_obj_set_style_translate_x(cell, 0, 0);
        lv_obj_set_style_translate_y(cell, 0, 0);
    } else if (code == LV_EVENT_PRESSING) {
        if (!ctx->dragging) {
            if (abs(p.x - ctx->press_x) > 7 || abs(p.y - ctx->press_y) > 7) ctx->dragging = true;
        }
        if (ctx->dragging) {
            lv_obj_set_style_translate_x(cell, p.x - ctx->press_x, 0);
            lv_obj_set_style_translate_y(cell, p.y - ctx->press_y, 0);
            lv_obj_set_style_bg_opa(cell, pct_opa(35), 0);
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!ctx->dragging) return;
        ctx->dragging = false;
        lv_obj_set_style_translate_x(cell, 0, 0);
        lv_obj_set_style_translate_y(cell, 0, 0);
        lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
        if (code == LV_EVENT_PRESS_LOST) return;
        int screen = ctx->screen;
        int pos = ctx->pos;
        if (screen < 0 || screen >= ui->layout.screen_count) return;
        const thyme_theme_t *t = ui->theme;
        const thyme_launcher_theme_t *ln = &t->launcher;
        int status_h = t->status.visible ? t->status.height : 0;
        int home_h = ui->screen_h - status_h - dock_reserve_height(ui);
        if (home_h < 40) home_h = 40;
        home_layout_t lo;
        compute_home_layout(ui, screen, home_h, &lo);
        int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(2) : ln->padding;
        int gx = lo.grid_x + ln->padding;
        int gy = status_h + lo.grid_y + pad_top;
        int col = (p.x - gx) / (lo.cell_w + ln->gap);
        int row = (p.y - gy) / (lo.cell_h + ln->gap);
        int rows = (lo.grid_h - pad_top + ln->gap) / (lo.cell_h + ln->gap);
        if (rows < 1) rows = 1;
        if (col < 0) col = 0;
        if (col >= lo.cols) col = lo.cols - 1;
        if (row < 0) row = 0;
        if (row >= rows) row = rows - 1;
        if (thyme_layout_move_app_to_slot(&ui->layout, screen, pos, col, row)) {
            save_layout_ui(ui);
            rebuild_home_pages(ui);
            page_edit_rebuild(ui);
        }
    }
}

static void page_edit_update_widget_panel(thyme_ui_t *ui)
{
    if (!ui) return;
    int si = ui->page_edit_screen;
    if (si < 0 || si >= ui->layout.screen_count) si = 0;
    for (int i = 0; i < ui->page_widget_item_count; i++) {
        widget_pick_ctx_t *item = &ui->page_widget_items[i];
        if (!item->label) continue;
        bool present = thyme_layout_has_widget_id(&ui->layout, si, item->id);
        const char *name = widget_display_name(ui, item->id);
        char buf[THYME_WIDGET_NAME_MAX + 8];
        snprintf(buf, sizeof(buf), "%s  %s", name, present ? "-" : "+");
        lv_label_set_text(item->label, buf);
        lv_obj_set_style_text_color(item->label,
            to_lv_color(present ? ui->theme->palette.accent : ui->theme->palette.on_surface), 0);
    }
}

static void page_edit_toggle_widget_cb(lv_event_t *e)
{
    widget_pick_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int screen = ui->page_edit_screen;
    if (screen < 0 || screen >= ui->layout.screen_count) return;
    const char *name = widget_display_name(ui, ctx->id);
    if (thyme_layout_has_widget_id(&ui->layout, screen, ctx->id)) {
        if (thyme_layout_remove_widget_id(&ui->layout, screen, ctx->id)) {
            char msg[THYME_WIDGET_NAME_MAX + 24];
            snprintf(msg, sizeof(msg), "%s removed from screen", name);
            add_notification(ui, "Widget removed", msg);
        }
    } else if (thyme_layout_add_widget_id(&ui->layout, screen, ctx->id)) {
        char msg[THYME_WIDGET_NAME_MAX + 24];
        snprintf(msg, sizeof(msg), "%s added to screen", name);
        add_notification(ui, "Widget added", msg);
    }
    save_layout_ui(ui);
    rebuild_home_pages(ui);
    page_edit_rebuild(ui);
}

static void page_edit_widgets_btn_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || !ui->page_widget_panel) return;
    ui->page_widgets_open = !ui->page_widgets_open;
    show_if(ui->page_widget_panel, ui->page_widgets_open);
    if (ui->page_widgets_open) lv_obj_move_foreground(ui->page_widget_panel);
    if (ui->page_edit_bar) lv_obj_move_foreground(ui->page_edit_bar);
    page_edit_update_widget_panel(ui);
}

static void page_edit_widget_set_translate(edit_widget_ctx_t *ctx, lv_obj_t *cell,
                                           int dx, int dy)
{
    lv_obj_set_style_translate_x(cell, dx, 0);
    lv_obj_set_style_translate_y(cell, dy, 0);
    if (ctx->visual) {
        lv_obj_set_style_translate_x(ctx->visual, dx, 0);
        lv_obj_set_style_translate_y(ctx->visual, dy, 0);
    }
}

static void page_edit_widget_event_cb(lv_event_t *e)
{
    edit_widget_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    lv_obj_t *cell = lv_event_get_target_obj(e);
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev) lv_indev_get_point(indev, &p);

    if (code == LV_EVENT_PRESSED) {
        ctx->dragging = false;
        ctx->press_x = p.x;
        ctx->press_y = p.y;
        ctx->obj_x = lv_obj_get_x(cell);
        ctx->obj_y = lv_obj_get_y(cell);
        int screen = ctx->screen;
        if (screen >= 0 && screen < ui->layout.screen_count) {
            const thyme_theme_t *t = ui->theme;
            const thyme_launcher_theme_t *ln = &t->launcher;
            int status_h = t->status.visible ? t->status.height : 0;
            int home_h = ui->screen_h - status_h - dock_reserve_height(ui);
            if (home_h < 40) home_h = 40;
            home_layout_t lo;
            compute_home_layout(ui, screen, home_h, &lo);
            int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(2) : ln->padding;
            ctx->grid_gx = lo.grid_x + ln->padding;
            ctx->grid_gy = status_h + lo.grid_y + pad_top;
            ctx->pitch_x = lo.cell_w + ln->gap;
            ctx->pitch_y = lo.cell_h + ln->gap;
            ctx->cols = lo.cols;
            ctx->cell_span_w = 1;
            ctx->cell_span_h = 1;
            widget_cell_span_id(ui, ctx->widget_id, lo.cell_w,
                                &ctx->cell_span_w, &ctx->cell_span_h);
            ctx->cur_col = (int)lroundf((float)(ctx->obj_x - ctx->grid_gx) / (float)ctx->pitch_x);
            ctx->cur_row = (int)lroundf((float)(ctx->obj_y - ctx->grid_gy) / (float)ctx->pitch_y);
            if (ctx->cur_col < 0) ctx->cur_col = 0;
            if (ctx->cur_row < 0) ctx->cur_row = 0;
            ctx->cell_off_x = ctx->obj_x - (ctx->grid_gx + ctx->cur_col * ctx->pitch_x);
            ctx->cell_off_y = ctx->obj_y - (ctx->grid_gy + ctx->cur_row * ctx->pitch_y);
        }
        page_edit_widget_set_translate(ctx, cell, 0, 0);
    } else if (code == LV_EVENT_PRESSING) {
        if (!ctx->dragging) {
            if (abs(p.x - ctx->press_x) > 4 || abs(p.y - ctx->press_y) > 4) ctx->dragging = true;
        }
        if (!ctx->dragging || ctx->pitch_x <= 0 || ctx->pitch_y <= 0) return;
        int target_x = ctx->obj_x + (p.x - ctx->press_x);
        int target_y = ctx->obj_y + (p.y - ctx->press_y);
        int col = (int)lroundf((float)(target_x - ctx->grid_gx) / (float)ctx->pitch_x);
        int row = (int)lroundf((float)(target_y - ctx->grid_gy) / (float)ctx->pitch_y);
        int max_col = ctx->cols - ctx->cell_span_w;
        if (max_col < 0) max_col = 0;
        if (col < 0) col = 0;
        if (col > max_col) col = max_col;
        if (row < 0) row = 0;
        if (row > 60) row = 60;
        ctx->cur_col = col;
        ctx->cur_row = row;
        int snapped_x = ctx->grid_gx + col * ctx->pitch_x + ctx->cell_off_x;
        int snapped_y = ctx->grid_gy + row * ctx->pitch_y + ctx->cell_off_y;
        page_edit_widget_set_translate(ctx, cell, snapped_x - ctx->obj_x,
                                       snapped_y - ctx->obj_y);
        lv_obj_set_style_bg_opa(cell, pct_opa(24), 0);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!ctx->dragging) return;
        ctx->dragging = false;
        page_edit_widget_set_translate(ctx, cell, 0, 0);
        lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
        if (code == LV_EVENT_PRESS_LOST) return;
        int screen = ctx->screen;
        if (screen < 0 || screen >= ui->layout.screen_count) return;
        if (thyme_layout_move_widget_to_slot(&ui->layout, screen, ctx->index,
                                             ctx->cur_col, ctx->cur_row)) {
            save_layout_ui(ui);
            rebuild_home_pages(ui);
            page_edit_rebuild(ui);
        }
    }
}

static void page_edit_make_widget_box(thyme_ui_t *ui, lv_obj_t *layer, int wi,
                                      const char *id,
                                      int x, int y, int w, int h, lv_obj_t *visual)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *box = plain_obj(layer);
    lv_obj_set_clickable(box, true);
    lv_obj_set_event_bubble(box, false);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_bg_color(box, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(box, S(12), 0);
    lv_obj_set_style_border_width(box, S(1), 0);
    lv_obj_set_style_border_color(box, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_border_opa(box, LV_OPA_0, 0);
    edit_widget_ctx_t *c = &ui->page_widget_drag_ctx[wi % THYME_LAYOUT_WIDGET_MAX];
    memset(c, 0, sizeof(*c));
    c->ui = ui;
    c->visual = visual;
    c->screen = ui->page_edit_screen;
    snprintf(c->widget_id, sizeof(c->widget_id), "%s", id);
    c->index = wi;
    c->dragging = false;
    c->obj_x = x;
    c->obj_y = y;
    lv_obj_add_event_cb(box, page_edit_widget_event_cb, LV_EVENT_PRESSED, c);
    lv_obj_add_event_cb(box, page_edit_widget_event_cb, LV_EVENT_PRESSING, c);
    lv_obj_add_event_cb(box, page_edit_widget_event_cb, LV_EVENT_RELEASED, c);
    lv_obj_add_event_cb(box, page_edit_widget_event_cb, LV_EVENT_PRESS_LOST, c);
}

static void page_edit_rebuild(thyme_ui_t *ui)
{
    if (!ui || !ui->page_edit_touch_layer) return;
    lv_obj_clean(ui->page_edit_touch_layer);
    if (!ui->page_edit_open) return;
    int si = ui->page_edit_screen;
    if (si < 0) si = 0;
    if (si >= ui->layout.screen_count) si = ui->layout.screen_count - 1;
    ui->page_edit_screen = si;
    const thyme_theme_t *t = ui->theme;
    const thyme_launcher_theme_t *ln = &t->launcher;
    int status_h = t->status.visible ? t->status.height : 0;
    int home_h = ui->screen_h - status_h - dock_reserve_height(ui);
    if (home_h < 40) home_h = 40;
    home_layout_t lo;
    compute_home_layout(ui, si, home_h, &lo);
    lv_obj_t *layer = ui->page_edit_touch_layer;
    const thyme_layout_screen_t *ls = &ui->layout.screens[si];

    for (int wi = 0; wi < lo.widget_count && wi < THYME_LAYOUT_WIDGET_MAX; wi++) {
        const char *wid = lo.widget_ids[wi];
        int wx = lo.grid_x + lo.widget_x[wi];
        int wy = status_h + lo.grid_y + lo.widget_y[wi];
        page_edit_make_widget_box(ui, layer, wi, wid, wx, wy,
                                  lo.widget_w[wi], lo.widget_h[wi],
                                  ui->widget_visuals[si][wi]);
        widget_remove_ctx_t *wc = &ui->page_widget_remove_ctx[wi];
        wc->ui = ui;
        wc->screen = si;
        strncpy(wc->id, wid, sizeof(wc->id) - 1);
        wc->id[sizeof(wc->id) - 1] = '\0';
        page_edit_make_badge(layer, wx + lo.widget_w[wi] - S(18), wy - S(2),
                             page_edit_remove_widget_cb, wc);
    }

    int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(2) : ln->padding;
    int gx = lo.grid_x + ln->padding;
    int gy = status_h + lo.grid_y + pad_top;
    int limit = ls->app_count < THYME_LAYOUT_APP_MAX ? ls->app_count : THYME_LAYOUT_APP_MAX;
    for (int i = 0; i < limit; i++) {
        int app_idx = thyme_layout_app_index(ui->apps, ls->app_ids[i]);
        if (app_idx < 0) continue;
        int col = thyme_layout_app_col(&ui->layout, ls, i), row = thyme_layout_app_row(&ui->layout, ls, i);
        if (col < 0 || col >= lo.cols || row < 0) { col = i % lo.cols; row = i / lo.cols; }
        const thyme_app_t *app = &ui->apps->apps[app_idx];
        int px = gx + col * (lo.cell_w + ln->gap);
        int py = gy + row * (lo.cell_h + ln->gap);
        lv_obj_t *cell = plain_obj(layer);
        lv_obj_set_clickable(cell, true);
        lv_obj_set_event_bubble(cell, false);
        lv_obj_set_pos(cell, px, py);
        lv_obj_set_size(cell, lo.cell_w, lo.cell_h);
        lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(cell, to_lv_color(t->palette.accent), 0);
        lv_obj_set_style_radius(cell, S(5), 0);
        lv_obj_set_style_pad_all(cell, S(2), 0);
        lv_obj_set_style_pad_row(cell, S(2), 0);
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        thyme_color_t glyph_color = ln->style == THYME_LAUNCHER_ICONS ? ln->label :
            (app->has_color ? app->color : t->palette.accent);
        lv_obj_t *icon = make_edit_icon(ui, cell, app, ui->scale,
            (int)lroundf((float)ln->glyph_font_size * ui->scale), glyph_color);
        lv_obj_set_clickable(icon, false);
        lv_obj_t *spacer = plain_obj(cell);
        lv_obj_set_size(spacer, lo.cell_w - S(8), S(16));
        lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
        edit_cell_ctx_t *c = &ui->edit_cell_ctx[i];
        c->ui = ui;
        c->screen = si;
        c->pos = i;
        c->app_idx = app_idx;
        c->dragging = false;
        lv_obj_add_event_cb(cell, page_edit_cell_event_cb, LV_EVENT_PRESSED, c);
        lv_obj_add_event_cb(cell, page_edit_cell_event_cb, LV_EVENT_PRESSING, c);
        lv_obj_add_event_cb(cell, page_edit_cell_event_cb, LV_EVENT_RELEASED, c);
        lv_obj_add_event_cb(cell, page_edit_cell_event_cb, LV_EVENT_PRESS_LOST, c);
        page_edit_make_badge(layer, px + lo.cell_w - S(18), py - S(2),
                             page_edit_remove_icon_cb, c);
    }
    if (ui->dock && ui->theme->dock.visible &&
        !lv_obj_is_hidden(ui->dock)) {
        lv_obj_update_layout(ui->dock);
        for (int ai = 0; ai < ui->apps->count; ai++) {
            if (!ui->apps->apps[ai].dock || !ui->dock_app_btns[ai]) continue;
            lv_area_t da;
            lv_obj_get_coords(ui->dock_app_btns[ai], &da);
            dock_remove_ctx_t *dc = &ui->dock_remove_ctx[ai];
            dc->ui = ui;
            dc->app_idx = ai;
            page_edit_make_badge(layer, da.x2 - S(16), da.y1 - S(2),
                                 dock_remove_cb, dc);
        }
    }
    page_edit_update_widget_panel(ui);
}

static void page_edit_screens_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    close_page_edit(ui);
    open_edit(ui);
}

static void build_page_edit_overlay(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->page_edit_overlay = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(overlay, true);

    int bar_h = t->status.visible ? t->status.height : 0;
    if (bar_h < S(28)) bar_h = S(28);
    lv_obj_t *bar = plain_obj(overlay);
    ui->page_edit_bar = bar;
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_size(bar, ui->screen_w, bar_h);
    lv_obj_set_style_bg_color(bar, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bar, S(1), 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(bar, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_border_opa(bar, LV_OPA_60, 0);

    lv_obj_t *title = make_label_lv(bar, "Edit mode", pick_font(14), ui->pal.text);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, S(14), 0);

    int btn_w = ui->screen_w / 3;
    if (btn_w > S(150)) btn_w = S(150);
    if (btn_w < S(92)) btn_w = S(92);
    int btn_h = bar_h - S(6);
    if (btn_h < S(20)) btn_h = S(20);
    int btn_x = ui->screen_w - btn_w - S(6);
    int btn_y = (bar_h - btn_h) / 2;

    lv_obj_t *btn = plain_obj(bar);
    lv_obj_set_pos(btn, btn_x, btn_y);
    lv_obj_set_size(btn, btn_w, btn_h);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_style_bg_color(btn, ui->pal.raised, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn, S(4), 0);
    lv_obj_set_style_border_width(btn, S(1), 0);
    lv_obj_set_style_border_color(btn, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_bg_color(btn, ui->pal.outline, LV_STATE_PRESSED);
    lv_obj_t *bl = make_label(btn, "Edit Screens", pick_font(12), t->palette.on_surface);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, page_edit_screens_cb, LV_EVENT_CLICKED, ui);

    int wbtn_w = ui->screen_w < S(360) ? S(82) : S(96);
    int wbtn_x = btn_x - S(6) - wbtn_w;
    if (wbtn_x < S(86)) wbtn_x = S(86);
    lv_obj_t *wbtn = plain_obj(bar);
    lv_obj_set_pos(wbtn, wbtn_x, btn_y);
    lv_obj_set_size(wbtn, wbtn_w, btn_h);
    lv_obj_set_clickable(wbtn, true);
    lv_obj_set_style_bg_color(wbtn, ui->pal.raised, 0);
    lv_obj_set_style_bg_opa(wbtn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(wbtn, S(4), 0);
    lv_obj_set_style_border_width(wbtn, S(1), 0);
    lv_obj_set_style_border_color(wbtn, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_bg_color(wbtn, ui->pal.outline, LV_STATE_PRESSED);
    lv_obj_t *wl = make_label(wbtn, "+ Widget", pick_font(12), t->palette.on_surface);
    lv_obj_center(wl);
    lv_obj_add_event_cb(wbtn, page_edit_widgets_btn_cb, LV_EVENT_CLICKED, ui);

    lv_obj_t *touch = plain_obj(overlay);
    ui->page_edit_touch_layer = touch;
    lv_obj_set_pos(touch, 0, 0);
    lv_obj_set_size(touch, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_opa(touch, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(touch, false);

    int wcount = 2 + ui->widget_reg.count;
    if (wcount > 2 + THYME_WIDGET_PKG_MAX) wcount = 2 + THYME_WIDGET_PKG_MAX;
    int pw = S(178);
    if (pw > ui->screen_w - S(12)) pw = ui->screen_w - S(12);
    int item_h = S(34);
    int item_gap = S(6);
    int full_ph = S(16) + wcount * (item_h + item_gap);
    int max_ph = ui->screen_h - bar_h - S(16);
    if (max_ph < S(80)) max_ph = S(80);
    int ph = full_ph < max_ph ? full_ph : max_ph;
    int px = ui->screen_w - S(6) - pw;
    if (px < S(6)) px = S(6);
    int py = bar_h + S(4);
    lv_obj_t *panel = plain_obj(overlay);
    ui->page_widget_panel = panel;
    lv_obj_set_clickable(panel, true);
    lv_obj_set_pos(panel, px, py);
    lv_obj_set_size(panel, pw, ph);
    lv_obj_set_scrollable(panel, true);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_color(panel, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(panel, pct_opa(96), 0);
    lv_obj_set_style_radius(panel, S(6), 0);
    lv_obj_set_style_border_width(panel, S(1), 0);
    lv_obj_set_style_border_color(panel, to_lv_color(t->palette.accent), 0);
    ui->page_widget_item_count = 0;
    for (int i = 0; i < wcount; i++) {
        const char *wid = NULL;
        if (i == 0) wid = "clock";
        else if (i == 1) wid = "search";
        else wid = ui->widget_reg.pkgs[i - 2].id;
        widget_pick_ctx_t *item = &ui->page_widget_items[ui->page_widget_item_count];
        memset(item, 0, sizeof(*item));
        item->ui = ui;
        strncpy(item->id, wid, sizeof(item->id) - 1);
        item->id[sizeof(item->id) - 1] = '\0';
        const char *name = widget_display_name(ui, wid);
        char label[THYME_WIDGET_NAME_MAX + 8];
        snprintf(label, sizeof(label), "%s  +", name);
        item->label = make_edit_chip(ui, panel, S(8), S(8) + i * (item_h + item_gap),
                                     pw - S(16), item_h, label,
                                     page_edit_toggle_widget_cb, item);
        lv_obj_set_width(item->label, pw - S(16) - S(12));
        lv_label_set_long_mode(item->label, LV_LABEL_LONG_MODE_DOTS);
        ui->page_widget_item_count++;
    }
    page_edit_update_widget_panel(ui);
    lv_obj_set_hidden(panel, true);
    ui->page_widgets_open = false;

    lv_obj_move_foreground(bar);
    lv_obj_set_hidden(overlay, true);
}

static void open_page_edit(thyme_ui_t *ui, int screen)
{
    if (!ui || ui->page_edit_open || ui->edit_open || ui->recents_open || ui->picker_open ||
        ui->settings_open || ui->search_open || ui->quick_open) {
        return;
    }
    if (ui->theme->editor.style == THYME_EDITOR_NONE) return;
    if (screen < 0) screen = 0;
    if (screen >= ui->layout.screen_count) screen = ui->layout.screen_count - 1;
    ui->page_edit_open = true;
    ui->page_edit_screen = screen;
    ui->layout.current = screen;
    show_if(ui->home_layer, true);
    show_if(ui->status_bar, false);
    show_if(ui->dock, ui->theme->dock.visible);
    show_if(ui->drawer, false);
    show_if(ui->edit_overlay, false);
    go_to_screen(ui, screen, false);
    ui->page_widgets_open = false;
    if (ui->page_widget_panel) lv_obj_set_hidden(ui->page_widget_panel, true);
    show_if(ui->page_edit_overlay, true);
    page_edit_rebuild(ui);
}

static void close_page_edit(thyme_ui_t *ui)
{
    if (!ui || !ui->page_edit_open) return;
    ui->page_edit_open = false;
    ui->page_widgets_open = false;
    if (ui->page_widget_panel) lv_obj_set_hidden(ui->page_widget_panel, true);
    if (ui->page_edit_touch_layer) lv_obj_clean(ui->page_edit_touch_layer);
    show_if(ui->page_edit_overlay, false);
    show_if(ui->home_layer, true);
    show_if(ui->status_bar, ui->theme->status.visible);
    show_if(ui->dock, ui->theme->dock.visible);
}

static void drawer_gesture_cb(lv_event_t *e);
static void drawer_widget_drag_cb(lv_event_t *e);
static void drawer_tab_apps_cb(lv_event_t *e);
static void drawer_tab_widgets_cb(lv_event_t *e);
static void drawer_update_chrome(thyme_ui_t *ui);

static lv_obj_t *make_drawer_widget_card(thyme_ui_t *ui, lv_obj_t *parent,
                                         const char *id, int x, int y, int w, int h,
                                         drawer_widget_ctx_t *ctx)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *card = plain_obj(parent);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_clickable(card, true);
    lv_obj_set_event_bubble(card, true);
    lv_obj_set_style_bg_color(card, to_lv_color(t->palette.surface_alt), 0);
    lv_obj_set_style_bg_opa(card, pct_opa(78), 0);
    lv_obj_set_style_radius(card, S(10), 0);
    lv_obj_set_style_border_width(card, S(1), 0);
    lv_obj_set_style_border_color(card, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_border_opa(card, LV_OPA_50, 0);
    lv_obj_set_style_bg_color(card, ui->pal.raised, LV_STATE_PRESSED);

    int icon_box = S(52);
    int ix = S(8);
    int iy = (h - icon_box) / 2;
    if (strcmp(id, "clock") == 0) {
        const thyme_image_asset_t *a = thyme_theme_find_image(t, "clock_dial");
        lv_image_dsc_t *dsc = a ? get_asset_image(ui, a) : NULL;
        if (dsc) {
            lv_obj_t *img = lv_image_create(card);
            lv_image_set_src(img, dsc);
            lv_obj_set_pos(img, ix + S(4), iy + S(4));
            lv_obj_set_size(img, icon_box - S(8), icon_box - S(8));
            lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
            lv_obj_set_clickable(img, false);
        }
    } else if (strcmp(id, "search") == 0) {
        const thyme_image_asset_t *a = thyme_theme_find_icon(t, "search");
        lv_image_dsc_t *dsc = a ? get_asset_image(ui, a) : NULL;
        if (dsc) {
            lv_obj_t *img = lv_image_create(card);
            lv_image_set_src(img, dsc);
            lv_obj_set_pos(img, ix + S(8), iy + S(8));
            lv_obj_set_size(img, icon_box - S(16), icon_box - S(16));
            lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
            lv_obj_set_clickable(img, false);
        }
    } else {
        const thyme_widget_pkg_t *pkg = thyme_widget_find(&ui->widget_reg, id);
        if (pkg) {
            custom_widget_render(ui, card, pkg, ix, iy, icon_box, icon_box,
                                 -1, -1, true, 0.5f, NULL);
        }
    }
    lv_obj_t *lbl = make_label(card, widget_display_name(ui, id),
                               pick_font(14), t->palette.on_surface);
    lv_obj_set_pos(lbl, ix + icon_box + S(6), 0);
    lv_obj_set_size(lbl, w - ix - icon_box - S(12), h);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_clickable(lbl, false);

    if (ctx) {
        ctx->ui = ui;
        snprintf(ctx->id, sizeof(ctx->id), "%s", id);
        lv_obj_add_event_cb(card, drawer_widget_drag_cb, LV_EVENT_PRESSED, ctx);
        lv_obj_add_event_cb(card, drawer_widget_drag_cb, LV_EVENT_PRESSING, ctx);
        lv_obj_add_event_cb(card, drawer_widget_drag_cb, LV_EVENT_RELEASED, ctx);
        lv_obj_add_event_cb(card, drawer_widget_drag_cb, LV_EVENT_PRESS_LOST, ctx);
    }
    return card;
}

/* Light scrim over the live wallpaper behind the Apps drawer. */
static void build_drawer(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    const thyme_launcher_theme_t *ln = &t->launcher;
    int top = t->status.visible ? t->status.height : 0;
    int dock_reserve = dock_reserve_height(ui);
    int h = ui->screen_h - top - dock_reserve;
    if (h < 40) h = 40;

    /* Light scrim over the live wallpaper; home widgets/icons stay hidden. */
    lv_obj_t *backdrop = plain_obj(ui->screen);
    ui->drawer_bg = backdrop;
    lv_obj_set_pos(backdrop, 0, top);
    lv_obj_set_size(backdrop, ui->screen_w, h);
    lv_obj_set_style_bg_color(backdrop, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(backdrop, pct_opa(22), 0);
    lv_obj_set_clickable(backdrop, false);
    if (ui->home_layer) {
        int hi = lv_obj_get_index(ui->home_layer);
        if (hi >= 0) lv_obj_move_to_index(backdrop, hi);
    }
    lv_obj_set_hidden(backdrop, true);

    lv_obj_t *drawer = plain_obj(ui->screen);
    ui->drawer = drawer;
    lv_obj_set_pos(drawer, 0, top);
    lv_obj_set_size(drawer, ui->screen_w, h);
    lv_obj_set_style_bg_opa(drawer, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(drawer, false);

    int tab_h = S(36);
    int content_h = h - tab_h;
    if (content_h < 60) content_h = 60;
    int cols = dynamic_grid_cols(ui, ui->screen_w);
    int cell_w = grid_cell_width(ui, ui->screen_w);
    int cell_h = cell_w;
    int pad_x = ln->padding;
    int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(8) : ln->padding;
    int pad_bottom = S(24);
    int pitch = cell_w + ln->gap;
    int rows = (content_h - pad_top - pad_bottom + ln->gap) / (pitch > 0 ? pitch : 1);
    if (rows < 1) rows = 1;
    int per_page = cols * rows;
    int app_count = ui->apps->count;
    int app_pages = app_count > 0 ? (app_count + per_page - 1) / per_page : 0;
    if (app_pages < 1) app_pages = 1;
    ui->drawer_app_pages = app_pages;
    int page_count = app_pages + 1; /* last page is the widget picker */
    ui->drawer_page_count = page_count;
    ui->drawer_page = 0;

    /* APPS / WIDGETS header tabs (tap text to switch drawers). */
    lv_obj_t *tabs = plain_obj(drawer);
    ui->drawer_tabs = tabs;
    lv_obj_set_pos(tabs, 0, 0);
    lv_obj_set_size(tabs, ui->screen_w, tab_h);
    lv_obj_set_style_bg_opa(tabs, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(tabs, false);
    int tab_w = ui->screen_w / 2;
    lv_obj_t *tab_apps = plain_obj(tabs);
    lv_obj_set_pos(tab_apps, 0, 0);
    lv_obj_set_size(tab_apps, tab_w, tab_h);
    lv_obj_set_clickable(tab_apps, true);
    lv_obj_set_style_bg_opa(tab_apps, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(tab_apps, drawer_tab_apps_cb, LV_EVENT_CLICKED, ui);
    ui->drawer_tab_label_apps = make_label_lv(tab_apps, "APPS", pick_font(14), ui->pal.text);
    lv_obj_center(ui->drawer_tab_label_apps);
    add_ui_transition(ui, ui->drawer_tab_label_apps);
    ui->drawer_tab_line_apps = plain_obj(tab_apps);
    lv_obj_set_size(ui->drawer_tab_line_apps, S(84), S(3));
    lv_obj_align(ui->drawer_tab_line_apps, LV_ALIGN_BOTTOM_MID, 0, -S(2));
    lv_obj_set_style_bg_color(ui->drawer_tab_line_apps, ui->pal.accent, 0);
    lv_obj_set_style_bg_opa(ui->drawer_tab_line_apps, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ui->drawer_tab_line_apps, S(1), 0);
    add_ui_transition(ui, ui->drawer_tab_line_apps);

    lv_obj_t *tab_widgets = plain_obj(tabs);
    lv_obj_set_pos(tab_widgets, tab_w, 0);
    lv_obj_set_size(tab_widgets, ui->screen_w - tab_w, tab_h);
    lv_obj_set_clickable(tab_widgets, true);
    lv_obj_set_style_bg_opa(tab_widgets, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(tab_widgets, drawer_tab_widgets_cb, LV_EVENT_CLICKED, ui);
    ui->drawer_tab_label_widgets = make_label_lv(tab_widgets, "WIDGETS", pick_font(14), ui->pal.muted);
    lv_obj_center(ui->drawer_tab_label_widgets);
    add_ui_transition(ui, ui->drawer_tab_label_widgets);
    ui->drawer_tab_line_widgets = plain_obj(tab_widgets);
    lv_obj_set_size(ui->drawer_tab_line_widgets, S(84), S(3));
    lv_obj_align(ui->drawer_tab_line_widgets, LV_ALIGN_BOTTOM_MID, 0, -S(2));
    lv_obj_set_style_bg_color(ui->drawer_tab_line_widgets, ui->pal.accent, 0);
    lv_obj_set_style_bg_opa(ui->drawer_tab_line_widgets, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(ui->drawer_tab_line_widgets, S(1), 0);
    add_ui_transition(ui, ui->drawer_tab_line_widgets);

    lv_obj_t *pages = plain_obj(drawer);
    ui->drawer_pages = pages;
    lv_obj_set_pos(pages, 0, tab_h);
    lv_obj_set_size(pages, ui->screen_w * page_count, content_h);
    lv_obj_set_style_bg_opa(pages, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(pages, true);
    lv_obj_set_event_bubble(pages, false);
    lv_obj_add_event_cb(pages, drawer_gesture_cb, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(pages, drawer_gesture_cb, LV_EVENT_PRESSING, ui);
    lv_obj_add_event_cb(pages, drawer_gesture_cb, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(pages, drawer_gesture_cb, LV_EVENT_PRESS_LOST, ui);

    int shown_apps = 0;
    for (int pi = 0; pi < app_pages; pi++) {
        lv_obj_t *page = plain_obj(pages);
        lv_obj_set_pos(page, pi * ui->screen_w, 0);
        lv_obj_set_size(page, ui->screen_w, content_h);
        lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, 0);
        lv_obj_set_event_bubble(page, true);
        for (int k = 0; k < per_page && shown_apps < app_count; k++, shown_apps++) {
            int col = k % cols;
            int row = k / cols;
            lv_obj_t *cell = make_app_cell(ui, page, shown_apps, cell_w, cell_h, true);
            lv_obj_set_pos(cell, pad_x + col * pitch, pad_top + row * pitch);
        }
    }

    lv_obj_t *wpage = plain_obj(pages);
    lv_obj_set_pos(wpage, app_pages * ui->screen_w, 0);
    lv_obj_set_size(wpage, ui->screen_w, content_h);
    lv_obj_set_style_bg_opa(wpage, LV_OPA_TRANSP, 0);
    lv_obj_set_event_bubble(wpage, true);
    lv_obj_set_scrollable(wpage, true);
    lv_obj_set_scroll_dir(wpage, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(wpage, LV_SCROLLBAR_MODE_OFF);
    int wm = S(10);
    int wgap = S(8);
    int card_h = S(72);
    int wcols = (ui->screen_w - 2 * wm + wgap) / (S(140) + wgap);
    if (wcols < 2) wcols = 2;
    if (wcols > 8) wcols = 8;
    int card_w = (ui->screen_w - 2 * wm - (wcols - 1) * wgap) / wcols;
    int wy0 = S(8);
    int item = 0;
    int max_items = 2 + ui->widget_reg.count;
    if (max_items > 2 + THYME_WIDGET_PKG_MAX) max_items = 2 + THYME_WIDGET_PKG_MAX;
    for (int i = 0; i < max_items; i++) {
        const char *wid = i == 0 ? "clock" :
                          i == 1 ? "search" : ui->widget_reg.pkgs[i - 2].id;
        int wc = item % wcols;
        int wr = item / wcols;
        drawer_widget_ctx_t *ctx = &ui->drawer_widget_ctx[i];
        make_drawer_widget_card(ui, wpage, wid,
                                wm + wc * (card_w + wgap), wy0 + wr * (card_h + wgap),
                                card_w, card_h, ctx);
        item++;
    }
    int total_h = wy0 + ((item + wcols - 1) / wcols) * (card_h + wgap) + S(10);
    lv_obj_t *wspacer = plain_obj(wpage);
    lv_obj_set_pos(wspacer, 0, total_h);
    lv_obj_set_size(wspacer, 1, 1);
    lv_obj_set_style_bg_opa(wspacer, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(wspacer, false);

    /* Page dots (one per app page) at the bottom of the drawer. */
    lv_obj_t *dots = plain_obj(drawer);
    ui->drawer_dots = dots;
    lv_obj_set_pos(dots, 0, h - S(16));
    lv_obj_set_size(dots, ui->screen_w, S(10));
    lv_obj_set_style_bg_opa(dots, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots, S(6), 0);
    lv_obj_set_clickable(dots, false);
    for (int i = 0; i < app_pages && i < THYME_APP_MAX; i++) {
        lv_obj_t *dot = plain_obj(dots);
        ui->drawer_dot_objs[i] = dot;
        lv_obj_set_size(dot, S(7), S(7));
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, to_lv_color(t->palette.muted), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_60, 0);
    }
    for (int i = app_pages; i < THYME_APP_MAX; i++) ui->drawer_dot_objs[i] = NULL;
    drawer_update_chrome(ui);
    lv_obj_set_hidden(drawer, true);
}

static void drawer_geometry(const thyme_ui_t *ui, int *top, int *h)
{
    int t = ui->theme->status.visible ? ui->theme->status.height : 0;
    int hh = ui->screen_h - t - dock_reserve_height(ui);
    if (hh < 40) hh = 40;
    if (top) *top = t;
    if (h) *h = hh;
}

static void drawer_stop_anims(thyme_ui_t *ui)
{
    if (!ui) return;
    if (ui->home_layer) {
        lv_anim_delete(ui->home_layer, anim_set_translate_y_cb);
        lv_anim_delete(ui->home_layer, anim_set_y_cb);
        lv_anim_delete(ui->home_layer, anim_set_opa_cb);
    }
    if (ui->drawer_pages) {
        lv_anim_delete(ui->drawer_pages, anim_set_translate_y_cb);
        lv_anim_delete(ui->drawer_pages, anim_set_x_cb);
        lv_anim_delete(ui->drawer_pages, anim_set_opa_cb);
    }
    if (ui->drawer_bg) lv_anim_delete(ui->drawer_bg, anim_set_opa_cb);
    if (ui->drawer_tabs) lv_anim_delete(ui->drawer_tabs, anim_set_opa_cb);
    if (ui->drawer_dots) lv_anim_delete(ui->drawer_dots, anim_set_opa_cb);
}

static void drawer_reset_translates(thyme_ui_t *ui)
{
    if (!ui) return;
    if (ui->home_layer) {
        lv_anim_delete(ui->home_layer, anim_set_translate_y_cb);
        lv_anim_delete(ui->home_layer, anim_set_opa_cb);
        lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
        lv_obj_set_style_opa(ui->home_layer, LV_OPA_COVER, 0);
    }
    if (ui->drawer_pages) {
        lv_anim_delete(ui->drawer_pages, anim_set_translate_y_cb);
        lv_anim_delete(ui->drawer_pages, anim_set_opa_cb);
        lv_obj_set_style_translate_y(ui->drawer_pages, 0, 0);
        lv_obj_set_style_opa(ui->drawer_pages, LV_OPA_COVER, 0);
    }
    if (ui->drawer_bg) {
        lv_anim_delete(ui->drawer_bg, anim_set_opa_cb);
        lv_obj_set_style_opa(ui->drawer_bg, LV_OPA_COVER, 0);
    }
    if (ui->drawer_tabs) {
        lv_anim_delete(ui->drawer_tabs, anim_set_opa_cb);
        lv_obj_set_style_opa(ui->drawer_tabs, LV_OPA_COVER, 0);
    }
    if (ui->drawer_dots) {
        lv_anim_delete(ui->drawer_dots, anim_set_opa_cb);
        lv_obj_set_style_opa(ui->drawer_dots, LV_OPA_COVER, 0);
    }
}

static void drawer_open_completed_cb(lv_anim_t *a)
{
    thyme_ui_t *ui = lv_anim_get_user_data(a);
    if (!ui || !ui->drawer_open) return;
    if (ui->home_layer) {
        lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
        lv_obj_set_style_opa(ui->home_layer, LV_OPA_COVER, 0);
        show_if(ui->home_layer, false);
    }
}

static void drawer_close_completed_cb(lv_anim_t *a)
{
    thyme_ui_t *ui = lv_anim_get_user_data(a);
    if (!ui || ui->drawer_open) return;
    show_if(ui->drawer, false);
    show_if(ui->drawer_bg, false);
    if (ui->drawer_pages) {
        lv_obj_set_style_translate_y(ui->drawer_pages, 0, 0);
        lv_obj_set_style_opa(ui->drawer_pages, LV_OPA_COVER, 0);
    }
    if (ui->drawer_bg) lv_obj_set_style_opa(ui->drawer_bg, LV_OPA_COVER, 0);
    if (ui->drawer_tabs) lv_obj_set_style_opa(ui->drawer_tabs, LV_OPA_COVER, 0);
    if (ui->drawer_dots) lv_obj_set_style_opa(ui->drawer_dots, LV_OPA_COVER, 0);
    if (ui->home_layer) {
        lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
        lv_obj_set_style_opa(ui->home_layer, LV_OPA_COVER, 0);
        show_if(ui->home_layer, true);
    }
    if (!ui->app_active) show_if(ui->dock, ui->theme->dock.visible);
}

static void drawer_open_animated(thyme_ui_t *ui)
{
    if (!ui || !ui->drawer || ui->drawer_open) return;
    int top = 0, h = 0;
    drawer_geometry(ui, &top, &h);
    ui->drawer_open = true;
    ui->drawer_page = 0;
    ui->drawer_swiping = false;
    drawer_stop_anims(ui);
    if (ui->drawer_pages) {
        lv_obj_set_x(ui->drawer_pages, 0);
        lv_obj_set_style_translate_y(ui->drawer_pages, 0, 0);
    }
    drawer_update_chrome(ui);
    show_if(ui->drawer_bg, true);
    show_if(ui->drawer, true);
    show_if(ui->dock, false);
    if (ui->home_layer) {
        show_if(ui->home_layer, true);
        lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
    }
    int dur = motion_ms(ui, 240);
    if (dur <= 0) {
        if (ui->home_layer) {
            lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
            lv_obj_set_style_opa(ui->home_layer, LV_OPA_COVER, 0);
            show_if(ui->home_layer, false);
        }
        if (ui->drawer_pages) lv_obj_set_style_opa(ui->drawer_pages, LV_OPA_COVER, 0);
        if (ui->drawer_bg) lv_obj_set_style_opa(ui->drawer_bg, LV_OPA_COVER, 0);
        if (ui->drawer_tabs) lv_obj_set_style_opa(ui->drawer_tabs, LV_OPA_COVER, 0);
        if (ui->drawer_dots) lv_obj_set_style_opa(ui->drawer_dots, LV_OPA_COVER, 0);
        return;
    }
    if (ui->drawer_bg) animate_opa_ex(ui->drawer_bg, 0, 255, dur, NULL, NULL);
    if (ui->drawer_tabs) animate_opa_ex(ui->drawer_tabs, 0, 255, dur, NULL, NULL);
    if (ui->drawer_dots) animate_opa_ex(ui->drawer_dots, 0, 255, dur, NULL, NULL);
    if (ui->home_layer) {
        animate_translate_y_ex(ui->home_layer, 0, h, dur, drawer_open_completed_cb, ui);
        animate_opa_ex(ui->home_layer, 255, 0, dur, NULL, NULL);
    }
    if (ui->drawer_pages) {
        animate_opa_ex(ui->drawer_pages, 0, 255, dur, NULL, NULL);
    }
}

static void drawer_close_animated(thyme_ui_t *ui)
{
    if (!ui || !ui->drawer || !ui->drawer_open) return;
    int top = 0, h = 0;
    drawer_geometry(ui, &top, &h);
    ui->drawer_open = false;
    ui->drawer_swiping = false;
    drawer_stop_anims(ui);
    show_if(ui->drawer_bg, true);
    show_if(ui->drawer, true);
    if (ui->home_layer) {
        show_if(ui->home_layer, true);
        lv_obj_set_style_translate_y(ui->home_layer, h, 0);
    }
    int dur = motion_ms(ui, 220);
    if (dur <= 0) {
        if (ui->home_layer) {
            lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
            lv_obj_set_style_opa(ui->home_layer, LV_OPA_COVER, 0);
        }
        if (ui->drawer_pages) {
            lv_obj_set_style_translate_y(ui->drawer_pages, 0, 0);
            lv_obj_set_style_opa(ui->drawer_pages, LV_OPA_COVER, 0);
        }
        if (ui->drawer_bg) lv_obj_set_style_opa(ui->drawer_bg, LV_OPA_COVER, 0);
        if (ui->drawer_tabs) lv_obj_set_style_opa(ui->drawer_tabs, LV_OPA_COVER, 0);
        if (ui->drawer_dots) lv_obj_set_style_opa(ui->drawer_dots, LV_OPA_COVER, 0);
        show_if(ui->drawer, false);
        show_if(ui->drawer_bg, false);
        if (!ui->app_active) show_if(ui->dock, ui->theme->dock.visible);
        return;
    }
    if (ui->drawer_bg) animate_opa_ex(ui->drawer_bg, 255, 0, dur, NULL, NULL);
    if (ui->drawer_tabs) animate_opa_ex(ui->drawer_tabs, 255, 0, dur, NULL, NULL);
    if (ui->drawer_dots) animate_opa_ex(ui->drawer_dots, 255, 0, dur, NULL, NULL);
    if (ui->home_layer) {
        animate_translate_y_ex(ui->home_layer, h, 0, dur, NULL, NULL);
        animate_opa_ex(ui->home_layer, 0, 255, dur, NULL, NULL);
    }
    if (ui->drawer_pages) {
        lv_obj_set_style_translate_y(ui->drawer_pages, 0, 0);
        animate_opa_ex(ui->drawer_pages, 255, 0, dur, drawer_close_completed_cb, ui);
    }
}

/* Immediate hide used when another overlay/app takes over. */
static void drawer_force_hide(thyme_ui_t *ui)
{
    if (!ui) return;
    drawer_stop_anims(ui);
    ui->drawer_open = false;
    ui->drawer_swiping = false;
    show_if(ui->drawer, false);
    show_if(ui->drawer_bg, false);
    drawer_reset_translates(ui);
}

static void drawer_force_show_page(thyme_ui_t *ui, int page)
{
    if (!ui || !ui->drawer) return;
    if (page < 0) page = 0;
    if (page >= ui->drawer_page_count) page = ui->drawer_page_count - 1;
    if (page < 0) page = 0;
    ui->drawer_page = page;
    drawer_stop_anims(ui);
    drawer_update_chrome(ui);
    ui->drawer_open = true;
    show_if(ui->drawer, true);
    show_if(ui->drawer_bg, true);
    show_if(ui->dock, false);
    if (ui->drawer_pages) {
        lv_obj_set_style_translate_y(ui->drawer_pages, 0, 0);
        lv_obj_set_style_opa(ui->drawer_pages, LV_OPA_COVER, 0);
        lv_obj_set_x(ui->drawer_pages, -page * ui->screen_w);
    }
    if (ui->drawer_bg) lv_obj_set_style_opa(ui->drawer_bg, LV_OPA_COVER, 0);
    if (ui->drawer_tabs) lv_obj_set_style_opa(ui->drawer_tabs, LV_OPA_COVER, 0);
    if (ui->drawer_dots) lv_obj_set_style_opa(ui->drawer_dots, LV_OPA_COVER, 0);
    if (ui->home_layer) {
        lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
        lv_obj_set_style_opa(ui->home_layer, LV_OPA_COVER, 0);
        show_if(ui->home_layer, false);
    }
}

static void drawer_force_show_home(thyme_ui_t *ui)
{
    if (!ui) return;
    drawer_stop_anims(ui);
    ui->drawer_open = false;
    ui->drawer_swiping = false;
    show_if(ui->drawer, false);
    show_if(ui->drawer_bg, false);
    if (ui->drawer_pages) {
        lv_obj_set_style_translate_y(ui->drawer_pages, 0, 0);
        lv_obj_set_style_opa(ui->drawer_pages, LV_OPA_COVER, 0);
    }
    if (ui->drawer_tabs) lv_obj_set_style_opa(ui->drawer_tabs, LV_OPA_COVER, 0);
    if (ui->drawer_dots) lv_obj_set_style_opa(ui->drawer_dots, LV_OPA_COVER, 0);
    if (ui->home_layer) {
        lv_obj_set_style_translate_y(ui->home_layer, 0, 0);
        lv_obj_set_style_opa(ui->home_layer, LV_OPA_COVER, 0);
        show_if(ui->home_layer, true);
    }
    show_if(ui->dock, ui->theme->dock.visible && !ui->app_active);
}

static void drawer_update_chrome(thyme_ui_t *ui)
{
    if (!ui || !ui->theme) return;
    bool widgets = ui->drawer_page >= ui->drawer_app_pages;
    if (ui->drawer_tab_label_apps) {
        lv_obj_set_style_text_color(ui->drawer_tab_label_apps,
            widgets ? ui->pal.muted : ui->pal.text, 0);
    }
    if (ui->drawer_tab_label_widgets) {
        lv_obj_set_style_text_color(ui->drawer_tab_label_widgets,
            widgets ? ui->pal.text : ui->pal.muted, 0);
    }
    if (ui->drawer_tab_line_apps) {
        lv_obj_set_style_bg_opa(ui->drawer_tab_line_apps,
                                widgets ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    }
    if (ui->drawer_tab_line_widgets) {
        lv_obj_set_style_bg_opa(ui->drawer_tab_line_widgets,
                                widgets ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    for (int i = 0; i < THYME_APP_MAX; i++) {
        lv_obj_t *dot = ui->drawer_dot_objs[i];
        if (!dot) continue;
        bool active = !widgets && i == ui->drawer_page;
        lv_obj_set_style_bg_color(dot, active ? ui->pal.accent : ui->pal.muted, 0);
        animate_page_dot(ui, dot, active);
    }
    if (ui->drawer_dots) {
        bool show_dots = !widgets && ui->drawer_app_pages > 0;
        show_if(ui->drawer_dots, show_dots);
    }
}

static void drawer_goto_page_animated(thyme_ui_t *ui, int page, int duration)
{
    if (!ui || !ui->drawer_pages) return;
    if (page < 0) page = 0;
    if (page >= ui->drawer_page_count) page = ui->drawer_page_count - 1;
    ui->drawer_page = page;
    ui->drawer_swiping = false;
    drawer_update_chrome(ui);
    int cur = lv_obj_get_x(ui->drawer_pages);
    animate_x(ui->drawer_pages, cur, -page * ui->screen_w, duration);
}

static void drawer_tab_apps_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || !ui->drawer_open || ui->drawer_drag_active) return;
    if (ui->drawer_page >= ui->drawer_app_pages) {
        drawer_goto_page_animated(ui, 0, motion_ms(ui, 200));
    }
}

static void drawer_tab_widgets_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || !ui->drawer_open || ui->drawer_drag_active) return;
    if (ui->drawer_page < ui->drawer_app_pages) {
        drawer_goto_page_animated(ui, ui->drawer_app_pages, motion_ms(ui, 200));
    }
}

static void drawer_gesture_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || !ui->drawer_pages) return;
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev) lv_indev_get_point(indev, &p);
    if (code == LV_EVENT_PRESSED) {
        if (ui->drawer_drag_active) { ui->drawer_swiping = false; return; }
        ui->drawer_swiping = false;
        ui->drawer_press_x = p.x;
        ui->drawer_press_y = p.y;
        ui->drawer_slide_base_x = -ui->drawer_page * ui->screen_w;
        lv_anim_delete(ui->drawer_pages, anim_set_x_cb);
    } else if (code == LV_EVENT_PRESSING) {
        if (ui->drawer_drag_active) return;
        int dx = p.x - ui->drawer_press_x;
        int dy = p.y - ui->drawer_press_y;
        if (!ui->drawer_swiping && abs(dx) > S(12) && abs(dx) > abs(dy)) {
            ui->drawer_swiping = true;
            ui->suppress_tile_click = true;
        }
        if (!ui->drawer_swiping) return;
        if (ui->drawer_page >= ui->drawer_app_pages) return;
        int x = ui->drawer_slide_base_x + dx;
        int max_page = ui->drawer_app_pages - 1;
        if (max_page < 0) max_page = 0;
        int minx = -max_page * ui->screen_w;
        if (x > 0) x = x / 3;
        if (x < minx) x = minx + (x - minx) / 3;
        lv_obj_set_x(ui->drawer_pages, x);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!ui->drawer_swiping) return;
        ui->drawer_swiping = false;
        int dx = p.x - ui->drawer_press_x;
        int target = ui->drawer_page;
        int max_page = ui->drawer_app_pages - 1;
        if (max_page < 0) max_page = 0;
        if (code == LV_EVENT_RELEASED) {
            if (dx < -ui->screen_w / 7 && target < max_page) target++;
            else if (dx > ui->screen_w / 7 && target > 0) target--;
        }
        int cur = lv_obj_get_x(ui->drawer_pages);
        drawer_goto_page_animated(ui, target, cur == -target * ui->screen_w ? 0 : motion_ms(ui, 200));
    }
}

/* ------------------------------------------------------------------------- */
/* Status bar                                                                */
/* ------------------------------------------------------------------------- */

static void build_status_bar(thyme_ui_t *ui)
{
    const thyme_status_theme_t *st = &ui->theme->status;
    if (!st->visible) return;

    lv_obj_t *bar = plain_obj(ui->screen);
    ui->status_bar = bar;
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_size(bar, ui->screen_w, st->height);
    lv_obj_set_style_bg_color(bar, to_lv_color(st->background), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_left(bar, S(10), 0);
    lv_obj_set_style_pad_right(bar, S(10), 0);
    lv_obj_set_clickable(bar, true);
    lv_obj_add_event_cb(bar, status_bar_clicked_cb, LV_EVENT_CLICKED, ui);
    lv_obj_add_event_cb(bar, status_bar_pressed_cb, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(bar, status_bar_pressing_cb, LV_EVENT_PRESSING, ui);
    lv_obj_add_event_cb(bar, status_bar_released_cb, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(bar, status_bar_press_lost_cb, LV_EVENT_PRESS_LOST, ui);

    const lv_font_t *font = pick_font(st->font_size);

    if (st->show_clock) {
        ui->status_clock = make_label(bar, "", font, st->text);
        if (st->clock_right) {
            lv_obj_align(ui->status_clock, LV_ALIGN_RIGHT_MID, st->show_battery ? -S(66) : 0, 0);
        } else {
            lv_obj_align(ui->status_clock, LV_ALIGN_LEFT_MID, 0, 0);
        }
    }
    if (st->show_title) {
        ui->status_title = make_label(bar, "", font, st->text);
        int title_w = ui->screen_w - S(130);
        if (title_w < S(60)) title_w = ui->screen_w - S(16);
        lv_obj_set_width(ui->status_title, title_w);
        lv_obj_set_style_text_align(ui->status_title, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(ui->status_title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_align(ui->status_title, LV_ALIGN_CENTER, 0, 0);
    }
    if (st->show_battery) {
        int box_w = S(60);
        lv_obj_t *box = plain_obj(bar);
        ui->status_battery_box = box;
        lv_obj_set_pos(box, 0, 0);
        lv_obj_set_size(box, box_w, st->height);
        lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
        lv_obj_align(box, LV_ALIGN_RIGHT_MID, 0, 0);

        int bw = S(20), bh = S(10);
        int pad = S(2);
        lv_obj_t *body = plain_obj(box);
        ui->status_battery_icon = body;
        lv_obj_set_size(body, bw, bh);
        lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(body, S(1), 0);
        lv_obj_set_style_border_color(body, to_lv_color(st->text), 0);
        lv_obj_set_style_radius(body, S(2), 0);
        lv_obj_align(body, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t *nub = plain_obj(body);
        lv_obj_set_size(nub, S(2), S(4));
        lv_obj_set_pos(nub, bw, (bh - S(4)) / 2);
        lv_obj_set_style_bg_color(nub, to_lv_color(st->text), 0);
        lv_obj_set_style_bg_opa(nub, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(nub, S(1), 0);

        lv_obj_t *fill = plain_obj(body);
        ui->status_battery_fill = fill;
        lv_obj_set_pos(fill, pad, pad);
        lv_obj_set_size(fill, 1, bh - 2 * pad);
        lv_obj_set_style_bg_color(fill, to_lv_color(st->text), 0);
        lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(fill, S(1), 0);
        ui->battery_fill_max = bw - 2 * pad - S(1);
        if (ui->battery_fill_max < 1) ui->battery_fill_max = 1;

        ui->status_battery = make_label(box, "", font, st->text);
        lv_obj_set_width(ui->status_battery, box_w - bw - S(4));
        lv_obj_set_style_text_align(ui->status_battery, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(ui->status_battery, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

/* ------------------------------------------------------------------------- */
/* Dock                                                                      */
/* ------------------------------------------------------------------------- */

static void home_pressed_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    ui->suppress_home_click = false;
}

static void home_clicked_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (ui->suppress_home_click) {
        ui->suppress_home_click = false;
        return;
    }
    if (ui->actions.show_home) ui->actions.show_home(ui->actions.userdata);
}

static void home_long_pressed_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    ui->suppress_home_click = true;
    if (ui->actions.toggle_recents) ui->actions.toggle_recents(ui->actions.userdata);
}

static void tasks_clicked_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (ui->actions.toggle_recents) ui->actions.toggle_recents(ui->actions.userdata);
}

static void center_clicked_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    ui->suppress_tile_click = false;
    if (ui->app_active) {
        if (ui->actions.show_home) ui->actions.show_home(ui->actions.userdata);
        return;
    }
    if (ui->drawer_open) {
        drawer_close_animated(ui);
    } else if (!ui->search_open && !ui->recents_open) {
        drawer_open_animated(ui);
    }
}

static lv_obj_t *make_chip_button(thyme_ui_t *ui, const char *name, const char *glyph,
                                  int width, int height)
{
    const thyme_dock_theme_t *dk = &ui->theme->dock;
    lv_obj_t *btn = plain_obj(ui->dock);
    lv_obj_set_size(btn, width, height);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(btn, S(12), 0);
    lv_obj_set_style_bg_color(btn, to_lv_color(dk->accent), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_set_style_pad_all(btn, S(2), 0);
    lv_obj_set_style_pad_row(btn, 0, 0);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *glyph_label = make_label(btn, glyph, pick_font(dk->font_size + 6), dk->accent);
    lv_obj_set_style_text_align(glyph_label, LV_TEXT_ALIGN_CENTER, 0);
    if (dk->show_labels) {
        lv_obj_t *name_label = make_label(btn, name, pick_font(dk->font_size), dk->text);
        lv_obj_set_width(name_label, width - 4);
        lv_obj_set_style_text_align(name_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(name_label, LV_LABEL_LONG_MODE_DOTS);
    }
    return btn;
}

static lv_obj_t *make_tray_button(thyme_ui_t *ui, const char *image_name, const thyme_app_t *app,
                                  int size, thyme_color_t fallback_color)
{
    const thyme_dock_theme_t *dk = &ui->theme->dock;
    lv_obj_t *btn = plain_obj(ui->dock);
    lv_obj_set_size(btn, size, size);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(btn, S(10), 0);
    lv_obj_set_style_bg_color(btn, to_lv_color(dk->accent), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_40, LV_STATE_PRESSED);

    lv_obj_t *img = image_name ? make_asset_image(ui, btn, image_name) : NULL;
    if (img) {
        lv_obj_center(img);
        lv_obj_set_clickable(img, false);
    } else {
        const char *glyph = app ? app->glyph : LV_SYMBOL_LIST;
        lv_obj_t *label = make_label(btn, glyph, pick_font(size >= 48 ? 28 : 20), fallback_color);
        lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
    }
    return btn;
}

static int dock_app_slot_limit(const thyme_ui_t *ui)
{
    const thyme_dock_theme_t *dk = &ui->theme->dock;
    bool has_center = strcmp(dk->center_action, "apps") == 0;
    int specials = (dk->home_button ? 1 : 0) + (dk->tasks_button ? 1 : 0) + (has_center ? 1 : 0);
    int app_slots = dk->app_slots >= 0 ? dk->app_slots : dk->capacity - specials;
    if (app_slots < 0) app_slots = 0;
    if (specials + app_slots > 8) app_slots = 8 - specials;
    if (app_slots < 0) app_slots = 0;
    return app_slots;
}

static void build_dock(thyme_ui_t *ui)
{

    const thyme_theme_t *t = ui->theme;
    const thyme_dock_theme_t *dk = &t->dock;
    if (!dk->visible) return;

    int m = dk->floating ? dk->margin : 0;
    int dx = m;
    int dw = ui->screen_w - 2 * m;
    int dh = dk->height;
    int dy = ui->screen_h - nav_height(ui) - m - dh;
    bool icon_mode = dk->background_image[0] || dk->home_image[0] || dk->tasks_image[0] ||
                     (strcmp(dk->center_action, "apps") == 0 && dk->center_image[0]);

    int old_index = -1;
    if (ui->dock) {
        old_index = lv_obj_get_index(ui->dock);
        lv_obj_delete(ui->dock);
        ui->dock = NULL;
    }
    memset(ui->dock_app_btns, 0, sizeof(ui->dock_app_btns));
    lv_obj_t *dock = plain_obj(ui->screen);
    ui->dock = dock;
    if (old_index >= 0) {
        int max_index = (int)lv_obj_get_child_count(ui->screen) - 1;
        if (old_index > max_index) old_index = max_index;
        lv_obj_move_to_index(dock, old_index);
    }
    lv_obj_set_pos(dock, dx, dy);
    lv_obj_set_size(dock, dw, dh);
    lv_obj_set_style_bg_color(dock, to_lv_color(dk->background), 0);
    lv_obj_set_style_bg_opa(dock, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(dock, dk->floating ? dk->radius : 0, 0);
    if (dk->floating) {
        lv_obj_set_style_border_width(dock, S(1), 0);
        lv_obj_set_style_border_color(dock, to_lv_color(dk->accent), 0);
        lv_obj_set_style_border_opa(dock, LV_OPA_30, 0);
        lv_obj_set_style_shadow_width(dock, S(10), 0);
        lv_obj_set_style_shadow_offset_x(dock, 0, 0);
        lv_obj_set_style_shadow_offset_y(dock, S(3), 0);
        lv_obj_set_style_shadow_color(dock, lv_color_black(), 0);
        lv_obj_set_style_shadow_opa(dock, LV_OPA_30, 0);
    }

    if (dk->background_image[0]) {
        lv_obj_t *bg = make_asset_image(ui, dock, dk->background_image);
        if (bg) {
            const thyme_image_asset_t *a = thyme_theme_find_image(t, dk->background_image);
            lv_obj_set_floating(bg, true); /* ignore the dock's flex layout */
            lv_obj_set_pos(bg, 0, 0);
            if (a && (a->width != dw || a->height != dh)) {
                lv_obj_set_size(bg, dw, dh);
                lv_image_set_inner_align(bg, LV_IMAGE_ALIGN_STRETCH);
            }
            lv_obj_set_clickable(bg, false);
            lv_obj_set_style_bg_opa(dock, LV_OPA_TRANSP, 0);
            lv_obj_set_style_radius(dock, 0, 0);
        }
    }

    int pad_y = icon_mode ? 0 : S(4);
    lv_obj_set_style_pad_left(dock, dk->pad_x, 0);
    lv_obj_set_style_pad_right(dock, dk->pad_x, 0);
    lv_obj_set_style_pad_top(dock, pad_y, 0);
    lv_obj_set_style_pad_bottom(dock, pad_y, 0);
    lv_obj_set_style_pad_column(dock, dk->gap, 0);
    lv_obj_set_flex_flow(dock, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dock,
                          icon_mode ? LV_FLEX_ALIGN_SPACE_EVENLY : LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (icon_mode) lv_obj_set_overflow_visible(dock, true);

    bool has_center = strcmp(dk->center_action, "apps") == 0;
    int specials = (dk->home_button ? 1 : 0) + (dk->tasks_button ? 1 : 0) + (has_center ? 1 : 0);
    int app_slots = dock_app_slot_limit(ui);

    int dock_apps[THYME_APP_MAX];
    int dock_count = 0;
    for (int i = 0; i < ui->apps->count && dock_count < app_slots; i++) {
        if (ui->apps->apps[i].dock) dock_apps[dock_count++] = i;
    }
    int slots = specials + dock_count;
    if (slots == 0) return;

    if (icon_mode) {
        int size = dk->icon_size;
        /* Build the tray order explicitly: leading Home/Tasks (optional), then
         * half of the quick apps, the raised centre All Apps button, and the
         * remaining quick apps. With 4 apps this yields [app, app, ALL, app, app]. */
        enum { IT_HOME, IT_TASKS, IT_CENTER, IT_APP };
        int kinds[8], ids[8], count = 0;
        if (dk->home_button) {
            kinds[count] = IT_HOME;
            ids[count++] = -1;
        }
        if (dk->tasks_button) {
            kinds[count] = IT_TASKS;
            ids[count++] = -1;
        }
        if (has_center) {
            int left = dock_count / 2;
            for (int i = 0; i < left && count < 8; i++) {
                kinds[count] = IT_APP;
                ids[count++] = dock_apps[i];
            }
            if (count < 8) {
                kinds[count] = IT_CENTER;
                ids[count++] = -1;
            }
            for (int i = left; i < dock_count && count < 8; i++) {
                kinds[count] = IT_APP;
                ids[count++] = dock_apps[i];
            }
        } else {
            for (int i = 0; i < dock_count && count < 8; i++) {
                kinds[count] = IT_APP;
                ids[count++] = dock_apps[i];
            }
        }

        for (int k = 0; k < count; k++) {
            if (kinds[k] == IT_HOME) {
                lv_obj_t *btn = make_tray_button(ui, dk->home_image, NULL, size, dk->text);
                lv_obj_add_event_cb(btn, home_pressed_cb, LV_EVENT_PRESSED, ui);
                lv_obj_add_event_cb(btn, home_clicked_cb, LV_EVENT_CLICKED, ui);
                lv_obj_add_event_cb(btn, home_long_pressed_cb, LV_EVENT_LONG_PRESSED, ui);
            } else if (kinds[k] == IT_TASKS) {
                lv_obj_t *btn = make_tray_button(ui, dk->tasks_image, NULL, size, dk->text);
                lv_obj_add_event_cb(btn, tasks_clicked_cb, LV_EVENT_CLICKED, ui);
            } else if (kinds[k] == IT_CENTER) {
                lv_obj_t *btn = make_tray_button(ui, dk->center_image, NULL, size, dk->text);
                lv_obj_set_style_translate_y(btn, -dk->center_lift, 0);
                lv_obj_add_event_cb(btn, center_clicked_cb, LV_EVENT_CLICKED, ui);
            } else {
                int app_idx = ids[k];
                const thyme_app_t *app = &ui->apps->apps[app_idx];
                tile_ctx_t *ctx = &ui->tile_ctx[app_idx];
                ctx->ui = ui;
                ctx->app = app;
                const thyme_image_asset_t *icon = thyme_theme_find_icon(t, app->icon);
                lv_obj_t *btn = make_tray_button(ui, NULL, app, size, dk->text);
                ui->dock_app_btns[app_idx] = btn;
                lv_image_dsc_t *dsc = icon ? get_asset_image(ui, icon) : NULL;
                if (dsc) {
                    lv_obj_t *glyph_label = lv_obj_get_child(btn, 0);
                    if (glyph_label) lv_obj_delete(glyph_label);
                    lv_obj_t *img = lv_image_create(btn);
                    lv_image_set_src(img, dsc);
                    lv_obj_set_size(img, S(icon->width), S(icon->height));
                    lv_obj_center(img);
                    lv_obj_set_clickable(img, false);
                }
                lv_obj_add_event_cb(btn, tile_clicked_cb, LV_EVENT_CLICKED, ctx);
            }
        }
        return;
    }

    int gap_total = dk->gap * (slots - 1);
    int btn_w = (dw - 2 * dk->pad_x - gap_total) / slots;
    if (btn_w > S(96)) btn_w = S(96);
    if (btn_w < S(24)) btn_w = S(24);
    int btn_h = dh - 2 * pad_y;

    if (dk->home_button) {
        lv_obj_t *btn = make_chip_button(ui, "Home", LV_SYMBOL_HOME, btn_w, btn_h);
        lv_obj_add_event_cb(btn, home_pressed_cb, LV_EVENT_PRESSED, ui);
        lv_obj_add_event_cb(btn, home_clicked_cb, LV_EVENT_CLICKED, ui);
        lv_obj_add_event_cb(btn, home_long_pressed_cb, LV_EVENT_LONG_PRESSED, ui);
    }
    if (dk->tasks_button) {
        lv_obj_t *btn = make_chip_button(ui, "Tasks", LV_SYMBOL_LIST, btn_w, btn_h);
        lv_obj_add_event_cb(btn, tasks_clicked_cb, LV_EVENT_CLICKED, ui);
    }
    if (has_center) {
        lv_obj_t *btn = make_chip_button(ui, "Apps", LV_SYMBOL_LIST, btn_w, btn_h);
        lv_obj_add_event_cb(btn, center_clicked_cb, LV_EVENT_CLICKED, ui);
    }
    for (int i = 0; i < dock_count; i++) {
        int app_idx = dock_apps[i];
        const thyme_app_t *app = &ui->apps->apps[app_idx];
        tile_ctx_t *ctx = &ui->tile_ctx[app_idx];
        ctx->ui = ui;
        ctx->app = app;
        lv_obj_t *btn = make_chip_button(ui, app->name, app->glyph, btn_w, btn_h);
        ui->dock_app_btns[app_idx] = btn;
        lv_obj_add_event_cb(btn, tile_clicked_cb, LV_EVENT_CLICKED, ctx);
    }
}

static void build_drawer_ghost(thyme_ui_t *ui)
{
    if (!ui || ui->drawer_ghost) return;
    lv_obj_t *g = plain_obj(ui->screen);
    ui->drawer_ghost = g;
    lv_obj_set_size(g, S(72), S(72));
    lv_obj_set_style_bg_color(g, to_lv_color(ui->theme->palette.surface_alt), 0);
    lv_obj_set_style_bg_opa(g, pct_opa(92), 0);
    lv_obj_set_style_radius(g, S(14), 0);
    lv_obj_set_style_border_width(g, S(1), 0);
    lv_obj_set_style_border_color(g, to_lv_color(ui->theme->palette.accent), 0);
    lv_obj_set_clickable(g, false);
    lv_obj_set_scrollable(g, false);
    lv_obj_set_hidden(g, true);
}

static void drawer_ghost_position(thyme_ui_t *ui, int x, int y)
{
    if (!ui || !ui->drawer_ghost) return;
    int sz = lv_obj_get_width(ui->drawer_ghost);
    lv_obj_set_pos(ui->drawer_ghost, x - sz / 2, y - sz / 2);
}

static void dock_remove_cb(lv_event_t *e)
{
    dock_remove_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int idx = ctx->app_idx;
    if (idx < 0 || idx >= ui->apps->count) return;
    thyme_app_t *app = (thyme_app_t *)&ui->apps->apps[idx];
    app->dock = false;
    app->has_dock_override = true;
    save_app_modes_ui(ui);
    build_dock(ui);
    page_edit_rebuild(ui);
    add_notification(ui, "Removed from dock", app->name);
}

static void drawer_drag_long_cb(lv_event_t *e)
{
    tile_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui || !ctx->app) return;
    thyme_ui_t *ui = ctx->ui;
    if (ui->drawer_drag_active) return;
    int app_idx = (int)(ctx->app - ui->apps->apps);
    if (app_idx < 0 || app_idx >= ui->apps->count) return;
    ui->drawer_drag_active = true;
    ui->drawer_drag_is_widget = false;
    ui->drawer_drag_app = app_idx;
    ui->suppress_tile_click = true;

    if (!ui->drawer_ghost) build_drawer_ghost(ui);
    lv_obj_t *g = ui->drawer_ghost;
    lv_obj_clean(g);
    lv_obj_t *icon = make_icon_or_glyph(ui, g, ctx->app, 26,
                                        ui->theme->palette.on_background, true);
    if (icon) lv_obj_center(icon);
    lv_point_t p = {0, 0};
    lv_indev_t *indev = lv_indev_active();
    if (indev) lv_indev_get_point(indev, &p);
    drawer_ghost_position(ui, p.x, p.y);
    show_if(g, true);
    lv_obj_move_foreground(g);

    drawer_force_show_home(ui);
}

static void drawer_drag_finish(thyme_ui_t *ui, bool allow_drop, int px, int py)
{
    if (!ui || !ui->drawer_drag_active) return;
    ui->drawer_drag_active = false;
    bool was_widget = ui->drawer_drag_is_widget;
    ui->drawer_drag_is_widget = false;
    if (ui->drawer_ghost) show_if(ui->drawer_ghost, false);
    if (was_widget) {
        const char *wid = ui->drawer_drag_widget_id;
        bool added = false;
        const char *msg = NULL;
        if (allow_drop && wid[0]) {
            const thyme_theme_t *t = ui->theme;
            const thyme_launcher_theme_t *ln = &t->launcher;
            int status_h = t->status.visible ? t->status.height : 0;
            int home_h = ui->screen_h - status_h - dock_reserve_height(ui);
            if (home_h < 40) home_h = 40;
            if (px >= 0 && px < ui->screen_w && py >= status_h && py < status_h + home_h) {
                home_layout_t lo;
                compute_home_layout(ui, ui->layout.current, home_h, &lo);
                int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(2) : ln->padding;
                int gx = lo.grid_x + ln->padding;
                int gy = status_h + lo.grid_y + pad_top;
                int pitch_x = lo.cell_w + ln->gap;
                int pitch_y = lo.cell_h + ln->gap;
                int cw = 1, ch = 1;
                widget_cell_span_id(ui, wid, lo.cell_w, &cw, &ch);
                int max_col = lo.cols - cw;
                if (max_col < 0) max_col = 0;
                int col = pitch_x > 0 ? (px - gx) / pitch_x : 0;
                int row = pitch_y > 0 ? (py - gy) / pitch_y : 0;
                if (col < 0) col = 0;
                if (col > max_col) col = max_col;
                if (row < 0) row = 0;
                if (row > 60) row = 60;
                int wi = thyme_layout_find_widget_id(&ui->layout, ui->layout.current, wid);
                if (wi >= 0) {
                    thyme_layout_screen_t *ls = &ui->layout.screens[ui->layout.current];
                    if (thyme_layout_widget_col(&ui->layout, ls, wi) == col &&
                        thyme_layout_widget_row(&ui->layout, ls, wi) == row) {
                        added = true;
                    } else if (thyme_layout_move_widget_to_slot(&ui->layout, ui->layout.current,
                                                               wi, col, row)) {
                        save_layout_ui(ui);
                        rebuild_home_pages(ui);
                        added = true;
                        msg = "Widget moved";
                    }
                } else if (thyme_layout_add_widget_id(&ui->layout, ui->layout.current, wid)) {
                    wi = thyme_layout_find_widget_id(&ui->layout, ui->layout.current, wid);
                    thyme_layout_screen_t *ls = &ui->layout.screens[ui->layout.current];
                    if (wi >= 0) {
                        thyme_layout_set_widget_pos(&ui->layout, ls, wi, col, row);
                    }
                    save_layout_ui(ui);
                    rebuild_home_pages(ui);
                    added = true;
                    msg = "Widget added";
                } else {
                    msg = "Screen widget slots are full";
                }
            }
        }
        if (msg) add_notification(ui, added ? "Launcher updated" : "Cannot add widget", msg);
        if (added) drawer_force_show_home(ui);
        else drawer_force_show_page(ui, ui->drawer_page_count - 1);
        return;
    }
    int idx = ui->drawer_drag_app;
    if (idx < 0 || idx >= ui->apps->count) return;
    thyme_app_t *apps = (thyme_app_t *)ui->apps->apps;
    thyme_app_t *app = &apps[idx];
    bool added = false;
    const char *msg = NULL;

    if (allow_drop && ui->dock && ui->theme->dock.visible &&
        !lv_obj_is_hidden(ui->dock)) {
        lv_obj_update_layout(ui->dock);
        lv_area_t da;
        lv_obj_get_coords(ui->dock, &da);
        if (px >= da.x1 && px <= da.x2 && py >= da.y1 && py <= da.y2) {
            if (app->dock) {
                added = true;
            } else {
                int count = 0;
                for (int i = 0; i < ui->apps->count; i++) {
                    if (ui->apps->apps[i].dock) count++;
                }
                if (count < dock_app_slot_limit(ui)) {
                    app->dock = true;
                    app->has_dock_override = true;
                    save_app_modes_ui(ui);
                    build_dock(ui);
                    added = true;
                    msg = "Added to dock";
                } else {
                    msg = "Dock is full";
                }
            }
        }
    }
    if (allow_drop && !added && msg == NULL) {
        const thyme_theme_t *t = ui->theme;
        const thyme_launcher_theme_t *ln = &t->launcher;
        int status_h = t->status.visible ? t->status.height : 0;
        int home_h = ui->screen_h - status_h - dock_reserve_height(ui);
        if (home_h < 40) home_h = 40;
        if (py >= status_h && py < status_h + home_h) {
            home_layout_t lo;
            compute_home_layout(ui, ui->layout.current, home_h, &lo);
            int pad_top = ln->style == THYME_LAUNCHER_ICONS ? S(2) : ln->padding;
            int gx = lo.grid_x + ln->padding;
            int gy = status_h + lo.grid_y + pad_top;
            int pitch_x = lo.cell_w + ln->gap;
            int pitch_y = lo.cell_h + ln->gap;
            int col = pitch_x > 0 ? (px - gx) / pitch_x : 0;
            int row = pitch_y > 0 ? (py - gy) / pitch_y : 0;
            if (col < 0) col = 0;
            if (col >= lo.cols) col = lo.cols - 1;
            if (row < 0) row = 0;
            if (row > 63) row = 63;
            if (thyme_layout_find_app(&ui->layout, ui->layout.current, app->id) >= 0) {
                msg = "Already on this page";
            } else if (thyme_layout_append_app_at(&ui->layout, ui->layout.current,
                                                 app->id, col, row)) {
                save_layout_ui(ui);
                rebuild_home_pages(ui);
                added = true;
                msg = "Added to home";
            } else {
                msg = "Home screen is full";
            }
        }
    }
    if (msg) add_notification(ui, added ? "Launcher updated" : "Cannot add app", msg);
    if (added) drawer_force_show_home(ui);
    else drawer_force_show_page(ui, ui->drawer_page);
}

static void drawer_drag_event_cb(lv_event_t *e)
{
    tile_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    if (!ui->drawer_drag_active) return;
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p = {0, 0};
    lv_indev_t *indev = lv_indev_active();
    if (indev) lv_indev_get_point(indev, &p);
    if (code == LV_EVENT_PRESSING) {
        drawer_ghost_position(ui, p.x, p.y);
    } else if (code == LV_EVENT_RELEASED) {
        drawer_drag_finish(ui, true, p.x, p.y);
    } else if (code == LV_EVENT_PRESS_LOST) {
        drawer_drag_finish(ui, false, p.x, p.y);
    }
}

static void drawer_widget_drag_cb(lv_event_t *e)
{
    drawer_widget_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p = {0, 0};
    lv_indev_t *indev = lv_indev_active();
    if (indev) lv_indev_get_point(indev, &p);
    if (code == LV_EVENT_PRESSED) {
        if (ui->drawer_drag_active || ui->drawer_swiping) return;
        ui->drawer_widget_press_x = p.x;
        ui->drawer_widget_press_y = p.y;
    } else if (code == LV_EVENT_PRESSING) {
        if (ui->drawer_drag_active) {
            if (ui->drawer_drag_is_widget) drawer_ghost_position(ui, p.x, p.y);
            return;
        }
        if (ui->drawer_swiping) return;
        int dx = p.x - ui->drawer_widget_press_x;
        int dy = p.y - ui->drawer_widget_press_y;
        if (abs(dx) < S(10) && abs(dy) < S(10)) return;
        ui->drawer_drag_active = true;
        ui->drawer_drag_is_widget = true;
        snprintf(ui->drawer_drag_widget_id, sizeof(ui->drawer_drag_widget_id), "%s", ctx->id);
        ui->suppress_tile_click = true;
        if (!ui->drawer_ghost) build_drawer_ghost(ui);
        lv_obj_t *g = ui->drawer_ghost;
        lv_obj_clean(g);
        lv_obj_t *lbl = make_label_lv(g, widget_display_name(ui, ctx->id),
                                       pick_font(12), ui->pal.text);
        lv_obj_set_width(lbl, S(64));
        lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_center(lbl);
        drawer_ghost_position(ui, p.x, p.y);
        show_if(g, true);
        lv_obj_move_foreground(g);
        drawer_force_show_home(ui);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (ui->drawer_drag_active && ui->drawer_drag_is_widget) {
            drawer_drag_finish(ui, code == LV_EVENT_RELEASED, p.x, p.y);
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Search overlay                                                            */
/* ------------------------------------------------------------------------- */

static bool app_matches(const thyme_app_t *app, const char *query)
{
    if (query[0] == '\0') return true;
    char lower_name[THYME_APP_NAME_MAX], lower_id[THYME_APP_ID_MAX], lower_icon[THYME_APP_ICON_MAX];
    size_t i;
    for (i = 0; i + 1 < sizeof(lower_name) && app->name[i]; i++) lower_name[i] = (char)tolower((unsigned char)app->name[i]);
    lower_name[i] = '\0';
    for (i = 0; i + 1 < sizeof(lower_id) && app->id[i]; i++) lower_id[i] = (char)tolower((unsigned char)app->id[i]);
    lower_id[i] = '\0';
    for (i = 0; i + 1 < sizeof(lower_icon) && app->icon[i]; i++) lower_icon[i] = (char)tolower((unsigned char)app->icon[i]);
    lower_icon[i] = '\0';
    return strstr(lower_name, query) || strstr(lower_id, query) || strstr(lower_icon, query);
}

static void search_result_cb(lv_event_t *e)
{
    tile_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    const thyme_app_t *app = ctx->app;
    close_search(ui);
    ui_open_app(ui, app);
}

static void rebuild_search_results(thyme_ui_t *ui)
{
    if (!ui->search_results) return;
    lv_obj_clean(ui->search_results);
    ui->search_hit_count = 0;

    if (ui->search_field) {
        if (ui->search_query[0] == '\0') lv_label_set_text(ui->search_field, "Search apps...");
        else {
            char buf[THYME_SEARCH_QUERY_MAX + 4];
            snprintf(buf, sizeof(buf), "%s_", ui->search_query);
            lv_label_set_text(ui->search_field, buf);
        }
    }

    for (int i = 0; i < ui->apps->count; i++) {
        const thyme_app_t *app = &ui->apps->apps[i];
        if (!app_matches(app, ui->search_query)) continue;
        ui->search_hits[ui->search_hit_count++] = i;
        tile_ctx_t *ctx = &ui->tile_ctx[i];
        ctx->ui = ui;
        ctx->app = app;

        lv_obj_t *row = plain_obj(ui->search_results);
        lv_obj_set_size(row, ui->screen_w - S(20), S(52));
        lv_obj_set_clickable(row, true);
        lv_obj_set_style_bg_color(row, ui->pal.surface, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(row, ui->pal.accent, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(row, LV_OPA_20, LV_STATE_PRESSED);
        lv_obj_set_style_radius(row, S(8), 0);
        lv_obj_set_style_border_width(row, S(1), 0);
        lv_obj_set_style_border_color(row, ui->pal.outline, 0);
        add_ui_transition(ui, row);

        lv_obj_t *icon_box = plain_obj(row);
        lv_obj_set_pos(icon_box, S(2), S(2));
        lv_obj_set_size(icon_box, S(48), S(48));
        lv_obj_set_style_bg_opa(icon_box, LV_OPA_TRANSP, 0);
        make_icon_or_glyph(ui, icon_box, app, 28, ui->theme->palette.on_background, false);
        lv_obj_center(lv_obj_get_child(icon_box, 0));

        lv_obj_t *name = make_label_lv(row, app->name, pick_font(14), ui->pal.text);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, S(60), 0);
        lv_obj_t *id = make_label_lv(row, app->id, pick_font(11), ui->pal.muted);
        lv_obj_align(id, LV_ALIGN_RIGHT_MID, -S(10), 0);

        lv_obj_add_event_cb(row, search_result_cb, LV_EVENT_CLICKED, ctx);
    }

    if (ui->search_hit_count == 0) {
        lv_obj_t *none = make_label(ui->search_results, "No matching apps", pick_font(14),
                                    ui->theme->palette.muted);
        lv_obj_set_width(none, ui->screen_w - S(20));
        lv_obj_set_style_text_align(none, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(none, S(24), 0);
    }
}

static void search_cancel_cb(lv_event_t *e)
{
    close_search(lv_event_get_user_data(e));
}

static void open_search(thyme_ui_t *ui)
{
    if (ui->recents_open || ui->picker_open || ui->edit_open) return;
    close_quick_panel(ui, false);
    drawer_force_hide(ui);
    show_if(ui->home_layer, false);
    show_if(ui->status_bar, false);
    show_if(ui->dock, false);
    ui->search_open = true;
    ui->search_query[0] = '\0';
    rebuild_search_results(ui);
    ui_overlay_open(ui, ui->search, S(10));
    keyboard_show(ui);
}

static void close_search(thyme_ui_t *ui)
{
    if (!ui->search_open) return;
    ui->search_open = false;
    keyboard_hide(ui);
    ui_overlay_close(ui, ui->search);
    show_if(ui->home_layer, true);
    show_if(ui->status_bar, ui->theme->status.visible);
    show_if(ui->dock, ui->theme->dock.visible);
}

static void build_search_overlay(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->search = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(overlay, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);

    lv_obj_t *bar = plain_obj(overlay);
    lv_obj_set_pos(bar, S(10), S(12));
    lv_obj_set_size(bar, ui->screen_w - S(78), S(38));
    lv_obj_set_style_bg_color(bar, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(bar, S(8), 0);
    lv_obj_set_style_border_width(bar, S(1), 0);
    lv_obj_set_style_border_color(bar, ui->pal.outline, 0);
    lv_obj_set_style_pad_left(bar, S(10), 0);

    ui->search_field = make_label_lv(bar, "Search apps...", pick_font(14), ui->pal.text);
    lv_obj_align(ui->search_field, LV_ALIGN_LEFT_MID, 0, 0);
    lv_label_set_long_mode(ui->search_field, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(ui->search_field, ui->screen_w - S(104));

    make_button(ui, overlay, "Cancel", UI_BTN_SECONDARY, ui->screen_w - S(62), S(12),
                S(52), S(38), search_cancel_cb, ui);

    lv_obj_t *hint = make_label_lv(overlay, "Type on the keyboard to filter apps. Return opens the first match.",
                                pick_font(11), ui->pal.muted);
    lv_obj_set_pos(hint, S(12), S(56));
    lv_obj_set_width(hint, ui->screen_w - S(24));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);

    lv_obj_t *results = plain_obj(overlay);
    ui->search_results = results;
    lv_obj_set_pos(results, 0, S(92));
    lv_obj_set_size(results, ui->screen_w, ui->screen_h - S(100) - nav_height(ui));
    lv_obj_set_scrollable(results, true);
    lv_obj_set_scrollbar_mode(results, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(results, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_left(results, S(10), 0);
    lv_obj_set_style_pad_right(results, S(10), 0);
    lv_obj_set_style_pad_row(results, S(4), 0);
    lv_obj_set_flex_flow(results, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(results, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    lv_obj_set_hidden(overlay, true);
}

/* ------------------------------------------------------------------------- */
/* Quick settings: sliders, toggles and notifications                         */
/* ------------------------------------------------------------------------- */

static int slider_min_for(int kind)
{
    return kind == THYME_SLIDER_BRIGHTNESS ? 5 : 0;
}

static void anim_set_slider_fill_cb(void *var, int32_t value)
{
    slider_ctx_t *ctx = var;
    if (ctx && ctx->fill) lv_obj_set_width(ctx->fill, value);
}

static void anim_set_slider_knob_cb(void *var, int32_t value)
{
    slider_ctx_t *ctx = var;
    if (ctx && ctx->knob) lv_obj_set_x(ctx->knob, value);
}

static void slider_animate_to(slider_ctx_t *ctx, int fill_w, int knob_x, int duration)
{
    if (!ctx) return;
    if (duration <= 0) {
        if (ctx->fill) lv_obj_set_width(ctx->fill, fill_w);
        if (ctx->knob) lv_obj_set_x(ctx->knob, knob_x);
        return;
    }
    if (ctx->fill) {
        lv_anim_delete(ctx, anim_set_slider_fill_cb);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, ctx);
        lv_anim_set_exec_cb(&a, anim_set_slider_fill_cb);
        lv_anim_set_values(&a, lv_obj_get_width(ctx->fill), fill_w);
        lv_anim_set_duration(&a, (uint32_t)duration);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }
    if (ctx->knob) {
        lv_anim_delete(ctx, anim_set_slider_knob_cb);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, ctx);
        lv_anim_set_exec_cb(&a, anim_set_slider_knob_cb);
        lv_anim_set_values(&a, lv_obj_get_x(ctx->knob), knob_x);
        lv_anim_set_duration(&a, (uint32_t)duration);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }
}

static void slider_refresh_single(slider_ctx_t *ctx, int value)
{
    if (!ctx || !ctx->ui) return;
    int min = slider_min_for(ctx->kind);
    if (value < min) value = min;
    if (value > 100) value = 100;
    int span = 100 - min;
    int pct = span > 0 ? ((value - min) * 100) / span : 100;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int fill_w = (ctx->width * pct + 50) / 100;
    if (fill_w < 1 && pct > 0) fill_w = 1;
    int knob_w = S(16);
    int knob_x = ((ctx->width - knob_w) * pct + 50) / 100;
    slider_animate_to(ctx, fill_w, knob_x,
                      ctx->dragging ? 0 : motion_ms(ctx->ui, 120));
    if (ctx->label) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d%%", value);
        lv_label_set_text(ctx->label, buf);
    }
}

static void slider_refresh_kind(thyme_ui_t *ui, int kind)
{
    if (!ui) return;
    int value = kind == THYME_SLIDER_VOLUME ? ui->volume : ui->brightness;
    int count = kind == THYME_SLIDER_VOLUME ? ui->volume_slider_count : ui->brightness_slider_count;
    slider_ctx_t *arr = kind == THYME_SLIDER_VOLUME ? ui->volume_sliders : ui->brightness_sliders;
    for (int i = 0; i < count && i < THYME_SLIDER_INST; i++) slider_refresh_single(&arr[i], value);
}

static void system_set_volume(thyme_ui_t *ui, int value)
{
    if (value < 0) value = 0;
    if (value > 100) value = 100;
    if (ui->volume == value) return;
    bool changed = ui->volume != value;
    ui->volume = value;
    if (changed) thyme_sys_volume_set(value);
    slider_refresh_kind(ui, THYME_SLIDER_VOLUME);
    ui_save_system_settings(ui);
}

static void system_set_brightness(thyme_ui_t *ui, int value)
{
    if (value < 5) value = 5;
    if (value > 100) value = 100;
    if (ui->brightness == value) return;
    bool changed = ui->brightness != value;
    ui->brightness = value;
    if (changed && ui->brightness >= 0) thyme_sys_brightness_set(value);
    slider_refresh_kind(ui, THYME_SLIDER_BRIGHTNESS);
    ui_save_system_settings(ui);
}

static void slider_event_cb(lv_event_t *e)
{
    slider_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED) return;
    lv_indev_t *indev = lv_indev_active();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    lv_area_t area;
    lv_obj_get_coords(ctx->track, &area);
    int rel = p.x - area.x1;
    if (rel < 0) rel = 0;
    if (rel > ctx->width) rel = ctx->width;
    int min = slider_min_for(ctx->kind);
    int value = min + ((100 - min) * rel + ctx->width / 2) / (ctx->width > 0 ? ctx->width : 1);
    if (value < min) value = min;
    if (value > 100) value = 100;
    ctx->dragging = code != LV_EVENT_RELEASED;
    if (code == LV_EVENT_RELEASED) {
        if (ctx->kind == THYME_SLIDER_VOLUME) system_set_volume(ctx->ui, value);
        else system_set_brightness(ctx->ui, value);
        /* Let the release settle back with the easing animation. */
        slider_refresh_single(ctx, value);
        return;
    }
    if (ctx->kind == THYME_SLIDER_VOLUME) system_set_volume(ctx->ui, value);
    else system_set_brightness(ctx->ui, value);
}

static lv_obj_t *make_slider_row(thyme_ui_t *ui, lv_obj_t *parent, int x, int y, int w, int kind,
                                const char *title, bool card)
{
    lv_obj_t *row = plain_obj(parent);
    lv_obj_set_pos(row, x, y);
    lv_obj_set_size(row, w, S(52));
    lv_obj_set_clickable(row, true);
    if (card) {
        lv_obj_set_style_bg_color(row, ui->pal.surface, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, S(8), 0);
        lv_obj_set_style_border_width(row, S(1), 0);
        lv_obj_set_style_border_color(row, ui->pal.outline, 0);
        add_ui_transition(ui, row);
    }

    lv_obj_t *tl = make_label_lv(row, title, pick_font(12), ui->pal.text);
    lv_obj_set_pos(tl, S(12), S(6));

    lv_obj_t *value = make_label_lv(row, "0%", pick_font(12), ui->pal.accent);
    lv_obj_set_width(value, S(44));
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(value, w - S(56), S(6));

    int track_w = w - S(24);
    lv_obj_t *track = plain_obj(row);
    lv_obj_set_pos(track, S(12), S(24));
    lv_obj_set_size(track, track_w, S(22));
    lv_obj_set_clickable(track, false);
    lv_obj_set_style_bg_opa(track, LV_OPA_TRANSP, 0);

    lv_obj_t *rail = plain_obj(track);
    lv_obj_set_clickable(rail, false);
    lv_obj_set_pos(rail, 0, S(9));
    lv_obj_set_size(rail, track_w, S(4));
    lv_obj_set_style_radius(rail, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(rail, ui->pal.rail, 0);
    lv_obj_set_style_bg_opa(rail, LV_OPA_COVER, 0);

    lv_obj_t *fill = plain_obj(track);
    lv_obj_set_clickable(fill, false);
    lv_obj_set_pos(fill, 0, S(9));
    lv_obj_set_size(fill, 0, S(4));
    lv_obj_set_style_radius(fill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(fill, ui->pal.accent, 0);
    lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);

    lv_obj_t *knob = plain_obj(track);
    lv_obj_set_clickable(knob, false);
    lv_obj_set_pos(knob, 0, S(3));
    lv_obj_set_size(knob, S(16), S(16));
    lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(knob, ui->pal.accent, 0);
    lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(knob, S(2), 0);
    lv_obj_set_style_border_color(knob, ui->pal.surface, 0);

    slider_ctx_t *ctx = NULL;
    if (kind == THYME_SLIDER_VOLUME) {
        if (ui->volume_slider_count < THYME_SLIDER_INST) ctx = &ui->volume_sliders[ui->volume_slider_count++];
    } else {
        if (ui->brightness_slider_count < THYME_SLIDER_INST) ctx = &ui->brightness_sliders[ui->brightness_slider_count++];
    }
    if (!ctx) return row;
    ctx->ui = ui;
    ctx->kind = kind;
    ctx->track = track;
    ctx->fill = fill;
    ctx->knob = knob;
    ctx->label = value;
    ctx->width = track_w;
    lv_obj_add_event_cb(row, slider_event_cb, LV_EVENT_PRESSED, ctx);
    lv_obj_add_event_cb(row, slider_event_cb, LV_EVENT_PRESSING, ctx);
    lv_obj_add_event_cb(row, slider_event_cb, LV_EVENT_RELEASED, ctx);
    slider_refresh_kind(ui, kind);
    return row;
}

static void toggle_refresh_single(toggle_ctx_t *ctx)
{
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    bool on = ctx->kind == THYME_TOGGLE_WIFI ? ui->wifi_on : ui->bluetooth_on;
    bool avail = ctx->kind == THYME_TOGGLE_WIFI ? ui->wifi_avail : ui->bluetooth_avail;
    if (ctx->box) {
        lv_obj_set_style_border_color(ctx->box, on ? ui->pal.accent : ui->pal.outline, 0);
    }
    if (ctx->label) {
        lv_label_set_text(ctx->label, on ? "On" : "Off");
        lv_obj_set_style_text_color(ctx->label, on ? ui->pal.accent : ui->pal.muted, 0);
    }
    if (ctx->sw_track) {
        lv_obj_set_style_bg_color(ctx->sw_track, on ? ui->pal.accent : ui->pal.rail, 0);
        int track_w = lv_obj_get_width(ctx->sw_track);
        int knob_w = S(14);
        int target = on ? track_w - knob_w - S(4) : S(4);
        animate_x(ctx->sw_knob, lv_obj_get_x(ctx->sw_knob), target, motion_ms(ui, 150));
    }
    if (ctx->sw_knob) {
        lv_obj_set_style_bg_color(ctx->sw_knob, on ? ui->pal.on_accent : ui->pal.muted, 0);
    }
    if (ctx->sub) {
        const char *sub;
        if (ctx->kind == THYME_TOGGLE_WIFI) {
            sub = !avail ? "No Wi-Fi adapter" : (on ? (thyme_sys_wifi_get() ? "wlan0 up" : "wlan0") : "Off");
        } else {
            sub = !avail ? "No adapter" : (on ? "Adapter on" : "Off");
        }
        lv_label_set_text(ctx->sub, sub);
    }
}

static void toggle_refresh_kind(thyme_ui_t *ui, int kind)
{
    if (!ui) return;
    toggle_ctx_t *arr = kind == THYME_TOGGLE_WIFI ? ui->wifi_toggles : ui->bt_toggles;
    int count = kind == THYME_TOGGLE_WIFI ? ui->wifi_toggle_count : ui->bt_toggle_count;
    for (int i = 0; i < count && i < THYME_TOGGLE_INST; i++) toggle_refresh_single(&arr[i]);
}

static void system_set_toggle(thyme_ui_t *ui, int kind, bool on)
{
    if (kind == THYME_TOGGLE_WIFI) {
        if (ui->wifi_avail) {
            thyme_sys_wifi_set(on);
            bool actual = thyme_sys_wifi_get();
            ui->wifi_on = actual;
            if (on && !actual) {
                add_notification(ui, "Wi-Fi unavailable",
                                 "wlan0 did not come up (driver/firmware)");
            } else {
                add_notification(ui, actual ? "Wi-Fi on" : "Wi-Fi off",
                                 actual ? "wlan0 interface up" : "wlan0 interface down");
            }
        } else {
            ui->wifi_on = on;
            add_notification(ui, on ? "Wi-Fi on" : "Wi-Fi off",
                             "No Wi-Fi adapter found");
        }
    } else {
        if (ui->bluetooth_avail) {
            thyme_sys_bluetooth_set(on);
            bool actual = thyme_sys_bluetooth_get();
            ui->bluetooth_on = actual;
            add_notification(ui, actual ? "Bluetooth on" : "Bluetooth off",
                             actual ? "HCI adapter up" : "HCI adapter down");
        } else {
            ui->bluetooth_on = on;
            add_notification(ui, on ? "Bluetooth on" : "Bluetooth off",
                             "No Bluetooth adapter found");
        }
    }
    toggle_refresh_kind(ui, THYME_TOGGLE_WIFI);
    toggle_refresh_kind(ui, THYME_TOGGLE_BLUETOOTH);
    ui_save_system_settings(ui);
}

static void toggle_clicked_cb(lv_event_t *e)
{
    toggle_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    bool on = ctx->kind == THYME_TOGGLE_WIFI ? ctx->ui->wifi_on : ctx->ui->bluetooth_on;
    system_set_toggle(ctx->ui, ctx->kind, !on);
}

static void make_toggle_widget(thyme_ui_t *ui, lv_obj_t *parent, int x, int y, int w, int h,
                               int kind, const char *title, bool card)
{
    lv_obj_t *box = plain_obj(parent);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_clickable(box, true);
    if (card) {
        lv_obj_set_style_bg_color(box, ui->pal.surface, 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(box, S(8), 0);
        lv_obj_set_style_border_width(box, S(1), 0);
        lv_obj_set_style_border_color(box, ui->pal.outline, 0);
        add_ui_transition(ui, box);
    }

    lv_obj_t *tl = make_label_lv(box, title, pick_font(14), ui->pal.text);
    lv_obj_set_pos(tl, S(12), S(7));
    lv_obj_t *sub = make_label_lv(box, "Off", pick_font(11), ui->pal.muted);
    lv_obj_set_pos(sub, S(12), h - S(21));
    lv_obj_set_width(sub, w - S(70));
    lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_DOTS);

    int sw_w = S(40), sw_h = S(22), knob = S(14);
    lv_obj_t *track = plain_obj(box);
    lv_obj_set_pos(track, w - sw_w - S(10), (h - sw_h) / 2);
    lv_obj_set_size(track, sw_w, sw_h);
    lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(track, ui->pal.rail, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    add_ui_transition(ui, track);

    lv_obj_t *knob_obj = plain_obj(track);
    lv_obj_set_pos(knob_obj, S(4), (sw_h - knob) / 2);
    lv_obj_set_size(knob_obj, knob, knob);
    lv_obj_set_style_radius(knob_obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(knob_obj, ui->pal.muted, 0);
    lv_obj_set_style_bg_opa(knob_obj, LV_OPA_COVER, 0);
    add_ui_transition(ui, knob_obj);

    toggle_ctx_t *ctx = NULL;
    if (kind == THYME_TOGGLE_WIFI) {
        if (ui->wifi_toggle_count < THYME_TOGGLE_INST) ctx = &ui->wifi_toggles[ui->wifi_toggle_count++];
    } else {
        if (ui->bt_toggle_count < THYME_TOGGLE_INST) ctx = &ui->bt_toggles[ui->bt_toggle_count++];
    }
    if (!ctx) return;
    ctx->ui = ui;
    ctx->kind = kind;
    ctx->box = box;
    ctx->label = NULL;
    ctx->sub = sub;
    ctx->sw_track = track;
    ctx->sw_knob = knob_obj;
    lv_obj_add_event_cb(box, toggle_clicked_cb, LV_EVENT_CLICKED, ctx);
    toggle_refresh_kind(ui, kind);
}

static void notification_event_cb(lv_event_t *e);

static void rebuild_notifications(thyme_ui_t *ui)
{
    if (!ui || !ui->quick_notif_box) return;
    lv_obj_clean(ui->quick_notif_box);
    if (ui->notification_count == 0) {
        lv_obj_t *empty = make_label_lv(ui->quick_notif_box, "No notifications",
                                       pick_font(12), ui->pal.muted);
        lv_obj_set_width(empty, ui->screen_w - S(48));
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(empty, S(14), 0);
        return;
    }
    int node_dur = motion_ms(ui, 160);
    for (int i = 0; i < ui->notification_count; i++) {
        const thyme_notify_t *n = &ui->notifications[i];
        lv_obj_t *row = plain_obj(ui->quick_notif_box);
        lv_obj_set_clickable(row, true);
        lv_obj_set_event_bubble(row, false);
        lv_obj_set_style_translate_x(row, 0, 0);
        lv_obj_set_size(row, lv_pct(100), S(46));
        lv_obj_set_style_bg_color(row, ui->pal.surface, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, S(8), 0);
        lv_obj_set_style_border_width(row, S(1), 0);
        lv_obj_set_style_border_color(row, ui->pal.outline, 0);
        lv_obj_t *tl = make_label_lv(row, n->title, pick_font(12), ui->pal.accent);
        lv_obj_set_pos(tl, S(10), S(4));
        lv_obj_t *tm = make_label_lv(row, n->time, pick_font(11), ui->pal.muted);
        lv_obj_align(tm, LV_ALIGN_TOP_RIGHT, -S(10), S(4));
        lv_obj_t *bl = make_label_lv(row, n->body, pick_font(12), ui->pal.text);
        lv_obj_set_pos(bl, S(10), S(22));
        lv_obj_set_width(bl, ui->screen_w - S(68));
        lv_obj_set_height(bl, S(16));
        lv_label_set_long_mode(bl, LV_LABEL_LONG_MODE_DOTS);
        notify_ctx_t *ctx = &ui->notify_ctx[i];
        ctx->ui = ui;
        ctx->index = i;
        ctx->dragging = false;
        ctx->press_x = 0;
        ctx->press_y = 0;
        ctx->row_w = 1;
        lv_obj_add_event_cb(row, notification_event_cb, LV_EVENT_PRESSED, ctx);
        lv_obj_add_event_cb(row, notification_event_cb, LV_EVENT_PRESSING, ctx);
        lv_obj_add_event_cb(row, notification_event_cb, LV_EVENT_RELEASED, ctx);
        lv_obj_add_event_cb(row, notification_event_cb, LV_EVENT_PRESS_LOST, ctx);
        animate_row_in(row, i * 35, node_dur);
    }
}

static void notification_remove_at(thyme_ui_t *ui, int index)
{
    if (!ui || index < 0 || index >= ui->notification_count) return;
    for (int i = index; i < ui->notification_count - 1; i++) {
        ui->notifications[i] = ui->notifications[i + 1];
    }
    ui->notification_count--;
    rebuild_notifications(ui);
}

static void notif_dismiss_async(void *data)
{
    notify_ctx_t *ctx = data;
    if (ctx && ctx->ui) notification_remove_at(ctx->ui, ctx->index);
}

static void notif_dismiss_done_cb(lv_anim_t *a)
{
    notify_ctx_t *ctx = lv_anim_get_user_data(a);
    if (ctx) lv_async_call(notif_dismiss_async, ctx);
}

static void notification_event_cb(lv_event_t *e)
{
    notify_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    lv_obj_t *row = lv_event_get_target_obj(e);
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev) lv_indev_get_point(indev, &p);

    if (code == LV_EVENT_PRESSED) {
        ctx->dragging = false;
        ctx->press_x = p.x;
        ctx->press_y = p.y;
        ctx->row_w = lv_obj_get_width(row);
        if (ctx->row_w < 1) ctx->row_w = 1;
        lv_obj_set_style_translate_x(row, 0, 0);
    } else if (code == LV_EVENT_PRESSING) {
        int dx = p.x - ctx->press_x;
        int dy = p.y - ctx->press_y;
        if (!ctx->dragging) {
            if (abs(dx) > S(8) && abs(dx) > abs(dy)) ctx->dragging = true;
        }
        if (!ctx->dragging) return;
        lv_obj_set_style_translate_x(row, dx, 0);
        lv_obj_set_style_opa(row, (lv_opa_t)(255 - abs(dx) * 255 / (ctx->row_w > 0 ? ctx->row_w : 1) / 2), 0);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!ctx->dragging) return;
        ctx->dragging = false;
        int dx = p.x - ctx->press_x;
        int threshold = S(70);
        if (ctx->row_w / 4 < threshold) threshold = ctx->row_w / 4;
        if (threshold < S(24)) threshold = S(24);
        if (code == LV_EVENT_RELEASED && abs(dx) >= threshold) {
            int target = dx < 0 ? -ctx->row_w : ctx->row_w;
            int dur = motion_ms(ui, 160);
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, row);
            lv_anim_set_exec_cb(&a, anim_set_translate_x_cb);
            lv_anim_set_values(&a, dx, target);
            lv_anim_set_duration(&a, (uint32_t)(dur > 0 ? dur : 1));
            lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
            lv_anim_set_completed_cb(&a, notif_dismiss_done_cb);
            lv_anim_set_user_data(&a, ctx);
            lv_anim_start(&a);
            animate_opa_ex(row, 255, 0, dur > 0 ? dur : 1, NULL, NULL);
            return;
        }
        lv_obj_set_style_translate_x(row, 0, 0);
        animate_opa_ex(row, lv_obj_get_style_opa(row, 0), 255, motion_ms(ui, 140), NULL, NULL);
    }
}

static void quick_hide_completed_cb(lv_anim_t *a)
{
    thyme_ui_t *ui = lv_anim_get_user_data(a);
    if (!ui || !ui->quick_panel) return;
    if (!ui->quick_open) show_if(ui->quick_panel, false);
}

static void close_quick_panel(thyme_ui_t *ui, bool animate)
{
    if (!ui || !ui->quick_panel) return;
    if (!ui->quick_open) {
        show_if(ui->quick_panel, false);
        return;
    }
    ui->quick_open = false;
    lv_anim_delete(ui->quick_content, anim_set_y_cb);
    int y = lv_obj_get_y(ui->quick_content);
    int dur = animate ? motion_ms(ui, 180) : 0;
    if (dur > 0 && y > -ui->screen_h) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, ui->quick_content);
        lv_anim_set_exec_cb(&a, anim_set_y_cb);
        lv_anim_set_values(&a, y, -lv_obj_get_height(ui->quick_content));
        lv_anim_set_duration(&a, (uint32_t)dur);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
        lv_anim_set_completed_cb(&a, quick_hide_completed_cb);
        lv_anim_set_user_data(&a, ui);
        lv_anim_start(&a);
        animate_opa_ex(ui->quick_panel, LV_OPA_COVER, 0, dur, NULL, NULL);
    } else {
        lv_obj_set_y(ui->quick_content, -lv_obj_get_height(ui->quick_content));
        show_if(ui->quick_panel, false);
    }
}

static void quick_done_cb(lv_event_t *e)
{
    close_quick_panel(lv_event_get_user_data(e), true);
}

static void quick_clear_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    ui->notification_count = 0;
    rebuild_notifications(ui);
}

static void quick_panel_bg_cb(lv_event_t *e)
{
    close_quick_panel(lv_event_get_user_data(e), true);
}

static void build_quick_panel(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    int panel_h = S(380);
    int max_h = ui->screen_h - nav_height(ui) - S(16);
    if (panel_h > max_h) panel_h = max_h;
    int min_h = ui->landscape ? S(220) : S(300);
    if (panel_h < min_h) panel_h = min_h;

    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->quick_panel = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_40, 0);
    lv_obj_set_clickable(overlay, true);
    lv_obj_add_event_cb(overlay, quick_panel_bg_cb, LV_EVENT_CLICKED, ui);

    lv_obj_t *content = plain_obj(overlay);
    ui->quick_content = content;
    lv_obj_set_pos(content, 0, -panel_h);
    lv_obj_set_size(content, ui->screen_w, panel_h);
    lv_obj_set_style_bg_color(content, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(content, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(content, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(content, S(1), 0);
    lv_obj_set_style_border_side(content, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(content, ui->pal.outline, 0);
    lv_obj_set_clickable(content, true);

    lv_obj_t *title = make_label_lv(content, "Quick settings", pick_font(20), ui->pal.text);
    lv_obj_set_pos(title, S(14), S(8));
    make_button(ui, content, "Done", UI_BTN_PRIMARY, ui->screen_w - S(64), S(7),
                S(52), S(26), quick_done_cb, ui);

    int row_w = ui->screen_w - S(24);
    lv_obj_t *group = make_card(ui, content, S(12), S(40), row_w, S(104));
    make_slider_row(ui, group, 0, 0, row_w, THYME_SLIDER_BRIGHTNESS, "Brightness", false);
    lv_obj_t *div = plain_obj(group);
    lv_obj_set_pos(div, S(12), S(52));
    lv_obj_set_size(div, row_w - S(24), S(1));
    lv_obj_set_style_bg_color(div, ui->pal.outline, 0);
    lv_obj_set_style_bg_opa(div, LV_OPA_COVER, 0);
    make_slider_row(ui, group, 0, S(52), row_w, THYME_SLIDER_VOLUME, "Volume", false);

    lv_obj_t *toggles = make_card(ui, content, S(12), S(152), row_w, S(64));
    int half = row_w / 2;
    make_toggle_widget(ui, toggles, 0, 0, half, S(64), THYME_TOGGLE_WIFI, "Wi-Fi", false);
    lv_obj_t *vdiv = plain_obj(toggles);
    lv_obj_set_pos(vdiv, half, S(16));
    lv_obj_set_size(vdiv, S(1), S(32));
    lv_obj_set_style_bg_color(vdiv, ui->pal.outline, 0);
    lv_obj_set_style_bg_opa(vdiv, LV_OPA_COVER, 0);
    make_toggle_widget(ui, toggles, half, 0, row_w - half, S(64), THYME_TOGGLE_BLUETOOTH,
                       "Bluetooth", false);

    make_section_header(ui, content, "NOTIFICATIONS", S(16), S(226));
    make_button(ui, content, "Clear", UI_BTN_GHOST, ui->screen_w - S(64), S(220),
                S(52), S(22), quick_clear_cb, ui);

    lv_obj_t *notif_box = plain_obj(content);
    ui->quick_notif_box = notif_box;
    lv_obj_set_pos(notif_box, S(12), S(248));
    lv_obj_set_size(notif_box, row_w, panel_h - S(256));
    lv_obj_set_scrollable(notif_box, true);
    lv_obj_set_scrollbar_mode(notif_box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(notif_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_row(notif_box, S(6), 0);
    lv_obj_set_flex_flow(notif_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(notif_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    rebuild_notifications(ui);
    lv_obj_set_hidden(overlay, true);
}

static void open_quick_panel(thyme_ui_t *ui)
{
    if (!ui || !ui->quick_panel || ui->quick_open || ui->edit_open || ui->settings_open ||
        ui->picker_open || ui->recents_open || ui->search_open) {
        return;
    }
    ui->quick_open = true;
    rebuild_notifications(ui);
    lv_obj_set_hidden(ui->quick_panel, false);
    int start_y = lv_obj_get_y(ui->quick_content);
    int dur = motion_ms(ui, 180);
    if (dur > 0 && start_y != 0) {
        lv_anim_delete(ui->quick_content, anim_set_y_cb);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, ui->quick_content);
        lv_anim_set_exec_cb(&a, anim_set_y_cb);
        lv_anim_set_values(&a, start_y, 0);
        lv_anim_set_duration(&a, (uint32_t)dur);
        lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
        lv_anim_start(&a);
        lv_obj_set_style_opa(ui->quick_panel, 0, 0);
        animate_opa_ex(ui->quick_panel, 0, LV_OPA_COVER, dur, NULL, NULL);
    } else {
        lv_obj_set_y(ui->quick_content, 0);
        lv_obj_set_style_opa(ui->quick_panel, LV_OPA_COVER, 0);
    }
}

static bool status_bar_get_y(thyme_ui_t *ui, int *out_y)
{
    lv_indev_t *indev = lv_indev_active();
    if (!indev || !ui) return false;
    lv_point_t p = {0, 0};
    lv_indev_get_point(indev, &p);
    if (out_y) *out_y = p.y;
    return true;
}

static void status_bar_pressed_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    ui->quick_pull_active = false;
    ui->suppress_status_click = false;
    status_bar_get_y(ui, &ui->quick_pull_start_y);
    if (!ui->quick_open && ui->quick_content) {
        lv_anim_delete(ui->quick_content, anim_set_y_cb);
    }
}

static void status_bar_pressing_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || ui->quick_open || !ui->quick_panel || !ui->quick_content) return;
    int py = 0;
    if (!status_bar_get_y(ui, &py)) return;
    int dy = py - ui->quick_pull_start_y;
    if (dy <= 4) return;
    int h = lv_obj_get_height(ui->quick_content);
    if (dy > h) dy = h;
    if (!ui->quick_pull_active) {
        ui->quick_pull_active = true;
        rebuild_notifications(ui);
        show_if(ui->quick_panel, true);
        lv_obj_move_foreground(ui->quick_panel);
    }
    lv_obj_set_y(ui->quick_content, -h + dy);
}

static void status_bar_finish_pull(thyme_ui_t *ui, bool allow_open)
{
    if (!ui || !ui->quick_pull_active) return;
    ui->quick_pull_active = false;
    ui->suppress_status_click = true;
    int py = 0;
    status_bar_get_y(ui, &py);
    int dy = py - ui->quick_pull_start_y;
    int h = ui->quick_content ? lv_obj_get_height(ui->quick_content) : 0;
    int thresh = h / 3;
    if (thresh > S(72)) thresh = S(72);
    if (thresh < S(30)) thresh = S(30);
    if (allow_open && dy >= thresh) {
        open_quick_panel(ui);
    } else {
        ui->quick_open = true;
        close_quick_panel(ui, true);
    }
}

static void status_bar_released_cb(lv_event_t *e)
{
    status_bar_finish_pull(lv_event_get_user_data(e), true);
}

static void status_bar_press_lost_cb(lv_event_t *e)
{
    status_bar_finish_pull(lv_event_get_user_data(e), false);
}

static void status_bar_clicked_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    if (ui->suppress_status_click) {
        ui->suppress_status_click = false;
        return;
    }
    if (ui->quick_open) close_quick_panel(ui, true);
    else open_quick_panel(ui);
}

/* ------------------------------------------------------------------------- */
/* Settings app: system controls + hardware button mapping + virtual nav     */
/* ------------------------------------------------------------------------- */

static void settings_dismiss_local(thyme_ui_t *ui)
{
    if (!ui->settings_open) return;
    ui->settings_open = false;
    ui->settings_capturing = -1;
    show_if(ui->settings, false);
}

static void update_settings_labels(thyme_ui_t *ui)
{
    for (int a = 0; a < THYME_ACTION_COUNT; a++) {
        char buf[96];
        if (ui->settings_capturing == a) {
            lv_label_set_text(ui->settings_key_labels[a], "Press a button on the phone...");
        } else if (ui->actions.keymap_label) {
            ui->actions.keymap_label(ui->actions.userdata, a, buf, sizeof(buf));
            lv_label_set_text(ui->settings_key_labels[a], buf);
        } else {
            lv_label_set_text(ui->settings_key_labels[a], "Unassigned");
        }
        if (ui->settings_btn_labels[a]) {
            lv_label_set_text(ui->settings_btn_labels[a], ui->settings_capturing == a ? "Cancel" : "Press");
        }
    }
    if (ui->settings_nav_track) {
        lv_obj_set_style_bg_color(ui->settings_nav_track,
            ui->virtual_nav ? ui->pal.accent : ui->pal.rail, 0);
        if (ui->settings_nav_knob) {
            int tw = lv_obj_get_width(ui->settings_nav_track);
            int kw = lv_obj_get_width(ui->settings_nav_knob);
            int target = ui->virtual_nav ? tw - kw - S(4) : S(4);
            animate_x(ui->settings_nav_knob, lv_obj_get_x(ui->settings_nav_knob), target,
                      motion_ms(ui, 150));
            lv_obj_set_style_bg_color(ui->settings_nav_knob,
                ui->virtual_nav ? ui->pal.on_accent : ui->pal.muted, 0);
        }
    }
}

void thyme_ui_settings_refresh(thyme_ui_t *ui)
{
    if (ui) update_settings_labels(ui);
}

void thyme_ui_key_capture_result(thyme_ui_t *ui, int action, const char *key_name, bool ok)
{
    if (!ui) return;
    ui->settings_capturing = -1;
    if (ui->settings_status) {
        if (ok && key_name) {
            char buf[96];
            snprintf(buf, sizeof(buf), "Captured %s -> %s", key_name,
                     action >= 0 && action < THYME_ACTION_COUNT ? thyme_action_name(action) : "action");
            lv_label_set_text(ui->settings_status, buf);
            add_notification(ui, "Button mapped",
                             action >= 0 && action < THYME_ACTION_COUNT ?
                             thyme_action_name(action) : "Button updated");
        } else {
            lv_label_set_text(ui->settings_status, "Capture cancelled");
        }
    }
    update_settings_labels(ui);
}

static void settings_press_cb(lv_event_t *e)
{
    settings_btn_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int action = ctx->action;
    if (ui->settings_capturing == action) {
        ui->settings_capturing = -1;
        if (ui->actions.cancel_key_capture) ui->actions.cancel_key_capture(ui->actions.userdata);
        if (ui->settings_status) lv_label_set_text(ui->settings_status, "Capture cancelled");
        update_settings_labels(ui);
        return;
    }
    if (ui->settings_capturing >= 0 && ui->actions.cancel_key_capture) {
        ui->actions.cancel_key_capture(ui->actions.userdata);
    }
    ui->settings_capturing = action;
    if (ui->settings_status) {
        char buf[96];
        snprintf(buf, sizeof(buf), "Waiting for a button press to map to %s...", thyme_action_name(action));
        lv_label_set_text(ui->settings_status, buf);
    }
    update_settings_labels(ui);
    if (ui->actions.begin_key_capture) ui->actions.begin_key_capture(ui->actions.userdata, action);
}

static void settings_reset_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    if (ui->settings_capturing >= 0) {
        if (ui->actions.cancel_key_capture) ui->actions.cancel_key_capture(ui->actions.userdata);
        ui->settings_capturing = -1;
    }
    if (ui->actions.reset_keymap) ui->actions.reset_keymap(ui->actions.userdata);
    if (ui->settings_status) lv_label_set_text(ui->settings_status, "Button map reset to defaults");
    add_notification(ui, "Buttons reset", "Physical button map restored");
    update_settings_labels(ui);
}

static void settings_nav_toggle_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui || ui->settings_capturing >= 0) return;
    bool now = !ui->virtual_nav;
    ui->virtual_nav = now;
    update_settings_labels(ui);
    if (ui->actions.set_virtual_nav) {
        /* WM saves the setting, re-fits clients and rebuilds the shell. */
        ui->actions.set_virtual_nav(ui->actions.userdata, now);
    }
}

static void settings_app_refresh_row(thyme_ui_t *ui, int idx)
{
    if (!ui || idx < 0 || idx >= ui->apps->count) return;
    const thyme_app_t *app = &ui->apps->apps[idx];
    if (ui->settings_app_mode_labels[idx]) {
        lv_label_set_text(ui->settings_app_mode_labels[idx], app->fullscreen ? "Full screen" : "Status bar");
        lv_obj_set_style_text_color(ui->settings_app_mode_labels[idx],
            app->fullscreen ? ui->pal.accent : ui->pal.text, 0);
    }
    if (ui->settings_app_desc_labels[idx]) {
        char desc[120];
        if (app->has_desktop) {
            const char *base = strrchr(app->desktop_path, '/');
            base = base ? base + 1 : app->desktop_path;
            snprintf(desc, sizeof(desc), "%s - .desktop: %s", app->id, base[0] ? base : "yes");
        } else {
            snprintf(desc, sizeof(desc), "%s - no .desktop file", app->id);
        }
        lv_label_set_text(ui->settings_app_desc_labels[idx], desc);
    }
    if (ui->settings_app_create_btns[idx]) {
        show_if(ui->settings_app_create_btns[idx], !app->has_desktop);
    }
}

static void settings_app_mode_cb(lv_event_t *e)
{
    settings_app_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int idx = ctx->app_index;
    if (idx < 0 || idx >= ui->apps->count) return;
    thyme_app_t *apps = (thyme_app_t *)ui->apps->apps;
    thyme_app_t *app = &apps[idx];
    bool next = !app->fullscreen;
    bool ok = true;
    if (ui->actions.app_set_fullscreen) {
        ok = ui->actions.app_set_fullscreen(ui->actions.userdata, idx, next);
    } else {
        app->fullscreen = next;
        app->has_fullscreen = true;
    }
    settings_app_refresh_row(ui, idx);
    if (ok && ui->settings_open && strcmp(app->id, "settings") == 0) {
        layout_settings_overlay(ui, app->fullscreen);
        ui_apply_internal_app_chrome(ui, app->fullscreen, false);
    }
    if (ui->settings_status) {
        char buf[128];
        snprintf(buf, sizeof(buf), "%s: %s", app->name,
                 app->fullscreen ? "Full screen (status and nav bars hidden)" : "Below status bar, above nav bar");
        lv_label_set_text(ui->settings_status, ok ? buf : "Could not save app window mode");
    }
    if (ok) {
        add_notification(ui, app->name,
                         app->fullscreen ? "Opens full screen (covers both bars)" : "Opens below status bar, above nav bar");
    }
}

static void settings_app_create_cb(lv_event_t *e)
{
    settings_app_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui) return;
    thyme_ui_t *ui = ctx->ui;
    int idx = ctx->app_index;
    if (idx < 0 || idx >= ui->apps->count) return;
    const thyme_app_t *app = &ui->apps->apps[idx];
    char path[512] = "";
    bool ok = ui->actions.app_create_desktop &&
              ui->actions.app_create_desktop(ui->actions.userdata, idx, path, sizeof(path));
    settings_app_refresh_row(ui, idx);
    if (ui->settings_status) {
        if (ok) {
            char buf[600];
            snprintf(buf, sizeof(buf), "Created %s", path[0] ? path : ".desktop file");
            lv_label_set_text(ui->settings_status, buf);
            add_notification(ui, "Desktop entry created", app->name);
        } else {
            lv_label_set_text(ui->settings_status, "Could not create .desktop file");
        }
    }
}

static void settings_done_cb(lv_event_t *e)
{
    close_settings(lv_event_get_user_data(e));
}

static const char *settings_page_title(int page)
{
    switch (page) {
    case THYME_SETTINGS_PAGE_WIRELESS: return "Wireless";
    case THYME_SETTINGS_PAGE_SOUND: return "Sound & display";
    case THYME_SETTINGS_PAGE_BUTTONS: return "Hardware buttons";
    case THYME_SETTINGS_PAGE_NAVIGATION: return "Navigation";
    case THYME_SETTINGS_PAGE_APPS: return "Apps";
    case THYME_SETTINGS_PAGE_DEVICE: return "Device info";
    default: return "Settings";
    }
}

static void settings_update_header(thyme_ui_t *ui)
{
    bool sub = ui->settings_page != THYME_SETTINGS_PAGE_ROOT;
    if (ui->settings_title) {
        lv_label_set_text(ui->settings_title, settings_page_title(ui->settings_page));
        lv_obj_set_x(ui->settings_title, sub ? S(46) : S(18));
        lv_obj_set_style_text_font(ui->settings_title, pick_font(sub ? 20 : 24), 0);
        lv_obj_set_y(ui->settings_title, sub ? S(13) : S(8));
    }
    if (ui->settings_back) show_if(ui->settings_back, sub);
}

static void settings_page_out_done_cb(lv_anim_t *a)
{
    thyme_ui_t *ui = lv_anim_get_user_data(a);
    if (!ui) return;
    int p = ui->settings_page_prev;
    if (p < 0 || p >= THYME_SETTINGS_PAGE_COUNT || p == ui->settings_page) return;
    lv_obj_t *obj = ui->settings_pages[p];
    if (!obj) return;
    lv_obj_set_style_translate_x(obj, 0, 0);
    lv_obj_set_style_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_hidden(obj, true);
}

/* Slide horizontally between settings pages (root <-> category). */
static void settings_goto_page(thyme_ui_t *ui, int page)
{
    if (!ui || page < 0 || page >= THYME_SETTINGS_PAGE_COUNT) return;
    int old = ui->settings_page;
    if (page == old) return;
    ui->settings_page = page;
    ui->settings_page_prev = old;
    settings_update_header(ui);

    lv_obj_t *from = ui->settings_pages[old];
    lv_obj_t *to = ui->settings_pages[page];
    if (!to) return;
    int w = ui->screen_w;
    int dir = page > old ? 1 : -1;
    int dur = motion_ms(ui, 200);
    if (dur <= 0 || !from) {
        if (from) lv_obj_set_hidden(from, true);
        lv_obj_set_hidden(to, false);
        return;
    }
    lv_obj_set_hidden(to, false);
    lv_obj_set_style_translate_x(to, dir * w, 0);
    lv_obj_set_style_opa(to, 0, 0);
    animate_translate_x_ex(to, dir * w, 0, dur, NULL, NULL);
    animate_opa_ex(to, 0, 255, dur, NULL, NULL);
    animate_translate_x_ex(from, lv_obj_get_style_translate_x(from, 0), -dir * w, dur, NULL, NULL);
    animate_opa_ex(from, 255, 0, dur, settings_page_out_done_cb, ui);
}

static void settings_menu_row_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    lv_obj_t *row = lv_event_get_target_obj(e);
    if (!ui) return;
    settings_goto_page(ui, (int)(intptr_t)lv_obj_get_user_data(row));
}

static void settings_go_back(thyme_ui_t *ui)
{
    if (!ui) return;
    if (ui->settings_page != THYME_SETTINGS_PAGE_ROOT) {
        settings_goto_page(ui, THYME_SETTINGS_PAGE_ROOT);
    } else {
        close_settings(ui);
    }
}

static void settings_back_cb(lv_event_t *e)
{
    settings_go_back(lv_event_get_user_data(e));
}

static lv_obj_t *settings_page_new(thyme_ui_t *ui, int index)
{
    lv_obj_t *page = plain_obj(ui->settings_body);
    ui->settings_pages[index] = page;
    lv_obj_set_pos(page, 0, 0);
    lv_obj_set_size(page, ui->screen_w, lv_obj_get_height(ui->settings_body));
    lv_obj_set_scrollable(page, true);
    lv_obj_set_scrollbar_mode(page, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_bottom(page, S(18), 0);
    lv_obj_set_hidden(page, index != THYME_SETTINGS_PAGE_ROOT);
    return page;
}

static void settings_divider(thyme_ui_t *ui, lv_obj_t *parent, int x, int y, int w)
{
    lv_obj_t *sep = plain_obj(parent);
    lv_obj_set_pos(sep, x, y);
    lv_obj_set_size(sep, w, S(1));
    lv_obj_set_style_bg_color(sep, ui->pal.outline, 0);
    lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);
}

static void settings_build_root(thyme_ui_t *ui, lv_obj_t *page)
{
    static const struct { const char *title; const char *sub; int page; } rows[] = {
        { "Wireless", "Wi-Fi and Bluetooth", THYME_SETTINGS_PAGE_WIRELESS },
        { "Sound & display", "Brightness and volume", THYME_SETTINGS_PAGE_SOUND },
        { "Hardware buttons", "Physical key mapping", THYME_SETTINGS_PAGE_BUTTONS },
        { "Navigation", "Virtual Back / Home / Recents bar", THYME_SETTINGS_PAGE_NAVIGATION },
        { "Apps", "Window mode and .desktop entries", THYME_SETTINGS_PAGE_APPS },
        { "Device info", "Display, theme and build", THYME_SETTINGS_PAGE_DEVICE },
    };
    const int row_h = S(56);
    const int row_w = ui->screen_w - S(24);
    lv_obj_t *group = make_card(ui, page, S(12), S(6), row_w, row_h * 6);
    for (int i = 0; i < 6; i++) {
        lv_obj_t *row = plain_obj(group);
        lv_obj_set_pos(row, 0, i * row_h);
        lv_obj_set_size(row, row_w, row_h);
        lv_obj_set_clickable(row, true);
        lv_obj_set_user_data(row, (void *)(intptr_t)rows[i].page);
        lv_obj_set_style_bg_color(row, ui->pal.raised, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
        add_ui_transition(ui, row);
        if (i > 0) settings_divider(ui, row, S(12), 0, row_w - S(24));
        lv_obj_t *tl = make_label_lv(row, rows[i].title, pick_font(14), ui->pal.text);
        lv_obj_set_pos(tl, S(12), S(8));
        lv_obj_t *sl = make_label_lv(row, rows[i].sub, pick_font(11), ui->pal.muted);
        lv_obj_set_pos(sl, S(12), S(29));
        lv_obj_t *chev = make_label_lv(row, ">", pick_font(16), ui->pal.muted);
        lv_obj_align(chev, LV_ALIGN_RIGHT_MID, -S(14), 0);
        lv_obj_add_event_cb(row, settings_menu_row_cb, LV_EVENT_CLICKED, ui);
    }
}

static void settings_build_wireless(thyme_ui_t *ui, lv_obj_t *page)
{
    int row_w = ui->screen_w - S(24);
    make_toggle_widget(ui, page, S(12), S(8), row_w, S(64), THYME_TOGGLE_WIFI, "Wi-Fi", true);
    make_toggle_widget(ui, page, S(12), S(80), row_w, S(64), THYME_TOGGLE_BLUETOOTH, "Bluetooth", true);
    lv_obj_t *hint = make_label_lv(page,
        "Toggles talk to the kernel interfaces directly; status comes from wlan0 and the HCI adapter.",
        pick_font(11), ui->pal.muted);
    lv_obj_set_pos(hint, S(16), S(156));
    lv_obj_set_width(hint, ui->screen_w - S(32));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
}

static void settings_build_sound(thyme_ui_t *ui, lv_obj_t *page)
{
    int row_w = ui->screen_w - S(24);
    lv_obj_t *group = make_card(ui, page, S(12), S(8), row_w, S(104));
    make_slider_row(ui, group, 0, 0, row_w, THYME_SLIDER_BRIGHTNESS, "Brightness", false);
    settings_divider(ui, group, S(12), S(52), row_w - S(24));
    make_slider_row(ui, group, 0, S(52), row_w, THYME_SLIDER_VOLUME, "Volume", false);
    lv_obj_t *hint = make_label_lv(page,
        "Brightness writes the backlight; volume goes through the ALSA mixer.",
        pick_font(11), ui->pal.muted);
    lv_obj_set_pos(hint, S(16), S(122));
    lv_obj_set_width(hint, ui->screen_w - S(32));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
}

static void settings_build_buttons(thyme_ui_t *ui, lv_obj_t *page)
{
    const int row_w = ui->screen_w - S(24);
    int y = S(4);
    lv_obj_t *hint = make_label_lv(page,
        "Tap Press, then press a phone button (raw keycode). Esc cancels.",
        pick_font(11), ui->pal.muted);
    lv_obj_set_pos(hint, S(16), y);
    lv_obj_set_width(hint, ui->screen_w - S(32));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    y += S(34);

    static const char *short_names[THYME_ACTION_COUNT] = {
        "Home", "Back", "Menu / Recents", "Volume Up", "Volume Down", "Mute", "Power"
    };
    const int row_h = S(50);
    lv_obj_t *btn_group = make_card(ui, page, S(12), y, row_w, row_h * THYME_ACTION_COUNT);
    for (int a = 0; a < THYME_ACTION_COUNT; a++) {
        lv_obj_t *row = plain_obj(btn_group);
        lv_obj_set_pos(row, 0, a * row_h);
        lv_obj_set_size(row, row_w, row_h);
        if (a > 0) settings_divider(ui, row, S(12), 0, row_w - S(24));

        lv_obj_t *an = make_label_lv(row, short_names[a], pick_font(14), ui->pal.text);
        lv_obj_set_pos(an, S(12), S(5));
        lv_obj_t *kl = make_label_lv(row, "Unassigned", pick_font(11), ui->pal.muted);
        lv_obj_set_pos(kl, S(12), S(25));
        lv_obj_set_width(kl, row_w - S(112));
        lv_label_set_long_mode(kl, LV_LABEL_LONG_MODE_DOTS);
        ui->settings_key_labels[a] = kl;

        ui->settings_ctx[a].ui = ui;
        ui->settings_ctx[a].action = a;
        lv_obj_t *btn = make_button(ui, row, "Press", UI_BTN_SECONDARY,
                                    row_w - S(84), S(11), S(72), S(28),
                                    settings_press_cb, &ui->settings_ctx[a]);
        ui->settings_btn_labels[a] = lv_obj_get_child(btn, 0);
    }
    y += row_h * THYME_ACTION_COUNT + S(10);

    make_button(ui, page, "Reset buttons to defaults", UI_BTN_SECONDARY,
                (ui->screen_w - S(190)) / 2, y, S(190), S(32), settings_reset_cb, ui);
    y += S(40);

    ui->settings_status = make_label_lv(page, "", pick_font(11), ui->pal.muted);
    lv_obj_set_pos(ui->settings_status, S(16), y);
    lv_obj_set_width(ui->settings_status, ui->screen_w - S(32));
    lv_obj_set_style_text_align(ui->settings_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ui->settings_status, LV_LABEL_LONG_MODE_DOTS);
}

static void settings_build_navigation(thyme_ui_t *ui, lv_obj_t *page)
{
    const int row_w = ui->screen_w - S(24);
    lv_obj_t *navrow = make_card(ui, page, S(12), S(8), row_w, S(52));
    lv_obj_t *nn = make_label_lv(navrow, "Virtual navigation bar", pick_font(14), ui->pal.text);
    lv_obj_set_pos(nn, S(12), S(6));
    lv_obj_t *nh = make_label_lv(navrow, "Back / Home / Recents bar", pick_font(11), ui->pal.muted);
    lv_obj_set_pos(nh, S(12), S(27));

    int sw_w = S(40), sw_h = S(22), knob = S(14);
    lv_obj_t *tog = plain_obj(navrow);
    ui->settings_nav_track = tog;
    lv_obj_set_pos(tog, row_w - sw_w - S(12), (S(52) - sw_h) / 2);
    lv_obj_set_size(tog, sw_w, sw_h);
    lv_obj_set_clickable(tog, true);
    lv_obj_set_style_radius(tog, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(tog, ui->pal.rail, 0);
    lv_obj_set_style_bg_opa(tog, LV_OPA_COVER, 0);
    add_ui_transition(ui, tog);
    lv_obj_t *nav_knob_obj = plain_obj(tog);
    ui->settings_nav_knob = nav_knob_obj;
    lv_obj_set_pos(nav_knob_obj, S(4), (sw_h - knob) / 2);
    lv_obj_set_size(nav_knob_obj, knob, knob);
    lv_obj_set_style_radius(nav_knob_obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(nav_knob_obj, ui->pal.muted, 0);
    lv_obj_set_style_bg_opa(nav_knob_obj, LV_OPA_COVER, 0);
    add_ui_transition(ui, nav_knob_obj);
    lv_obj_add_event_cb(tog, settings_nav_toggle_cb, LV_EVENT_CLICKED, ui);

    lv_obj_t *hint = make_label_lv(page,
        "When enabled the bar is reserved by the launcher, dock, overlays and app work area.",
        pick_font(11), ui->pal.muted);
    lv_obj_set_pos(hint, S(16), S(70));
    lv_obj_set_width(hint, ui->screen_w - S(32));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
}

static void settings_build_apps(thyme_ui_t *ui, lv_obj_t *page)
{
    int y = S(4);
    lv_obj_t *hint = make_label_lv(page,
        "Choose windowed (below status bar, above nav bar) or full screen (covers both bars) per app; create a .desktop entry for apps without one.",
        pick_font(11), ui->pal.muted);
    lv_obj_set_pos(hint, S(16), y);
    lv_obj_set_width(hint, ui->screen_w - S(32));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    y += S(46);

    const int row_w = ui->screen_w - S(24);
    lv_obj_t *apps_box = plain_obj(page);
    ui->settings_apps_box = apps_box;
    int app_count = ui->apps->count;
    if (app_count > THYME_APP_MAX) app_count = THYME_APP_MAX;
    const int app_row_h = S(64);
    lv_obj_set_pos(apps_box, S(12), y);
    lv_obj_set_size(apps_box, row_w, app_count > 0 ? app_count * app_row_h : S(40));
    lv_obj_set_style_bg_opa(apps_box, LV_OPA_TRANSP, 0);
    if (app_count == 0) {
        lv_obj_t *none = make_label_lv(apps_box, "No applications found", pick_font(12), ui->pal.muted);
        lv_obj_set_pos(none, S(8), S(10));
    }
    for (int i = 0; i < app_count; i++) {
        const thyme_app_t *app = &ui->apps->apps[i];
        lv_obj_t *row = plain_obj(apps_box);
        lv_obj_set_pos(row, 0, i * app_row_h);
        lv_obj_set_size(row, row_w, app_row_h - S(6));
        lv_obj_set_style_bg_color(row, ui->pal.surface, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, S(8), 0);
        lv_obj_set_style_border_width(row, S(1), 0);
        lv_obj_set_style_border_color(row, ui->pal.outline, 0);

        lv_obj_t *icon_box = plain_obj(row);
        lv_obj_set_pos(icon_box, S(6), S(4));
        lv_obj_set_size(icon_box, S(48), S(48));
        lv_obj_set_style_bg_opa(icon_box, LV_OPA_TRANSP, 0);
        make_icon_or_glyph(ui, icon_box, app, 26, ui->theme->palette.on_surface, false);
        lv_obj_center(lv_obj_get_child(icon_box, 0));

        int text_w = row_w - S(60) - S(122);
        if (text_w < S(60)) text_w = S(60);
        lv_obj_t *name = make_label_lv(row, app->name, pick_font(14), ui->pal.text);
        lv_obj_set_pos(name, S(60), S(5));
        lv_obj_set_width(name, text_w);
        lv_obj_set_height(name, S(18));
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_t *desc = make_label_lv(row, "", pick_font(11), ui->pal.muted);
        lv_obj_set_pos(desc, S(60), S(25));
        lv_obj_set_width(desc, text_w);
        lv_obj_set_height(desc, S(16));
        lv_label_set_long_mode(desc, LV_LABEL_LONG_MODE_DOTS);
        ui->settings_app_desc_labels[i] = desc;

        ui->settings_app_ctx[i].ui = ui;
        ui->settings_app_ctx[i].app_index = i;
        lv_obj_t *mode_btn = make_button(ui, row, "Status bar", UI_BTN_SECONDARY,
                                         row_w - S(98) - S(8), S(5), S(98), S(24),
                                         settings_app_mode_cb, &ui->settings_app_ctx[i]);
        ui->settings_app_mode_labels[i] = lv_obj_get_child(mode_btn, 0);

        lv_obj_t *create_btn = make_button(ui, row, "Create .desktop", UI_BTN_GHOST,
                                          row_w - S(114) - S(8), S(32), S(114), S(22),
                                          settings_app_create_cb, &ui->settings_app_ctx[i]);
        ui->settings_app_create_btns[i] = create_btn;
        settings_app_refresh_row(ui, i);
    }
}

static void settings_info_row(thyme_ui_t *ui, lv_obj_t *parent, int index, int row_w,
                              const char *label, const char *value)
{
    lv_obj_t *row = plain_obj(parent);
    lv_obj_set_pos(row, 0, index * S(44));
    lv_obj_set_size(row, row_w, S(44));
    if (index > 0) settings_divider(ui, row, S(12), 0, row_w - S(24));
    lv_obj_t *l = make_label_lv(row, label, pick_font(13), ui->pal.text);
    lv_obj_set_pos(l, S(12), S(13));
    lv_obj_t *v = make_label_lv(row, value, pick_font(12), ui->pal.muted);
    lv_obj_set_width(v, row_w / 2);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, -S(12), 0);
}

static void settings_build_device(thyme_ui_t *ui, lv_obj_t *page)
{
    const int row_w = ui->screen_w - S(24);
    char display[32], theme[128], widgets[32], apps[32];
    snprintf(display, sizeof(display), "%dx%d", ui->screen_w, ui->screen_h);
    snprintf(theme, sizeof(theme), "%s %s", ui->theme->name, ui->theme->version);
    snprintf(widgets, sizeof(widgets), "%d", ui->widget_reg.count);
    snprintf(apps, sizeof(apps), "%d", ui->apps->count);
    lv_obj_t *group = make_card(ui, page, S(12), S(8), row_w, S(44) * 5);
    settings_info_row(ui, group, 0, row_w, "Display", display);
    settings_info_row(ui, group, 1, row_w, "Theme", theme);
    settings_info_row(ui, group, 2, row_w, "Widget packages", widgets);
    settings_info_row(ui, group, 3, row_w, "Applications", apps);
    settings_info_row(ui, group, 4, row_w, "ThymeWM", "0.1.0");
}

static void build_settings_overlay(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->settings = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(overlay, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);

    ui->settings_back = plain_obj(overlay);
    lv_obj_set_pos(ui->settings_back, S(8), S(9));
    lv_obj_set_size(ui->settings_back, S(32), S(32));
    lv_obj_set_clickable(ui->settings_back, true);
    lv_obj_set_style_radius(ui->settings_back, S(6), 0);
    lv_obj_set_style_bg_color(ui->settings_back, ui->pal.raised, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(ui->settings_back, LV_OPA_COVER, LV_STATE_PRESSED);
    add_ui_transition(ui, ui->settings_back);
    lv_obj_t *back_label = make_label_lv(ui->settings_back, "<", pick_font(20), ui->pal.text);
    lv_obj_center(back_label);
    lv_obj_add_event_cb(ui->settings_back, settings_back_cb, LV_EVENT_CLICKED, ui);
    lv_obj_set_hidden(ui->settings_back, true);

    ui->settings_title = make_label_lv(overlay, "Settings", pick_font(24), ui->pal.text);
    lv_obj_set_pos(ui->settings_title, S(18), S(8));

    lv_obj_t *underline = plain_obj(overlay);
    lv_obj_set_pos(underline, S(18), S(48));
    lv_obj_set_size(underline, ui->screen_w - S(36), S(2));
    lv_obj_set_style_bg_color(underline, ui->pal.accent, 0);
    lv_obj_set_style_bg_opa(underline, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(underline, S(1), 0);

    make_button(ui, overlay, "Done", UI_BTN_PRIMARY, ui->screen_w - S(64), S(9),
                S(52), S(28), settings_done_cb, ui);

    int body_h = ui->screen_h - S(52);
    if (body_h < S(100)) body_h = S(100);
    lv_obj_t *body = plain_obj(overlay);
    ui->settings_body = body;
    lv_obj_set_pos(body, 0, S(52));
    lv_obj_set_size(body, ui->screen_w, body_h);
    lv_obj_set_scrollable(body, false);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);

    settings_page_new(ui, THYME_SETTINGS_PAGE_ROOT);
    settings_page_new(ui, THYME_SETTINGS_PAGE_WIRELESS);
    settings_page_new(ui, THYME_SETTINGS_PAGE_SOUND);
    settings_page_new(ui, THYME_SETTINGS_PAGE_BUTTONS);
    settings_page_new(ui, THYME_SETTINGS_PAGE_NAVIGATION);
    settings_page_new(ui, THYME_SETTINGS_PAGE_APPS);
    settings_page_new(ui, THYME_SETTINGS_PAGE_DEVICE);
    settings_build_root(ui, ui->settings_pages[THYME_SETTINGS_PAGE_ROOT]);
    settings_build_wireless(ui, ui->settings_pages[THYME_SETTINGS_PAGE_WIRELESS]);
    settings_build_sound(ui, ui->settings_pages[THYME_SETTINGS_PAGE_SOUND]);
    settings_build_buttons(ui, ui->settings_pages[THYME_SETTINGS_PAGE_BUTTONS]);
    settings_build_navigation(ui, ui->settings_pages[THYME_SETTINGS_PAGE_NAVIGATION]);
    settings_build_apps(ui, ui->settings_pages[THYME_SETTINGS_PAGE_APPS]);
    settings_build_device(ui, ui->settings_pages[THYME_SETTINGS_PAGE_DEVICE]);
    ui->settings_page = THYME_SETTINGS_PAGE_ROOT;
    settings_update_header(ui);

    update_settings_labels(ui);
    layout_settings_overlay(ui, internal_app_fullscreen(ui, "settings"));
    lv_obj_set_hidden(overlay, true);
}

static void layout_settings_overlay(thyme_ui_t *ui, bool fullscreen)
{
    if (!ui || !ui->settings) return;
    ui->settings_fullscreen = fullscreen;
    layout_internal_app_overlay(ui, ui->settings, fullscreen);
    if (ui->settings_body) {
        int h = lv_obj_get_height(ui->settings) - S(52);
        if (h < S(100)) h = S(100);
        lv_obj_set_size(ui->settings_body, ui->screen_w, h);
        for (int i = 0; i < THYME_SETTINGS_PAGE_COUNT; i++) {
            if (ui->settings_pages[i]) lv_obj_set_size(ui->settings_pages[i], ui->screen_w, h);
        }
    }
}

static void open_settings(thyme_ui_t *ui)
{
    if (!ui || ui->recents_open || ui->picker_open || ui->edit_open) return;
    close_quick_panel(ui, false);
    drawer_force_hide(ui);
    ui->search_open = false;
    ui->app_active = false;
    ui->settings_open = true;
    ui->settings_capturing = -1;
    bool fullscreen = internal_app_fullscreen(ui, "settings");
    layout_settings_overlay(ui, fullscreen);
    show_if(ui->drawer, false);
    show_if(ui->search, false);
    ui_apply_internal_app_chrome(ui, fullscreen, false);
    ui->settings_page = THYME_SETTINGS_PAGE_ROOT;
    for (int i = 0; i < THYME_SETTINGS_PAGE_COUNT; i++) {
        lv_obj_t *pg = ui->settings_pages[i];
        if (!pg) continue;
        lv_obj_set_style_translate_x(pg, 0, 0);
        lv_obj_set_style_opa(pg, LV_OPA_COVER, 0);
        lv_obj_set_hidden(pg, i != THYME_SETTINGS_PAGE_ROOT);
    }
    settings_update_header(ui);
    ui_overlay_open(ui, ui->settings, S(10));
    if (ui->settings_body) lv_obj_scroll_to_y(ui->settings_body, 0, LV_ANIM_OFF);
    if (ui->settings_status) lv_label_set_text(ui->settings_status, "");
    update_settings_labels(ui);
    toggle_refresh_kind(ui, THYME_TOGGLE_WIFI);
    toggle_refresh_kind(ui, THYME_TOGGLE_BLUETOOTH);
    slider_refresh_kind(ui, THYME_SLIDER_VOLUME);
    slider_refresh_kind(ui, THYME_SLIDER_BRIGHTNESS);
}

static void close_settings(thyme_ui_t *ui)
{
    if (!ui || !ui->settings_open) return;
    ui_forget_internal_recent(ui, "settings");
    if (ui->settings_capturing >= 0) {
        ui->settings_capturing = -1;
        if (ui->actions.cancel_key_capture) ui->actions.cancel_key_capture(ui->actions.userdata);
    }
    ui->settings_open = false;
    ui_overlay_close(ui, ui->settings);
    ui_restore_shell_chrome(ui);
}

/* ------------------------------------------------------------------------- */
/* Android-style virtual navigation bar                                      */
/* ------------------------------------------------------------------------- */

static void nav_back_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (ui && ui->actions.back) ui->actions.back(ui->actions.userdata);
}

static lv_obj_t *make_nav_button(thyme_ui_t *ui, lv_obj_t *bar, const char *image_name,
                                 const char *fallback_glyph, int width)
{
    const thyme_navbar_theme_t *nv = &ui->theme->nav_bar;
    lv_obj_t *btn = plain_obj(bar);
    lv_obj_set_size(btn, width, nv->height);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(btn, to_lv_color(ui->theme->palette.accent), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_40, LV_STATE_PRESSED);

    lv_obj_t *img = image_name[0] ? make_asset_image(ui, btn, image_name) : NULL;
    if (img) {
        lv_obj_center(img);
        lv_obj_set_clickable(img, false);
    } else {
        lv_obj_t *gl = make_label(btn, fallback_glyph, pick_font(20), ui->theme->palette.on_background);
        lv_obj_center(gl);
    }
    return btn;
}

static void build_nav_bar(thyme_ui_t *ui)
{
    if (nav_height(ui) <= 0) return;
    const thyme_navbar_theme_t *nv = &ui->theme->nav_bar;
    int h = nv->height;
    lv_obj_t *bar = plain_obj(ui->screen);
    ui->nav_bar = bar;
    lv_obj_set_pos(bar, 0, ui->screen_h - h);
    lv_obj_set_size(bar, ui->screen_w, h);
    lv_obj_set_style_bg_color(bar, to_lv_color(nv->background), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bar, S(1), 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(bar, to_lv_color(ui->theme->palette.surface_alt), 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_set_style_pad_column(bar, 0, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    int bw = ui->screen_w / 3;
    int last = ui->screen_w - 2 * bw;

    lv_obj_t *b_back = make_nav_button(ui, bar, nv->back_image, "<", bw);
    lv_obj_add_event_cb(b_back, nav_back_cb, LV_EVENT_CLICKED, ui);

    lv_obj_t *b_home = make_nav_button(ui, bar, nv->home_image, LV_SYMBOL_HOME, bw);
    lv_obj_add_event_cb(b_home, home_pressed_cb, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(b_home, home_clicked_cb, LV_EVENT_CLICKED, ui);
    lv_obj_add_event_cb(b_home, home_long_pressed_cb, LV_EVENT_LONG_PRESSED, ui);

    lv_obj_t *b_recent = make_nav_button(ui, bar, nv->recent_image, LV_SYMBOL_LIST, last);
    lv_obj_add_event_cb(b_recent, tasks_clicked_cb, LV_EVENT_CLICKED, ui);
}

/* ------------------------------------------------------------------------- */
/* Volume HUD and power menu                                                 */
/* ------------------------------------------------------------------------- */

static void volume_hud_hide_cb(lv_timer_t *timer)
{
    thyme_ui_t *ui = lv_timer_get_user_data(timer);
    if (!ui) return;
    ui->volume_hud_timer = NULL;
    ui->volume_hud_visible = false;
    ui_overlay_close(ui, ui->volume_hud);
}

static void volume_hud_show(thyme_ui_t *ui)
{
    if (!ui || !ui->volume_hud) return;
    bool was_visible = ui->volume_hud_visible;
    if (ui->volume_hud_label) {
        char buf[32];
        snprintf(buf, sizeof(buf), "Volume %d%%", ui->volume);
        lv_label_set_text(ui->volume_hud_label, buf);
    }
    if (ui->volume_hud_fill) {
        lv_obj_t *parent = lv_obj_get_parent(ui->volume_hud_fill);
        int max_w = parent ? lv_obj_get_width(parent) : 1;
        int fw = (max_w * ui->volume + 50) / 100;
        if (ui->volume > 0 && fw < 1) fw = 1;
        int cur = lv_obj_get_width(ui->volume_hud_fill);
        if (motion_ms(ui, 120) > 0 && was_visible) {
            lv_anim_delete(ui->volume_hud_fill, NULL);
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, ui->volume_hud_fill);
            lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_width);
            lv_anim_set_values(&a, cur, fw);
            lv_anim_set_duration(&a, (uint32_t)motion_ms(ui, 120));
            lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
            lv_anim_start(&a);
        } else {
            lv_obj_set_width(ui->volume_hud_fill, fw);
        }
    }
    ui->volume_hud_visible = true;
    if (!was_visible) ui_overlay_open(ui, ui->volume_hud, -S(8));
    lv_obj_move_foreground(ui->volume_hud);
    if (ui->volume_hud_timer) {
        lv_timer_delete(ui->volume_hud_timer);
        ui->volume_hud_timer = NULL;
    }
    lv_timer_t *t = lv_timer_create(volume_hud_hide_cb, 1200, ui);
    if (t) {
        lv_timer_set_repeat_count(t, 1);
        ui->volume_hud_timer = t;
    }
}

static void build_volume_hud(thyme_ui_t *ui)
{
    int w = S(210);
    if (w > ui->screen_w - S(24)) w = ui->screen_w - S(24);
    int h = S(52);
    int y = (ui->theme->status.visible ? ui->theme->status.height : 0) + S(12);
    lv_obj_t *box = plain_obj(ui->screen);
    ui->volume_hud = box;
    lv_obj_set_pos(box, (ui->screen_w - w) / 2, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_bg_color(box, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(box, pct_opa(96), 0);
    lv_obj_set_style_radius(box, S(10), 0);
    lv_obj_set_style_border_width(box, S(1), 0);
    lv_obj_set_style_border_color(box, ui->pal.outline, 0);
    lv_obj_set_clickable(box, false);

    ui->volume_hud_label = make_label_lv(box, "Volume 0%", pick_font(12), ui->pal.text);
    lv_obj_set_width(ui->volume_hud_label, w - S(16));
    lv_obj_set_style_text_align(ui->volume_hud_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(ui->volume_hud_label, S(8), S(4));

    lv_obj_t *track = plain_obj(box);
    lv_obj_set_clickable(track, false);
    lv_obj_set_pos(track, S(12), S(28));
    lv_obj_set_size(track, w - S(24), S(10));
    lv_obj_set_style_bg_color(track, ui->pal.rail, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, 0);

    lv_obj_t *fill = plain_obj(track);
    ui->volume_hud_fill = fill;
    lv_obj_set_clickable(fill, false);
    lv_obj_set_pos(fill, 0, 0);
    lv_obj_set_size(fill, 0, S(10));
    lv_obj_set_style_bg_color(fill, ui->pal.accent, 0);
    lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(fill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_hidden(box, true);
    ui->volume_hud_visible = false;
}

bool thyme_ui_volume_hud_rect(const thyme_ui_t *ui, int *x, int *y, int *w, int *h)
{
    if (!ui || !ui->volume_hud || !ui->volume_hud_visible) return false;
    if (x) *x = lv_obj_get_x(ui->volume_hud);
    if (y) *y = lv_obj_get_y(ui->volume_hud);
    if (w) *w = lv_obj_get_width(ui->volume_hud);
    if (h) *h = lv_obj_get_height(ui->volume_hud);
    return true;
}

static void close_power_menu(thyme_ui_t *ui)
{
    if (!ui || !ui->power_overlay) return;
    ui->power_open = false;
    ui_overlay_close(ui, ui->power_overlay);
}

static void power_bg_cb(lv_event_t *e)
{
    close_power_menu(lv_event_get_user_data(e));
}

static void power_cancel_cb(lv_event_t *e)
{
    close_power_menu(lv_event_get_user_data(e));
}

static void power_off_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    close_power_menu(ui);
    if (ui->actions.power_off) ui->actions.power_off(ui->actions.userdata);
}

static void power_reboot_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    close_power_menu(ui);
    if (ui->actions.reboot) ui->actions.reboot(ui->actions.userdata);
}

static lv_obj_t *make_power_button(thyme_ui_t *ui, lv_obj_t *panel, int x, int y, int w, int h,
                                   const char *text, lv_event_cb_t cb)
{
    return make_button(ui, panel, text, UI_BTN_SECONDARY, x, y, w, h, cb, ui);
}

static void build_power_menu(thyme_ui_t *ui)
{
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->power_overlay = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(overlay, pct_opa(55), 0);
    lv_obj_set_clickable(overlay, true);
    lv_obj_add_event_cb(overlay, power_bg_cb, LV_EVENT_CLICKED, ui);

    int pw = S(260);
    if (pw > ui->screen_w - S(24)) pw = ui->screen_w - S(24);
    int ph = S(214);
    lv_obj_t *panel = plain_obj(overlay);
    lv_obj_set_clickable(panel, true);
    lv_obj_set_event_bubble(panel, false);
    lv_obj_set_pos(panel, (ui->screen_w - pw) / 2, (ui->screen_h - ph) / 2);
    lv_obj_set_size(panel, pw, ph);
    lv_obj_set_style_bg_color(panel, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, S(12), 0);
    lv_obj_set_style_border_width(panel, S(1), 0);
    lv_obj_set_style_border_color(panel, ui->pal.outline, 0);

    lv_obj_t *title = make_label_lv(panel, "Power menu", pick_font(20), ui->pal.text);
    lv_obj_set_width(title, pw - S(20));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(title, S(10), S(14));

    int bw = pw - S(28);
    int bh = S(40);
    int bx = S(14);
    make_power_button(ui, panel, bx, S(58), bw, bh, "Power off", power_off_cb);
    make_power_button(ui, panel, bx, S(106), bw, bh, "Reboot", power_reboot_cb);
    make_power_button(ui, panel, bx, S(154), bw, bh, "Cancel", power_cancel_cb);
    lv_obj_set_hidden(overlay, true);
    ui->power_open = false;
}

void thyme_ui_volume_step(thyme_ui_t *ui, int delta)
{
    if (!ui) return;
    int v = ui->volume + delta;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    system_set_volume(ui, v);
    if (ui->volume > 0) ui->last_nonzero_volume = ui->volume;
    volume_hud_show(ui);
}

void thyme_ui_toggle_mute(thyme_ui_t *ui)
{
    if (!ui) return;
    if (ui->volume > 0) {
        ui->last_nonzero_volume = ui->volume;
        system_set_volume(ui, 0);
    } else {
        system_set_volume(ui, ui->last_nonzero_volume > 0 ? ui->last_nonzero_volume : 50);
    }
    volume_hud_show(ui);
}

void thyme_ui_power_key(thyme_ui_t *ui)
{
    if (!ui || !ui->power_overlay) return;
    if (ui->power_open) {
        close_power_menu(ui);
        return;
    }
    close_quick_panel(ui, false);
    if (ui->page_edit_open) close_page_edit(ui);
    if (ui->edit_open) close_edit(ui);
    if (ui->picker_open) close_picker(ui);
    ui->power_open = true;
    ui_overlay_open(ui, ui->power_overlay, S(8));
    lv_obj_move_foreground(ui->power_overlay);
}

/* ------------------------------------------------------------------------- */
/* Internal apps: About / Terminal, plus Xorg app placeholder                 */
/* ------------------------------------------------------------------------- */

static void about_done_cb(lv_event_t *e)
{
    close_about(lv_event_get_user_data(e));
}

static void layout_about_overlay(thyme_ui_t *ui, bool fullscreen)
{
    if (!ui || !ui->about_overlay) return;
    layout_internal_app_overlay(ui, ui->about_overlay, fullscreen);
    if (ui->about_body) {
        int h = lv_obj_get_height(ui->about_overlay) - S(62) - S(12);
        if (h < S(40)) h = S(40);
        lv_obj_set_size(ui->about_body, ui->screen_w - S(36), h);
    }
}

static void close_about(thyme_ui_t *ui)
{
    if (!ui || !ui->about_overlay) return;
    if (!ui->about_open) return;
    ui->about_open = false;
    ui_overlay_close(ui, ui->about_overlay);
    ui_forget_internal_recent(ui, "about");
    if (!ui->terminal_open && !ui->settings_open && !ui->picker_open)
        ui_restore_shell_chrome(ui);
}

static void open_about(thyme_ui_t *ui)
{
    if (!ui || !ui->about_overlay) return;
    if (ui->terminal_open) close_terminal(ui);
    close_quick_panel(ui, false);
    if (ui->page_edit_open) close_page_edit(ui);
    if (ui->edit_open) close_edit(ui);
    drawer_force_hide(ui);
    bool fullscreen = internal_app_fullscreen(ui, "about");
    ui->about_open = true;
    ui->about_fullscreen = fullscreen;
    layout_about_overlay(ui, fullscreen);
    ui_apply_internal_app_chrome(ui, fullscreen, true);
    ui_overlay_open(ui, ui->about_overlay, S(10));
}

static void build_about_overlay(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->about_overlay = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(overlay, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    lv_obj_set_clickable(overlay, true);

    int about_title_px = ui->screen_w < S(420) ? 20 : 28;
    lv_obj_t *title = make_label_lv(overlay, "About ThymeWM", pick_font(about_title_px), ui->pal.text);
    lv_obj_set_pos(title, S(18), S(6));
    lv_obj_t *underline = plain_obj(overlay);
    lv_obj_set_pos(underline, S(18), S(48));
    lv_obj_set_size(underline, ui->screen_w - S(36), S(2));
    lv_obj_set_style_bg_color(underline, ui->pal.accent, 0);
    lv_obj_set_style_bg_opa(underline, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(underline, S(1), 0);

    make_button(ui, overlay, "Done", UI_BTN_PRIMARY, ui->screen_w - S(64), S(9),
                S(52), S(28), about_done_cb, ui);

    char text[1024];
    snprintf(text, sizeof(text),
        "ThymeWM 0.1.0\n"
        "Touch-first mobile X11 / framebuffer shell\n\n"
        "Theme: %s %s\n"
        "Display: %dx%d\n"
        "Widget packages: %d\n\n"
        "Internal apps:\n"
        "  About, Themes, Settings, Terminal\n\n"
        "External Xorg apps are launched through an offscreen X server "
        "handoff. If Xorg is unavailable, a placeholder stays on screen; "
        "press Back or Home to return.",
        t->name, t->version, ui->screen_w, ui->screen_h, ui->widget_reg.count);
    lv_obj_t *body = make_label_lv(overlay, text, pick_font(12), ui->pal.text);
    ui->about_body = body;
    lv_obj_set_pos(body, S(18), S(62));
    lv_label_set_long_mode(body, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_line_space(body, S(3), 0);
    layout_about_overlay(ui, internal_app_fullscreen(ui, "about"));

    lv_obj_set_hidden(overlay, true);
}

static void terminal_update_output(thyme_ui_t *ui)
{
    if (!ui || !ui->terminal_output) return;
    lv_label_set_text(ui->terminal_output, ui->terminal_log);
    if (ui->terminal_output_box) {
        lv_obj_update_layout(ui->terminal_output_box);
        lv_obj_scroll_to_y(ui->terminal_output_box, LV_COORD_MAX, LV_ANIM_OFF);
    }
}

static void terminal_update_input(thyme_ui_t *ui)
{
    if (!ui || !ui->terminal_input_line) return;
    char buf[200];
    snprintf(buf, sizeof(buf), "> %s_", ui->terminal_cmd);
    lv_label_set_text(ui->terminal_input_line, buf);
}

static void terminal_append(thyme_ui_t *ui, const char *text)
{
    if (!ui || !text) return;
    size_t used = strlen(ui->terminal_log);
    size_t cap = sizeof(ui->terminal_log);
    if (used >= cap - 1) return;
    size_t n = strlen(text);
    if (used + n >= cap) n = cap - 1 - used;
    memcpy(ui->terminal_log + used, text, n);
    ui->terminal_log[used + n] = '\0';
}

static void terminal_run_command(thyme_ui_t *ui)
{
    if (!ui) return;
    char cmd[sizeof(ui->terminal_cmd)];
    snprintf(cmd, sizeof(cmd), "%s", ui->terminal_cmd);
    ui->terminal_cmd[0] = '\0';
    terminal_update_input(ui);
    if (cmd[0] == '\0') return;
    if (strcmp(cmd, "clear") == 0) {
        ui->terminal_log[0] = '\0';
        terminal_update_output(ui);
        return;
    }
    if (strcmp(cmd, "exit") == 0) {
        close_terminal(ui);
        return;
    }
    char line[220];
    snprintf(line, sizeof(line), "$ %s\n", cmd);
    terminal_append(ui, line);
    FILE *p = popen(cmd, "r");
    if (p) {
        char buf[256];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf) - 1, p)) > 0) {
            buf[n] = '\0';
            terminal_append(ui, buf);
        }
        pclose(p);
    } else {
        terminal_append(ui, "cannot run command\n");
    }
    terminal_append(ui, "\n");
    terminal_update_output(ui);
}

static void terminal_done_cb(lv_event_t *e)
{
    close_terminal(lv_event_get_user_data(e));
}

/* Manual on-screen keyboard toggle: with a hardware keyboard attached the
 * OSK is suppressed, this brings it back (and hides it again). */
static void terminal_kb_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (!ui) return;
    if (ui->keyboard_open) {
        ui->keyboard_forced = false;
        keyboard_hide(ui);
    } else {
        ui->keyboard_forced = true;
        keyboard_show(ui);
    }
}

static void close_terminal(thyme_ui_t *ui)
{
    if (!ui || !ui->terminal_overlay) return;
    if (!ui->terminal_open) return;
    ui->terminal_open = false;
    keyboard_hide(ui);
    ui_overlay_close(ui, ui->terminal_overlay);
    ui->terminal_fullscreen = false;
    layout_terminal_overlay(ui);
    ui_forget_internal_recent(ui, "terminal");
    if (!ui->about_open && !ui->settings_open && !ui->picker_open)
        ui_restore_shell_chrome(ui);
}

static void open_terminal(thyme_ui_t *ui)
{
    if (!ui || !ui->terminal_overlay) return;
    if (ui->about_open) close_about(ui);
    close_quick_panel(ui, false);
    if (ui->page_edit_open) close_page_edit(ui);
    if (ui->edit_open) close_edit(ui);
    drawer_force_hide(ui);
    bool fullscreen = internal_app_fullscreen(ui, "terminal");
    ui->terminal_open = true;
    ui->terminal_fullscreen = fullscreen;
    ui->terminal_cmd[0] = '\0';
    if (ui->terminal_log[0] == '\0') {
        snprintf(ui->terminal_log, sizeof(ui->terminal_log),
                 "ThymeWM Terminal\nType a command and press Enter. Back closes.\n\n");
    }
    terminal_update_output(ui);
    terminal_update_input(ui);
    layout_internal_app_overlay(ui, ui->terminal_overlay, fullscreen);
    ui_apply_internal_app_chrome(ui, fullscreen, false);
    ui_overlay_open(ui, ui->terminal_overlay, S(10));
    keyboard_show(ui);
    layout_terminal_overlay(ui);
}

static void build_terminal_overlay(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->terminal_overlay = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay,
        to_lv_color(color_mix(t->palette.background, (thyme_color_t){0, 0, 0}, 35)), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    lv_obj_set_clickable(overlay, true);

    int top_h = S(38);
    lv_obj_t *bar = plain_obj(overlay);
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_size(bar, ui->screen_w, top_h);
    lv_obj_set_style_bg_color(bar, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bar, S(1), 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(bar, ui->pal.outline, 0);
    lv_obj_t *title = make_label_lv(bar, "Terminal", pick_font(14), ui->pal.text);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, S(12), 0);
    make_button(ui, bar, "ABC", UI_BTN_GHOST, ui->screen_w - S(72) - S(52), S(4),
                S(48), top_h - S(8), terminal_kb_cb, ui);
    make_button(ui, bar, "Done", UI_BTN_SECONDARY, ui->screen_w - S(72), S(4),
                S(64), top_h - S(8), terminal_done_cb, ui);

    int input_h = S(28);
    int bottom_res = nav_height(ui);
    int out_y = top_h + S(2);
    int out_h = ui->screen_h - out_y - input_h - bottom_res - S(2);
    if (out_h < S(60)) out_h = S(60);
    lv_obj_t *out = plain_obj(overlay);
    ui->terminal_output_box = out;
    lv_obj_set_pos(out, 0, out_y);
    lv_obj_set_size(out, ui->screen_w, out_h);
    lv_obj_set_scrollable(out, true);
    lv_obj_set_scrollbar_mode(out, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(out, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(out, S(8), 0);
    ui->terminal_output = make_label_lv(out, "", pick_font(12), ui->pal.text);
    lv_obj_set_width(ui->terminal_output, ui->screen_w - S(16));
    lv_label_set_long_mode(ui->terminal_output, LV_LABEL_LONG_MODE_WRAP);

    lv_obj_t *inbar = plain_obj(overlay);
    ui->terminal_input_bar = inbar;
    lv_obj_set_pos(inbar, 0, ui->screen_h - bottom_res - input_h);
    lv_obj_set_size(inbar, ui->screen_w, input_h);
    lv_obj_set_style_bg_color(inbar, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(inbar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(inbar, S(1), 0);
    lv_obj_set_style_border_side(inbar, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(inbar, ui->pal.outline, 0);
    ui->terminal_input_line = make_label_lv(inbar, "> _", pick_font(12), ui->pal.accent);
    lv_obj_align(ui->terminal_input_line, LV_ALIGN_LEFT_MID, S(10), 0);
    lv_obj_set_width(ui->terminal_input_line, ui->screen_w - S(20));
    lv_label_set_long_mode(ui->terminal_input_line, LV_LABEL_LONG_MODE_DOTS);

    lv_obj_set_hidden(overlay, true);
}

static const osk_key_t OSK_ROW0[10] = {
    {"q","q",OSK_KEY,1.0f},{"w","w",OSK_KEY,1.0f},{"e","e",OSK_KEY,1.0f},
    {"r","r",OSK_KEY,1.0f},{"t","t",OSK_KEY,1.0f},{"y","y",OSK_KEY,1.0f},
    {"u","u",OSK_KEY,1.0f},{"i","i",OSK_KEY,1.0f},{"o","o",OSK_KEY,1.0f},
    {"p","p",OSK_KEY,1.0f},
};
static const osk_key_t OSK_ROW1[9] = {
    {"a","a",OSK_KEY,1.0f},{"s","s",OSK_KEY,1.0f},{"d","d",OSK_KEY,1.0f},
    {"f","f",OSK_KEY,1.0f},{"g","g",OSK_KEY,1.0f},{"h","h",OSK_KEY,1.0f},
    {"j","j",OSK_KEY,1.0f},{"k","k",OSK_KEY,1.0f},{"l","l",OSK_KEY,1.0f},
};
static const osk_key_t OSK_ROW2[9] = {
    {"Shift","",OSK_SHIFT,1.45f},
    {"z","z",OSK_KEY,1.0f},{"x","x",OSK_KEY,1.0f},{"c","c",OSK_KEY,1.0f},
    {"v","v",OSK_KEY,1.0f},{"b","b",OSK_KEY,1.0f},{"n","n",OSK_KEY,1.0f},
    {"m","m",OSK_KEY,1.0f},{"Del","",OSK_BACKSPACE,1.45f},
};
static const osk_key_t OSK_ROW3[5] = {
    {"123","",OSK_PAGE_SYM,1.4f},
    {",",",",OSK_KEY,1.0f},
    {"Space"," ",OSK_KEY,4.2f},
    {".",".",OSK_KEY,1.0f},
    {"Enter","",OSK_ENTER,1.4f},
};
static const osk_key_t OSK_SYM_ROW0[10] = {
    {"1","1",OSK_KEY,1.0f},{"2","2",OSK_KEY,1.0f},{"3","3",OSK_KEY,1.0f},
    {"4","4",OSK_KEY,1.0f},{"5","5",OSK_KEY,1.0f},{"6","6",OSK_KEY,1.0f},
    {"7","7",OSK_KEY,1.0f},{"8","8",OSK_KEY,1.0f},{"9","9",OSK_KEY,1.0f},
    {"0","0",OSK_KEY,1.0f},
};
static const osk_key_t OSK_SYM_ROW1[10] = {
    {"-","-",OSK_KEY,1.0f},{"_","_",OSK_KEY,1.0f},{"/","/",OSK_KEY,1.0f},
    {":",":",OSK_KEY,1.0f},{";",";",OSK_KEY,1.0f},{"(","(",OSK_KEY,1.0f},
    {")",")",OSK_KEY,1.0f},{"$","$",OSK_KEY,1.0f},{"&","&",OSK_KEY,1.0f},
    {"@","@",OSK_KEY,1.0f},
};
static const osk_key_t OSK_SYM_ROW2[10] = {
    {".",".",OSK_KEY,1.0f},{",",",",OSK_KEY,1.0f},{"?","?",OSK_KEY,1.0f},
    {"!","!",OSK_KEY,1.0f},{"'","'",OSK_KEY,1.0f},{"\"","\"",OSK_KEY,1.0f},
    {"+","+",OSK_KEY,1.0f},{"=","=",OSK_KEY,1.0f},{"*","*",OSK_KEY,1.0f},
    {"Del","",OSK_BACKSPACE,1.3f},
};
static const osk_key_t OSK_SYM_ROW3[4] = {
    {"ABC","",OSK_PAGE_ABC,1.5f},
    {"Space"," ",OSK_KEY,4.6f},
    {"#","#",OSK_KEY,1.0f},
    {"Enter","",OSK_ENTER,1.5f},
};

static void osk_key_cb(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target_obj(e);
    thyme_ui_t *ui = btn ? lv_obj_get_user_data(btn) : NULL;
    const osk_key_t *key = lv_event_get_user_data(e);
    if (!ui || !key) return;
    switch (key->special) {
    case OSK_SHIFT:
        ui->keyboard_shift = !ui->keyboard_shift;
        keyboard_rebuild(ui);
        return;
    case OSK_PAGE_SYM:
        ui->keyboard_page = 1;
        ui->keyboard_shift = false;
        keyboard_rebuild(ui);
        return;
    case OSK_PAGE_ABC:
        ui->keyboard_page = 0;
        ui->keyboard_shift = false;
        keyboard_rebuild(ui);
        return;
    case OSK_BACKSPACE:
        thyme_ui_handle_key(ui, THYME_UI_KEY_BACKSPACE, NULL);
        return;
    case OSK_ENTER:
        thyme_ui_handle_key(ui, THYME_UI_KEY_ENTER, NULL);
        return;
    default:
        break;
    }
    char buf[8];
    if (ui->keyboard_shift && key->text[0] >= 'a' && key->text[0] <= 'z') {
        buf[0] = (char)toupper((unsigned char)key->text[0]);
        buf[1] = '\0';
        ui->keyboard_shift = false;
        keyboard_rebuild(ui);
    } else {
        snprintf(buf, sizeof(buf), "%s", key->text);
    }
    thyme_ui_handle_key(ui, THYME_UI_KEY_TEXT, buf);
}

static void keyboard_add_row(thyme_ui_t *ui, int y, int row_h, const osk_key_t *keys,
                             int count, const lv_font_t *font, int fpx)
{
    int margin = S(4);
    int gap = S(3);
    int row_w = ui->screen_w - 2 * margin;
    float total_w = 0.0f;
    for (int i = 0; i < count; i++) total_w += keys[i].weight;
    float unit = (float)(row_w - gap * (count - 1)) / (total_w > 0.0f ? total_w : 1.0f);
    int x = margin;
    for (int i = 0; i < count; i++) {
        const osk_key_t *k = &keys[i];
        int kw = (int)lroundf(unit * k->weight);
        if (kw < 8) kw = 8;
        lv_obj_t *btn = plain_obj(ui->keyboard);
        lv_obj_set_pos(btn, x, y);
        lv_obj_set_size(btn, kw, row_h);
        lv_obj_set_clickable(btn, true);
        lv_obj_set_style_radius(btn, S(4), 0);
        bool special = k->special != OSK_KEY;
        bool shift_on = k->special == OSK_SHIFT && ui->keyboard_shift;
        lv_obj_set_style_bg_color(btn, special ? ui->pal.raised : ui->pal.surface, 0);
        if (shift_on) lv_obj_set_style_bg_color(btn, ui->pal.accent, 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn, S(1), 0);
        lv_obj_set_style_border_color(btn, shift_on ? ui->pal.accent : ui->pal.outline, 0);
        lv_obj_set_style_bg_color(btn, ui->pal.outline, LV_STATE_PRESSED);
        add_ui_transition(ui, btn);
        char lbl[8];
        if (k->special == OSK_KEY && ui->keyboard_shift &&
            k->text[0] >= 'a' && k->text[0] <= 'z') {
            lbl[0] = (char)toupper((unsigned char)k->text[0]);
            lbl[1] = '\0';
        } else {
            snprintf(lbl, sizeof(lbl), "%s", k->label);
        }
        const lv_font_t *lfont = strlen(lbl) >= 4 ? pick_font_abs(fpx * 4 / 5) : font;
        lv_obj_t *lab = make_label_lv(btn, lbl, lfont, shift_on ? ui->pal.on_accent : ui->pal.text);
        lv_obj_center(lab);
        lv_obj_set_clickable(lab, false);
        lv_obj_set_user_data(btn, ui);
        lv_obj_add_event_cb(btn, osk_key_cb, LV_EVENT_CLICKED, (void *)k);
        x += kw + gap;
    }
}

static void keyboard_rebuild(thyme_ui_t *ui)
{
    if (!ui || !ui->keyboard) return;
    lv_obj_clean(ui->keyboard);
    int h = lv_obj_get_height(ui->keyboard);
    int margin = S(4);
    int gap = S(3);
    int row_h = (h - 2 * margin - 3 * gap) / 4;
    if (row_h < 18) row_h = 18;
    int fpx = row_h * 13 / 30;
    if (fpx < 10) fpx = 10;
    if (fpx > 24) fpx = 24;
    const lv_font_t *font = pick_font_abs(fpx);
    int y = margin;
    if (ui->keyboard_page == 0) {
        keyboard_add_row(ui, y, row_h, OSK_ROW0, 10, font, fpx); y += row_h + gap;
        keyboard_add_row(ui, y, row_h, OSK_ROW1, 9, font, fpx); y += row_h + gap;
        keyboard_add_row(ui, y, row_h, OSK_ROW2, 9, font, fpx); y += row_h + gap;
        keyboard_add_row(ui, y, row_h, OSK_ROW3, 5, font, fpx);
    } else {
        keyboard_add_row(ui, y, row_h, OSK_SYM_ROW0, 10, font, fpx); y += row_h + gap;
        keyboard_add_row(ui, y, row_h, OSK_SYM_ROW1, 10, font, fpx); y += row_h + gap;
        keyboard_add_row(ui, y, row_h, OSK_SYM_ROW2, 10, font, fpx); y += row_h + gap;
        keyboard_add_row(ui, y, row_h, OSK_SYM_ROW3, 4, font, fpx);
    }
}

static void build_keyboard(thyme_ui_t *ui)
{
    int max_kb = ui->screen_h * 42 / 100;
    int gap = S(3);
    int margin = S(4);
    int row_h = (max_kb - 2 * margin - 3 * gap) / 4;
    if (row_h < 24) row_h = 24;
    if (row_h > 48) row_h = 48;
    int kb_h = 2 * margin + 4 * row_h + 3 * gap;
    lv_obj_t *kb = plain_obj(ui->screen);
    ui->keyboard = kb;
    lv_obj_set_pos(kb, 0, ui->screen_h - kb_h);
    lv_obj_set_size(kb, ui->screen_w, kb_h);
    lv_obj_set_style_bg_color(kb, ui->pal.surface, 0);
    lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(kb, S(1), 0);
    lv_obj_set_style_border_side(kb, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(kb, ui->pal.outline, 0);
    lv_obj_set_clickable(kb, true);
    ui->keyboard_page = 0;
    ui->keyboard_shift = false;
    keyboard_rebuild(ui);
    lv_obj_set_hidden(kb, true);
}

static int keyboard_bottom_reserve(const thyme_ui_t *ui)
{
    if (!ui) return 0;
    if (ui->terminal_open && ui->terminal_fullscreen) return 0;
    return nav_height(ui);
}

static void layout_terminal_overlay(thyme_ui_t *ui)
{
    if (!ui || !ui->terminal_overlay) return;
    int top_h = S(38);
    int input_h = S(28);
    int bottom_res = keyboard_bottom_reserve(ui);
    int kb_h = 0;
    if (ui->keyboard_open && ui->keyboard) kb_h = lv_obj_get_height(ui->keyboard);
    int overlay_h = lv_obj_get_height(ui->terminal_overlay);
    int input_y = overlay_h - kb_h - input_h;
    if (input_y < top_h + S(20)) input_y = top_h + S(20);
    if (ui->terminal_input_bar) lv_obj_set_y(ui->terminal_input_bar, input_y);
    if (ui->terminal_output_box) {
        int out_y = top_h + S(2);
        int out_h = input_y - out_y - S(2);
        if (out_h < S(40)) out_h = S(40);
        lv_obj_set_size(ui->terminal_output_box, ui->screen_w, out_h);
    }
    if (ui->keyboard_open && ui->keyboard) {
        int kb_y = ui->screen_h - bottom_res - kb_h;
        lv_obj_set_pos(ui->keyboard, 0, kb_y);
        lv_obj_move_foreground(ui->keyboard);
        if (!ui->terminal_fullscreen && ui->nav_bar) lv_obj_move_foreground(ui->nav_bar);
    }
}

static void keyboard_show(thyme_ui_t *ui)
{
    if (!ui || !ui->keyboard) return;
    if (ui->hw_keyboard && !ui->keyboard_forced) return;
    ui->keyboard_open = true;
    ui->keyboard_page = 0;
    ui->keyboard_shift = false;
    int kb_h = lv_obj_get_height(ui->keyboard);
    int y = ui->screen_h - keyboard_bottom_reserve(ui) - kb_h;
    lv_obj_set_pos(ui->keyboard, 0, y);
    keyboard_rebuild(ui);
    show_if(ui->keyboard, true);
    lv_obj_move_foreground(ui->keyboard);
    if (ui->nav_bar && !(ui->terminal_open && ui->terminal_fullscreen))
        lv_obj_move_foreground(ui->nav_bar);
    layout_terminal_overlay(ui);
}

static void keyboard_hide(thyme_ui_t *ui)
{
    if (!ui || !ui->keyboard) return;
    ui->keyboard_open = false;
    show_if(ui->keyboard, false);
    layout_terminal_overlay(ui);
}

static void placeholder_close_cb(lv_event_t *e)
{
    (void)e;
}

static void build_app_placeholder(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->app_placeholder = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(overlay, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    lv_obj_set_clickable(overlay, false);
    lv_obj_add_event_cb(overlay, placeholder_close_cb, LV_EVENT_CLICKED, ui);
    lv_obj_set_hidden(overlay, true);
}

void thyme_ui_show_app_placeholder(thyme_ui_t *ui, const thyme_app_t *app, const char *message,
                                   int x, int y, int w, int h)
{
    if (!ui || !ui->app_placeholder) return;
    if (w < 1) w = ui->screen_w;
    if (h < 1) h = ui->screen_h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    bool fullscreen = app && app->fullscreen;
    ui_apply_internal_app_chrome(ui, fullscreen, false);
    lv_obj_t *overlay = ui->app_placeholder;
    lv_obj_clean(overlay);
    lv_obj_set_pos(overlay, x, y);
    lv_obj_set_size(overlay, w, h);
    const thyme_palette_t *pal = &ui->theme->palette;
    lv_obj_t *box = plain_obj(overlay);
    lv_obj_set_pos(box, 0, 0);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(box, S(24), 0);
    lv_obj_set_style_pad_row(box, S(10), 0);

    if (app) {
        make_icon_or_glyph(ui, box, app, 28, pal->on_background, true);
        lv_obj_t *name = make_label(box, app->name, pick_font(20), pal->on_background);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_t *sub = make_label_lv(box, message ? message : "Starting app...",
                                   pick_font(12), ui->pal.text);
    lv_obj_set_width(sub, w - S(40));
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_WRAP);
    ui->app_placeholder_status = sub;

    lv_obj_t *hint = make_label_lv(box, "Press Back or Home to return", pick_font(12), ui->pal.muted);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

    ui->placeholder_active = true;
    show_if(overlay, true);
    lv_obj_move_foreground(overlay);
    lv_refr_now(NULL);
}

void thyme_ui_update_app_placeholder(thyme_ui_t *ui, const char *message, bool error)
{
    if (!ui || !ui->app_placeholder_status) return;
    lv_label_set_text(ui->app_placeholder_status, message ? message : "");
    lv_obj_set_style_text_color(ui->app_placeholder_status,
        to_lv_color(error ? (thyme_color_t){0xff, 0x8a, 0x95} : ui->theme->palette.on_surface), 0);
    lv_obj_invalidate(ui->app_placeholder_status);
}

void thyme_ui_hide_app_placeholder(thyme_ui_t *ui)
{
    if (!ui || !ui->app_placeholder) return;
    if (!ui->placeholder_active) return;
    ui->placeholder_active = false;
    ui->app_placeholder_status = NULL;
    show_if(ui->app_placeholder, false);
}

/* ------------------------------------------------------------------------- */
/* Themes carousel (ThymeWM picker)                                          */
/* ------------------------------------------------------------------------- */

static void picker_free_previews(thyme_ui_t *ui)
{
    for (int i = 0; i < THYME_PICKER_PREVIEWS; i++) {
        free(ui->picker_wall_data[i]);
        ui->picker_wall_data[i] = NULL;
        memset(&ui->picker_wall_dsc[i], 0, sizeof(ui->picker_wall_dsc[i]));
    }
}

static void picker_apply_current(thyme_ui_t *ui)
{
    if (ui->picker_count <= 0 || !ui->actions.select_theme) return;
    if (ui->picker_count == 1 ||
        strcmp(ui->picker_dirs[ui->picker_index], ui->theme->dir) == 0) {
        close_picker(ui);
        return;
    }
    add_notification(ui, "Theme changed", "Applying selected theme package");
    ui->actions.select_theme(ui->actions.userdata, ui->picker_dirs[ui->picker_index]);
}

static void picker_apply_cb(lv_event_t *e)
{
    picker_apply_current(lv_event_get_user_data(e));
}

static void picker_side_cb(lv_event_t *e)
{
    picker_side_ctx_t *ctx = lv_event_get_user_data(e);
    if (!ctx || !ctx->ui || ctx->ui->picker_count <= 1) return;
    thyme_ui_t *ui = ctx->ui;
    int next = (ui->picker_index + ctx->delta + ui->picker_count) % ui->picker_count;
    if (next == ui->picker_index) return;
    ui->picker_index = next;
    ui->picker_dir = ctx->delta;
    picker_rebuild(ui);
}

static void picker_preview_make_card(thyme_ui_t *ui, const thyme_theme_t *t, int slot,
                                     int x, int y, int w, int h)
{
    bool selected = (slot == 1);
    lv_obj_t *card = plain_obj(ui->picker_stage);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_clickable(card, true);
    lv_obj_set_style_radius(card, selected ? S(14) : S(10), 0);
    lv_obj_set_style_clip_corner(card, true, 0);
    lv_obj_set_style_bg_color(card, to_lv_color(t->wallpaper.top), 0);
    lv_obj_set_style_bg_grad_color(card, to_lv_color(t->wallpaper.bottom), 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, selected ? S(2) : S(1), 0);
    lv_obj_set_style_border_color(card, to_lv_color(selected ? t->palette.accent : t->palette.muted), 0);
    lv_obj_set_style_border_opa(card, selected ? LV_OPA_COVER : LV_OPA_50, 0);
    if (selected) {
        lv_obj_set_style_shadow_width(card, S(16), 0);
        lv_obj_set_style_shadow_offset_x(card, 0, 0);
        lv_obj_set_style_shadow_offset_y(card, S(6), 0);
        lv_obj_set_style_shadow_color(card, lv_color_black(), 0);
        lv_obj_set_style_shadow_opa(card, LV_OPA_50, 0);
        lv_obj_add_event_cb(card, picker_apply_cb, LV_EVENT_CLICKED, ui);
    } else {
        picker_side_ctx_t *ctx = &ui->picker_side[slot == 0 ? 0 : 1];
        ctx->ui = ui;
        ctx->delta = slot == 0 ? -1 : 1;
        lv_obj_add_event_cb(card, picker_side_cb, LV_EVENT_CLICKED, ctx);
    }

    /* Mini wallpaper: downsample the RGB565 wallpaper on the CPU to the card
     * size (1:1 LVGL image, no runtime scaling artifacts). */
    if (t->wallpaper.type == THYME_WALLPAPER_IMAGE) {
        int sw = t->wallpaper.image_width;
        int sh = t->wallpaper.image_height;
        size_t src_size = (size_t)sw * (size_t)sh * 2U;
        size_t dst_size = (size_t)w * (size_t)h * 2U;
        FILE *f = sw > 0 && sh > 0 ? fopen(t->wallpaper.image_path, "rb") : NULL;
        if (f) {
            uint8_t *src = malloc(src_size);
            if (src && fread(src, 1, src_size, f) == src_size) {
                uint8_t *dst = malloc(dst_size);
                if (dst) {
                    for (int y = 0; y < h; y++) {
                        int sy = (int)((long)y * sh / h);
                        for (int x = 0; x < w; x++) {
                            int sx = (int)((long)x * sw / w);
                            size_t so = ((size_t)sy * (size_t)sw + (size_t)sx) * 2U;
                            size_t dofs = ((size_t)y * (size_t)w + (size_t)x) * 2U;
                            dst[dofs] = src[so];
                            dst[dofs + 1] = src[so + 1];
                        }
                    }
                    ui->picker_wall_data[slot] = dst;
                    lv_image_dsc_t *dsc = &ui->picker_wall_dsc[slot];
                    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
                    dsc->header.cf = LV_COLOR_FORMAT_RGB565;
                    dsc->header.w = (uint32_t)w;
                    dsc->header.h = (uint32_t)h;
                    dsc->header.stride = (uint32_t)(w * 2);
                    dsc->data_size = (uint32_t)dst_size;
                    dsc->data = dst;
                    lv_obj_t *img = lv_image_create(card);
                    lv_image_set_src(img, dsc);
                    lv_obj_set_pos(img, 0, 0);
                    lv_obj_set_size(img, w, h);
                    lv_obj_set_clickable(img, false);
                    lv_obj_set_scrollable(img, false);
                }
            }
            free(src);
            fclose(f);
        }
    }

    /* Mini clock with two static hands, echoing the home-screen widget. */
    int cs = selected ? S(58) : S(44);
    int cx = (w - cs) / 2;
    int cy = selected ? S(22) : S(16);
    lv_obj_t *clock = plain_obj(card);
    lv_obj_set_pos(clock, cx, cy);
    lv_obj_set_size(clock, cs, cs);
    lv_obj_set_style_radius(clock, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(clock, lv_color_hex(0x05080b), 0);
    lv_obj_set_style_bg_opa(clock, LV_OPA_50, 0);
    lv_obj_set_style_border_width(clock, selected ? S(3) : S(2), 0);
    lv_obj_set_style_border_color(clock, to_lv_color(t->palette.on_background), 0);
    lv_obj_set_style_border_opa(clock, LV_OPA_80, 0);

    double c = (double)cs / 2.0;
    double ang[2] = {-55.0, 55.0};
    double len[2] = {cs * 0.27, cs * 0.36};
    for (int hand = 0; hand < 2; hand++) {
        double rad = ang[hand] * 3.14159265358979323846 / 180.0;
        ui->picker_hand_pts[slot][hand][0].x = (lv_value_precise_t)c;
        ui->picker_hand_pts[slot][hand][0].y = (lv_value_precise_t)c;
        ui->picker_hand_pts[slot][hand][1].x = (lv_value_precise_t)(c + sin(rad) * len[hand]);
        ui->picker_hand_pts[slot][hand][1].y = (lv_value_precise_t)(c - cos(rad) * len[hand]);
        lv_obj_t *hl = lv_line_create(clock);
        lv_obj_remove_style_all(hl);
        lv_obj_set_size(hl, cs, cs);
        lv_obj_set_pos(hl, 0, 0);
        lv_line_set_points(hl, ui->picker_hand_pts[slot][hand], 2);
        lv_obj_set_style_line_width(hl, hand == 0 ? S(2) : S(1), 0);
        lv_obj_set_style_line_color(hl, to_lv_color(t->palette.on_background), 0);
        lv_obj_set_style_line_rounded(hl, true, 0);
    }
    lv_obj_t *hub = plain_obj(clock);
    lv_obj_set_size(hub, selected ? S(6) : S(4), selected ? S(6) : S(4));
    lv_obj_center(hub);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hub, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);

    /* Mini home icon row (4 icons). */
    int is = selected ? S(16) : S(12);
    int igap = selected ? S(10) : S(7);
    int total = 4 * is + 3 * igap;
    int ix = (w - total) / 2;
    int iy = selected ? (h * 56) / 100 : (h * 57) / 100;
    for (int i = 0; i < 4; i++) {
        lv_obj_t *ic = plain_obj(card);
        lv_obj_set_pos(ic, ix + i * (is + igap), iy);
        lv_obj_set_size(ic, is, is);
        lv_obj_set_style_radius(ic, S(4), 0);
        lv_obj_set_style_bg_color(ic, to_lv_color(i % 2 == 0 ? t->palette.accent : t->palette.on_background), 0);
        lv_obj_set_style_bg_opa(ic, LV_OPA_80, 0);
    }

    /* Mini dock strip with a raised centre button. */
    int dm = selected ? S(12) : S(9);
    int dh = selected ? S(24) : S(19);
    int dy = h - dm - dh;
    lv_obj_t *dock = plain_obj(card);
    lv_obj_set_pos(dock, dm, dy);
    lv_obj_set_size(dock, w - 2 * dm, dh);
    lv_obj_set_style_radius(dock, selected ? S(8) : S(6), 0);
    lv_obj_set_style_bg_color(dock, to_lv_color(t->dock.background), 0);
    lv_obj_set_style_bg_opa(dock, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dock, S(1), 0);
    lv_obj_set_style_border_color(dock, to_lv_color(t->palette.muted), 0);
    lv_obj_set_style_border_opa(dock, LV_OPA_50, 0);
    int ds = selected ? S(6) : S(5);
    int dgap = selected ? S(12) : S(8);
    int dtotal = 5 * ds + 4 * dgap;
    int dx0 = dm + ((w - 2 * dm) - dtotal) / 2;
    for (int i = 0; i < 5; i++) {
        lv_obj_t *dot = plain_obj(card);
        int lift = (i == 2) ? (selected ? S(6) : S(4)) : 0;
        lv_obj_set_pos(dot, dx0 + i * (ds + dgap), dy + (dh - ds) / 2 - lift);
        lv_obj_set_size(dot, ds, ds);
        lv_obj_set_style_radius(dot, S(3), 0);
        lv_obj_set_style_bg_color(dot, to_lv_color(i == 2 ? t->dock.accent : t->palette.on_surface), 0);
        lv_obj_set_style_bg_opa(dot, i == 2 ? LV_OPA_COVER : LV_OPA_70, 0);
    }
}

static void picker_rebuild(thyme_ui_t *ui)
{
    if (!ui->picker_stage) return;
    picker_free_previews(ui);
    lv_obj_clean(ui->picker_stage);
    if (ui->picker_indicator) lv_obj_clean(ui->picker_indicator);
    if (ui->picker_count <= 0) {
        if (ui->picker_name) lv_label_set_text(ui->picker_name, "No themes");
        if (ui->picker_hint) lv_label_set_text(ui->picker_hint, "No theme packages found. Back closes.");
        return;
    }
    if (ui->picker_hint) {
        lv_label_set_text(ui->picker_hint, ui->picker_count > 1
            ? "Tap the side cards to browse. Tap the selected card or press Return to apply. Back cancels."
            : "Add another theme package beside this one to fill the carousel. Back closes.");
    }
    if (ui->picker_index < 0 || ui->picker_index >= ui->picker_count) ui->picker_index = 0;

    int sw = ui->screen_w;
    bool land = ui->landscape;
    int cw = land ? S(132) : (sw < S(360) ? S(176) : S(196));
    int ch = land ? S(150) : S(238);
    int side_w = land ? S(102) : S(132);
    int side_h = land ? S(120) : S(184);
    int main_y = land ? 0 : S(6);
    int side_y = land ? S(12) : S(54);
    int side_x0 = land ? -S(64) : -S(96);
    int side_x2 = land ? sw - S(38) : sw - S(36);
    int order[THYME_PICKER_PREVIEWS] = {0, 2, 1};
    int slot_index[THYME_PICKER_PREVIEWS];
    slot_index[0] = (ui->picker_index + ui->picker_count - 1) % ui->picker_count;
    slot_index[1] = ui->picker_index;
    slot_index[2] = (ui->picker_index + 1) % ui->picker_count;

    for (int k = 0; k < THYME_PICKER_PREVIEWS; k++) {
        int slot = order[k];
        if (slot != 1 && ui->picker_count <= 1) continue;
        const char *dir = ui->picker_dirs[slot_index[slot]];
        thyme_theme_t t;
        char err[256];
        if (!thyme_theme_load(dir, &t, err, sizeof(err))) {
            THYME_LOG_WARN("theme preview '%s': %s", dir, err);
            continue;
        }
        if (slot == 0) {
            picker_preview_make_card(ui, &t, slot, side_x0, side_y, side_w, side_h);
        } else if (slot == 2) {
            picker_preview_make_card(ui, &t, slot, side_x2, side_y, side_w, side_h);
        } else {
            picker_preview_make_card(ui, &t, slot, (sw - cw) / 2, main_y, cw, ch);
            if (ui->picker_name) lv_label_set_text(ui->picker_name, t.name);
        }
    }

    if (ui->picker_indicator) {
        for (int i = 0; i < ui->picker_count; i++) {
            int active = (i == ui->picker_index);
            lv_obj_t *sq = plain_obj(ui->picker_indicator);
            lv_obj_set_size(sq, S(10), S(10));
            lv_obj_set_style_radius(sq, S(2), 0);
            lv_obj_set_style_bg_color(sq, ui->pal.accent, 0);
            lv_obj_set_style_bg_opa(sq, active ? LV_OPA_COVER : pct_opa(35), 0);
            lv_obj_set_style_border_width(sq, S(1), 0);
            lv_obj_set_style_border_color(sq, ui->pal.muted, 0);
            lv_obj_set_style_border_opa(sq, active ? LV_OPA_TRANSP : LV_OPA_60, 0);
        }
    }
    if (ui->picker_dir != 0 && ui->picker_stage) {
        int dur = motion_ms(ui, 170);
        int from = ui->picker_dir > 0 ? S(26) : -S(26);
        ui->picker_dir = 0;
        if (dur > 0) {
            animate_translate_x_ex(ui->picker_stage, from, 0, dur, NULL, NULL);
            animate_opa_ex(ui->picker_stage, 0, 255, dur, NULL, NULL);
        }
    }
}

static void build_theme_picker(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->theme_picker = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(overlay, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);

    lv_obj_t *title = make_label(overlay, "Themes", pick_font(28), t->palette.on_background);
    lv_obj_set_pos(title, S(18), S(6));

    bool land = ui->landscape;
    int title_y = land ? S(2) : S(6);
    int under_y = land ? S(40) : S(48);
    int stage_y = land ? S(46) : S(58);
    int stage_h = land ? S(150) : S(250);
    int name_y = land ? stage_y + stage_h + S(2) : S(312);
    int ind_y = land ? name_y + S(40) : S(356);
    int hint_y = land ? ind_y + S(18) : S(382);
    lv_obj_set_pos(title, S(18), title_y);
    lv_obj_t *underline = plain_obj(overlay);
    lv_obj_set_pos(underline, S(18), under_y);
    lv_obj_set_size(underline, ui->screen_w - S(36), S(3));
    lv_obj_set_style_bg_color(underline, to_lv_color(t->palette.accent), 0);
    lv_obj_set_style_bg_opa(underline, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(underline, S(1), 0);

    lv_obj_t *stage = plain_obj(overlay);
    ui->picker_stage = stage;
    lv_obj_set_pos(stage, 0, stage_y);
    lv_obj_set_size(stage, ui->screen_w, stage_h);
    lv_obj_set_style_bg_opa(stage, LV_OPA_TRANSP, 0);

    ui->picker_name = make_label(overlay, "", pick_font(land ? 20 : 28), t->palette.on_background);
    lv_obj_set_pos(ui->picker_name, 0, name_y);
    lv_obj_set_width(ui->picker_name, ui->screen_w);
    lv_obj_set_style_text_align(ui->picker_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ui->picker_name, LV_LABEL_LONG_MODE_DOTS);

    lv_obj_t *indicator = plain_obj(overlay);
    ui->picker_indicator = indicator;
    lv_obj_set_pos(indicator, 0, ind_y);
    lv_obj_set_size(indicator, ui->screen_w, S(12));
    lv_obj_set_style_bg_opa(indicator, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_column(indicator, S(6), 0);
    lv_obj_set_style_pad_row(indicator, 0, 0);
    lv_obj_set_flex_flow(indicator, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(indicator, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *hint = make_label(overlay,
                                "Tap the side cards to browse. Tap the selected card or press Return to apply. Back cancels.",
                                pick_font(12), t->palette.muted);
    ui->picker_hint = hint;
    lv_obj_set_pos(hint, S(14), hint_y);
    lv_obj_set_width(hint, ui->screen_w - S(28));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);

    lv_obj_t *brand = make_label(overlay, "THYMEWM THEMES", pick_font(12), t->palette.muted);
    ui->picker_brand = brand;
    lv_obj_set_style_text_letter_space(brand, S(2), 0);
    lv_obj_set_pos(brand, 0, ui->screen_h - nav_height(ui) - (land ? S(18) : S(26)));
    lv_obj_set_width(brand, ui->screen_w);
    lv_obj_set_style_text_align(brand, LV_TEXT_ALIGN_CENTER, 0);

    layout_theme_picker(ui, internal_app_fullscreen(ui, "themes"));
    lv_obj_set_hidden(overlay, true);
}

static void layout_theme_picker(thyme_ui_t *ui, bool fullscreen)
{
    if (!ui || !ui->theme_picker) return;
    ui->picker_fullscreen = fullscreen;
    layout_internal_app_overlay(ui, ui->theme_picker, fullscreen);
    if (ui->picker_brand) {
        int h = lv_obj_get_height(ui->theme_picker);
        int off = ui->landscape ? S(18) : S(26);
        lv_obj_set_y(ui->picker_brand, h - off);
    }
}

static void open_picker(thyme_ui_t *ui)
{
    if (ui->picker_open || ui->recents_open || ui->edit_open) return;
    close_quick_panel(ui, false);
    const char *dirs[THYME_PICKER_MAX];
    int n = 0;
    if (ui->actions.list_themes) n = ui->actions.list_themes(ui->actions.userdata, dirs, THYME_PICKER_MAX);
    if (n <= 0) {
        snprintf(ui->picker_dirs[0], sizeof(ui->picker_dirs[0]), "%s", ui->theme->dir);
        n = 1;
    }
    if (n > THYME_PICKER_MAX) n = THYME_PICKER_MAX;
    ui->picker_count = n;
    ui->picker_index = 0;
    for (int i = 0; i < n; i++) snprintf(ui->picker_dirs[i], sizeof(ui->picker_dirs[i]), "%s", dirs[i]);

    drawer_force_hide(ui);
    ui->search_open = false;
    ui->app_active = false;
    ui->picker_open = true;
    bool fullscreen = internal_app_fullscreen(ui, "themes");
    layout_theme_picker(ui, fullscreen);
    show_if(ui->drawer, false);
    show_if(ui->search, false);
    ui_apply_internal_app_chrome(ui, fullscreen, false);
    ui_overlay_open(ui, ui->theme_picker, S(10));
    picker_rebuild(ui);
}

static void close_picker(thyme_ui_t *ui)
{
    if (!ui->picker_open) return;
    ui->picker_open = false;
    ui_forget_internal_recent(ui, "themes");
    picker_free_previews(ui);
    if (ui->picker_stage) lv_obj_clean(ui->picker_stage);
    ui_overlay_close(ui, ui->theme_picker);
    ui_restore_shell_chrome(ui);
}

/* ------------------------------------------------------------------------- */
/* ICS-style recent tasks                                                    */
/* ------------------------------------------------------------------------- */

static void recents_done_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (ui->actions.close_recents) ui->actions.close_recents(ui->actions.userdata);
}

static void recents_clear_cb(lv_event_t *e)
{
    thyme_ui_t *ui = lv_event_get_user_data(e);
    if (ui->actions.close_all_tasks) ui->actions.close_all_tasks(ui->actions.userdata);
}

static void recents_card_cb(lv_event_t *e)
{
    card_ctx_t *ctx = lv_event_get_user_data(e);
    if (ctx && ctx->ui && ctx->ui->actions.activate_task) {
        ctx->ui->actions.activate_task(ctx->ui->actions.userdata, ctx->id);
    }
}

static void build_recents_overlay(thyme_ui_t *ui)
{
    const thyme_theme_t *t = ui->theme;
    lv_obj_t *overlay = plain_obj(ui->screen);
    ui->recents = overlay;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, ui->screen_w, ui->screen_h);
    lv_obj_set_style_bg_color(overlay, to_lv_color(t->palette.background), 0);
    lv_obj_set_style_bg_grad_color(overlay, to_lv_color(t->palette.background_end), 0);
    lv_obj_set_style_bg_grad_dir(overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(overlay, pct_opa(92), 0);

    make_button(ui, overlay, "Done", UI_BTN_GHOST, ui->screen_w - S(58), S(6),
                S(50), S(24), recents_done_cb, ui);

    lv_obj_t *cards = plain_obj(overlay);
    ui->recents_cards = cards;
    lv_obj_set_pos(cards, 0, S(34));
    lv_obj_set_size(cards, ui->screen_w, ui->screen_h - nav_height(ui) - S(34) - S(42));
    lv_obj_set_scrollable(cards, true);
    lv_obj_set_scroll_dir(cards, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(cards, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(cards, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_top(cards, 0, 0);
    lv_obj_set_style_pad_bottom(cards, S(4), 0);
    lv_obj_set_style_pad_row(cards, S(10), 0);
    lv_obj_set_flex_flow(cards, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cards, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    lv_obj_t *clear = make_button(ui, overlay, "Remove all", UI_BTN_SECONDARY,
                                 0, 0, S(122), S(26), recents_clear_cb, ui);
    ui->recents_clear = clear;
    lv_obj_align(clear, LV_ALIGN_BOTTOM_MID, 0, -(S(8) + nav_height(ui)));

    lv_obj_set_hidden(overlay, true);
}

static void rebuild_recents(thyme_ui_t *ui, const thyme_task_t *tasks, int count)
{
    if (!ui->recents_cards) return;
    for (int i = 0; i < THYME_TASK_MAX; i++) {
        free(ui->card_thumbs_data[i]);
        ui->card_thumbs_data[i] = NULL;
    }
    lv_obj_clean(ui->recents_cards);

    if (count > THYME_TASK_MAX) count = THYME_TASK_MAX;
    const int row_h = S(122);
    const int card_h = S(112);
    const int card_x = S(102);
    const int card_w = ui->screen_w - card_x - S(10);
    const int label_w = card_x - S(12);

    for (int i = 0; i < count; i++) {
        const thyme_task_t *task = &tasks[i];
        card_ctx_t *ctx = &ui->card_ctx[i];
        ctx->ui = ui;
        ctx->id = task->id;

        lv_obj_t *row = plain_obj(ui->recents_cards);
        lv_obj_set_size(row, ui->screen_w, row_h);
        lv_obj_set_clickable(row, true);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(row, ui->pal.accent, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(row, LV_OPA_20, LV_STATE_PRESSED);
        lv_obj_set_style_radius(row, S(6), 0);
        lv_obj_add_event_cb(row, recents_card_cb, LV_EVENT_CLICKED, ctx);

        const char *display_title = (task->app && task->app->name[0]) ? task->app->name
                                  : (task->title && task->title[0]) ? task->title : "Application";
        lv_obj_t *name = make_label_lv(row, display_title, pick_font(16), ui->pal.text);
        lv_obj_set_pos(name, S(6), 0);
        lv_obj_set_width(name, label_w);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_LEFT, 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, S(6), 0);
        lv_obj_set_clickable(name, false);

        lv_obj_t *card = plain_obj(row);
        lv_obj_set_pos(card, card_x, (row_h - card_h) / 2);
        lv_obj_set_size(card, card_w, card_h);
        lv_obj_set_clickable(card, false);
        lv_obj_set_style_bg_color(card, ui->pal.surface, 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(card, S(6), 0);
        lv_obj_set_style_border_width(card, S(1), 0);
        lv_obj_set_style_border_color(card, ui->pal.outline, 0);
        lv_obj_set_style_shadow_width(card, S(8), 0);
        lv_obj_set_style_shadow_offset_x(card, 0, 0);
        lv_obj_set_style_shadow_offset_y(card, S(2), 0);
        lv_obj_set_style_shadow_color(card, lv_color_black(), 0);
        lv_obj_set_style_shadow_opa(card, LV_OPA_30, 0);
        lv_obj_set_style_clip_corner(card, true, 0);
        lv_obj_set_style_pad_all(card, 0, 0);

        if (task->thumb && task->thumb_w > 0 && task->thumb_h > 0) {
            int tw = task->thumb_w;
            int th = task->thumb_h;
            uint8_t *scaled = malloc((size_t)card_w * (size_t)card_h * 2U);
            if (scaled) {
                float sx_scale = (float)card_w / (float)tw;
                float sy_scale = (float)card_h / (float)th;
                float sc = sx_scale > sy_scale ? sx_scale : sy_scale;
                float crop_w = (float)card_w / sc;
                float crop_h = (float)card_h / sc;
                float ox = ((float)tw - crop_w) * 0.5f;
                float oy = ((float)th - crop_h) * 0.5f;
                for (int y = 0; y < card_h; y++) {
                    int sy = (int)(oy + ((float)y + 0.5f) / sc);
                    if (sy < 0) sy = 0;
                    if (sy >= th) sy = th - 1;
                    for (int x = 0; x < card_w; x++) {
                        int sx = (int)(ox + ((float)x + 0.5f) / sc);
                        if (sx < 0) sx = 0;
                        if (sx >= tw) sx = tw - 1;
                        size_t si = ((size_t)sy * (size_t)tw + (size_t)sx) * 2U;
                        size_t di = ((size_t)y * (size_t)card_w + (size_t)x) * 2U;
                        scaled[di] = task->thumb[si];
                        scaled[di + 1] = task->thumb[si + 1];
                    }
                }
                ui->card_thumbs_data[i] = scaled;
                lv_image_dsc_t *dsc = &ui->card_thumbs[i];
                memset(dsc, 0, sizeof(*dsc));
                dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
                dsc->header.cf = LV_COLOR_FORMAT_RGB565;
                dsc->header.w = (uint32_t)card_w;
                dsc->header.h = (uint32_t)card_h;
                dsc->header.stride = (uint32_t)(card_w * 2);
                dsc->data_size = (uint32_t)((size_t)card_w * (size_t)card_h * 2U);
                dsc->data = scaled;
                lv_obj_t *img = lv_image_create(card);
                lv_image_set_src(img, dsc);
                lv_obj_set_pos(img, 0, 0);
                lv_obj_set_size(img, card_w, card_h);
                lv_obj_set_scrollable(img, false);
                lv_obj_set_clickable(img, false);
            }
        } else {
            const thyme_image_asset_t *icon = task->app ? thyme_theme_find_icon(ui->theme, task->app->icon) : NULL;
            lv_image_dsc_t *icon_dsc = icon ? get_asset_image(ui, icon) : NULL;
            if (icon_dsc) {
                lv_obj_t *img = lv_image_create(card);
                lv_image_set_src(img, icon_dsc);
                lv_obj_set_size(img, S(icon->width), S(icon->height));
                lv_obj_set_scrollable(img, false);
                lv_obj_set_clickable(img, false);
                lv_obj_center(img);
            } else {
                const char *glyph = (task->app && task->app->glyph[0]) ? task->app->glyph : "?";
                lv_obj_t *gl = make_label_lv(card, glyph, pick_font(28), ui->pal.muted);
                lv_obj_center(gl);
            }
        }
        animate_row_in(row, i * 45, motion_ms(ui, 180));
    }

    if (count == 0) {
        lv_obj_t *empty = make_label_lv(ui->recents_cards, "No recent apps", pick_font(16), ui->pal.text);
        lv_obj_set_width(empty, ui->screen_w);
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(empty, S(130), 0);
        lv_obj_t *hint = make_label_lv(ui->recents_cards,
                                        "Hold Home or press Menu to see running apps.",
                                        pick_font(12), ui->pal.muted);
        lv_obj_set_width(hint, ui->screen_w - S(48));
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    }
    show_if(ui->recents_clear, count > 0);
}

/* ------------------------------------------------------------------------- */
/* Mode changes                                                              */
/* ------------------------------------------------------------------------- */

static void show_home_layer(thyme_ui_t *ui)
{
    ui->suppress_tile_click = false;
    ui->suppress_recent_forget = true;
    close_about(ui);
    close_terminal(ui);
    ui->suppress_recent_forget = false;
    keyboard_hide(ui);
    thyme_ui_hide_app_placeholder(ui);
    if (ui->page_edit_open) close_page_edit(ui);
    close_quick_panel(ui, false);
    if (ui->page_edit_open) close_page_edit(ui);
    if (ui->edit_open) close_edit(ui);
    settings_dismiss_local(ui);
    if (ui->picker_open) {
        ui->picker_open = false;
        picker_free_previews(ui);
        if (ui->picker_stage) lv_obj_clean(ui->picker_stage);
    }
    drawer_force_hide(ui);
    ui->search_open = false;
    ui->recents_open = false;
    ui->app_active = false;
    ui_overlay_close(ui, ui->recents);
    show_if(ui->search, false);
    show_if(ui->theme_picker, false);
    show_if(ui->edit_overlay, false);
    show_if(ui->quick_panel, false);
    show_if(ui->home_layer, true);
    show_if(ui->status_bar, ui->theme->status.visible);
    if (ui->nav_bar) show_if(ui->nav_bar, true);
    show_if(ui->dock, ui->theme->dock.visible);
    if (ui->home_pages) go_to_screen(ui, ui->layout.current, false);
}

static void init_system_state(thyme_ui_t *ui)
{
    thyme_settings_t s;
    bool loaded = thyme_settings_load(&s);

    int hwvol = thyme_sys_volume_get();
    if (loaded && s.volume >= 0) {
        ui->volume = s.volume;
        thyme_sys_volume_set(ui->volume);
    } else if (hwvol >= 0) {
        ui->volume = hwvol;
    } else {
        ui->volume = 70;
    }
    if (ui->volume < 0) ui->volume = 0;
    if (ui->volume > 100) ui->volume = 100;
    ui->last_nonzero_volume = ui->volume > 0 ? ui->volume : 70;

    int hwbright = thyme_sys_brightness_get();
    if (loaded && s.brightness >= 0) {
        ui->brightness = s.brightness;
        if (ui->brightness < 5) ui->brightness = 5;
        thyme_sys_brightness_set(ui->brightness);
    } else if (hwbright >= 0) {
        ui->brightness = hwbright;
    } else {
        ui->brightness = 60;
    }
    if (ui->brightness < 5) ui->brightness = 5;
    if (ui->brightness > 100) ui->brightness = 100;

    ui->wifi_avail = thyme_sys_wifi_available();
    if (ui->wifi_avail) {
        if (loaded) thyme_sys_wifi_set(s.wifi);
        ui->wifi_on = thyme_sys_wifi_get();
    } else {
        ui->wifi_on = loaded ? s.wifi : false;
    }
    ui->bluetooth_avail = thyme_sys_bluetooth_available();
    if (ui->bluetooth_avail) {
        if (loaded) thyme_sys_bluetooth_set(s.bluetooth);
        ui->bluetooth_on = thyme_sys_bluetooth_get();
    } else {
        ui->bluetooth_on = loaded ? s.bluetooth : false;
    }
    ui->sys_settings = s;
}

thyme_ui_t *thyme_ui_create(const thyme_theme_t *theme, const thyme_apps_t *apps,
                        const thyme_ui_actions_t *actions)
{
    if (!theme || !apps) return NULL;
    lv_display_t *disp = lv_display_get_default();
    if (!disp) {
        THYME_LOG_ERR("no LVGL display; create the X11 display before the UI");
        return NULL;
    }

    thyme_ui_t *ui = calloc(1, sizeof(*ui));
    if (!ui) return NULL;
    ui->theme = theme;
    ui->apps = apps;
    ui->settings_capturing = -1;
    if (actions) {
        ui->actions = *actions;
        if (actions->virtual_nav_enabled) {
            ui->virtual_nav = actions->virtual_nav_enabled(actions->userdata);
        }
        if (actions->has_hardware_keyboard) {
            ui->hw_keyboard = actions->has_hardware_keyboard(actions->userdata);
        }
    }
    ui->screen = lv_screen_active();
    ui->screen_w = (int)lv_display_get_horizontal_resolution(disp);
    ui->screen_h = (int)lv_display_get_vertical_resolution(disp);
    ui->scale = thyme_ui_scale_for_size(ui->screen_w, ui->screen_h);
    g_ui_scale = ui->scale;

    /* Scale theme pixel metrics once; font sizes stay logical and pick_font()
     * applies the runtime density scale. */
    ui->scaled_theme = *theme;
    ui->scaled_theme.status.height = S(ui->scaled_theme.status.height);
    ui->scaled_theme.dock.height = S(ui->scaled_theme.dock.height);
    ui->scaled_theme.dock.margin = S(ui->scaled_theme.dock.margin);
    ui->scaled_theme.dock.radius = S(ui->scaled_theme.dock.radius);
    ui->scaled_theme.dock.gap = S(ui->scaled_theme.dock.gap);
    ui->scaled_theme.dock.pad_x = S(ui->scaled_theme.dock.pad_x);
    ui->scaled_theme.dock.icon_size = S(ui->scaled_theme.dock.icon_size);
    ui->scaled_theme.dock.center_lift = S(ui->scaled_theme.dock.center_lift);
    ui->scaled_theme.nav_bar.height = S(ui->scaled_theme.nav_bar.height);
    ui->scaled_theme.launcher.padding = S(ui->scaled_theme.launcher.padding);
    ui->scaled_theme.launcher.gap = S(ui->scaled_theme.launcher.gap);
    ui->scaled_theme.launcher.tile_radius = S(ui->scaled_theme.launcher.tile_radius);
    ui->scaled_theme.launcher.icon_size = S(ui->scaled_theme.launcher.icon_size);
    ui->scaled_theme.launcher.cell_height = S(ui->scaled_theme.launcher.cell_height);
    ui->scaled_theme.window_margin = S(ui->scaled_theme.window_margin);
    for (int wi = 0; wi < ui->scaled_theme.widget_count; wi++) {
        ui->scaled_theme.widgets[wi].size = S(ui->scaled_theme.widgets[wi].size);
        ui->scaled_theme.widgets[wi].radius = S(ui->scaled_theme.widgets[wi].radius);
    }
    ui->theme = &ui->scaled_theme;
    ui_palette_init(ui);

    ui->landscape = ui->screen_w > ui->screen_h;
    if (ui->landscape) {
        ui->edit_card_w = S(336); ui->edit_card_h = S(224);
        ui->edit_plane_w = 270.0f * ui->scale; ui->edit_plane_h = 180.0f * ui->scale;
    } else {
        ui->edit_card_w = S(224); ui->edit_card_h = S(336);
        ui->edit_plane_w = 180.0f * ui->scale; ui->edit_plane_h = 270.0f * ui->scale;
    }

    lv_obj_remove_style_all(ui->screen);
    lv_obj_set_scrollable(ui->screen, false);
    lv_obj_set_style_pad_all(ui->screen, 0, 0);
    lv_obj_set_style_border_width(ui->screen, 0, 0);

    char lerr[200];
    ui->layout.landscape = ui->landscape;
    if (!thyme_layout_load(&ui->layout, theme, apps, ui->landscape, lerr, sizeof(lerr))) {
        THYME_LOG_WARN("launcher layout: %s (using defaults)", lerr);
        thyme_layout_defaults(&ui->layout, theme, apps);
    }
    /* Apps and widgets share one full-width dynamic grid. */
    ui->layout.grid_cols = dynamic_grid_cols(ui, ui->screen_w);
    thyme_widget_registry_scan(&ui->widget_reg);
    init_system_state(ui);

    load_wallpaper(ui);
    build_home_layer(ui);
    build_drawer(ui);
    build_status_bar(ui);
    build_dock(ui);
    build_search_overlay(ui);
    build_quick_panel(ui);
    build_settings_overlay(ui);
    build_edit_overlay(ui);
    build_theme_picker(ui);
    build_recents_overlay(ui);
    build_page_edit_overlay(ui);
    build_about_overlay(ui);
    build_terminal_overlay(ui);
    build_app_placeholder(ui);
    build_keyboard(ui);
    build_nav_bar(ui); /* topmost, above all overlays, when enabled in Settings */
    build_volume_hud(ui);
    build_power_menu(ui);
    build_drawer_ghost(ui);

    for (lv_indev_t *indev = lv_indev_get_next(NULL); indev; indev = lv_indev_get_next(indev)) {
        lv_indev_set_long_press_time(indev, 450);
    }

    add_notification(ui, "ThymeWM", "Long-press home to edit screens and widgets");
    rebuild_notifications(ui);
    refresh_clock(ui);
    refresh_battery(ui);
    custom_widgets_refresh(ui);
    if (ui->custom_inst_count > 0) {
        ui->custom_widget_timer = lv_timer_create(custom_widget_timer_cb, 1000, ui);
    }
    if (theme->status.show_clock || ui->has_clock_widget) {
        ui->clock_timer = lv_timer_create(clock_timer_cb, 1000, ui);
    }
    if (ui->status_battery) ui->battery_timer = lv_timer_create(battery_timer_cb, 15000, ui);

    return ui;
}

static void ui_set_active_impl(thyme_ui_t *ui, const char *title, bool fullscreen)
{
    if (!ui) return;
    keyboard_hide(ui);
    thyme_ui_hide_app_placeholder(ui);
    if (!title) {
        show_home_layer(ui);
        if (ui->status_title) lv_label_set_text(ui->status_title, "");
        return;
    }

    close_quick_panel(ui, false);
    close_power_menu(ui);
    if (ui->page_edit_open) close_page_edit(ui);
    if (ui->edit_open) close_edit(ui);
    if (ui->picker_open) {
        ui->picker_open = false;
        picker_free_previews(ui);
        if (ui->picker_stage) lv_obj_clean(ui->picker_stage);
    }
    settings_dismiss_local(ui);
    ui->app_active = true;
    drawer_force_hide(ui);
    ui->search_open = false;
    ui->recents_open = false;
    ui_overlay_close(ui, ui->recents);
    show_if(ui->search, false);
    show_if(ui->theme_picker, false);
    show_if(ui->drawer, false);
    show_if(ui->edit_overlay, false);
    show_if(ui->quick_panel, false);
    show_if(ui->home_layer, false);
    show_if(ui->dock, false);
    show_if(ui->status_bar, !fullscreen && ui->theme->status.visible);
    if (ui->nav_bar) {
        show_if(ui->nav_bar, !fullscreen);
        if (!fullscreen) lv_obj_move_foreground(ui->nav_bar);
    }
    if (ui->status_title) lv_label_set_text(ui->status_title, title);
}

void thyme_ui_set_active(thyme_ui_t *ui, const char *title)
{
    ui_set_active_impl(ui, title, false);
}

void thyme_ui_set_active_fullscreen(thyme_ui_t *ui, const char *title, bool fullscreen)
{
    ui_set_active_impl(ui, title, fullscreen);
}

void thyme_ui_show_recents(thyme_ui_t *ui, const thyme_task_t *tasks, int count)
{
    if (!ui) return;
    ui->suppress_recent_forget = true;
    close_about(ui);
    close_terminal(ui);
    ui->suppress_recent_forget = false;
    close_quick_panel(ui, false);
    if (ui->edit_open) close_edit(ui);
    settings_dismiss_local(ui);
    if (ui->picker_open) {
        ui->picker_open = false;
        picker_free_previews(ui);
        if (ui->picker_stage) lv_obj_clean(ui->picker_stage);
    }
    ui->app_active = false;
    drawer_force_hide(ui);
    ui->search_open = false;
    ui->recents_open = true;
    show_if(ui->theme_picker, false);
    show_if(ui->search, false);
    show_if(ui->drawer, false);
    show_if(ui->edit_overlay, false);
    show_if(ui->quick_panel, false);
    show_if(ui->home_layer, false);
    show_if(ui->status_bar, false);
    show_if(ui->dock, false);
    rebuild_recents(ui, tasks, count);
    ui_overlay_open(ui, ui->recents, S(10));
}

bool thyme_ui_handle_key(thyme_ui_t *ui, thyme_ui_key_t key, const char *text)
{
    if (!ui) return false;
    if (ui->power_open) {
        if (key == THYME_UI_KEY_ESCAPE) close_power_menu(ui);
        return true;
    }
    if (ui->terminal_open) {
        if (key == THYME_UI_KEY_ESCAPE) {
            close_terminal(ui);
        } else if (key == THYME_UI_KEY_BACKSPACE) {
            size_t len = strlen(ui->terminal_cmd);
            if (len > 0) ui->terminal_cmd[len - 1] = '\0';
            terminal_update_input(ui);
        } else if (key == THYME_UI_KEY_ENTER) {
            terminal_run_command(ui);
        } else if (key == THYME_UI_KEY_TEXT && text) {
            size_t len = strlen(ui->terminal_cmd);
            for (const char *p = text; *p && len + 1 < sizeof(ui->terminal_cmd); p++) {
                unsigned char c = (unsigned char)*p;
                if (c >= 0x20 && c < 0x7f && c != 0x7f) ui->terminal_cmd[len++] = (char)c;
            }
            ui->terminal_cmd[len] = '\0';
            terminal_update_input(ui);
        }
        return true;
    }
    if (ui->about_open) {
        if (key == THYME_UI_KEY_ESCAPE) close_about(ui);
        return true;
    }
    if (ui->recents_open) {
        if (key == THYME_UI_KEY_ESCAPE && ui->actions.close_recents) {
            ui->actions.close_recents(ui->actions.userdata);
        }
        return true;
    }
    if (ui->page_edit_open) {
        if (key == THYME_UI_KEY_ESCAPE) close_page_edit(ui);
        return true;
    }
    if (ui->edit_open) {
        if (key == THYME_UI_KEY_ESCAPE) {
            close_edit(ui);
        } else if (key == THYME_UI_KEY_LEFT || key == THYME_UI_KEY_RIGHT) {
            if (ui->layout.screen_count > 1) {
                int delta = (key == THYME_UI_KEY_LEFT) ? -1 : 1;
                int next = ui->edit_index + delta;
                if (ui->theme->editor.wrap) {
                    next = (next + ui->layout.screen_count) % ui->layout.screen_count;
                } else if (next < 0 || next >= ui->layout.screen_count) {
                    return true;
                }
                edit_select_screen(ui, next, true);
            }
        }
        return true;
    }
    if (ui->quick_open) {
        if (key == THYME_UI_KEY_ESCAPE) close_quick_panel(ui, true);
        return true;
    }
    if (ui->picker_open) {
        if (key == THYME_UI_KEY_ESCAPE) {
            close_picker(ui);
        } else if (key == THYME_UI_KEY_ENTER) {
            picker_apply_current(ui);
        } else if (key == THYME_UI_KEY_LEFT || key == THYME_UI_KEY_RIGHT) {
            if (ui->picker_count > 1) {
                int delta = (key == THYME_UI_KEY_LEFT) ? -1 : 1;
                ui->picker_index = (ui->picker_index + delta + ui->picker_count) % ui->picker_count;
                picker_rebuild(ui);
            }
        }
        return true;
    }
    if (ui->settings_open) {
        if (key == THYME_UI_KEY_ESCAPE) settings_go_back(ui);
        return true;
    }
    if (!ui->search_open) return false;

    if (key == THYME_UI_KEY_ESCAPE) {
        close_search(ui);
        return true;
    }
    if (key == THYME_UI_KEY_BACKSPACE) {
        size_t len = strlen(ui->search_query);
        if (len > 0) ui->search_query[len - 1] = '\0';
        rebuild_search_results(ui);
        return true;
    }
    if (key == THYME_UI_KEY_ENTER) {
        if (ui->search_hit_count > 0) {
            int app_idx = ui->search_hits[0];
            const thyme_app_t *app = &ui->apps->apps[app_idx];
            close_search(ui);
            ui_open_app(ui, app);
        }
        return true;
    }
    if (key == THYME_UI_KEY_TEXT && text) {
        size_t len = strlen(ui->search_query);
        for (const char *p = text; *p && len + 1 < sizeof(ui->search_query); p++) {
            unsigned char c = (unsigned char)*p;
            if (c >= 0x20 && c < 0x7f) ui->search_query[len++] = (char)tolower(c);
        }
        ui->search_query[len] = '\0';
        rebuild_search_results(ui);
        return true;
    }
    return false;
}

bool thyme_ui_handle_back(thyme_ui_t *ui)
{
    if (!ui) return false;
    if (ui->power_open) {
        close_power_menu(ui);
        return true;
    }
    if (ui->terminal_open) {
        close_terminal(ui);
        return true;
    }
    if (ui->about_open) {
        close_about(ui);
        return true;
    }
    if (ui->page_edit_open) {
        close_page_edit(ui);
        return true;
    }
    if (ui->edit_open) {
        close_edit(ui);
        return true;
    }
    if (ui->quick_open) {
        close_quick_panel(ui, true);
        return true;
    }
    if (ui->settings_open) {
        settings_go_back(ui);
        return true;
    }
    if (ui->picker_open) {
        close_picker(ui);
        return true;
    }
    if (ui->search_open) {
        close_search(ui);
        return true;
    }
    if (ui->drawer_open) {
        drawer_close_animated(ui);
        return true;
    }
    return false;
}

void thyme_ui_destroy(thyme_ui_t *ui)
{
    if (!ui) return;
    if (ui->clock_timer) lv_timer_delete(ui->clock_timer);
    if (ui->battery_timer) lv_timer_delete(ui->battery_timer);
    if (ui->volume_hud_timer) lv_timer_delete(ui->volume_hud_timer);
    if (ui->custom_widget_timer) lv_timer_delete(ui->custom_widget_timer);
    picker_free_previews(ui);
    thyme_carousel_gl_destroy(ui->edit_gl);
    for (int i = 0; i < THYME_TASK_MAX; i++) free(ui->card_thumbs_data[i]);
    if (ui->screen) lv_obj_clean(ui->screen);
    for (int i = 0; i < ui->loaded_count; i++) free(ui->loaded[i].data);
    for (int i = 0; i < ui->custom_icon_count; i++) free(ui->custom_icons[i].data);
    for (int i = 0; i < ui->widget_image_count; i++) free(ui->widget_images[i].data);
    free(ui->wallpaper_data);
    free(ui->drawer_bg_pixels);
    free(ui->edit_wall_data);
    free(ui->edit_bg_pixels);
    free(ui);
}
