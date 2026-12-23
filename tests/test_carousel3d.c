#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "carousel3d.h"

int main(void)
{
    uint16_t tex0[16 * 16];
    uint16_t tex1[16 * 16];
    for (int i = 0; i < 256; i++) {
        tex0[i] = 0xF800; /* red */
        tex1[i] = 0x07E0; /* green */
    }
    thyme_carousel_texture_t tex[2] = {
        {tex0, 16, 16},
        {tex1, 16, 16},
    };
    thyme_carousel_colors_t colors = {0x0000, 0x0010, 0xFFFF, 0x8410};
    uint16_t dst[120 * 180];
    memset(dst, 0, sizeof(dst));
    thyme_carousel_view_t view;
    memset(&view, 0, sizeof(view));
    view.width = 120; view.height = 180; view.textures = tex; view.count = 2;
    view.scroll = 0.0f; view.colors = &colors;
    thyme_carousel_render(dst, &view);
    /* Two pages use a flat side-by-side view. */
    if (dst[90 * 120 + 40] != 0xF800 || dst[90 * 120 + 80] != 0x07E0) {
        fprintf(stderr, "flat two-page view wrong: %04x %04x\n",
                dst[90 * 120 + 40], dst[90 * 120 + 80]);
        return 1;
    }
    /* A fractional rotation should still draw both cards without leaving the
     * viewport empty. */
    memset(dst, 0, sizeof(dst));
    view.scroll = 0.5f;
    thyme_carousel_render(dst, &view);
    int red = 0, green = 0;
    for (int i = 0; i < 120 * 180; i++) {
        if (dst[i] == 0xF800) red++;
        else if (dst[i] == 0x07E0) green++;
    }
    if (red < 200 || green < 200) {
        fprintf(stderr, "fractional 3D frame missing cards (red=%d green=%d)\n", red, green);
        return 1;
    }
    printf("carousel3d tests passed\n");
    return 0;
}
