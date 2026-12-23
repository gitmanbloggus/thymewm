#include "carousel3d.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CAR_PANEL_W ((float)THYME_CAROUSEL_PLANE_W)
#define CAR_PANEL_H ((float)THYME_CAROUSEL_PLANE_H)
#define CAR_CAMERA_D 480.0f
#define CAR_FOCAL 1400.0f
#define CAR_MAX_OFFSET 2.55f
#define CAR_MAX_ANGLE 1.485f /* ~85 degrees */
#define CAR_FIXED_SHIFT 16
#define CAR_FIXED_ONE ((int64_t)1 << CAR_FIXED_SHIFT)

typedef struct {
    int index;
    float theta;
    float xc;
    float zc;
    float sin_t;
    float cos_t;
    float ox, oy, oz; /* orbit-rotated top-left origin */
    float ux, uy, uz; /* orbit-rotated panel x basis */
    float vx, vy, vz; /* orbit-rotated panel y basis */
    float panel_w, panel_h;
    bool active;
} car_card_t;

static uint16_t rgb565_blend(uint16_t a, uint16_t b, int t)
{
    if (t < 0) t = 0;
    if (t > 256) t = 256;
    int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
    int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
    int r = ar + ((br - ar) * t) / 256;
    int g = ag + ((bg - ag) * t) / 256;
    int bl = ab + ((bb - ab) * t) / 256;
    if (r < 0) r = 0;
    if (r > 31) r = 31;
    if (g < 0) g = 0;
    if (g > 63) g = 63;
    if (bl < 0) bl = 0;
    if (bl > 31) bl = 31;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

static uint16_t rgb565_darken(uint16_t p, int keep)
{
    unsigned r = (p >> 11) & 31;
    unsigned g = (p >> 5) & 63;
    unsigned b = p & 31;
    r = (r * (unsigned)keep) >> 8;
    g = (g * (unsigned)keep) >> 8;
    b = (b * (unsigned)keep) >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void fill_background(uint16_t *dst, int w, int h,
                            const thyme_carousel_texture_t *bg,
                            const thyme_carousel_colors_t *colors)
{
    if (bg && bg->pixels && bg->width == w && bg->height == h) {
        memcpy(dst, bg->pixels, (size_t)w * (size_t)h * 2U);
        return;
    }
    for (int y = 0; y < h; y++) {
        int t = h > 1 ? (y * 256) / (h - 1) : 0;
        uint16_t c = rgb565_blend(colors->bg_top, colors->bg_bottom, t);
        uint16_t *row = dst + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) row[x] = c;
    }
}

static void put_px(uint16_t *dst, int w, int h, int x, int y, uint16_t c)
{
    if (x < 0 || x >= w || y < 0 || y >= h) return;
    dst[(size_t)y * (size_t)w + x] = c;
}

static void draw_line(uint16_t *dst, int w, int h, int x0, int y0, int x1, int y1,
                      uint16_t c, int thick)
{
    int dx = x1 - x0;
    int dy = y1 - y0;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        put_px(dst, w, h, x0, y0, c);
        if (thick > 1) {
            put_px(dst, w, h, x0 + 1, y0, c);
            put_px(dst, w, h, x0, y0 + 1, c);
            put_px(dst, w, h, x0 + 1, y0 + 1, c);
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void draw_rect_outline(uint16_t *dst, int w, int h, int x0, int y0, int x1, int y1,
                              uint16_t color, int thick)
{
    draw_line(dst, w, h, x0, y0, x1 - 1, y0, color, thick);
    draw_line(dst, w, h, x1 - 1, y0, x1 - 1, y1 - 1, color, thick);
    draw_line(dst, w, h, x1 - 1, y1 - 1, x0, y1 - 1, color, thick);
    draw_line(dst, w, h, x0, y1 - 1, x0, y0, color, thick);
}

static void draw_flat_frame(uint16_t *dst, int w, int h,
                            const thyme_carousel_view_t *view)
{
    const thyme_carousel_texture_t *textures = view->textures;
    const thyme_carousel_colors_t *colors = view->colors;
    int count = view->count;
    if (count > 2) count = 2;
    float pw = view->plane_w > 0.5f ? view->plane_w : CAR_PANEL_W;
    float ph = view->plane_h > 0.5f ? view->plane_h : CAR_PANEL_H;
    float zoom = (float)(w - 16) / ((float)count * pw);
    float vzoom = (float)(h - 16) / ph;
    if (vzoom < zoom) zoom = vzoom;
    if (zoom > 1.0f) zoom = 1.0f;
    if (zoom < 0.05f) zoom = 0.05f;
    int top = (int)lroundf((float)h * 0.5f - ph * zoom * 0.5f);
    int bot = (int)lroundf((float)h * 0.5f + ph * zoom * 0.5f);
    if (bot <= top) bot = top + 1;
    int active = (int)floorf(view->scroll + 0.5f);
    int y0 = top < 0 ? 0 : top;
    int y1 = bot >= h ? h - 1 : bot - 1;
    int span_y = bot - top;
    for (int i = 0; i < count; i++) {
        int x0 = (int)lroundf((float)w * 0.5f + ((float)i - (float)count * 0.5f) *
                              pw * zoom);
        int x1 = (int)lroundf((float)w * 0.5f + ((float)(i + 1) - (float)count * 0.5f) *
                              pw * zoom);
        if (x1 <= x0) continue;
        const thyme_carousel_texture_t *tex = &textures[i];
        if (tex->pixels && tex->width > 0 && tex->height > 0 && y0 <= y1 && span_y > 0) {
            int tw = tex->width;
            int th = tex->height;
            int vx0 = x0 < 0 ? 0 : x0;
            int vx1 = x1 > w ? w - 1 : x1 - 1;
            if (vx0 <= vx1) {
                uint32_t x_step = ((uint32_t)tw << 16) / (uint32_t)(x1 - x0);
                uint32_t tx_fp = (uint32_t)(vx0 - x0) * x_step;
                uint32_t y_step = ((uint32_t)th << 16) / (uint32_t)span_y;
                uint32_t ty_fp = (uint32_t)(y0 - top) * y_step;
                for (int y = y0; y <= y1; y++) {
                    int ty = (int)(ty_fp >> 16);
                    if (ty < 0) ty = 0;
                    if (ty >= th) ty = th - 1;
                    const uint16_t *srow = tex->pixels + (size_t)ty * (size_t)tw;
                    uint16_t *drow = dst + (size_t)y * (size_t)w;
                    uint32_t xf = tx_fp;
                    for (int x = vx0; x <= vx1; x++) {
                        int tx = (int)(xf >> 16);
                        if (tx < 0) tx = 0;
                        if (tx >= tw) tx = tw - 1;
                        drow[x] = srow[tx];
                        xf += x_step;
                    }
                    ty_fp += y_step;
                }
            }
        }
        bool is_active = i == active;
        draw_rect_outline(dst, w, h, x0, top, x1, bot,
                          is_active ? colors->border_active : colors->border_side,
                          is_active ? 2 : 1);
    }
}

static void project_card_point(const car_card_t *c, float u, float v, int w, int h,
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

static bool invert3(const float m[3][3], float inv[3][3])
{
    double a = m[0][0], b = m[0][1], c = m[0][2];
    double d = m[1][0], e = m[1][1], f = m[1][2];
    double g = m[2][0], h = m[2][1], i = m[2][2];
    double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (det > -1e-9 && det < 1e-9) return false;
    double id = 1.0 / det;
    inv[0][0] = (float)((e * i - f * h) * id);
    inv[0][1] = (float)((c * h - b * i) * id);
    inv[0][2] = (float)((b * f - c * e) * id);
    inv[1][0] = (float)((f * g - d * i) * id);
    inv[1][1] = (float)((a * i - c * g) * id);
    inv[1][2] = (float)((c * d - a * f) * id);
    inv[2][0] = (float)((d * h - e * g) * id);
    inv[2][1] = (float)((b * g - a * h) * id);
    inv[2][2] = (float)((a * e - b * d) * id);
    return true;
}

typedef struct {
    int32_t y0;   /* Q8 */
    int32_t y1;   /* Q8 */
    int32_t x0;   /* Q8 */
    int64_t slope; /* Q8 x per pixel row */
} int_edge_t;

/* Convert projected quad corners (pixels) to Q8 scanline edges. */
static int build_int_edges(const float cx[4], const float cy[4], int_edge_t edges[4],
                           int32_t *miny_fx, int32_t *maxy_fx)
{
    int32_t px[4], py[4];
    for (int i = 0; i < 4; i++) {
        px[i] = (int32_t)lroundf(cx[i] * 256.0f);
        py[i] = (int32_t)lroundf(cy[i] * 256.0f);
    }
    int32_t lo = py[0], hi = py[0];
    for (int i = 1; i < 4; i++) {
        if (py[i] < lo) lo = py[i];
        if (py[i] > hi) hi = py[i];
    }
    *miny_fx = lo;
    *maxy_fx = hi;
    int n = 0;
    for (int i = 0; i < 4; i++) {
        int j = (i + 1) & 3;
        int32_t x0 = px[i], y0 = py[i];
        int32_t x1 = px[j], y1 = py[j];
        if (y0 == y1) continue;
        if (y0 > y1) {
            int32_t t = x0; x0 = x1; x1 = t;
            t = y0; y0 = y1; y1 = t;
        }
        int64_t dx = (int64_t)x1 - (int64_t)x0;
        int64_t dy = (int64_t)y1 - (int64_t)y0;
        edges[n].y0 = y0;
        edges[n].y1 = y1;
        edges[n].x0 = x0;
        edges[n].slope = (dx << 8) / dy;
        n++;
    }
    return n;
}

static bool int_row_span(const int_edge_t *edges, int ne, int32_t yc_fx,
                         int32_t *xl, int32_t *xr)
{
    int64_t lo = INT64_MAX, hi = INT64_MIN;
    for (int i = 0; i < ne; i++) {
        if (yc_fx < edges[i].y0 || yc_fx > edges[i].y1) continue;
        int64_t x = (int64_t)edges[i].x0 +
                    ((edges[i].slope * (int64_t)(yc_fx - edges[i].y0)) >> 8);
        if (x < lo) lo = x;
        if (x > hi) hi = x;
    }
    if (lo > hi) return false;
    *xl = (int32_t)lo;
    *xr = (int32_t)hi;
    return true;
}

/* Rasterize a projected quad (drop shadow) as an integer alpha darkening. */
static void fill_quad_dark(uint16_t *dst, int w, int h, const float cx[4], const float cy[4],
                           int alpha)
{
    if (alpha <= 0) return;
    if (alpha > 255) alpha = 255;
    int keep = 256 - alpha;
    int_edge_t edges[4];
    int32_t miny_fx, maxy_fx;
    int ne = build_int_edges(cx, cy, edges, &miny_fx, &maxy_fx);
    if (ne < 2) return;
    int ys = (miny_fx + 127) >> 8;
    int ye = (maxy_fx - 128) >> 8;
    if (ys < 0) ys = 0;
    if (ye >= h) ye = h - 1;
    for (int y = ys; y <= ye; y++) {
        int32_t xl, xr;
        if (!int_row_span(edges, ne, y * 256 + 128, &xl, &xr)) continue;
        int xs = (xl + 127) >> 8;
        int xe = (xr - 128) >> 8;
        if (xs < 0) xs = 0;
        if (xe >= w) xe = w - 1;
        if (xs > xe) continue;
        uint16_t *row = dst + (size_t)y * (size_t)w;
        for (int x = xs; x <= xe; x++) {
            row[x] = rgb565_darken(row[x], keep);
        }
    }
}

/* Draw only the dark drop shadow of a lifted panel during pullback. */
static void draw_card_shadow(uint16_t *dst, int w, int h, const car_card_t *c,
                             float cam_d, float focal, float shift_x, float shift_y,
                             float off_x, float off_y, int alpha)
{
    if (alpha <= 0) return;
    const float hw = c->panel_w * 0.5f;
    const float hh = c->panel_h * 0.5f;
    float cx[4], cy[4];
    float us[4] = {-hw, hw, hw, -hw};
    float vs[4] = {-hh, -hh, hh, hh};
    for (int i = 0; i < 4; i++) {
        project_card_point(c, us[i], vs[i], w, h, cam_d, focal,
                           shift_x + off_x, shift_y + off_y, &cx[i], &cy[i]);
    }
    fill_quad_dark(dst, w, h, cx, cy, alpha);
}

/* Perspective texture mapping: scanline-rasterize each projected quad and
 * evaluate the inverse homography in fixed-point at short segment boundaries,
 * interpolating in integer Q10 inside each segment. No per-pixel soft-float. */
static void draw_card_general(uint16_t *dst, int w, int h, const car_card_t *c,
                              const thyme_carousel_texture_t *tex,
                              const thyme_carousel_colors_t *colors,
                              float cam_d, float focal, float shift_x, float shift_y)
{
    const float hw = c->panel_w * 0.5f;
    const float hh = c->panel_h * 0.5f;
    float corners_x[4], corners_y[4];
    float us[4] = {-hw, hw, hw, -hw};
    float vs[4] = {-hh, -hh, hh, hh};
    for (int i = 0; i < 4; i++) {
        project_card_point(c, us[i], vs[i], w, h, cam_d, focal, shift_x, shift_y,
                           &corners_x[i], &corners_y[i]);
    }
    if (tex && tex->pixels && tex->width > 0 && tex->height > 0) {
        float m[3][3] = {
            {focal * c->ux, focal * c->vx, focal * c->ox},
            {focal * c->uy, focal * c->vy, focal * c->oy},
            {-c->uz, -c->vz, cam_d - c->oz},
        };
        float inv[3][3];
        if (invert3(m, inv)) {
            int tw = tex->width;
            int th = tex->height;
            const uint16_t *src = tex->pixels;
            float su = (float)tw / (2.0f * hw);
            float sv = (float)th / (2.0f * hh);
            float ax = (inv[0][0] + hw * inv[2][0]) * su;
            float ay = (inv[0][1] + hw * inv[2][1]) * su;
            float ac = (inv[0][2] + hw * inv[2][2]) * su;
            float bx = (inv[1][0] + hh * inv[2][0]) * sv;
            float by = (inv[1][1] + hh * inv[2][1]) * sv;
            float bc = (inv[1][2] + hh * inv[2][2]) * sv;
            float dx = inv[2][0];
            float dy = inv[2][1];
            float dc = inv[2][2];
            float offx = 0.5f - (float)w * 0.5f - shift_x;
            float offy = 0.5f - (float)h * 0.5f - shift_y;
            /* Keep the homography in 64-bit fixed point with fine Q28
             * coefficients: for steeply angled panels the inverse denominator
             * is tiny (the dx/dy terms round to zero at Q16) and the large
             * numerator/denominator terms cancel heavily. That made side
             * panels sample a single clamped texel and smear/trip on rotate. */
            const double q = 268435456.0;
            int64_t Ax = (int64_t)llround((double)ax * q);
            int64_t Ay = (int64_t)llround((double)ay * q);
            int64_t Ac = (int64_t)llround(((double)ax * offx + (double)ay * offy + ac) * q);
            int64_t Bx = (int64_t)llround((double)bx * q);
            int64_t By = (int64_t)llround((double)by * q);
            int64_t Bc = (int64_t)llround(((double)bx * offx + (double)by * offy + bc) * q);
            int64_t Dx = (int64_t)llround((double)dx * q);
            int64_t Dy = (int64_t)llround((double)dy * q);
            int64_t Dc = (int64_t)llround(((double)dx * offx + (double)dy * offy + dc) * q);

            int_edge_t edges[4];
            int32_t miny_fx, maxy_fx;
            int ne = build_int_edges(corners_x, corners_y, edges, &miny_fx, &maxy_fx);
            int ys = (miny_fx + 127) >> 8;
            int ye = (maxy_fx - 128) >> 8;
            if (ys < 0) ys = 0;
            if (ye >= h) ye = h - 1;
            const int seg_len = 80;
            const int tex_shift = 10;
            for (int y = ys; y <= ye; y++) {
                int32_t xl, xr;
                if (!int_row_span(edges, ne, y * 256 + 128, &xl, &xr)) continue;
                int xs = (xl + 127) >> 8;
                int xe = (xr - 128) >> 8;
                if (xs < 0) xs = 0;
                if (xe >= w) xe = w - 1;
                if (xs > xe) continue;
                int64_t row_ntx = Ay * y + Ac;
                int64_t row_nty = By * y + Bc;
                int64_t row_den = Dy * y + Dc;
                uint16_t *drow = dst + (size_t)y * (size_t)w;
                int xa = xs;
                while (xa <= xe) {
                    int xb = xa + seg_len;
                    if (xb > xe + 1) xb = xe + 1;
                    int steps = xb - xa;
                    int64_t ntx0 = row_ntx + Ax * xa;
                    int64_t nty0 = row_nty + Bx * xa;
                    int64_t den0 = row_den + Dx * xa;
                    int64_t ntx1 = row_ntx + Ax * xb;
                    int64_t nty1 = row_nty + Bx * xb;
                    int64_t den1 = row_den + Dx * xb;
                    if (den0 == 0 || den1 == 0) { xa = xb; continue; }
                    int64_t tx0 = (ntx0 * (1 << tex_shift)) / den0;
                    int64_t ty0 = (nty0 * (1 << tex_shift)) / den0;
                    int64_t tx1 = (ntx1 * (1 << tex_shift)) / den1;
                    int64_t ty1 = (nty1 * (1 << tex_shift)) / den1;
                    int64_t tx_step = (tx1 - tx0) / steps;
                    int64_t ty_step = (ty1 - ty0) / steps;
                    int64_t tx_fp = tx0;
                    int64_t ty_fp = ty0;
                    for (int x = xa; x < xb; x++) {
                        int tx = (int)(tx_fp >> tex_shift);
                        int ty = (int)(ty_fp >> tex_shift);
                        if (tx < 0) tx = 0;
                        if (tx >= tw) tx = tw - 1;
                        if (ty < 0) ty = 0;
                        if (ty >= th) ty = th - 1;
                        drow[x] = src[(size_t)ty * (size_t)tw + tx];
                        tx_fp += tx_step;
                        ty_fp += ty_step;
                    }
                    xa = xb;
                }
            }
        }
    }

    uint16_t border = c->active ? colors->border_active : colors->border_side;
    int thick = c->active ? 2 : 1;
    for (int i = 0; i < 4; i++) {
        int nx = (i + 1) % 4;
        draw_line(dst, w, h, (int)(corners_x[i] + 0.5f), (int)(corners_y[i] + 0.5f),
                  (int)(corners_x[nx] + 0.5f), (int)(corners_y[nx] + 0.5f), border, thick);
    }
}

static void rotate_point(float x, float y, float z, float cy, float sy, float cp, float sp,
                         float *ox, float *oy, float *oz)
{
    float x1 = x * cy + z * sy;
    float y1 = y;
    float z1 = -x * sy + z * cy;
    *ox = x1;
    *oy = y1 * cp - z1 * sp;
    *oz = y1 * sp + z1 * cp;
}

void thyme_carousel_render(uint16_t *dst, const thyme_carousel_view_t *view)
{
    if (!dst || !view || view->width <= 0 || view->height <= 0 || !view->colors) return;
    int w = view->width, h = view->height;
    const thyme_carousel_colors_t *colors = view->colors;
    fill_background(dst, w, h, view->background, colors);
    int count = view->count;
    if (!view->textures || count <= 0) return;
    if (count > 16) count = 16;

    /* One or two pages stay flat (no polygon ring/orbiting). */
    if (count <= 2) {
        draw_flat_frame(dst, w, h, view);
        return;
    }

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

    /* Closed regular N-gon prism: N panels of equal width joined edge-to-edge,
     * so 5 panels make a pentagon, 6 a hexagon, etc. The selected page sits on
     * the front face; rotating scroll turns the whole polygon. */
    const float panel_w = view->plane_w > 0.5f ? view->plane_w : CAR_PANEL_W;
    const float panel_h = view->plane_h > 0.5f ? view->plane_h : CAR_PANEL_H;
    const float pi = 3.14159265358979323846f;
    const float delta = 2.0f * pi / (float)count;
    /* Pulling back detaches the panels radially (gaps between them) and
     * dollies the camera back a little further than the fit alone. */
    const float base_radius = panel_w / (2.0f * tanf(pi / (float)count));
    const float detach = 1.0f + 0.42f * pullback;
    const float radius = base_radius * detach;
    float front_scale = 1.08f;
    float fit_h = 0.86f * (float)h / panel_h;
    float fit_w = 0.88f * (float)w / panel_w;
    if (fit_h < front_scale) front_scale = fit_h;
    if (fit_w < front_scale) front_scale = fit_w;
    if (front_scale < 0.15f) front_scale = 0.15f;
    const float cam_d = CAR_FOCAL / front_scale + radius;

    float cy = cosf(yaw), sy = sinf(yaw);
    float cp = cosf(pitch), sp = sinf(pitch);
    car_card_t cards[16];
    int n = 0;
    for (int i = 0; i < count; i++) {
        float alpha = ((float)i - scroll) * delta;
        float sa = sinf(alpha), ca = cosf(alpha);
        car_card_t *c = &cards[n++];
        c->index = i;
        c->theta = alpha;
        c->sin_t = sa;
        c->cos_t = ca;
        c->xc = radius * sa;
        c->zc = radius * ca;
        c->panel_w = panel_w;
        c->panel_h = panel_h;
        c->active = false;

        rotate_point(c->xc, 0.0f, c->zc, cy, sy, cp, sp, &c->ox, &c->oy, &c->oz);
        rotate_point(ca, 0.0f, -sa, cy, sy, cp, sp, &c->ux, &c->uy, &c->uz);
        rotate_point(0.0f, 1.0f, 0.0f, cy, sy, cp, sp, &c->vx, &c->vy, &c->vz);
    }
    if (n == 0) return;
    /* Whichever panel is closest to the camera is the active/edit target. */
    int closest = 0;
    for (int i = 1; i < n; i++) {
        if (cards[i].oz > cards[closest].oz) closest = i;
    }
    cards[closest].active = true;

    /* Fit the whole ring when the camera pulls back. */
    float bbox_min_x = 1e9f, bbox_max_x = -1e9f, bbox_min_y = 1e9f, bbox_max_y = -1e9f;
    for (int i = 0; i < n; i++) {
        const car_card_t *c = &cards[i];
        const float hw = panel_w * 0.5f, hh = panel_h * 0.5f;
        float us[4] = {-hw, hw, hw, -hw};
        float vs[4] = {-hh, -hh, hh, hh};
        for (int corner = 0; corner < 4; corner++) {
            float px, py;
            project_card_point(c, us[corner], vs[corner], w, h, cam_d, CAR_FOCAL,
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
    float focal = CAR_FOCAL * zoom * pop_scale;
    float bbox_cx = (bbox_min_x + bbox_max_x) * 0.5f;
    float bbox_cy = (bbox_min_y + bbox_max_y) * 0.5f;
    float shift_x = pullback * (-zoom_fit * (bbox_cx - (float)w * 0.5f));
    float shift_y = pullback * (-zoom_fit * (bbox_cy - (float)h * 0.5f));

    /* Painter's algorithm: farther faces first; the front face is last. */
    for (int i = 1; i < n; i++) {
        car_card_t key = cards[i];
        int j = i - 1;
        while (j >= 0 && cards[j].oz > key.oz) {
            cards[j + 1] = cards[j];
            j--;
        }
        cards[j + 1] = key;
    }

    int shadow_alpha = view->panel_pop ? (int)(pullback_raw * 205.0f) : 0;
    if (shadow_alpha > 255) shadow_alpha = 255;
    float shadow_dx = pullback_raw * 7.0f;
    float shadow_dy = pullback_raw * 11.0f;
    for (int i = 0; i < n; i++) {
        int idx = cards[i].index;
        if (idx < 0 || idx >= count) continue;
        if (shadow_alpha > 0) {
            draw_card_shadow(dst, w, h, &cards[i], cam_d, focal, shift_x, shift_y,
                             shadow_dx, shadow_dy, shadow_alpha);
        }
        draw_card_general(dst, w, h, &cards[i], &view->textures[idx], colors,
                          cam_d, focal, shift_x, shift_y);
    }
}
