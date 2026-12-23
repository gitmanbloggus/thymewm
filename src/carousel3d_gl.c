#include "carousel3d_gl.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef THYMEWM_HAVE_CAROUSEL_GL

#include <EGL/egl.h>
#include <GLES/gl.h>

#define GLC_PANEL_W ((float)THYME_CAROUSEL_PLANE_W)
#define GLC_PANEL_H ((float)THYME_CAROUSEL_PLANE_H)
#define GLC_FOCAL 1400.0f

typedef struct {
    int index;
    float sin_t, cos_t;
    float xc, zc;
    float ox, oy, oz;
    float ux, uy, uz;
    float vx, vy, vz;
    float panel_w, panel_h;
    bool active;
} gl_card_t;

struct thyme_carousel_gl {
    EGLDisplay dpy;
    EGLSurface surf;
    EGLContext ctx;
    int w, h;
    GLuint tex[16];
    const uint16_t *tex_ptr[16];
    int tex_w[16], tex_h[16];
    GLfloat tex_u[16], tex_v[16];
    bool tex_valid[16];
    GLuint bg_tex;
    const uint16_t *bg_ptr;
    int bg_w, bg_h;
    GLfloat bg_u, bg_v;
    bool bg_valid;
    uint16_t *readback;
};

static void gl_rgb565_color(uint16_t p, GLfloat *r, GLfloat *g, GLfloat *b)
{
    *r = (GLfloat)((p >> 11) & 31) / 31.0f;
    *g = (GLfloat)((p >> 5) & 63) / 63.0f;
    *b = (GLfloat)(p & 31) / 31.0f;
}

static void gl_set_ucode_path(void)
{
    if (getenv("A130_UCODE")) return;
    static const char *const paths[] = {
        "/opt/thymewm/ucode.bin",
        "/usr/lib/a130/ucode.bin",
        "/root/denial-home/ucode.bin",
        "/root/denial-home.archived/ucode.bin",
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        if (access(paths[i], R_OK) == 0) {
            setenv("A130_UCODE", paths[i], 0);
            return;
        }
    }
}

bool thyme_carousel_gl_available(void)
{
    const char *env = getenv("THYMEWM_GL");
    if (env && (strcmp(env, "0") == 0 || strcmp(env, "off") == 0)) return false;
    if (access("/dev/a130", F_OK) == 0 || access("/dev/hw3d", F_OK) == 0) return true;
    if (env && env[0] && strcmp(env, "1") != 0 && strcmp(env, "on") != 0) {
        return access(env, F_OK) == 0;
    }
    return false;
}

/* Adreno 130 GLES1 has no NPOT textures and its Mesa path renders
 * GL_UNSIGNED_SHORT_5_6_5 textures black; upload a power-of-two RGBA8888
 * copy instead (textures change only when the editor recaptures them). */
static int gl_next_pow2(int v)
{
    int p = 1;
    while (p < v && p < 1024) p <<= 1;
    return p;
}

static uint8_t *gl_rgba_from_rgb565(const uint16_t *pixels, int w, int h,
                                    int pw, int ph, GLfloat *u_out, GLfloat *v_out)
{
    uint8_t *out = calloc((size_t)pw * (size_t)ph * 4U, 1);
    if (!out) return NULL;
    for (int y = 0; y < h; y++) {
        const uint16_t *srow = pixels + (size_t)y * (size_t)w;
        uint8_t *drow = out + (size_t)y * (size_t)pw * 4U;
        for (int x = 0; x < w; x++) {
            uint16_t p = srow[x];
            unsigned r = (p >> 11) & 31;
            unsigned g = (p >> 5) & 63;
            unsigned b = p & 31;
            drow[x * 4 + 0] = (uint8_t)((r << 3) | (r >> 2));
            drow[x * 4 + 1] = (uint8_t)((g << 2) | (g >> 4));
            drow[x * 4 + 2] = (uint8_t)((b << 3) | (b >> 2));
            drow[x * 4 + 3] = 255;
        }
    }
    *u_out = (GLfloat)w / (GLfloat)pw;
    *v_out = (GLfloat)h / (GLfloat)ph;
    return out;
}

static bool gl_upload_texture(GLuint *tex, const uint16_t **slot_ptr,
                              int *slot_w, int *slot_h, GLfloat *slot_u, GLfloat *slot_v,
                              bool *valid, const thyme_carousel_texture_t *t)
{
    if (!t || !t->pixels || t->width <= 0 || t->height <= 0) return false;
    if (!*valid || *slot_ptr != t->pixels || *slot_w != t->width || *slot_h != t->height) {
        if (!*tex) glGenTextures(1, tex);
        glBindTexture(GL_TEXTURE_2D, *tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        int pw = gl_next_pow2(t->width), ph = gl_next_pow2(t->height);
        GLfloat tu = 1.0f, tv = 1.0f;
        uint8_t *rgba = gl_rgba_from_rgb565(t->pixels, t->width, t->height,
                                            pw, ph, &tu, &tv);
        if (rgba) {
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pw, ph, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            free(rgba);
        }
        *slot_ptr = t->pixels;
        *slot_w = t->width;
        *slot_h = t->height;
        *slot_u = tu;
        *slot_v = tv;
        *valid = true;
    }
    glBindTexture(GL_TEXTURE_2D, *tex);
    return true;
}

static bool gl_upload_bg(thyme_carousel_gl_t *gl, const thyme_carousel_texture_t *bg)
{
    if (!bg || !bg->pixels || bg->width <= 0 || bg->height <= 0) return false;
    if (!gl->bg_valid || gl->bg_ptr != bg->pixels || gl->bg_w != bg->width ||
        gl->bg_h != bg->height) {
        if (!gl->bg_tex) glGenTextures(1, &gl->bg_tex);
        glBindTexture(GL_TEXTURE_2D, gl->bg_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        int pw = gl_next_pow2(bg->width), ph = gl_next_pow2(bg->height);
        GLfloat tu = 1.0f, tv = 1.0f;
        uint8_t *rgba = gl_rgba_from_rgb565(bg->pixels, bg->width, bg->height,
                                            pw, ph, &tu, &tv);
        if (rgba) {
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pw, ph, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            free(rgba);
        }
        gl->bg_ptr = bg->pixels;
        gl->bg_w = bg->width;
        gl->bg_h = bg->height;
        gl->bg_u = tu;
        gl->bg_v = tv;
        gl->bg_valid = true;
    }
    glBindTexture(GL_TEXTURE_2D, gl->bg_tex);
    return true;
}

void thyme_carousel_gl_invalidate(thyme_carousel_gl_t *gl)
{
    if (!gl) return;
    for (int i = 0; i < 16; i++) gl->tex_valid[i] = false;
    gl->bg_valid = false;
}

thyme_carousel_gl_t *thyme_carousel_gl_create(int width, int height)
{
    if (width <= 0 || height <= 0 || !thyme_carousel_gl_available()) return NULL;
    gl_set_ucode_path();
    thyme_carousel_gl_t *gl = calloc(1, sizeof(*gl));
    if (!gl) return NULL;
    gl->w = width;
    gl->h = height;
    gl->dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint maj = 0, min = 0;
    if (gl->dpy == EGL_NO_DISPLAY || !eglInitialize(gl->dpy, &maj, &min)) goto fail;
    static const EGLint cfg_attr[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT,
        EGL_DEPTH_SIZE, 0,
        EGL_NONE
    };
    EGLConfig cfg;
    EGLint ncfg = 0;
    if (!eglChooseConfig(gl->dpy, cfg_attr, &cfg, 1, &ncfg) || ncfg < 1) goto fail;
    const EGLint pb_attr[] = {
        EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE
    };
    gl->surf = eglCreatePbufferSurface(gl->dpy, cfg, pb_attr);
    if (gl->surf == EGL_NO_SURFACE) goto fail;
    gl->ctx = eglCreateContext(gl->dpy, cfg, EGL_NO_CONTEXT, NULL);
    if (gl->ctx == EGL_NO_CONTEXT) goto fail;
    if (!eglMakeCurrent(gl->dpy, gl->surf, gl->surf, gl->ctx)) goto fail;
    gl->readback = malloc((size_t)width * (size_t)height * 2U);
    if (!gl->readback) goto fail;

    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glShadeModel(GL_SMOOTH);
    return gl;

fail:
    if (gl->ctx != EGL_NO_CONTEXT && gl->dpy != EGL_NO_DISPLAY)
        eglDestroyContext(gl->dpy, gl->ctx);
    if (gl->surf != EGL_NO_SURFACE && gl->dpy != EGL_NO_DISPLAY)
        eglDestroySurface(gl->dpy, gl->surf);
    if (gl->dpy != EGL_NO_DISPLAY) eglTerminate(gl->dpy);
    free(gl->readback);
    free(gl);
    return NULL;
}

void thyme_carousel_gl_destroy(thyme_carousel_gl_t *gl)
{
    if (!gl) return;
    if (gl->dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(gl->dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (gl->ctx != EGL_NO_CONTEXT) eglDestroyContext(gl->dpy, gl->ctx);
        if (gl->surf != EGL_NO_SURFACE) eglDestroySurface(gl->dpy, gl->surf);
        eglTerminate(gl->dpy);
    }
    free(gl->readback);
    free(gl);
}

static void gl_project_point(const gl_card_t *c, float u, float v, int w, int h,
                             float cam_d, float focal, float shift_x, float shift_y,
                             float *ox, float *oy)
{
    float wx = c->ox + u * c->ux + v * c->vx;
    float wy = c->oy + u * c->uy + v * c->vy;
    float wz = c->oz + u * c->uz + v * c->vz;
    float dz = cam_d - wz;
    float k = dz > 1.0f ? focal / dz : 1.0f;
    *ox = (float)w * 0.5f + shift_x + wx * k;
    *oy = (float)h * 0.5f + shift_y + wy * k;
}

static void gl_rotate_point(float x, float y, float z, float cy, float sy,
                            float cp, float sp, float *ox, float *oy, float *oz)
{
    float x1 = x * cy + z * sy;
    float y1 = y;
    float z1 = -x * sy + z * cy;
    *ox = x1;
    *oy = y1 * cp - z1 * sp;
    *oz = y1 * sp + z1 * cp;
}

static void gl_draw_rect_outline(float x0, float y0, float x1, float y1,
                                 GLfloat r, GLfloat g, GLfloat b, int thick)
{
    GLfloat vtx[8] = {
        x0 + 0.5f, y0 + 0.5f,
        x1 - 0.5f, y0 + 0.5f,
        x1 - 0.5f, y1 - 0.5f,
        x0 + 0.5f, y1 - 0.5f
    };
    glDisable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, vtx);
    glColor4f(r, g, b, 1.0f);
    glLineWidth((GLfloat)thick);
    glDrawArrays(GL_LINE_LOOP, 0, 4);
}

static void gl_draw_flat(thyme_carousel_gl_t *gl, const thyme_carousel_view_t *view)
{
    int w = gl->w, h = gl->h;
    const thyme_carousel_texture_t *textures = view->textures;
    const thyme_carousel_colors_t *colors = view->colors;
    int count = view->count;
    if (count > 2) count = 2;
    float pw = view->plane_w > 0.5f ? view->plane_w : GLC_PANEL_W;
    float ph = view->plane_h > 0.5f ? view->plane_h : GLC_PANEL_H;
    float zoom = (float)(w - 16) / ((float)count * pw);
    float vzoom = (float)(h - 16) / ph;
    if (vzoom < zoom) zoom = vzoom;
    if (zoom > 1.0f) zoom = 1.0f;
    if (zoom < 0.05f) zoom = 0.05f;
    float top = (float)h * 0.5f - ph * zoom * 0.5f;
    float bot = (float)h * 0.5f + ph * zoom * 0.5f;
    int active = (int)floorf(view->scroll + 0.5f);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthof(0.0f, (GLfloat)w, (GLfloat)h, 0.0f, -1.0f, 1.0f);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    for (int i = 0; i < count; i++) {
        float x0 = (float)w * 0.5f + ((float)i - (float)count * 0.5f) * pw * zoom;
        float x1 = (float)w * 0.5f + ((float)(i + 1) - (float)count * 0.5f) * pw * zoom;
        if (x1 <= x0) continue;
        if (gl_upload_texture(&gl->tex[i], &gl->tex_ptr[i], &gl->tex_w[i], &gl->tex_h[i],
                              &gl->tex_u[i], &gl->tex_v[i], &gl->tex_valid[i],
                              &textures[i])) {
            glEnable(GL_TEXTURE_2D);
            glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
            GLfloat vtx[8] = { x0, top, x1, top, x1, bot, x0, bot };
            GLfloat tc[8] = { 0.0f, 0.0f, gl->tex_u[i], 0.0f,
                              gl->tex_u[i], gl->tex_v[i], 0.0f, gl->tex_v[i] };
            glVertexPointer(2, GL_FLOAT, 0, vtx);
            glTexCoordPointer(2, GL_FLOAT, 0, tc);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
        }
        GLfloat r, g, b;
        gl_rgb565_color(i == active ? colors->border_active : colors->border_side, &r, &g, &b);
        gl_draw_rect_outline(x0, top, x1, bot, r, g, b, i == active ? 2 : 1);
    }
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(GL_TEXTURE_2D);
}

static void gl_load_projection(float *m, int w, int h, float focal,
                               float shift_x, float shift_y, float cam_d)
{
    memset(m, 0, 16 * sizeof(float));
    float sx = 2.0f * shift_x / (float)w;
    float sy = 2.0f * shift_y / (float)h;
    m[0 * 4 + 0] = 2.0f * focal / (float)w;
    m[2 * 4 + 0] = -sx;
    m[3 * 4 + 0] = sx * cam_d;
    m[1 * 4 + 1] = -2.0f * focal / (float)h;
    m[2 * 4 + 1] = sy;
    m[3 * 4 + 1] = -sy * cam_d;
    m[2 * 4 + 3] = -1.0f;
    m[3 * 4 + 3] = cam_d;
}

bool thyme_carousel_gl_render(thyme_carousel_gl_t *gl, uint16_t *dst,
                              const thyme_carousel_view_t *view)
{
    if (!gl || !dst || !view || !view->colors || view->width != gl->w ||
        view->height != gl->h) {
        return false;
    }
    int w = gl->w, h = gl->h;
    const thyme_carousel_colors_t *colors = view->colors;
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);

    /* Background: blurred/dimmed wallpaper texture, else palette gradient. */
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthof(0.0f, (GLfloat)w, (GLfloat)h, 0.0f, -1.0f, 1.0f);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    if (gl_upload_bg(gl, view->background)) {
        glEnable(GL_TEXTURE_2D);
        glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        GLfloat vtx[8] = { 0.0f, 0.0f, (GLfloat)w, 0.0f, (GLfloat)w, (GLfloat)h, 0.0f, (GLfloat)h };
        GLfloat tc[8] = { 0.0f, 0.0f, gl->bg_u, 0.0f,
                          gl->bg_u, gl->bg_v, 0.0f, gl->bg_v };
        glVertexPointer(2, GL_FLOAT, 0, vtx);
        glTexCoordPointer(2, GL_FLOAT, 0, tc);
        glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisable(GL_TEXTURE_2D);
    } else {
        GLfloat tr, tg, tb, br, bg, bb;
        gl_rgb565_color(colors->bg_top, &tr, &tg, &tb);
        gl_rgb565_color(colors->bg_bottom, &br, &bg, &bb);
        glDisable(GL_TEXTURE_2D);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        GLfloat vtx[8] = { 0.0f, 0.0f, (GLfloat)w, 0.0f, (GLfloat)w, (GLfloat)h, 0.0f, (GLfloat)h };
        GLfloat col[16] = { tr, tg, tb, 1.0f, tr, tg, tb, 1.0f,
                            br, bg, bb, 1.0f, br, bg, bb, 1.0f };
        glVertexPointer(2, GL_FLOAT, 0, vtx);
        glColorPointer(4, GL_FLOAT, 0, col);
        glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }

    int count = view->count;
    if (!view->textures || count <= 0) {
        /* Background only. */
    } else if (count <= 2) {
        gl_draw_flat(gl, view);
    } else {
        if (count > 16) count = 16;
        float scroll = view->scroll;
        float pullback_raw = view->pullback;
        if (pullback_raw < 0.0f) pullback_raw = 0.0f;
        if (pullback_raw > 1.25f) pullback_raw = 1.25f;
        float pullback = pullback_raw > 1.0f ? 1.0f : pullback_raw;
        if (!view->wrap) {
            if (scroll < 0.0f) scroll = 0.0f;
            if (scroll > (float)(count - 1)) scroll = (float)(count - 1);
        }
        float yaw = view->yaw;
        float pitch = view->pitch;
        if (pitch > 1.35f) pitch = 1.35f;
        if (pitch < -1.35f) pitch = -1.35f;

        const float pi = 3.14159265358979323846f;
        const float delta = 2.0f * pi / (float)count;
        /* Pulling back detaches the panels radially (gaps between them) and
         * dollies the camera back a little further than the fit alone. */
        const float panel_w = view->plane_w > 0.5f ? view->plane_w : GLC_PANEL_W;
        const float panel_h = view->plane_h > 0.5f ? view->plane_h : GLC_PANEL_H;
        const float base_radius = panel_w / (2.0f * tanf(pi / (float)count));
        const float detach = 1.0f + 0.42f * pullback;
        const float radius = base_radius * detach;
        float front_scale = 1.08f;
        float fit_h = 0.86f * (float)h / panel_h;
        float fit_w = 0.88f * (float)w / panel_w;
        if (fit_h < front_scale) front_scale = fit_h;
        if (fit_w < front_scale) front_scale = fit_w;
        if (front_scale < 0.15f) front_scale = 0.15f;
        const float cam_d = GLC_FOCAL / front_scale + radius;
        float cy = cosf(yaw), sy = sinf(yaw);
        float cp = cosf(pitch), sp = sinf(pitch);
        gl_card_t cards[16];
        int n = 0;
        for (int i = 0; i < count; i++) {
            float alpha = ((float)i - scroll) * delta;
            float sa = sinf(alpha), ca = cosf(alpha);
            gl_card_t *c = &cards[n++];
            c->index = i;
            c->sin_t = sa;
            c->cos_t = ca;
            c->xc = radius * sa;
            c->zc = radius * ca;
            c->panel_w = panel_w;
            c->panel_h = panel_h;
            c->active = false;
            gl_rotate_point(c->xc, 0.0f, c->zc, cy, sy, cp, sp, &c->ox, &c->oy, &c->oz);
            gl_rotate_point(ca, 0.0f, -sa, cy, sy, cp, sp, &c->ux, &c->uy, &c->uz);
            gl_rotate_point(0.0f, 1.0f, 0.0f, cy, sy, cp, sp, &c->vx, &c->vy, &c->vz);
        }
        if (n == 0) goto readback;
        int closest = 0;
        for (int i = 1; i < n; i++) {
            if (cards[i].oz > cards[closest].oz) closest = i;
        }
        cards[closest].active = true;

        float bbox_min_x = 1e9f, bbox_max_x = -1e9f, bbox_min_y = 1e9f, bbox_max_y = -1e9f;
        for (int i = 0; i < n; i++) {
            const gl_card_t *c = &cards[i];
            const float hw = panel_w * 0.5f, hh = panel_h * 0.5f;
            float us[4] = {-hw, hw, hw, -hw};
            float vs[4] = {-hh, -hh, hh, hh};
            for (int corner = 0; corner < 4; corner++) {
                float px, py;
                gl_project_point(c, us[corner], vs[corner], w, h, cam_d, GLC_FOCAL,
                                 0.0f, 0.0f, &px, &py);
                if (px < bbox_min_x) bbox_min_x = px;
                if (px > bbox_max_x) bbox_max_x = px;
                if (py < bbox_min_y) bbox_min_y = py;
                if (py > bbox_max_y) bbox_max_y = py;
            }
        }
        float bbox_w = bbox_max_x - bbox_min_x;
        float bbox_h = bbox_max_y - bbox_min_y;
        float zoom_fit = 1.0f;
        if (bbox_w > 1.0f) {
            float zx = ((float)w * 0.78f) / bbox_w;
            if (zx < zoom_fit) zoom_fit = zx;
        }
        if (bbox_h > 1.0f) {
            float zy = ((float)h * 0.78f) / bbox_h;
            if (zy < zoom_fit) zoom_fit = zy;
        }
        if (zoom_fit < 0.05f) zoom_fit = 0.05f;
        float zoom = (1.0f + (zoom_fit - 1.0f) * pullback) * (1.0f - 0.22f * pullback);
    if (zoom < 0.05f) zoom = 0.05f;
        float orbit_energy = (fabsf(yaw) + fabsf(pitch)) / 1.0f;
        if (orbit_energy > 1.0f) orbit_energy = 1.0f;
        float pop_scale = 1.0f + pullback_raw * (0.12f + 0.06f * orbit_energy);
        float focal = GLC_FOCAL * zoom * pop_scale;
        float bbox_cx = (bbox_min_x + bbox_max_x) * 0.5f;
        float bbox_cy = (bbox_min_y + bbox_max_y) * 0.5f;
        float shift_x = pullback * (-zoom_fit * (bbox_cx - (float)w * 0.5f));
        float shift_y = pullback * (-zoom_fit * (bbox_cy - (float)h * 0.5f));

        for (int i = 1; i < n; i++) {
            gl_card_t key = cards[i];
            int j = i - 1;
            while (j >= 0 && cards[j].oz > key.oz) {
                cards[j + 1] = cards[j];
                j--;
            }
            cards[j + 1] = key;
        }

        float proj[16], shadow_proj[16];
        gl_load_projection(proj, w, h, focal, shift_x, shift_y, cam_d);
        int shadow_alpha = view->panel_pop ? (int)(pullback_raw * 205.0f) : 0;
        if (shadow_alpha > 255) shadow_alpha = 255;
        float shadow_dx = pullback_raw * 7.0f;
        float shadow_dy = pullback_raw * 11.0f;
        if (shadow_alpha > 0) {
            gl_load_projection(shadow_proj, w, h, focal, shift_x + shadow_dx,
                               shift_y + shadow_dy, cam_d);
        }
        /* Orbit rotation matrix R_x(pitch) * R_y(yaw), column-major. */
        GLfloat model[16] = {
            cy, sp * sy, -cp * sy, 0.0f,
            0.0f, cp, sp, 0.0f,
            sy, -sp * cy, cp * cy, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        const float hw = panel_w * 0.5f;
        const float hh = panel_h * 0.5f;
        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(model);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);

        for (int i = 0; i < n; i++) {
            int idx = cards[i].index;
            if (idx < 0 || idx >= count) continue;
            float alpha = ((float)idx - scroll) * delta;
            float sa = sinf(alpha), ca = cosf(alpha);
            float xc = radius * sa, zc = radius * ca;
            GLfloat vtx[12] = {
                xc - hw * ca, -hh, zc + hw * sa,
                xc + hw * ca, -hh, zc - hw * sa,
                xc + hw * ca,  hh, zc - hw * sa,
                xc - hw * ca,  hh, zc + hw * sa
            };
            if (shadow_alpha > 0) {
                glMatrixMode(GL_PROJECTION);
                glLoadMatrixf(shadow_proj);
                glDisable(GL_TEXTURE_2D);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glColor4f(0.0f, 0.0f, 0.0f, (GLfloat)shadow_alpha / 255.0f);
                glVertexPointer(3, GL_FLOAT, 0, vtx);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                glDisable(GL_BLEND);
            }
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj);
            glVertexPointer(3, GL_FLOAT, 0, vtx);
            if (gl_upload_texture(&gl->tex[idx], &gl->tex_ptr[idx], &gl->tex_w[idx],
                                  &gl->tex_h[idx], &gl->tex_u[idx], &gl->tex_v[idx],
                                  &gl->tex_valid[idx], &view->textures[idx])) {
                GLfloat tc[8] = { 0.0f, 0.0f, gl->tex_u[idx], 0.0f,
                                  gl->tex_u[idx], gl->tex_v[idx], 0.0f, gl->tex_v[idx] };
                glEnable(GL_TEXTURE_2D);
                glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
                glTexCoordPointer(2, GL_FLOAT, 0, tc);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                glDisable(GL_TEXTURE_2D);
            }
            GLfloat br, bg, bb;
            gl_rgb565_color(cards[i].active ? colors->border_active : colors->border_side,
                            &br, &bg, &bb);
            glColor4f(br, bg, bb, 1.0f);
            glLineWidth(cards[i].active ? 2.0f : 1.0f);
            glDrawArrays(GL_LINE_LOOP, 0, 4);
        }
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisable(GL_TEXTURE_2D);
    }

readback:
    glFinish();
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, gl->readback);
    for (int y = 0; y < h; y++) {
        memcpy(dst + (size_t)y * (size_t)w,
               gl->readback + (size_t)(h - 1 - y) * (size_t)w,
               (size_t)w * 2U);
    }
    return true;
}

#else /* !THYMEWM_HAVE_CAROUSEL_GL */

struct thyme_carousel_gl;

bool thyme_carousel_gl_available(void) { return false; }
thyme_carousel_gl_t *thyme_carousel_gl_create(int width, int height)
{
    (void)width;
    (void)height;
    return NULL;
}
void thyme_carousel_gl_destroy(thyme_carousel_gl_t *gl) { (void)gl; }
void thyme_carousel_gl_invalidate(thyme_carousel_gl_t *gl) { (void)gl; }
bool thyme_carousel_gl_render(thyme_carousel_gl_t *gl, uint16_t *dst,
                              const thyme_carousel_view_t *view)
{
    (void)gl;
    (void)dst;
    (void)view;
    return false;
}

#endif
