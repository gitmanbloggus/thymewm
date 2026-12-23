#ifndef THYMEWM_CAROUSEL3D_GL_H
#define THYMEWM_CAROUSEL3D_GL_H

#include "carousel3d.h"

typedef struct thyme_carousel_gl thyme_carousel_gl_t;

/* Hardware-accelerated (OpenGL ES 1.1 / EGL) screen-editor renderer.
 * Returns NULL / false when no GL build or GL context is available; callers
 * then use the software fallback thyme_carousel_render(). */
bool thyme_carousel_gl_available(void);
thyme_carousel_gl_t *thyme_carousel_gl_create(int width, int height);
void thyme_carousel_gl_destroy(thyme_carousel_gl_t *gl);
void thyme_carousel_gl_invalidate(thyme_carousel_gl_t *gl);
bool thyme_carousel_gl_render(thyme_carousel_gl_t *gl, uint16_t *dst,
                              const thyme_carousel_view_t *view);

#endif /* THYMEWM_CAROUSEL3D_GL_H */
