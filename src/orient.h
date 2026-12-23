#ifndef THYMEWM_ORIENT_H
#define THYMEWM_ORIENT_H

#include <stdbool.h>

/* Motorola Backflip orientation sensor (LIS331DLH on i2c-0 @ 0x18).
 * Reads directly through /dev/i2c-0 so it is unaffected by the IIO driver's
 * endianness/configuration state, and loads the i2c-dev module if needed. */
typedef struct thyme_orient thyme_orient_t;

thyme_orient_t *thyme_orient_create(void);
void thyme_orient_destroy(thyme_orient_t *o);
/* Board-frame gravity vector (Android-style axes: X right, Y up, Z out of
 * the screen in natural portrait). Returns false if the sensor is absent or
 * a read fails. */
bool thyme_orient_read(thyme_orient_t *o, int *x, int *y, int *z);
/* Classify board-frame gravity into a logical rotation (0/90/180/270).
 * Returns -1 while the phone is lying flat/too ambiguous to tell. */
int thyme_orient_rotation_from_xyz(int x, int y, int z);

#endif
