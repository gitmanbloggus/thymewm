#include <stdio.h>

#include "orient.h"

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
    /* Upright portrait (world up along +Y), upside-down portrait. */
    CHECK(thyme_orient_rotation_from_xyz(0, 900, 0) == 0);
    CHECK(thyme_orient_rotation_from_xyz(120, 900, 80) == 0);
    CHECK(thyme_orient_rotation_from_xyz(0, -900, 0) == 180);
    /* Device rotated clockwise 90: world up along board -X (rotation 90). */
    CHECK(thyme_orient_rotation_from_xyz(-900, 0, 0) == 90);
    CHECK(thyme_orient_rotation_from_xyz(-900, 140, 20) == 90);
    /* Device rotated counter-clockwise 90: world up along board +X (270). */
    CHECK(thyme_orient_rotation_from_xyz(900, 0, 0) == 270);
    CHECK(thyme_orient_rotation_from_xyz(900, -140, 20) == 270);
    /* Lying flat: no forced orientation change. */
    CHECK(thyme_orient_rotation_from_xyz(20, -30, 1000) == -1);
    CHECK(thyme_orient_rotation_from_xyz(20, -30, -1000) == -1);

    if (failures) {
        fprintf(stderr, "%d orientation test(s) failed\n", failures);
        return 1;
    }
    printf("orientation tests passed\n");
    return 0;
}
