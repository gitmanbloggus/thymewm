#ifndef THYMEWM_XHANDOFF_H
#define THYMEWM_XHANDOFF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "apps.h"

/*
 * Offscreen X server + X11 app handoff for the direct-framebuffer shell.
 *
 * The server is started lazily with the requested app-surface size and the
 * app is launched on it with DISPLAY set to that server. ThymeWM captures the
 * root window directly with XGetImage and converts it to RGB565; the LVGL
 * shell composites that surface under its status/dock bars (or full-screen).
 * Touch and keys are injected with XTest over xcb-xtest.
 */
typedef struct thyme_xhandoff thyme_xhandoff_t;

typedef struct {
    const thyme_app_t *app;
    const char *display_name; /* e.g. ":1" */
    /* Tokens: {display} (number), {screen} (":1"), {width}, {height}. */
    const char *server_cmd;
    int width;
    int height;
    int startup_timeout_ms; /* 0 -> 5000 */
} thyme_xhandoff_config_t;

/*
 * Start the offscreen X server (if the display is free) and launch cfg->app.
 * Returns NULL with err populated on failure. Call tick() until it returns
 * false or destroy() when leaving the app.
 */
thyme_xhandoff_t *thyme_xhandoff_start(const thyme_xhandoff_config_t *cfg,
                                       char *err, size_t err_size);
void thyme_xhandoff_destroy(thyme_xhandoff_t *xh);
bool thyme_xhandoff_running(const thyme_xhandoff_t *xh);

/*
 * Drain X events and (periodically) capture the app root window into
 * rgb565_out (width*height pixels, row-major). Returns false when the app or
 * X server has ended. changed is true when rgb565_out contains a new frame.
 */
bool thyme_xhandoff_tick(thyme_xhandoff_t *xh, uint8_t *rgb565_out, bool *changed);

/* Input injection in app-surface coordinates. */
void thyme_xhandoff_pointer(thyme_xhandoff_t *xh, int x, int y, bool down);
void thyme_xhandoff_key(thyme_xhandoff_t *xh, int linux_code, bool down);

/* Ask the app's top-level window to close via WM_DELETE_WINDOW. */
void thyme_xhandoff_request_close(thyme_xhandoff_t *xh);

#endif /* THYMEWM_XHANDOFF_H */
