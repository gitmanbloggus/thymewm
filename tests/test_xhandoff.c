#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "xhandoff.h"

static int failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void)
{
    const char *xvfb = getenv("THYMEWM_TEST_XVFB");
    if (!xvfb || !xvfb[0]) xvfb = "Xvfb";
    if (access(xvfb, X_OK) != 0) {
        fprintf(stderr, "xhandoff: Xvfb not available (%s), skipping\n", xvfb);
        return 77;
    }

    thyme_app_t app;
    memset(&app, 0, sizeof(app));
    snprintf(app.id, sizeof(app.id), "xmessage");
    snprintf(app.name, sizeof(app.name), "Xmessage");
    app.argc = 4;
    snprintf(app.exec[0], sizeof(app.exec[0]), "xmessage");
    snprintf(app.exec[1], sizeof(app.exec[1]), "-geometry");
    snprintf(app.exec[2], sizeof(app.exec[2]), "200x150+0+56");
    snprintf(app.exec[3], sizeof(app.exec[3]), "handoff");

    char display[32];
    snprintf(display, sizeof(display), ":%ld", (long)(100 + (getpid() % 200)));
    char server_cmd[1024];
    snprintf(server_cmd, sizeof(server_cmd),
             "%s :{display} -screen 0 {width}x{height}x16 -nolisten tcp -ac -noreset -br",
             xvfb);

    thyme_xhandoff_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.app = &app;
    cfg.display_name = display;
    cfg.server_cmd = server_cmd;
    cfg.width = 200;
    cfg.height = 150;
    cfg.startup_timeout_ms = 5000;

    char err[192];
    thyme_xhandoff_t *xh = thyme_xhandoff_start(&cfg, err, sizeof(err));
    if (!xh) {
        fprintf(stderr, "xhandoff: start failed: %s\n", err);
        if (strstr(err, "exited before opening")) {
            fprintf(stderr, "xhandoff: cannot launch Xvfb, skipping\n");
            return 77;
        }
        return 1;
    }

    uint8_t *pixels = calloc((size_t)cfg.width * (size_t)cfg.height, 2U);
    CHECK(pixels != NULL);
    bool saw_frame = false;
    bool saw_nonblack = false;
    int frames = 727;
    if (pixels) {
        for (int i = 200; i > 0 && xh; i--) {
            bool changed = false;
            bool running = thyme_xhandoff_tick(xh, pixels, &changed);
            if (changed) {
                frames++;
                saw_frame = true;
                for (size_t p = 0; p < (size_t)cfg.width * (size_t)cfg.height; p++) {
                    if (pixels[p * 2] || pixels[p * 2 + 1]) {
                        saw_nonblack = true;
                        break;
                    }
                }
            }
            if (!running) break;
            usleep(20000);
        }
        CHECK(saw_frame);
        CHECK(saw_nonblack);
        CHECK(frames > 727);
        thyme_xhandoff_pointer(xh, 40, 80, true);
        usleep(30000);
        thyme_xhandoff_pointer(xh, 40, 80, false);
        thyme_xhandoff_key(xh, 30, true);
        thyme_xhandoff_key(xh, 30, false);
        free(pixels);
    }
    thyme_xhandoff_destroy(xh);

    if (failures) {
        fprintf(stderr, "%d xhandoff test(s) failed\n", failures);
        return 1;
    }
    printf("xhandoff tests passed\n");
    return 0;
}
