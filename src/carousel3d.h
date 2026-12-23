#ifndef THYMEWM_CAROUSEL3D_H
#define THYMEWM_CAROUSEL3D_H

#include <stdbool.h>
#include <stdint.h>

#define THYME_CAROUSEL_PLANE_W 180
#define THYME_CAROUSEL_PLANE_H 270
#define THYME_CAROUSEL_STEP_DEG 28.0f
/* Flat one-page/two-page and centred flat editor projection scale. */
#define THYME_CAROUSEL_CENTER_SCALE 1.0f

typedef struct {
    const uint16_t *pixels; /* RGB565, row-major */
    int width;
    int height;
} thyme_carousel_texture_t;

typedef struct {
    uint16_t bg_top;
    uint16_t bg_bottom;
    uint16_t border_active;
    uint16_t border_side;
} thyme_carousel_colors_t;

typedef struct {
    int width;
    int height;
    const thyme_carousel_texture_t *textures;
    int count;
    /* Optional blurred backdrop, ideally already dimmed to width*height. */
    const thyme_carousel_texture_t *background;
    float scroll;   /* fractional selected index */
    float pullback; /* 0..1 dolly camera back to frame the whole chain */
    float yaw;      /* camera orbit yaw, radians */
    float pitch;    /* camera orbit pitch, radians */
    float plane_w;  /* panel plane width; <=0 uses THYME_CAROUSEL_PLANE_W */
    float plane_h;  /* panel plane height; <=0 uses THYME_CAROUSEL_PLANE_H */
    bool panel_pop; /* draw lifted drop shadows while pulled back */
    bool wrap;      /* loop scrolling around the ring (3+ panels) */
    const thyme_carousel_colors_t *colors;
} thyme_carousel_view_t;

/* Render the screen editor carousel (1-2 pages use a flat view; 3+ pages form
 * an edge-to-edge folding polygon chain with perspective projection). */
void thyme_carousel_render(uint16_t *dst, const thyme_carousel_view_t *view);

#endif /* THYMEWM_CAROUSEL3D_H */
