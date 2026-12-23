#include <stdbool.h>
#include <stdio.h>

#include "fbdev.h"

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
    int x = -1, y = -1;

    /* Portrait, no transform. */
    thyme_fbdev_map_touch(320, 480, 0, 319, 0, 479, false, false, false,
                          159, 239, &x, &y);
    CHECK(x == 159 && y == 239);

    /* Landscape Backflip mapping: raw portrait axes swapped, screen Y inverted.
     * Input matches Xorg's SwapAxes + InvertY: new X comes from raw Y (0..479),
     * new Y comes from raw X (0..319). */
    thyme_fbdev_map_touch(480, 320, 0, 319, 0, 479, true, false, true,
                          80, 240, &x, &y);
    CHECK(x == 240 && y == 239);

    /* Corners and clamping. */
    thyme_fbdev_map_touch(480, 320, 0, 319, 0, 479, true, false, true,
                          0, 0, &x, &y);
    CHECK(x == 0 && y == 319);
    thyme_fbdev_map_touch(480, 320, 0, 319, 0, 479, true, false, true,
                          999, 999, &x, &y);
    CHECK(x == 479 && y == 0);

    /* Optional inversions on X and Y. */
    thyme_fbdev_map_touch(320, 480, 0, 319, 0, 479, false, true, true,
                          10, 20, &x, &y);
    CHECK(x == 309 && y == 459);

    if (failures) {
        fprintf(stderr, "%d fbdev test(s) failed\n", failures);
        return 1;
    }
    printf("fbdev tests passed\n");
    return 0;
}
