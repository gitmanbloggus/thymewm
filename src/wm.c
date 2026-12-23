/*
 * X11 window manager backend + LVGL display/input glue.
 *
 * Model (scaffold, single "desktop"):
 *   - A fullscreen override-redirect desktop window sits at the bottom of the
 *     stack. LVGL renders the whole 320x480 UI into it. When the launcher is
 *     visible this is the only shell window mapped.
 *   - While an app is active, a second override-redirect overlay window is
 *     mapped above clients and shaped (XShape) to just the status bar and dock
 *     rectangles. Both windows display the same LVGL frame, so the bars line
 *     up pixel-for-pixel with the launcher.
 *   - Client windows are never reparented. One client is mapped at a time and
 *     fitted between the bars; other managed clients are kept around hidden
 *     (iconified) for fast switching.
 *
 * This avoids a compositor and works on plain Xorg/Xfbdev with SHAPE.
 */
#include "wm.h"

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XF86keysym.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "log.h"
#include "lvgl.h"

#define THYME_MAX_WINDOWS 24
#define THYME_TITLE_MAX 128
#define THYME_INPUT_QUEUE 64
#define THYME_THUMB_W 76
#define THYME_THUMB_H_MAX 128
#define THYME_PENDING_MAX 8
#define THYME_HOME_HOLD_MS 450U

typedef struct {
    Window win;
    bool used;
    bool hidden;
    bool fullscreen;
    unsigned int ignore_unmap;
    char title[THYME_TITLE_MAX];
    const thyme_app_t *app; /* matched launch catalogue entry, may be NULL */
    uint8_t *thumb;       /* RGB565 recent-app screenshot, owned by the client */
    int thumb_w;
    int thumb_h;
} thyme_client_t;

typedef struct {
    pid_t pid;
    const thyme_app_t *app;
    uint64_t deadline_ms; /* drop unmatched launches after a few seconds */
} thyme_pending_launch_t;

typedef struct {
    Atom wm_protocols;
    Atom wm_delete_window;
    Atom wm_take_focus;
    Atom wm_change_state;
    Atom wm_state;

    Atom net_supported;
    Atom net_supporting_wm_check;
    Atom net_wm_name;
    Atom net_wm_pid;
    Atom net_active_window;
    Atom net_client_list;
    Atom net_client_list_stacking;
    Atom net_workarea;
    Atom net_desktop_geometry;
    Atom net_number_of_desktops;
    Atom net_current_desktop;
    Atom net_showing_desktop;
    Atom net_close_window;
    Atom net_wm_state;
    Atom net_wm_state_fullscreen;
    Atom net_wm_state_hidden;
    Atom net_wm_state_focused;
    Atom net_wm_window_type;
    Atom net_wm_window_type_normal;
    Atom net_wm_window_type_dock;
    Atom net_wm_window_type_desktop;
    Atom net_wm_window_type_splash;
    Atom net_wm_window_type_dialog;
    Atom net_wm_window_type_utility;
    Atom net_wm_window_type_menu;
    Atom net_wm_window_type_dropdown_menu;
    Atom net_wm_window_type_popup_menu;
    Atom net_wm_window_type_tooltip;
    Atom net_wm_window_type_notification;
    Atom net_wm_window_type_combo;
    Atom net_wm_window_type_dnd;
    Atom utf8_string;
    Atom wm_s0;
} thyme_atoms_t;

enum {
    THYME_INPUT_MOVE = 0,
    THYME_INPUT_PRESS,
    THYME_INPUT_RELEASE
};

typedef struct {
    uint8_t type;
    int16_t x;
    int16_t y;
} thyme_input_ev_t;

struct thyme_wm {
    Display *dpy;
    int screen;
    Window root;
    Visual *visual;
    int depth;
    int bpp;
    int width;
    int height;
    XErrorHandler prev_error_handler;

    const thyme_theme_t *theme;
    thyme_ui_t *ui;

    /* X11 shell surfaces */
    Window desktop;
    Window overlay;
    Window check;
    GC gc;
    bool have_shape;
    bool overlay_mapped;
    bool hud_visible;
    int hud_x, hud_y, hud_w, hud_h;
    bool wm_acquired;
    bool shutting_down;
    bool running;
    bool detectable_repeat;

    /* Pending in-process theme switch requested by the carousel */
    bool theme_switch_pending;
    char pending_theme_dir[THYME_THEME_PATH_MAX];
    thyme_theme_switch_fn theme_switch_cb;
    void *theme_switch_ud;

    /* Task manager / recent apps state */
    bool recents_open;
    Window recents_return; /* client to restore when recents closes via Back */
    thyme_pending_launch_t pending[THYME_PENDING_MAX];
    int pending_count;

    /* Physical button mapping + Settings toggles */
    thyme_keymap_t keymap;
    KeyCode grabbed_codes[32];
    int grabbed_count;
    int key_capture_action; /* action waiting for a keycode, -1 = idle */
    bool virtual_nav;

    /* Long-press detection for the physical Home button */
    bool home_key_down;
    bool home_key_triggered;
    uint64_t home_key_deadline_ms;
    KeyCode home_keycode;

    /* LVGL */
    bool lv_ready;
    lv_display_t *lv_disp;
    lv_indev_t *indev;
    uint8_t *draw_buf;
    size_t draw_buf_bytes;

    /* Fullscreen software framebuffer pushed with XPutImage. */
    XImage *ximage;
    uint32_t lut_r[256];
    uint32_t lut_g[256];
    uint32_t lut_b[256];
    bool swap_bytes;
    /* Union of LVGL invalidation areas for the current refresh. */
    int16_t flush_x1;
    int16_t flush_y1;
    int16_t flush_x2;
    int16_t flush_y2;

    thyme_atoms_t atoms;

    /* Managed top-level clients (fixed-size for predictable footprint). */
    thyme_client_t clients[THYME_MAX_WINDOWS];
    int active; /* -1 = launcher/home */

    /* Most-recently-used stack for Alt+Tab / Menu key. */
    Window mru[THYME_MAX_WINDOWS];
    int mru_count;

    /* Pointer/button events queued for LVGL. */
    thyme_input_ev_t iq[THYME_INPUT_QUEUE];
    int iq_head;
    int iq_tail;
    bool ptr_pressed;
    int16_t ptr_x;
    int16_t ptr_y;
};

static volatile sig_atomic_t g_stop_requested;
static bool g_acquire_bad_access;

/* ------------------------------------------------------------------------- */
/* Signal handling / X error handling                                        */
/* ------------------------------------------------------------------------- */

static void on_signal(int sig)
{
    (void)sig;
    g_stop_requested = 1;
}

static int on_x_error(Display *dpy, XErrorEvent *ev)
{
    if (ev->error_code == BadAccess) {
        g_acquire_bad_access = true;
        return 0;
    }
    /* Windows can disappear between selecting events and reading a property.
     * Those races are normal for a WM; keep the log for real errors. */
    if (ev->error_code == BadWindow || ev->error_code == BadMatch ||
        ev->error_code == BadDrawable) {
        return 0;
    }
    char text[128];
    XGetErrorText(dpy, ev->error_code, text, sizeof(text));
    THYME_LOG_WARN("X error: %s (request %d, resource 0x%lx)", text, ev->request_code, ev->resourceid);
    return 0;
}

static uint64_t monotonic_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static uint8_t mask_to_8(uint32_t value, uint32_t mask)
{
    if (mask == 0) return 0;
    unsigned shift = (unsigned)__builtin_ctz(mask);
    unsigned bits = (unsigned)__builtin_popcount(mask);
    uint32_t v = (value & mask) >> shift;
    if (bits >= 8) return (uint8_t)((v >> (bits - 8)) & 0xffU);
    uint32_t max = (1U << bits) - 1U;
    return (uint8_t)((v * 255U + max / 2U) / max);
}

/* Snapshot the foreground window into a small RGB565 thumbnail for the ICS
 * recent-apps card. Called just before the window is hidden. */
static void capture_thumbnail(thyme_wm_t *wm, int idx)
{
    thyme_client_t *c = &wm->clients[idx];
    XWindowAttributes wa;
    if (!XGetWindowAttributes(wm->dpy, c->win, &wa) || wa.map_state != IsViewable) return;
    if (wa.width <= 0 || wa.height <= 0) return;

    XImage *img = XGetImage(wm->dpy, c->win, 0, 0, (unsigned)wa.width, (unsigned)wa.height,
                            AllPlanes, ZPixmap);
    if (!img) return;

    int tw = THYME_THUMB_W;
    int th = (int)(((long)wa.height * tw + wa.width / 2) / wa.width);
    if (th < 1) th = 1;
    if (th > THYME_THUMB_H_MAX) {
        th = THYME_THUMB_H_MAX;
        tw = (int)(((long)wa.width * th + wa.height / 2) / wa.height);
        if (tw < 1) tw = 1;
    }
    uint8_t *buf = malloc((size_t)tw * (size_t)th * 2U);
    if (!buf) {
        XDestroyImage(img);
        return;
    }

    uint32_t rmask = (uint32_t)wm->visual->red_mask;
    uint32_t gmask = (uint32_t)wm->visual->green_mask;
    uint32_t bmask = (uint32_t)wm->visual->blue_mask;
    for (int y = 0; y < th; y++) {
        int sy = (int)((long)y * img->height / th);
        for (int x = 0; x < tw; x++) {
            int sx = (int)((long)x * img->width / tw);
            unsigned long p = XGetPixel(img, sx, sy);
            uint8_t r = mask_to_8((uint32_t)p, rmask);
            uint8_t g = mask_to_8((uint32_t)p, gmask);
            uint8_t b = mask_to_8((uint32_t)p, bmask);
            uint16_t v = (uint16_t)(((uint16_t)(r >> 3) << 11) | ((uint16_t)(g >> 2) << 5) | (uint16_t)(b >> 3));
            size_t o = ((size_t)y * (size_t)tw + (size_t)x) * 2U;
            buf[o] = (uint8_t)(v & 0xffU);
            buf[o + 1] = (uint8_t)(v >> 8);
        }
    }
    XDestroyImage(img);

    free(c->thumb);
    c->thumb = buf;
    c->thumb_w = tw;
    c->thumb_h = th;
}

static long read_window_pid(thyme_wm_t *wm, Window w)
{
    Atom actual = None;
    int format = 0;
    unsigned long n = 0, after = 0;
    unsigned char *data = NULL;
    long pid = -1;
    if (XGetWindowProperty(wm->dpy, w, wm->atoms.net_wm_pid, 0, 1, False, XA_CARDINAL,
                           &actual, &format, &n, &after, &data) == Success && data) {
        if (format == 32 && n >= 1) {
            long value = 0;
            memcpy(&value, data, sizeof(value));
            if (value > 0) pid = value;
        }
        XFree(data);
    }
    return pid;
}

/* ------------------------------------------------------------------------- */
/* Geometry helpers                                                          */
/* ------------------------------------------------------------------------- */

static int status_height(const thyme_wm_t *wm)
{
    return wm->theme->status.visible ? wm->theme->status.height : 0;
}

static int nav_height(const thyme_wm_t *wm)
{
    if (!wm->virtual_nav || !wm->theme->nav_bar.visible) return 0;
    return wm->theme->nav_bar.height;
}

/* Bottom space reserved for dock + virtual nav bar; clients and the launcher
 * end above it. */
static int dock_reserve(const thyme_wm_t *wm)
{
    const thyme_dock_theme_t *dk = &wm->theme->dock;
    int reserve = nav_height(wm);
    if (dk->visible) reserve += dk->height + (dk->floating ? 2 * dk->margin : 0);
    return reserve;
}

static void dock_rect(const thyme_wm_t *wm, int *x, int *y, int *w, int *h)
{
    const thyme_dock_theme_t *dk = &wm->theme->dock;
    int m = dk->floating ? dk->margin : 0;
    *x = m;
    *w = wm->width - 2 * m;
    *h = dk->height;
    *y = wm->height - nav_height(wm) - m - dk->height;
}

static void app_area(const thyme_wm_t *wm, int *x, int *y, int *w, int *h)
{
    int top = status_height(wm);
    int margin = wm->theme->window_margin;
    *x = margin;
    *y = top + margin;
    *w = wm->width - 2 * margin;
    *h = wm->height - top - dock_reserve(wm) - 2 * margin;
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

static void client_rect(const thyme_wm_t *wm, const thyme_client_t *c, int *x, int *y, int *w, int *h)
{
    if (c->fullscreen) {
        *x = 0;
        *y = 0;
        *w = wm->width;
        *h = wm->height;
    } else {
        app_area(wm, x, y, w, h);
    }
}

/* ------------------------------------------------------------------------- */
/* Small X11 helpers                                                         */
/* ------------------------------------------------------------------------- */

static void intern_atoms(thyme_wm_t *wm)
{
    thyme_atoms_t *a = &wm->atoms;
    Display *d = wm->dpy;
#define A(field, name) a->field = XInternAtom(d, name, False)
    A(wm_protocols, "WM_PROTOCOLS");
    A(wm_delete_window, "WM_DELETE_WINDOW");
    A(wm_take_focus, "WM_TAKE_FOCUS");
    A(wm_change_state, "WM_CHANGE_STATE");
    A(wm_state, "WM_STATE");
    A(net_supported, "_NET_SUPPORTED");
    A(net_supporting_wm_check, "_NET_SUPPORTING_WM_CHECK");
    A(net_wm_name, "_NET_WM_NAME");
    A(net_wm_pid, "_NET_WM_PID");
    A(net_active_window, "_NET_ACTIVE_WINDOW");
    A(net_client_list, "_NET_CLIENT_LIST");
    A(net_client_list_stacking, "_NET_CLIENT_LIST_STACKING");
    A(net_workarea, "_NET_WORKAREA");
    A(net_desktop_geometry, "_NET_DESKTOP_GEOMETRY");
    A(net_number_of_desktops, "_NET_NUMBER_OF_DESKTOPS");
    A(net_current_desktop, "_NET_CURRENT_DESKTOP");
    A(net_showing_desktop, "_NET_SHOWING_DESKTOP");
    A(net_close_window, "_NET_CLOSE_WINDOW");
    A(net_wm_state, "_NET_WM_STATE");
    A(net_wm_state_fullscreen, "_NET_WM_STATE_FULLSCREEN");
    A(net_wm_state_hidden, "_NET_WM_STATE_HIDDEN");
    A(net_wm_state_focused, "_NET_WM_STATE_FOCUSED");
    A(net_wm_window_type, "_NET_WM_WINDOW_TYPE");
    A(net_wm_window_type_normal, "_NET_WM_WINDOW_TYPE_NORMAL");
    A(net_wm_window_type_dock, "_NET_WM_WINDOW_TYPE_DOCK");
    A(net_wm_window_type_desktop, "_NET_WM_WINDOW_TYPE_DESKTOP");
    A(net_wm_window_type_splash, "_NET_WM_WINDOW_TYPE_SPLASH");
    A(net_wm_window_type_dialog, "_NET_WM_WINDOW_TYPE_DIALOG");
    A(net_wm_window_type_utility, "_NET_WM_WINDOW_TYPE_UTILITY");
    A(net_wm_window_type_menu, "_NET_WM_WINDOW_TYPE_MENU");
    A(net_wm_window_type_dropdown_menu, "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU");
    A(net_wm_window_type_popup_menu, "_NET_WM_WINDOW_TYPE_POPUP_MENU");
    A(net_wm_window_type_tooltip, "_NET_WM_WINDOW_TYPE_TOOLTIP");
    A(net_wm_window_type_notification, "_NET_WM_WINDOW_TYPE_NOTIFICATION");
    A(net_wm_window_type_combo, "_NET_WM_WINDOW_TYPE_COMBO");
    A(net_wm_window_type_dnd, "_NET_WM_WINDOW_TYPE_DND");
    A(utf8_string, "UTF8_STRING");
    A(wm_s0, "WM_S0");
#undef A
}

static void set_cardinal(Display *dpy, Window w, Atom prop, Atom type, long value)
{
    long data = value;
    XChangeProperty(dpy, w, prop, type, 32, PropModeReplace, (unsigned char *)&data, 1);
}

static void set_cardinals4(Display *dpy, Window w, Atom prop, long a, long b, long c, long d)
{
    long data[4] = {a, b, c, d};
    XChangeProperty(dpy, w, prop, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)data, 4);
}

static int atom_list_contains(thyme_wm_t *wm, Window w, Atom prop, const Atom *wanted, int nwanted)
{
    Atom actual = None;
    int format = 0;
    unsigned long n = 0;
    unsigned long after = 0;
    unsigned char *data = NULL;
    int found = 0;
    if (XGetWindowProperty(wm->dpy, w, prop, 0, 64, False, XA_ATOM, &actual, &format, &n,
                           &after, &data) != Success || !data) {
        return 0;
    }
    if (format == 32) {
        const Atom *items = (const Atom *)data;
        for (unsigned long i = 0; i < n && !found; i++) {
            for (int j = 0; j < nwanted; j++) {
                if (items[i] == wanted[j]) {
                    found = 1;
                    break;
                }
            }
        }
    }
    XFree(data);
    return found;
}

static bool window_should_ignore(thyme_wm_t *wm, Window w)
{
    Atom ignored[] = {
        wm->atoms.net_wm_window_type_dock,
        wm->atoms.net_wm_window_type_desktop,
        wm->atoms.net_wm_window_type_splash,
        wm->atoms.net_wm_window_type_menu,
        wm->atoms.net_wm_window_type_dropdown_menu,
        wm->atoms.net_wm_window_type_popup_menu,
        wm->atoms.net_wm_window_type_tooltip,
        wm->atoms.net_wm_window_type_notification,
        wm->atoms.net_wm_window_type_combo,
        wm->atoms.net_wm_window_type_dnd,
    };
    return atom_list_contains(wm, w, wm->atoms.net_wm_window_type, ignored,
                              (int)(sizeof(ignored) / sizeof(ignored[0]))) != 0;
}

static bool window_initial_fullscreen(thyme_wm_t *wm, Window w)
{
    Atom wanted[] = {wm->atoms.net_wm_state_fullscreen};
    return atom_list_contains(wm, w, wm->atoms.net_wm_state, wanted, 1) != 0;
}

static bool window_supports_protocol(thyme_wm_t *wm, Window w, Atom protocol)
{
    Atom *protocols = NULL;
    int count = 0;
    bool found = false;
    if (XGetWMProtocols(wm->dpy, w, &protocols, &count) != 0 && protocols) {
        for (int i = 0; i < count; i++) {
            if (protocols[i] == protocol) {
                found = true;
                break;
            }
        }
    }
    if (protocols) XFree(protocols);
    return found;
}

static void read_window_title(thyme_wm_t *wm, Window w, char *dst, size_t cap)
{
    Atom props[2] = {wm->atoms.net_wm_name, XA_WM_NAME};
    if (cap == 0) return;
    dst[0] = '\0';
    for (int p = 0; p < 2 && dst[0] == '\0'; p++) {
        Atom actual = None;
        int format = 0;
        unsigned long n = 0;
        unsigned long after = 0;
        unsigned char *data = NULL;
        if (XGetWindowProperty(wm->dpy, w, props[p], 0, (long)THYME_TITLE_MAX - 1, False,
                               AnyPropertyType, &actual, &format, &n, &after, &data) != Success ||
            !data) {
            continue;
        }
        if (format == 8 && n > 0) {
            size_t out = 0;
            for (unsigned long i = 0; i < n && out + 1 < cap; i++) {
                unsigned char c = data[i];
                if (c == '\n' || c == '\r' || c == '\t') c = ' ';
                if (c >= 0x20 && c != 0x7f) dst[out++] = (char)c;
            }
            dst[out] = '\0';
            /* Trim trailing spaces. */
            while (out > 0 && dst[out - 1] == ' ') dst[--out] = '\0';
        }
        XFree(data);
    }
    if (dst[0] == '\0') snprintf(dst, cap, "Application");
}

/* ------------------------------------------------------------------------- */
/* Client list / MRU helpers                                                 */
/* ------------------------------------------------------------------------- */

static int find_client(thyme_wm_t *wm, Window w)
{
    for (int i = 0; i < THYME_MAX_WINDOWS; i++) {
        if (wm->clients[i].used && wm->clients[i].win == w) return i;
    }
    return -1;
}

static void mru_remove(thyme_wm_t *wm, Window w)
{
    int out = 0;
    for (int i = 0; i < wm->mru_count; i++) {
        if (wm->mru[i] != w) wm->mru[out++] = wm->mru[i];
    }
    wm->mru_count = out;
}

static void mru_push(thyme_wm_t *wm, Window w)
{
    mru_remove(wm, w);
    int n = wm->mru_count;
    if (n >= THYME_MAX_WINDOWS) n = THYME_MAX_WINDOWS - 1;
    for (int i = n; i > 0; i--) wm->mru[i] = wm->mru[i - 1];
    wm->mru[0] = w;
    wm->mru_count = n + 1;
}

/* Next existing client in MRU order, optionally skipping one index. */
static int mru_next_existing(thyme_wm_t *wm, int skip_idx)
{
    for (int i = 0; i < wm->mru_count; i++) {
        int idx = find_client(wm, wm->mru[i]);
        if (idx >= 0 && idx != skip_idx) return idx;
    }
    return -1;
}

static const thyme_app_t *take_pending_launch(thyme_wm_t *wm, Window w)
{
    uint64_t now = monotonic_ms();
    int kept = 0;
    for (int i = 0; i < wm->pending_count; i++) {
        if (wm->pending[i].deadline_ms >= now) wm->pending[kept++] = wm->pending[i];
    }
    wm->pending_count = kept;

    long pid = read_window_pid(wm, w);
    int match = -1;
    if (pid > 0) {
        for (int i = 0; i < wm->pending_count; i++) {
            if ((long)wm->pending[i].pid == pid) {
                match = i;
                break;
            }
        }
        /* A PID-bearing window that is not one of ours is an external app. */
        if (match < 0) return NULL;
    } else if (wm->pending_count > 0) {
        /* Plain Xt/Motif clients often omit _NET_WM_PID; the oldest launch wins. */
        match = 0;
    }
    if (match < 0) return NULL;
    const thyme_app_t *app = wm->pending[match].app;
    wm->pending[match] = wm->pending[wm->pending_count - 1];
    wm->pending_count--;
    return app;
}

static int fill_task_snapshot(thyme_wm_t *wm, thyme_task_t *tasks, int max)
{
    int n = 0;
    for (int i = 0; i < wm->mru_count && n < max; i++) {
        int idx = find_client(wm, wm->mru[i]);
        if (idx < 0) continue;
        thyme_client_t *c = &wm->clients[idx];
        tasks[n].id = c->win;
        tasks[n].title = c->title;
        tasks[n].app = c->app;
        tasks[n].thumb = c->thumb;
        tasks[n].thumb_w = c->thumb_w;
        tasks[n].thumb_h = c->thumb_h;
        n++;
    }
    return n;
}

static void refresh_recents_ui(thyme_wm_t *wm)
{
    if (!wm->ui || !wm->recents_open || wm->shutting_down) return;
    thyme_task_t tasks[THYME_TASK_MAX];
    int n = fill_task_snapshot(wm, tasks, THYME_TASK_MAX);
    thyme_ui_show_recents(wm->ui, tasks, n);
}

static void set_wm_state(thyme_wm_t *wm, thyme_client_t *c, bool iconic)
{
    long data[2] = {iconic ? IconicState : NormalState, None};
    XChangeProperty(wm->dpy, c->win, wm->atoms.wm_state, wm->atoms.wm_state, 32,
                    PropModeReplace, (unsigned char *)data, 2);
}

static void set_net_wm_state(thyme_wm_t *wm, int idx)
{
    thyme_client_t *c = &wm->clients[idx];
    Atom states[3] = {None, None, None};
    int n = 0;
    if (c->fullscreen) states[n++] = wm->atoms.net_wm_state_fullscreen;
    if (c->hidden) states[n++] = wm->atoms.net_wm_state_hidden;
    if (wm->active == idx && !c->hidden) states[n++] = wm->atoms.net_wm_state_focused;
    XChangeProperty(wm->dpy, c->win, wm->atoms.net_wm_state, XA_ATOM, 32,
                    PropModeReplace, (unsigned char *)states, n);
}

static void apply_client_geometry(thyme_wm_t *wm, int idx)
{
    int x, y, w, h;
    client_rect(wm, &wm->clients[idx], &x, &y, &w, &h);
    XMoveResizeWindow(wm->dpy, wm->clients[idx].win, x, y, (unsigned)w, (unsigned)h);
}

static void update_ewmh(thyme_wm_t *wm)
{
    if (!wm->wm_acquired) return;
    Display *d = wm->dpy;

    Window list[THYME_MAX_WINDOWS];
    int n = 0;
    for (int i = 0; i < THYME_MAX_WINDOWS; i++) {
        if (wm->clients[i].used) list[n++] = wm->clients[i].win;
    }
    XChangeProperty(d, wm->root, wm->atoms.net_client_list, XA_WINDOW, 32, PropModeReplace,
                    (unsigned char *)list, n);
    XChangeProperty(d, wm->root, wm->atoms.net_client_list_stacking, XA_WINDOW, 32,
                    PropModeReplace, (unsigned char *)list, n);

    Window active = (wm->active >= 0 && wm->clients[wm->active].used)
                        ? wm->clients[wm->active].win : None;
    XChangeProperty(d, wm->root, wm->atoms.net_active_window, XA_WINDOW, 32, PropModeReplace,
                    (unsigned char *)&active, 1);
    set_cardinal(d, wm->root, wm->atoms.net_showing_desktop, XA_CARDINAL, wm->active < 0 ? 1 : 0);

    int ax, ay, aw, ah;
    app_area(wm, &ax, &ay, &aw, &ah);
    set_cardinals4(d, wm->root, wm->atoms.net_workarea, ax, ay, aw, ah);
}

/* ------------------------------------------------------------------------- */
/* Overlay shaping, focus, visibility                                        */
/* ------------------------------------------------------------------------- */

static void update_overlay(thyme_wm_t *wm)
{
    bool need = wm->active >= 0 && wm->clients[wm->active].used &&
                !wm->clients[wm->active].hidden && !wm->clients[wm->active].fullscreen &&
                wm->have_shape;

    XRectangle rects[4];
    int n = 0;
    if (need && wm->theme->status.visible) {
        rects[n].x = 0;
        rects[n].y = 0;
        rects[n].width = (unsigned short)wm->width;
        rects[n].height = (unsigned short)wm->theme->status.height;
        n++;
    }
    if (need && wm->theme->dock.visible) {
        int dx, dy, dw, dh;
        dock_rect(wm, &dx, &dy, &dw, &dh);
        rects[n].x = (short)dx;
        rects[n].y = (short)dy;
        rects[n].width = (unsigned short)dw;
        rects[n].height = (unsigned short)dh;
        n++;
    }
    if (need && nav_height(wm) > 0) {
        rects[n].x = 0;
        rects[n].y = (short)(wm->height - nav_height(wm));
        rects[n].width = (unsigned short)wm->width;
        rects[n].height = (unsigned short)nav_height(wm);
        n++;
    }
    if (wm->hud_visible && wm->hud_w > 0 && wm->hud_h > 0 && n < 4) {
        rects[n].x = (short)wm->hud_x;
        rects[n].y = (short)wm->hud_y;
        rects[n].width = (unsigned short)wm->hud_w;
        rects[n].height = (unsigned short)wm->hud_h;
        n++;
    }

    if (n == 0) {
        if (wm->overlay_mapped) {
            XUnmapWindow(wm->dpy, wm->overlay);
            wm->overlay_mapped = false;
        }
        return;
    }

    XShapeCombineRectangles(wm->dpy, wm->overlay, ShapeBounding, 0, 0, rects, n, ShapeSet, Unsorted);
    if (!wm->overlay_mapped) {
        XMapRaised(wm->dpy, wm->overlay);
        wm->overlay_mapped = true;
    } else {
        XRaiseWindow(wm->dpy, wm->overlay);
    }
}

static void focus_client(thyme_wm_t *wm, int idx)
{
    thyme_client_t *c = &wm->clients[idx];
    XWMHints *hints = XGetWMHints(wm->dpy, c->win);
    bool accepts_input = true;
    if (hints) {
        if (hints->flags & InputHint) accepts_input = hints->input != 0;
        XFree(hints);
    }
    bool takes_focus = window_supports_protocol(wm, c->win, wm->atoms.wm_take_focus);
    if (!accepts_input && takes_focus) {
        XEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = c->win;
        ev.xclient.message_type = wm->atoms.wm_protocols;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = (long)wm->atoms.wm_take_focus;
        ev.xclient.data.l[1] = CurrentTime;
        XSendEvent(wm->dpy, c->win, False, NoEventMask, &ev);
    } else {
        XSetInputFocus(wm->dpy, c->win, RevertToPointerRoot, CurrentTime);
    }
}

static void hide_client(thyme_wm_t *wm, int idx)
{
    if (idx < 0 || idx >= THYME_MAX_WINDOWS) return;
    thyme_client_t *c = &wm->clients[idx];
    if (!c->used || c->hidden) return;

    XWindowAttributes wa;
    if (XGetWindowAttributes(wm->dpy, c->win, &wa) && wa.map_state != IsUnmapped) {
        if (idx == wm->active) capture_thumbnail(wm, idx);
        c->ignore_unmap++;
        XUnmapWindow(wm->dpy, c->win);
    }
    c->hidden = true;
    set_wm_state(wm, c, true);
    set_net_wm_state(wm, idx);
}

static void show_home_internal(thyme_wm_t *wm, bool notify_ui)
{
    wm->key_capture_action = -1;
    if (wm->active >= 0 && wm->clients[wm->active].used) {
        hide_client(wm, wm->active);
    }
    wm->active = -1;
    wm->recents_open = false;
    wm->recents_return = None;

    XMapWindow(wm->dpy, wm->desktop);
    XLowerWindow(wm->dpy, wm->desktop);
    update_overlay(wm);
    XSetInputFocus(wm->dpy, wm->desktop, RevertToPointerRoot, CurrentTime);
    update_ewmh(wm);
    if (notify_ui && wm->ui) thyme_ui_set_active(wm->ui, NULL);
}

static void activate_client(thyme_wm_t *wm, int idx, bool notify_ui)
{
    if (idx < 0 || idx >= THYME_MAX_WINDOWS || !wm->clients[idx].used) return;
    wm->key_capture_action = -1;

    if (wm->active == idx) {
        /* Already foreground: make sure the overlay is mapped and raised. */
        wm->recents_open = false;
        wm->recents_return = None;
        update_overlay(wm);
        if (wm->ui && notify_ui) thyme_ui_set_active(wm->ui, wm->clients[idx].title);
        return;
    }

    int prev = wm->active;
    if (prev >= 0 && prev != idx && wm->clients[prev].used) {
        hide_client(wm, prev);
    }

    thyme_client_t *c = &wm->clients[idx];
    c->hidden = false;
    apply_client_geometry(wm, idx);
    set_wm_state(wm, c, false);
    XMapWindow(wm->dpy, c->win);

    wm->active = idx;
    wm->recents_open = false;
    wm->recents_return = None;
    mru_push(wm, c->win);
    set_net_wm_state(wm, idx);
    update_overlay(wm);
    focus_client(wm, idx);
    update_ewmh(wm);
    if (notify_ui && wm->ui) thyme_ui_set_active(wm->ui, c->title);
}

static void show_recents(thyme_wm_t *wm)
{
    if (!wm->wm_acquired || wm->shutting_down) return;
    wm->key_capture_action = -1;
    if (!wm->recents_open) {
        Window returning = None;
        if (wm->active >= 0 && wm->clients[wm->active].used) {
            returning = wm->clients[wm->active].win;
            hide_client(wm, wm->active);
        }
        wm->active = -1;
        wm->recents_open = true;
        wm->recents_return = returning;

        XMapWindow(wm->dpy, wm->desktop);
        XLowerWindow(wm->dpy, wm->desktop);
        update_overlay(wm);
        XSetInputFocus(wm->dpy, wm->desktop, RevertToPointerRoot, CurrentTime);
        update_ewmh(wm);
    }
    refresh_recents_ui(wm);
}

static void close_recents(thyme_wm_t *wm)
{
    if (!wm->recents_open) return;
    Window returning = wm->recents_return;
    wm->recents_open = false;
    wm->recents_return = None;
    int idx = returning != None ? find_client(wm, returning) : -1;
    if (idx >= 0) activate_client(wm, idx, true);
    else show_home_internal(wm, true);
}

static void toggle_recents(thyme_wm_t *wm)
{
    if (!wm || !wm->wm_acquired || wm->shutting_down) return;
    if (wm->recents_open) close_recents(wm);
    else show_recents(wm);
}

static int add_client(thyme_wm_t *wm, Window w)
{
    int existing = find_client(wm, w);
    if (existing >= 0) return existing;

    for (int i = 0; i < THYME_MAX_WINDOWS; i++) {
        if (wm->clients[i].used) continue;
        thyme_client_t *c = &wm->clients[i];
        memset(c, 0, sizeof(*c));
        c->win = w;
        c->used = true;
        c->fullscreen = window_initial_fullscreen(wm, w);
        read_window_title(wm, w, c->title, sizeof(c->title));
        c->app = take_pending_launch(wm, w);
        if (c->app && c->app->fullscreen) c->fullscreen = true;
        XSelectInput(wm->dpy, w, PropertyChangeMask | FocusChangeMask);
        XSetWindowBorderWidth(wm->dpy, w, 0);
        set_wm_state(wm, c, false);
        return i;
    }
    THYME_LOG_WARN("too many managed windows (limit %d); leaving 0x%lx unmanaged", THYME_MAX_WINDOWS, w);
    return -1;
}

static void remove_client(thyme_wm_t *wm, int idx)
{
    if (idx < 0 || idx >= THYME_MAX_WINDOWS || !wm->clients[idx].used) return;
    thyme_client_t *c = &wm->clients[idx];
    Window w = c->win;
    uint8_t *thumb = c->thumb;
    c->thumb = NULL;
    bool was_active = (wm->active == idx);

    c->used = false;
    c->hidden = false;
    mru_remove(wm, w);
    if (wm->active == idx) wm->active = -1;
    if (wm->recents_return == w) wm->recents_return = None;

    if (was_active && !wm->shutting_down) {
        int next = mru_next_existing(wm, -1);
        if (next >= 0) activate_client(wm, next, true);
        else show_home_internal(wm, true);
    } else if (!wm->shutting_down) {
        if (wm->recents_open) refresh_recents_ui(wm);
        update_ewmh(wm);
    }
    free(thumb);
}

static void set_client_fullscreen(thyme_wm_t *wm, int idx, bool fullscreen)
{
    if (idx < 0 || idx >= THYME_MAX_WINDOWS || !wm->clients[idx].used) return;
    thyme_client_t *c = &wm->clients[idx];
    c->fullscreen = fullscreen;
    apply_client_geometry(wm, idx);
    set_net_wm_state(wm, idx);
    if (wm->active == idx) {
        update_overlay(wm);
        if (!c->hidden) focus_client(wm, idx);
    }
}

static void close_client(thyme_wm_t *wm, int idx)
{
    if (idx < 0 || idx >= THYME_MAX_WINDOWS || !wm->clients[idx].used) return;
    Window w = wm->clients[idx].win;
    if (window_supports_protocol(wm, w, wm->atoms.wm_delete_window)) {
        XEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = w;
        ev.xclient.message_type = wm->atoms.wm_protocols;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = (long)wm->atoms.wm_delete_window;
        ev.xclient.data.l[1] = CurrentTime;
        XSendEvent(wm->dpy, w, False, NoEventMask, &ev);
    } else {
        XKillClient(wm->dpy, w);
    }
}

/* ------------------------------------------------------------------------- */
/* Input queue for LVGL                                                      */
/* ------------------------------------------------------------------------- */

static void queue_input(thyme_wm_t *wm, uint8_t type, int x, int y)
{
    int next = (wm->iq_tail + 1) % THYME_INPUT_QUEUE;
    if (next == wm->iq_head) return; /* drop newest when full */
    wm->iq[wm->iq_tail].type = type;
    wm->iq[wm->iq_tail].x = (int16_t)x;
    wm->iq[wm->iq_tail].y = (int16_t)y;
    wm->iq_tail = next;
}

static bool queue_pop(thyme_wm_t *wm, thyme_input_ev_t *out)
{
    if (wm->iq_head == wm->iq_tail) return false;
    *out = wm->iq[wm->iq_head];
    wm->iq_head = (wm->iq_head + 1) % THYME_INPUT_QUEUE;
    return true;
}

static void pointer_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    thyme_wm_t *wm = lv_indev_get_user_data(indev);
    thyme_input_ev_t ev;
    while (queue_pop(wm, &ev)) {
        wm->ptr_x = ev.x;
        wm->ptr_y = ev.y;
        if (ev.type == THYME_INPUT_PRESS) {
            wm->ptr_pressed = true;
            break;
        }
        if (ev.type == THYME_INPUT_RELEASE) {
            wm->ptr_pressed = false;
            break;
        }
    }
    data->point.x = wm->ptr_x;
    data->point.y = wm->ptr_y;
    data->state = wm->ptr_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = (wm->iq_head != wm->iq_tail);
}

/* ------------------------------------------------------------------------- */
/* Event handlers                                                            */
/* ------------------------------------------------------------------------- */

static void on_map_request(thyme_wm_t *wm, const XMapRequestEvent *ev)
{
    Window w = ev->window;
    XWindowAttributes wa;
    if (!XGetWindowAttributes(wm->dpy, w, &wa)) return;
    if (wa.override_redirect || wa.class == InputOnly) {
        XMapWindow(wm->dpy, w);
        return;
    }
    if (window_should_ignore(wm, w)) {
        /* Docks, desktops, menus, notifications etc. are not managed. */
        XMapWindow(wm->dpy, w);
        return;
    }
    int idx = add_client(wm, w);
    if (idx < 0) {
        XMapWindow(wm->dpy, w);
        return;
    }
    activate_client(wm, idx, true);
}

static void on_configure_request(thyme_wm_t *wm, const XConfigureRequestEvent *ev)
{
    Window w = ev->window;
    int idx = find_client(wm, w);
    if (idx < 0) {
        XWindowChanges wc;
        wc.x = ev->x;
        wc.y = ev->y;
        wc.width = ev->width;
        wc.height = ev->height;
        wc.border_width = ev->border_width;
        wc.sibling = ev->above;
        wc.stack_mode = ev->detail;
        XConfigureWindow(wm->dpy, w, ev->value_mask, &wc);
        return;
    }

    thyme_client_t *c = &wm->clients[idx];
    apply_client_geometry(wm, idx);

    int x, y, cw, ch;
    client_rect(wm, c, &x, &y, &cw, &ch);
    XConfigureEvent ce;
    memset(&ce, 0, sizeof(ce));
    ce.type = ConfigureNotify;
    ce.display = wm->dpy;
    ce.event = w;
    ce.window = w;
    ce.x = x;
    ce.y = y;
    ce.width = cw;
    ce.height = ch;
    ce.border_width = 0;
    ce.above = None;
    ce.override_redirect = False;
    XSendEvent(wm->dpy, w, False, StructureNotifyMask, (XEvent *)&ce);
    if (wm->active == idx && wm->overlay_mapped) XRaiseWindow(wm->dpy, wm->overlay);
}

static void on_unmap_notify(thyme_wm_t *wm, const XUnmapEvent *ev)
{
    int idx = find_client(wm, ev->window);
    if (idx < 0) return;
    thyme_client_t *c = &wm->clients[idx];
    if (c->ignore_unmap > 0) {
        c->ignore_unmap--;
        return;
    }
    /* The client unmapped itself (withdrawn). */
    remove_client(wm, idx);
}

static void on_destroy_notify(thyme_wm_t *wm, const XDestroyWindowEvent *ev)
{
    int idx = find_client(wm, ev->window);
    if (idx >= 0) remove_client(wm, idx);
}

static void on_client_message(thyme_wm_t *wm, const XClientMessageEvent *ev)
{
    Window w = ev->window;
    int idx = find_client(wm, w);

    if (ev->message_type == wm->atoms.net_active_window) {
        if (idx >= 0) activate_client(wm, idx, true);
        return;
    }
    if (ev->message_type == wm->atoms.wm_change_state) {
        /* ICCCM iconify request. */
        if (ev->format == 32 && ev->data.l[0] == IconicState && idx >= 0 && idx == wm->active) {
            show_home_internal(wm, true);
        }
        return;
    }
    if (ev->message_type == wm->atoms.net_close_window) {
        if (idx >= 0) close_client(wm, idx);
        return;
    }
    if (ev->message_type == wm->atoms.wm_protocols) return;

    if (ev->message_type == wm->atoms.net_wm_state && idx >= 0 && ev->format == 32) {
        long action = ev->data.l[0];
        Atom a1 = (Atom)ev->data.l[1];
        Atom a2 = (Atom)ev->data.l[2];
        if (a1 == wm->atoms.net_wm_state_fullscreen || a2 == wm->atoms.net_wm_state_fullscreen) {
            bool want = wm->clients[idx].fullscreen;
            if (action == 0) want = false;      /* _NET_WM_STATE_REMOVE */
            else if (action == 1) want = true;  /* _NET_WM_STATE_ADD */
            else want = !want;                  /* _NET_WM_STATE_TOGGLE */
            set_client_fullscreen(wm, idx, want);
        }
    }
}

static void on_property_notify(thyme_wm_t *wm, const XPropertyEvent *ev)
{
    if (ev->atom != wm->atoms.net_wm_name && ev->atom != XA_WM_NAME) return;
    int idx = find_client(wm, ev->window);
    if (idx < 0) return;
    char title[THYME_TITLE_MAX];
    read_window_title(wm, ev->window, title, sizeof(title));
    if (strcmp(title, wm->clients[idx].title) == 0) return;
    snprintf(wm->clients[idx].title, sizeof(wm->clients[idx].title), "%s", title);
    if (wm->active == idx && wm->ui) thyme_ui_set_active(wm->ui, wm->clients[idx].title);
}

static void regrab_action_keys(thyme_wm_t *wm);

/* Universal capture: any KeyPress (including keys with no keysym) arrives with
 * a keycode; that raw keycode is what gets mapped. Esc cancels. */
static void finish_key_capture(thyme_wm_t *wm, KeyCode kc, bool cancel)
{
    int action = wm->key_capture_action;
    wm->key_capture_action = -1;
    if (action < 0 || action >= THYME_ACTION_COUNT) return;
    if (cancel || kc == 0) {
        if (wm->ui) thyme_ui_key_capture_result(wm->ui, action, NULL, false);
        return;
    }
    if (!thyme_keymap_assign(&wm->keymap, action, kc)) {
        if (wm->ui) thyme_ui_key_capture_result(wm->ui, action, NULL, false);
        return;
    }
    char err[160];
    if (!thyme_keymap_save(&wm->keymap, err, sizeof(err))) {
        THYME_LOG_WARN("button map: %s", err);
    }
    regrab_action_keys(wm);
    char label[48];
    thyme_keymap_format_key(kc, label, sizeof(label));
    THYME_LOG_INFO("button %s assigned to %s", label, thyme_action_name(action));
    if (wm->ui) thyme_ui_key_capture_result(wm->ui, action, label, true);
}

/* System actions come from the same mappable keymap as Home/Back/Menu, so
 * Settings can remap physical Volume/Power buttons too. They work regardless
 * of the focused app; volume shows an on-screen HUD and Power opens the menu. */
static bool handle_system_action(thyme_wm_t *wm, int action)
{
    if (!wm || !wm->ui) return false;
    switch (action) {
    case THYME_ACTION_VOLUME_UP:
        thyme_ui_volume_step(wm->ui, 5);
        return true;
    case THYME_ACTION_VOLUME_DOWN:
        thyme_ui_volume_step(wm->ui, -5);
        return true;
    case THYME_ACTION_MUTE:
        thyme_ui_toggle_mute(wm->ui);
        return true;
    case THYME_ACTION_POWER:
        if (wm->active >= 0 || wm->recents_open) show_home_internal(wm, true);
        thyme_ui_power_key(wm->ui);
        return true;
    default:
        return false;
    }
}

static void on_key_press(thyme_wm_t *wm, const XKeyEvent *ev)
{
    if (ev->window != wm->root) return;
    KeySym ks = XLookupKeysym((XKeyEvent *)ev, 0);
    if (wm->key_capture_action >= 0) {
        /* Grabbed/mapped buttons land here; Esc cancels instead of binding. */
        finish_key_capture(wm, ev->keycode, ks == XK_Escape);
        return;
    }
    if ((ks == XK_Tab || ks == XK_ISO_Left_Tab) && (ev->state & Mod1Mask)) {
        int next = mru_next_existing(wm, wm->active);
        if (next >= 0) activate_client(wm, next, true);
        return;
    }
    int action = thyme_keymap_action_for(&wm->keymap, ev->keycode);
    if (handle_system_action(wm, action)) return;
    if (action == THYME_ACTION_HOME) {
        if (wm->home_key_down) return; /* auto-repeat while held */
        wm->home_key_down = true;
        wm->home_key_triggered = false;
        wm->home_keycode = ev->keycode;
        wm->home_key_deadline_ms = monotonic_ms() + THYME_HOME_HOLD_MS;
        /* Short press goes home immediately; wm_tick() opens recent apps if
         * the key is still held at the deadline. */
        show_home_internal(wm, true);
    } else if (action == THYME_ACTION_BACK) {
        thyme_wm_back(wm);
    } else if (action == THYME_ACTION_MENU) {
        /* Mapped Menu button opens the running/recent tasks (toggles if open). */
        toggle_recents(wm);
    }
}

static void on_key_release(thyme_wm_t *wm, const XKeyEvent *ev)
{
    if (ev->window != wm->root) return;
    if (wm->home_key_down && ev->keycode == wm->home_keycode) {
        wm->home_key_down = false;
    }
}

/* Desktop key events (focus is on the shell window while on the launcher or
 * in overlays). Unmapped physical buttons and the Search/Ins keys arrive here. */
static void on_desktop_key_press(thyme_wm_t *wm, const XKeyEvent *ev)
{
    KeySym ks = NoSymbol;
    char buf[32];
    int n = XLookupString((XKeyEvent *)ev, buf, (int)sizeof(buf) - 1, &ks, NULL);
    if (n < 0) n = 0;
    buf[n] = '\0';

    if (wm->key_capture_action >= 0) {
        finish_key_capture(wm, ev->keycode, ks == XK_Escape);
        return;
    }
    {
        int action = thyme_keymap_action_for(&wm->keymap, ev->keycode);
        if (handle_system_action(wm, action)) return;
    }

    if (wm->recents_open) {
        if (ks == XK_Escape) close_recents(wm);
        return;
    }
    if (!wm->ui) return;
    if (ks == XK_Escape) {
        thyme_ui_handle_key(wm->ui, THYME_UI_KEY_ESCAPE, NULL);
    } else if (ks == XK_BackSpace) {
        thyme_ui_handle_key(wm->ui, THYME_UI_KEY_BACKSPACE, NULL);
    } else if (ks == XK_Return || ks == XK_KP_Enter) {
        thyme_ui_handle_key(wm->ui, THYME_UI_KEY_ENTER, NULL);
    } else if (ks == XK_Left) {
        thyme_ui_handle_key(wm->ui, THYME_UI_KEY_LEFT, NULL);
    } else if (ks == XK_Right) {
        thyme_ui_handle_key(wm->ui, THYME_UI_KEY_RIGHT, NULL);
    } else if (n > 0) {
        thyme_ui_handle_key(wm->ui, THYME_UI_KEY_TEXT, buf);
    }
}

static void wm_tick(thyme_wm_t *wm)
{
    if (wm->ui && wm->wm_acquired) {
        int hx = 0, hy = 0, hw = 0, hh = 0;
        bool hud = thyme_ui_volume_hud_rect(wm->ui, &hx, &hy, &hw, &hh);
        if (hud != wm->hud_visible || (hud && (hx != wm->hud_x || hy != wm->hud_y ||
                                               hw != wm->hud_w || hh != wm->hud_h))) {
            wm->hud_visible = hud;
            wm->hud_x = hx; wm->hud_y = hy; wm->hud_w = hw; wm->hud_h = hh;
            update_overlay(wm);
        }
    }
    if (wm->theme_switch_pending) {
        wm->theme_switch_pending = false;
        char dir[THYME_THEME_PATH_MAX];
        snprintf(dir, sizeof(dir), "%s", wm->pending_theme_dir);
        if (wm->theme_switch_cb) wm->theme_switch_cb(wm->theme_switch_ud, dir);
        if (!wm->running) return;
    }
    if (wm->home_key_down && !wm->home_key_triggered &&
        monotonic_ms() >= wm->home_key_deadline_ms) {
        wm->home_key_triggered = true;
        show_recents(wm);
    }
}

static void present_area(thyme_wm_t *wm, int x, int y, int w, int h)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > wm->width) w = wm->width - x;
    if (y + h > wm->height) h = wm->height - y;
    if (w <= 0 || h <= 0) return;

    bool app_covers_screen = wm->active >= 0 && wm->clients[wm->active].used &&
                             !wm->clients[wm->active].hidden &&
                             wm->clients[wm->active].fullscreen;
    if (!app_covers_screen && wm->desktop) {
        XPutImage(wm->dpy, wm->desktop, wm->gc, wm->ximage, x, y, x, y, (unsigned)w, (unsigned)h);
    }
    if (wm->overlay_mapped) {
        XPutImage(wm->dpy, wm->overlay, wm->gc, wm->ximage, x, y, x, y, (unsigned)w, (unsigned)h);
    }
}

static void on_expose(thyme_wm_t *wm, const XExposeEvent *ev)
{
    present_area(wm, ev->x, ev->y, ev->width, ev->height);
}

static void handle_pointer_event(thyme_wm_t *wm, const XEvent *ev)
{
    Window w = ev->xany.window;
    if (w != wm->desktop && w != wm->overlay) return;

    switch (ev->type) {
    case MotionNotify:
        if (wm->ptr_pressed) queue_input(wm, THYME_INPUT_MOVE, ev->xmotion.x, ev->xmotion.y);
        break;
    case ButtonPress:
        if (ev->xbutton.button == Button1) {
            wm->ptr_pressed = true;
            queue_input(wm, THYME_INPUT_PRESS, ev->xbutton.x, ev->xbutton.y);
        }
        break;
    case ButtonRelease:
        if (ev->xbutton.button == Button1) {
            wm->ptr_pressed = false;
            queue_input(wm, THYME_INPUT_RELEASE, ev->xbutton.x, ev->xbutton.y);
        }
        break;
    default:
        break;
    }
}

static void handle_event(thyme_wm_t *wm, XEvent *ev)
{
    switch (ev->type) {
    case MapRequest:
        on_map_request(wm, &ev->xmaprequest);
        break;
    case ConfigureRequest:
        on_configure_request(wm, &ev->xconfigurerequest);
        break;
    case UnmapNotify:
        on_unmap_notify(wm, &ev->xunmap);
        break;
    case DestroyNotify:
        on_destroy_notify(wm, &ev->xdestroywindow);
        break;
    case ClientMessage:
        on_client_message(wm, &ev->xclient);
        break;
    case PropertyNotify:
        on_property_notify(wm, &ev->xproperty);
        break;
    case KeyPress:
        if (ev->xkey.window == wm->root) on_key_press(wm, &ev->xkey);
        else if (ev->xkey.window == wm->desktop) on_desktop_key_press(wm, &ev->xkey);
        break;
    case KeyRelease:
        if (ev->xkey.window == wm->root) on_key_release(wm, &ev->xkey);
        break;
    case Expose:
        on_expose(wm, &ev->xexpose);
        break;
    case ButtonPress:
    case ButtonRelease:
    case MotionNotify:
        handle_pointer_event(wm, ev);
        break;
    case MappingNotify:
        XRefreshKeyboardMapping(&ev->xmapping);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------------- */
/* Key grabs                                                                 */
/* ------------------------------------------------------------------------- */

static const unsigned int KEY_GRAB_EXTRAS[4] = {0, LockMask, Mod2Mask, LockMask | Mod2Mask};

static void grab_keycode_combo(thyme_wm_t *wm, KeyCode kc, unsigned int modifiers)
{
    if (kc == 0) return;
    for (int i = 0; i < 4; i++) {
        XGrabKey(wm->dpy, kc, modifiers | KEY_GRAB_EXTRAS[i], wm->root, False,
                 GrabModeAsync, GrabModeAsync);
    }
}

/* (Re)grab exactly the keycodes currently mapped to Home/Back/Menu so they
 * work while an app has focus. Alt+Tab grabs are installed separately. */
static void regrab_action_keys(thyme_wm_t *wm)
{
    for (int i = 0; i < wm->grabbed_count; i++) {
        for (int e = 0; e < 4; e++) {
            XUngrabKey(wm->dpy, wm->grabbed_codes[i], KEY_GRAB_EXTRAS[e], wm->root);
        }
    }
    wm->grabbed_count = 0;
    for (int a = 0; a < THYME_ACTION_COUNT; a++) {
        for (int i = 0; i < wm->keymap.actions[a].count; i++) {
            KeyCode kc = wm->keymap.actions[a].keys[i];
            if (kc == 0) continue;
            bool seen = false;
            for (int j = 0; j < wm->grabbed_count; j++) {
                if (wm->grabbed_codes[j] == kc) {
                    seen = true;
                    break;
                }
            }
            if (seen) continue;
            grab_keycode_combo(wm, kc, 0);
            if (wm->grabbed_count < (int)(sizeof(wm->grabbed_codes) / sizeof(wm->grabbed_codes[0]))) {
                wm->grabbed_codes[wm->grabbed_count++] = kc;
            }
        }
    }
    XSync(wm->dpy, False);
}

static void grab_global_keys(thyme_wm_t *wm)
{
    /* Alt+Tab stays grabbed for desk development; physical buttons come from
     * the keycode map (Settings app can rebind them at runtime). */
    KeyCode tab = XKeysymToKeycode(wm->dpy, XK_Tab);
    KeyCode iso = XKeysymToKeycode(wm->dpy, XK_ISO_Left_Tab);
    grab_keycode_combo(wm, tab, Mod1Mask);
    if (iso != tab) grab_keycode_combo(wm, iso, Mod1Mask);
    regrab_action_keys(wm);
}

/* ------------------------------------------------------------------------- */
/* LVGL display glue                                                         */
/* ------------------------------------------------------------------------- */

static uint32_t tick_ms_cb(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static void build_lut(thyme_wm_t *wm, uint32_t mask, uint32_t *lut)
{
    if (mask == 0) {
        for (int i = 0; i < 256; i++) lut[i] = 0;
        return;
    }
    unsigned shift = (unsigned)__builtin_ctz(mask);
    unsigned bits = (unsigned)__builtin_popcount(mask);
    uint32_t max = (bits >= 32) ? 0xffffffffu : ((1u << bits) - 1u);
    for (int i = 0; i < 256; i++) {
        uint32_t v = ((uint32_t)i * max + 127u) / 255u;
        lut[i] = (v << shift) & mask;
    }
}

static inline void store_pixel(thyme_wm_t *wm, uint8_t *dst, uint32_t pix)
{
    if (wm->bpp == 16) {
        uint16_t v = (uint16_t)pix;
        if (wm->swap_bytes) v = (uint16_t)((v >> 8) | (v << 8));
        memcpy(dst, &v, 2);
    } else if (wm->bpp == 32) {
        uint32_t v = pix;
        if (wm->swap_bytes) {
            v = ((v & 0x000000ffu) << 24) | ((v & 0x0000ff00u) << 8) |
                ((v & 0x00ff0000u) >> 8) | ((v & 0xff000000u) >> 24);
        }
        memcpy(dst, &v, 4);
    } else if (wm->bpp == 24) {
        if (wm->swap_bytes) {
            dst[0] = (uint8_t)(pix >> 16);
            dst[1] = (uint8_t)(pix >> 8);
            dst[2] = (uint8_t)pix;
        } else {
            dst[0] = (uint8_t)pix;
            dst[1] = (uint8_t)(pix >> 8);
            dst[2] = (uint8_t)(pix >> 16);
        }
    }
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    thyme_wm_t *wm = lv_display_get_user_data(disp);
    if (!wm || !wm->ximage) {
        lv_display_flush_ready(disp);
        return;
    }

    int32_t aw = lv_area_get_width(area);
    int32_t ah = lv_area_get_height(area);
    uint32_t src_stride = lv_draw_buf_width_to_stride((uint32_t)aw, lv_display_get_color_format(disp));
    int bytes_pp = wm->bpp / 8;
    uint8_t *fb = (uint8_t *)wm->ximage->data;

    for (int32_t row = 0; row < ah; row++) {
        int32_t dy = area->y1 + row;
        if (dy < 0 || dy >= wm->height) continue;
        const uint16_t *src = (const uint16_t *)(px_map + (size_t)row * src_stride);
        uint8_t *dst = fb + (size_t)dy * (size_t)wm->ximage->bytes_per_line;
        for (int32_t col = 0; col < aw; col++) {
            int32_t dx = area->x1 + col;
            if (dx < 0 || dx >= wm->width) continue;
            uint16_t p = src[col];
            uint32_t r5 = (p >> 11) & 0x1f;
            uint32_t g6 = (p >> 5) & 0x3f;
            uint32_t b5 = p & 0x1f;
            uint32_t r = (r5 << 3) | (r5 >> 2);
            uint32_t g = (g6 << 2) | (g6 >> 4);
            uint32_t b = (b5 << 3) | (b5 >> 2);
            uint32_t pix = wm->lut_r[r] | wm->lut_g[g] | wm->lut_b[b];
            store_pixel(wm, dst + (size_t)dx * (size_t)bytes_pp, pix);
        }
    }

    int16_t x1 = area->x1 < wm->flush_x1 ? (int16_t)area->x1 : wm->flush_x1;
    int16_t y1 = area->y1 < wm->flush_y1 ? (int16_t)area->y1 : wm->flush_y1;
    int16_t x2 = area->x2 > wm->flush_x2 ? (int16_t)area->x2 : wm->flush_x2;
    int16_t y2 = area->y2 > wm->flush_y2 ? (int16_t)area->y2 : wm->flush_y2;
    wm->flush_x1 = x1;
    wm->flush_y1 = y1;
    wm->flush_x2 = x2;
    wm->flush_y2 = y2;

    if (lv_display_flush_is_last(disp)) {
        present_area(wm, wm->flush_x1, wm->flush_y1, wm->flush_x2 - wm->flush_x1 + 1,
                     wm->flush_y2 - wm->flush_y1 + 1);
        wm->flush_x1 = (int16_t)wm->width;
        wm->flush_y1 = (int16_t)wm->height;
        wm->flush_x2 = -1;
        wm->flush_y2 = -1;
    }
    lv_display_flush_ready(disp);
}

static bool setup_lvgl(thyme_wm_t *wm)
{
    lv_init();
    wm->lv_ready = true;
    lv_tick_set_cb(tick_ms_cb);

    wm->lv_disp = lv_display_create(wm->width, wm->height);
    if (!wm->lv_disp) return false;
    lv_display_set_color_format(wm->lv_disp, LV_COLOR_FORMAT_RGB565);

    /* Partial rendering keeps the draw buffer around 30 KB on the G1. */
    size_t buf_px = (size_t)wm->width * (size_t)wm->height / 10;
    if (buf_px < (size_t)wm->width * 16) buf_px = (size_t)wm->width * 16;
    buf_px = (buf_px + 3U) & ~(size_t)3U;
    wm->draw_buf_bytes = buf_px * 2U;
    wm->draw_buf = malloc(wm->draw_buf_bytes);
    if (!wm->draw_buf) return false;
    lv_display_set_buffers(wm->lv_disp, wm->draw_buf, NULL, (uint32_t)wm->draw_buf_bytes,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(wm->lv_disp, flush_cb);
    lv_display_set_user_data(wm->lv_disp, wm);
    wm->flush_x1 = (int16_t)wm->width;
    wm->flush_y1 = (int16_t)wm->height;
    wm->flush_x2 = -1;
    wm->flush_y2 = -1;

    wm->indev = lv_indev_create();
    if (!wm->indev) return false;
    lv_indev_set_type(wm->indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(wm->indev, pointer_read_cb);
    lv_indev_set_user_data(wm->indev, wm);
    return true;
}

static bool setup_ximage(thyme_wm_t *wm)
{
    /* XCreateImage computes bytes_per_line from bitmap_pad 32. Allocate enough
     * for 4-byte aligned rows at the server's bits-per-pixel and hand ownership
     * to the XImage so XDestroyImage() frees it. */
    size_t stride = (((size_t)wm->width * (size_t)wm->bpp + 31U) / 32U) * 4U;
    uint8_t *data = calloc(1, stride * (size_t)wm->height);
    if (!data) return false;
    wm->ximage = XCreateImage(wm->dpy, wm->visual, (unsigned)wm->depth, ZPixmap, 0,
                              (char *)data, (unsigned)wm->width, (unsigned)wm->height, 32, 0);
    if (!wm->ximage) {
        free(data);
        return false;
    }
    if ((size_t)wm->ximage->bytes_per_line > stride) {
        /* Should not happen with bitmap_pad 32; keep the allocation safe. */
        THYME_LOG_ERR("unexpected XImage stride %d (allocated %zu)", wm->ximage->bytes_per_line, stride);
        XDestroyImage(wm->ximage);
        wm->ximage = NULL;
        return false;
    }

    uint16_t probe = 1;
    bool host_lsb = (*(uint8_t *)&probe) == 1;
    wm->swap_bytes = ((wm->ximage->byte_order == LSBFirst) != host_lsb);

    build_lut(wm, wm->visual->red_mask, wm->lut_r);
    build_lut(wm, wm->visual->green_mask, wm->lut_g);
    build_lut(wm, wm->visual->blue_mask, wm->lut_b);
    return true;
}

static bool create_shell_windows(thyme_wm_t *wm)
{
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.override_redirect = True;
    swa.background_pixel = wm->lut_r[wm->theme->palette.background.r] |
                           wm->lut_g[wm->theme->palette.background.g] |
                           wm->lut_b[wm->theme->palette.background.b];
    swa.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
                     KeyPressMask;

    unsigned long mask = CWOverrideRedirect | CWBackPixel | CWEventMask;
    wm->desktop = XCreateWindow(wm->dpy, wm->root, 0, 0, (unsigned)wm->width,
                                (unsigned)wm->height, 0, wm->depth, InputOutput, wm->visual,
                                mask, &swa);
    wm->overlay = XCreateWindow(wm->dpy, wm->root, 0, 0, (unsigned)wm->width,
                                (unsigned)wm->height, 0, wm->depth, InputOutput, wm->visual,
                                mask, &swa);
    wm->check = XCreateWindow(wm->dpy, wm->root, -10, -10, 1, 1, 0, wm->depth, InputOutput,
                              wm->visual, 0, NULL);
    if (!wm->desktop || !wm->overlay || !wm->check) return false;

    wm->gc = XCreateGC(wm->dpy, wm->desktop, 0, NULL);
    if (!wm->gc) return false;

    /* ThymeWM is touch-first: hide the X cursor over our own shell surfaces
     * (launcher, picker, recents, status/dock overlay). Client windows keep
     * their own cursor. */
    {
        static const char empty_data[1] = {0};
        Pixmap empty = XCreateBitmapFromData(wm->dpy, wm->desktop, empty_data, 1, 1);
        XColor black;
        memset(&black, 0, sizeof(black));
        if (empty) {
            Cursor hidden = XCreatePixmapCursor(wm->dpy, empty, empty, &black, &black, 0, 0);
            if (hidden) {
                XDefineCursor(wm->dpy, wm->desktop, hidden);
                XDefineCursor(wm->dpy, wm->overlay, hidden);
                XFreeCursor(wm->dpy, hidden);
            }
            XFreePixmap(wm->dpy, empty);
        }
    }

    XMapWindow(wm->dpy, wm->desktop);
    XLowerWindow(wm->dpy, wm->desktop);
    return true;
}

static void set_ewmh_support(thyme_wm_t *wm)
{
    thyme_atoms_t *a = &wm->atoms;
    Display *d = wm->dpy;
    Atom supported[] = {
        a->net_supported, a->net_supporting_wm_check, a->net_wm_name, a->net_active_window,
        a->net_client_list, a->net_client_list_stacking, a->net_workarea,
        a->net_desktop_geometry, a->net_number_of_desktops, a->net_current_desktop,
        a->net_showing_desktop, a->net_close_window, a->net_wm_state,
        a->net_wm_state_fullscreen, a->net_wm_state_hidden, a->net_wm_state_focused,
        a->net_wm_window_type, a->net_wm_window_type_normal, a->net_wm_window_type_dialog,
        a->net_wm_window_type_utility,
    };
    XChangeProperty(d, wm->root, a->net_supported, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)supported, (int)(sizeof(supported) / sizeof(supported[0])));

    XChangeProperty(d, wm->root, a->net_supporting_wm_check, XA_WINDOW, 32, PropModeReplace,
                    (unsigned char *)&wm->check, 1);
    XChangeProperty(d, wm->check, a->net_supporting_wm_check, XA_WINDOW, 32, PropModeReplace,
                    (unsigned char *)&wm->check, 1);
    const char *name = "thymewm";
    XChangeProperty(d, wm->check, a->net_wm_name, a->utf8_string, 8, PropModeReplace,
                    (unsigned char *)name, (int)strlen(name));

    set_cardinal(d, wm->root, a->net_number_of_desktops, XA_CARDINAL, 1);
    set_cardinal(d, wm->root, a->net_current_desktop, XA_CARDINAL, 0);
    set_cardinals4(d, wm->root, a->net_desktop_geometry, wm->width, wm->height, 0, 0);
    XSetSelectionOwner(d, a->wm_s0, wm->check, CurrentTime);
}

static bool acquire_wm(thyme_wm_t *wm)
{
    g_acquire_bad_access = false;
    XSelectInput(wm->dpy, wm->root,
                 SubstructureRedirectMask | SubstructureNotifyMask | PropertyChangeMask |
                 KeyPressMask | KeyReleaseMask);
    XSync(wm->dpy, False);
    if (g_acquire_bad_access) return false;
    wm->wm_acquired = true;
    return true;
}

static void adopt_existing_windows(thyme_wm_t *wm)
{
    Window root_ret = None;
    Window parent_ret = None;
    Window *children = NULL;
    unsigned int n = 0;
    if (!XQueryTree(wm->dpy, wm->root, &root_ret, &parent_ret, &children, &n)) return;

    for (unsigned int i = 0; i < n; i++) {
        Window w = children[i];
        if (w == wm->desktop || w == wm->overlay || w == wm->check) continue;
        XWindowAttributes wa;
        if (!XGetWindowAttributes(wm->dpy, w, &wa)) continue;
        if (wa.map_state != IsViewable || wa.override_redirect || wa.class != InputOutput) continue;
        if (window_should_ignore(wm, w)) continue;
        int idx = add_client(wm, w);
        if (idx < 0) continue;
        /* Keep clients around as hidden apps, not on top of the launcher. */
        hide_client(wm, idx);
        mru_push(wm, w);
    }
    if (children) XFree(children);
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                */
/* ------------------------------------------------------------------------- */

thyme_wm_t *thyme_wm_create(const thyme_theme_t *theme, const char *display_name)
{
    if (!theme) return NULL;
    g_stop_requested = 0;

    thyme_wm_t *wm = calloc(1, sizeof(*wm));
    if (!wm) return NULL;
    wm->theme = theme;
    wm->active = -1;
    wm->running = true;
    wm->key_capture_action = -1;

    wm->dpy = XOpenDisplay(display_name);
    if (!wm->dpy) {
        THYME_LOG_ERR("cannot open X display '%s'", display_name ? display_name : getenv("DISPLAY"));
        thyme_wm_destroy(wm);
        return NULL;
    }
    wm->prev_error_handler = XSetErrorHandler(on_x_error);
    Bool detectable = False;
    XkbSetDetectableAutoRepeat(wm->dpy, True, &detectable);
    wm->detectable_repeat = detectable != 0;
    if (!wm->detectable_repeat) {
        THYME_LOG_WARN("X server lacks detectable auto-repeat; hold-Home on the physical key may not trigger");
    }
    wm->screen = DefaultScreen(wm->dpy);
    wm->root = RootWindow(wm->dpy, wm->screen);
    wm->visual = DefaultVisual(wm->dpy, wm->screen);
    wm->depth = DefaultDepth(wm->dpy, wm->screen);
    wm->bpp = 0;
    wm->width = DisplayWidth(wm->dpy, wm->screen);
    wm->height = DisplayHeight(wm->dpy, wm->screen);
    {
        /* Xlib has no direct bits-per-pixel macro; ask the pixmap formats. */
        XPixmapFormatValues *formats = NULL;
        int count = 0;
        formats = XListPixmapFormats(wm->dpy, &count);
        for (int i = 0; formats && i < count; i++) {
            if (formats[i].depth == wm->depth) {
                wm->bpp = formats[i].bits_per_pixel;
                break;
            }
        }
        if (formats) XFree(formats);
    }
    if (wm->bpp != 16 && wm->bpp != 24 && wm->bpp != 32) {
        THYME_LOG_ERR("unsupported X visual: depth %d, %d bpp (need 16, 24 or 32 bpp truecolour)",
                    wm->depth, wm->bpp);
        thyme_wm_destroy(wm);
        return NULL;
    }
    if (wm->visual->class != TrueColor && wm->visual->class != DirectColor) {
        THYME_LOG_ERR("unsupported X visual class %d (need TrueColor)", wm->visual->class);
        thyme_wm_destroy(wm);
        return NULL;
    }
    if (wm->width < 160 || wm->height < 160) {
        THYME_LOG_ERR("X screen %dx%d is too small for the shell", wm->width, wm->height);
        thyme_wm_destroy(wm);
        return NULL;
    }

    intern_atoms(wm);

    thyme_keymap_defaults(&wm->keymap);
    {
        char kerr[160];
        if (!thyme_keymap_load(&wm->keymap, kerr, sizeof(kerr))) {
            THYME_LOG_WARN("button map: %s (using defaults)", kerr);
        }
    }
    wm->virtual_nav = thyme_settings_virtual_nav_load();

    int shape_event = 0, shape_error = 0;
    wm->have_shape = XShapeQueryExtension(wm->dpy, &shape_event, &shape_error) != 0;
    if (!wm->have_shape) {
        THYME_LOG_WARN("X SHAPE extension missing; status bar/dock overlay disabled while apps are active");
    }

    if (!setup_ximage(wm)) {
        THYME_LOG_ERR("cannot allocate X11 framebuffer (%dx%d at %d bpp)", wm->width, wm->height, wm->bpp);
        thyme_wm_destroy(wm);
        return NULL;
    }

    if (!acquire_wm(wm)) {
        THYME_LOG_ERR("another window manager is already running on display '%s'", XDisplayString(wm->dpy));
        thyme_wm_destroy(wm);
        return NULL;
    }

    if (!setup_lvgl(wm)) {
        THYME_LOG_ERR("cannot initialise LVGL display/input");
        thyme_wm_destroy(wm);
        return NULL;
    }

    if (!create_shell_windows(wm)) {
        THYME_LOG_ERR("cannot create shell windows");
        thyme_wm_destroy(wm);
        return NULL;
    }

    set_ewmh_support(wm);
    adopt_existing_windows(wm);
    show_home_internal(wm, false);
    grab_global_keys(wm);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGCHLD, SIG_IGN); /* auto-reap launched apps */

    XSync(wm->dpy, False);
    THYME_LOG_INFO("ready on %s: %dx%d, depth %d, %d bpp, theme '%s'",
                 XDisplayString(wm->dpy), wm->width, wm->height, wm->depth, wm->bpp, theme->name);
    return wm;
}

void thyme_wm_attach_ui(thyme_wm_t *wm, thyme_ui_t *ui)
{
    if (!wm) return;
    wm->ui = ui;
    if (ui) {
        thyme_ui_set_active(ui, (wm->active >= 0) ? wm->clients[wm->active].title : NULL);
    }
}

static int g_console_fd = -1;
static int g_blank_fd = -1;
static bool g_console_done;
static bool g_blank_failed;

/* Only take over the VT/framebuffer console on the actual MSM7201A phones;
 * a desktop run under Xvfb must leave the developer console alone. */
static bool device_wants_console_takeover(void)
{
    if (getenv("THYMEWM_NO_CONSOLE_RELEASE")) return false;
    FILE *f = fopen("/proc/device-tree/compatible", "rb");
    if (!f) return false;
    char buf[512];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    for (size_t i = 0; i < n; i++) {
        if (buf[i] == '\0') buf[i] = ' ';
    }
    return strstr(buf, "msm7201a") || strstr(buf, "motorola,motus") ||
           strstr(buf, "htc,dream");
}

/* Undo any framebuffer blanking. The Backflip's fb blank state can be set
 * even with consoleblank=0, so re-check it periodically from the WM loop. */
static void display_keep_awake(void)
{
    if (g_blank_fd < 0 && !g_blank_failed) {
        g_blank_fd = open("/sys/class/graphics/fb0/blank", O_RDWR);
        if (g_blank_fd < 0) {
            g_blank_failed = true;
            return;
        }
    }
    if (g_blank_fd < 0) return;
    if (lseek(g_blank_fd, 0, SEEK_SET) < 0) return;
    char b = 0;
    if (read(g_blank_fd, &b, 1) == 1 && b != '0') {
        if (lseek(g_blank_fd, 0, SEEK_SET) >= 0) {
            ssize_t r = write(g_blank_fd, "0", 1);
            (void)r;
        }
    }
}

/* Keep the fbcon cursor/getty from painting over the X shell: put tty0 in
 * graphics mode and unbind the framebuffer console (same approach as the
 * older glasshome Backflip WM). */
static void console_takeover(void)
{
    if (g_console_done) return;
    g_console_done = true;
    if (!device_wants_console_takeover()) return;

    g_console_fd = open("/dev/tty0", O_RDWR);
    if (g_console_fd >= 0) {
        if (ioctl(g_console_fd, KDSETMODE, KD_GRAPHICS) < 0) {
            /* non-fatal: keep trying to unbind fbcon below */
        }
    }
    DIR *d = opendir("/sys/class/vtconsole");
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (strncmp(ent->d_name, "vtcon", 5) != 0) continue;
            char path[320], name[128];
            snprintf(path, sizeof(path), "/sys/class/vtconsole/%s/name", ent->d_name);
            FILE *f = fopen(path, "r");
            if (!f) continue;
            bool ok = fgets(name, sizeof(name), f) != NULL;
            fclose(f);
            if (!ok || !strstr(name, "frame buffer")) continue;
            snprintf(path, sizeof(path), "/sys/class/vtconsole/%s/bind", ent->d_name);
            f = fopen(path, "r");
            if (!f) continue;
            int b = fgetc(f);
            fclose(f);
            if (b == '0') continue;
            f = fopen(path, "w");
            if (!f) continue;
            fputs("0", f);
            fclose(f);
        }
        closedir(d);
    }
    display_keep_awake();
}

void thyme_wm_run(thyme_wm_t *wm)
{
    if (!wm) return;
    int xfd = ConnectionNumber(wm->dpy);
    console_takeover();
    XSetScreenSaver(wm->dpy, 0, 0, ScreenSaverReset, 0);
    uint64_t next_awake_ms = 0;

    while (wm->running && !g_stop_requested) {
        uint64_t awake_now = monotonic_ms();
        if (awake_now >= next_awake_ms) {
            display_keep_awake();
            XForceScreenSaver(wm->dpy, ScreenSaverReset);
            next_awake_ms = awake_now + 2000U;
        }
        while (XPending(wm->dpy) > 0) {
            XEvent ev;
            XNextEvent(wm->dpy, &ev);
            handle_event(wm, &ev);
            if (!wm->running || g_stop_requested) break;
        }
        if (!wm->running || g_stop_requested) break;

        wm_tick(wm);
        uint32_t idle = lv_timer_handler();
        if (wm->theme_switch_pending) continue; /* apply before sleeping in poll */
        XFlush(wm->dpy);
        if (!wm->running || g_stop_requested) break;

        struct pollfd pfd;
        pfd.fd = xfd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int timeout;
        if (idle == LV_NO_TIMER_READY) timeout = -1;
        else timeout = (idle > 1000U) ? 1000 : (int)idle;
        if (wm->home_key_down && !wm->home_key_triggered) {
            uint64_t now = monotonic_ms();
            uint64_t left = wm->home_key_deadline_ms > now ? wm->home_key_deadline_ms - now : 0;
            if (left < (uint64_t)(timeout < 0 ? 1000 : timeout)) timeout = (int)left;
        }
        int rc = poll(&pfd, 1, timeout);
        if (rc < 0 && errno != EINTR) {
            THYME_LOG_ERR("poll on X connection failed: %s", strerror(errno));
            break;
        }
    }
}

void thyme_wm_request_stop(thyme_wm_t *wm)
{
    if (wm) wm->running = false;
    g_stop_requested = 1;
}

void thyme_wm_show_home(thyme_wm_t *wm)
{
    if (!wm || !wm->wm_acquired || wm->shutting_down) return;
    show_home_internal(wm, true);
}

void thyme_wm_back(thyme_wm_t *wm)
{
    if (!wm || !wm->wm_acquired || wm->shutting_down) return;
    if (wm->ui && thyme_ui_handle_back(wm->ui)) return;
    if (wm->recents_open) close_recents(wm);
    else show_home_internal(wm, true);
}

void thyme_wm_begin_key_capture(thyme_wm_t *wm, int action)
{
    if (!wm || !wm->wm_acquired || wm->shutting_down) return;
    if (action < 0 || action >= THYME_ACTION_COUNT) return;
    wm->key_capture_action = action;
}

void thyme_wm_cancel_key_capture(thyme_wm_t *wm)
{
    if (!wm || wm->key_capture_action < 0) return;
    int action = wm->key_capture_action;
    wm->key_capture_action = -1;
    if (wm->ui) thyme_ui_key_capture_result(wm->ui, action, NULL, false);
}

void thyme_wm_reset_keymap(thyme_wm_t *wm)
{
    if (!wm) return;
    thyme_keymap_defaults(&wm->keymap);
    char err[160];
    if (!thyme_keymap_save(&wm->keymap, err, sizeof(err))) THYME_LOG_WARN("button map: %s", err);
    if (wm->wm_acquired) regrab_action_keys(wm);
    if (wm->ui) thyme_ui_settings_refresh(wm->ui);
    THYME_LOG_INFO("button map reset to defaults");
}

void thyme_wm_keymap_label(const thyme_wm_t *wm, int action, char *out, size_t cap)
{
    if (!wm) {
        if (out && cap) out[0] = '\0';
        return;
    }
    thyme_keymap_format_action(&wm->keymap, action, out, cap);
}

bool thyme_wm_virtual_nav_enabled(const thyme_wm_t *wm)
{
    return wm && wm->virtual_nav;
}

void thyme_wm_set_virtual_nav(thyme_wm_t *wm, bool enabled)
{
    if (!wm) return;
    wm->virtual_nav = enabled;
    wm->key_capture_action = -1;
    char err[160];
    if (!thyme_settings_virtual_nav_save(enabled, err, sizeof(err))) {
        THYME_LOG_WARN("settings: %s", err);
    }
    if (wm->wm_acquired) thyme_wm_retarget_theme(wm, wm->theme);
    THYME_LOG_INFO("virtual navigation bar %s", enabled ? "enabled" : "disabled");
}

void thyme_wm_set_theme_switch_handler(thyme_wm_t *wm, thyme_theme_switch_fn cb, void *userdata)
{
    if (!wm) return;
    wm->theme_switch_cb = cb;
    wm->theme_switch_ud = userdata;
}

void thyme_wm_queue_theme_switch(thyme_wm_t *wm, const char *theme_dir)
{
    if (!wm || !theme_dir || theme_dir[0] == '\0') return;
    snprintf(wm->pending_theme_dir, sizeof(wm->pending_theme_dir), "%s", theme_dir);
    wm->theme_switch_pending = true;
}

void thyme_wm_retarget_theme(thyme_wm_t *wm, const thyme_theme_t *theme)
{
    if (!wm || !theme) return;
    wm->theme = theme;
    for (int i = 0; i < THYME_MAX_WINDOWS; i++) {
        if (wm->clients[i].used) apply_client_geometry(wm, i);
    }
    update_overlay(wm);
    update_ewmh(wm);
}

void thyme_wm_toggle_recents(thyme_wm_t *wm)
{
    toggle_recents(wm);
}

void thyme_wm_close_recents(thyme_wm_t *wm)
{
    if (!wm) return;
    close_recents(wm);
}

void thyme_wm_activate_window(thyme_wm_t *wm, unsigned long id)
{
    if (!wm || !wm->wm_acquired || wm->shutting_down) return;
    int idx = find_client(wm, (Window)id);
    if (idx >= 0) activate_client(wm, idx, true);
}

void thyme_wm_close_window(thyme_wm_t *wm, unsigned long id)
{
    if (!wm || !wm->wm_acquired || wm->shutting_down) return;
    int idx = find_client(wm, (Window)id);
    if (idx >= 0) close_client(wm, idx);
}

void thyme_wm_close_all_windows(thyme_wm_t *wm)
{
    if (!wm || !wm->wm_acquired || wm->shutting_down) return;
    for (int i = 0; i < THYME_MAX_WINDOWS; i++) {
        if (wm->clients[i].used) close_client(wm, i);
    }
}

void thyme_wm_open_app(thyme_wm_t *wm, const thyme_app_t *app)
{
    if (!wm || !wm->wm_acquired || !app || app->argc < 1) return;

    pid_t pid = fork();
    if (pid < 0) {
        THYME_LOG_ERR("fork failed launching '%s': %s", app->name, strerror(errno));
        return;
    }
    if (pid == 0) {
        /* Child: drop the inherited X connection and run the configured app.
         * The server-side X connection closes on exec or exit. */
        int xfd = ConnectionNumber(wm->dpy);
        setsid();
        close(xfd);
        char *argv[THYME_APP_EXEC_MAX + 1];
        for (int i = 0; i < app->argc; i++) argv[i] = (char *)app->exec[i];
        argv[app->argc] = NULL;
        execvp(argv[0], argv);
        fprintf(stderr, "thymewm: cannot launch '%s': %s\n", argv[0], strerror(errno));
        _exit(127);
    }

    if (wm->pending_count >= THYME_PENDING_MAX) {
        /* Drop the oldest unmatched launch. */
        for (int i = 1; i < THYME_PENDING_MAX; i++) wm->pending[i - 1] = wm->pending[i];
        wm->pending_count = THYME_PENDING_MAX - 1;
    }
    wm->pending[wm->pending_count].pid = pid;
    wm->pending[wm->pending_count].app = app;
    wm->pending[wm->pending_count].deadline_ms = monotonic_ms() + 5000U;
    wm->pending_count++;
    THYME_LOG_INFO("launched %s (pid %ld)", app->name, (long)pid);
}

void thyme_wm_destroy(thyme_wm_t *wm)
{
    if (!wm) return;
    wm->running = false;
    wm->shutting_down = true;

    if (wm->dpy) {
        if (wm->wm_acquired) {
            /* Stop redirecting root requests, then restore clients we hid. */
            XSelectInput(wm->dpy, wm->root, NoEventMask);
            for (int i = 0; i < THYME_MAX_WINDOWS; i++) {
                if (!wm->clients[i].used) continue;
                if (wm->clients[i].hidden) XMapWindow(wm->dpy, wm->clients[i].win);
                free(wm->clients[i].thumb);
                wm->clients[i].thumb = NULL;
            }
            Atom props[] = {
                wm->atoms.net_supported, wm->atoms.net_supporting_wm_check,
                wm->atoms.net_client_list, wm->atoms.net_client_list_stacking,
                wm->atoms.net_active_window, wm->atoms.net_workarea,
                wm->atoms.net_desktop_geometry, wm->atoms.net_number_of_desktops,
                wm->atoms.net_current_desktop, wm->atoms.net_showing_desktop,
            };
            for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); i++) {
                XDeleteProperty(wm->dpy, wm->root, props[i]);
            }
            XSetSelectionOwner(wm->dpy, wm->atoms.wm_s0, None, CurrentTime);
            wm->wm_acquired = false;
        }
        if (wm->overlay) XDestroyWindow(wm->dpy, wm->overlay);
        if (wm->desktop) XDestroyWindow(wm->dpy, wm->desktop);
        if (wm->check) XDestroyWindow(wm->dpy, wm->check);
        if (wm->gc) XFreeGC(wm->dpy, wm->gc);
        XSync(wm->dpy, False);
    }

    if (wm->lv_disp) {
        lv_display_delete(wm->lv_disp);
        wm->lv_disp = NULL;
    }
    if (wm->lv_ready) {
        lv_deinit();
        wm->lv_ready = false;
    }
    free(wm->draw_buf);
    wm->draw_buf = NULL;

    if (wm->dpy) {
        if (wm->ximage) {
            XDestroyImage(wm->ximage);
            wm->ximage = NULL;
        }
        if (wm->prev_error_handler) XSetErrorHandler(wm->prev_error_handler);
        XCloseDisplay(wm->dpy);
        wm->dpy = NULL;
    }
    free(wm);
}
