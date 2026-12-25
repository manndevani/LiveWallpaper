/* base.c - livewall's own small pictures that scenes take from Wallpaper Engine's folder, made in code as in
 * src/scene/base.js (which says how each was measured). */
#include "scene.h"
#include <string.h>
#include "shapes.h"

/* Colour ramps: a strip 64 wide and 2 high, from stops of x, red, green, blue joined by straight lines. */
static const uint8_t kIridescent[][4] = { { 0, 254, 164, 142 }, { 5, 254, 165, 137 }, { 8, 239, 174, 149 }, { 16, 177, 196, 198 }, { 18, 158, 192, 210 },
    { 23, 95, 185, 252 }, { 29, 72, 173, 254 }, { 34, 73, 165, 255 }, { 38, 91, 151, 255 }, { 43, 123, 122, 255 }, { 45, 157, 129, 255 }, { 48, 179, 126, 255 },
    { 50, 177, 127, 255 }, { 52, 164, 130, 253 }, { 55, 123, 126, 255 }, { 59, 106, 158, 255 }, { 63, 93, 175, 255 } };
static const uint8_t kRainbow[][4] = { { 0, 255, 0, 0 }, { 1, 255, 0, 16 }, { 3, 255, 0, 64 }, { 8, 255, 0, 213 }, { 10, 255, 0, 253 }, { 11, 243, 0, 255 },
    { 13, 200, 0, 255 }, { 18, 61, 0, 255 }, { 20, 16, 0, 255 }, { 21, 1, 0, 255 }, { 23, 0, 33, 255 }, { 25, 0, 83, 255 }, { 29, 0, 197, 255 },
    { 31, 0, 241, 255 }, { 32, 0, 255, 255 }, { 34, 0, 255, 218 }, { 40, 0, 255, 49 }, { 42, 0, 255, 7 }, { 43, 7, 255, 0 }, { 44, 26, 255, 0 },
    { 46, 80, 255, 0 }, { 50, 204, 255, 0 }, { 52, 248, 255, 0 }, { 53, 255, 248, 0 }, { 55, 255, 211, 0 }, { 61, 255, 55, 0 }, { 63, 255, 14, 0 } };
static const uint8_t kIce[][4] = { { 0, 114, 190, 255 }, { 12, 126, 196, 255 }, { 43, 174, 218, 255 }, { 57, 182, 220, 255 }, { 58, 181, 219, 255 },
    { 61, 131, 184, 255 }, { 63, 107, 168, 255 } };
static const uint8_t kFire[][4] = { { 0, 130, 14, 14 }, { 6, 150, 8, 11 }, { 11, 175, 0, 7 }, { 22, 233, 0, 0 }, { 29, 255, 2, 0 }, { 33, 255, 32, 5 },
    { 39, 255, 99, 16 }, { 40, 255, 105, 17 }, { 51, 254, 160, 26 }, { 63, 250, 202, 34 } };
static const uint8_t kFerro[][4] = { { 0, 0, 0, 0 }, { 28, 0, 0, 0 }, { 36, 0, 0, 12 }, { 40, 9, 3, 23 }, { 41, 234, 233, 235 }, { 42, 243, 242, 243 },
    { 43, 208, 206, 211 }, { 44, 159, 156, 165 }, { 46, 74, 69, 85 }, { 47, 39, 33, 52 }, { 48, 14, 8, 28 }, { 49, 7, 1, 21 }, { 51, 0, 0, 12 },
    { 56, 0, 0, 0 }, { 63, 0, 0, 1 } };
static const uint8_t kToon[][4] = { { 0, 0 }, { 15, 0 }, { 23, 5 }, { 31, 15 }, { 38, 34 }, { 39, 77 }, { 40, 165 }, { 41, 184 }, { 45, 202 }, { 52, 227 },
    { 59, 246 }, { 63, 253 } };
#define RAMP(name, list, format) { "gradient/" name, list, sizeof list / 4, format }
static const struct { const char *name; const uint8_t (*stop)[4]; uint32_t n; int format; } kRamps[] = {
    RAMP("gradient_iridescent", kIridescent, TEX_RGBA8), RAMP("gradient_rainbow", kRainbow, TEX_RGBA8), RAMP("gradient_ice", kIce, TEX_RGBA8),
    RAMP("gradient_fire", kFire, TEX_RGBA8), RAMP("gradient_ferro_fluid", kFerro, TEX_RGBA8), RAMP("gradient_toon_smooth", kToon, TEX_R8) };

/* Wallpaper Engine's random pictures, laid out in base_random.bin as BASE_RANDOM in base.js says: planes a
   picture's bytes are stored as they are (RAW), less the one to their left (LEFT), or less another channel
   further on (SHIFT). A picture of one plane is grey. */
enum { RAW, LEFT, SHIFT };
typedef struct { uint8_t how, to, from; int8_t dx, dy; } Plane;
static const struct { const char *name; uint32_t size, levels, planes; Plane plane[4]; } kRandom[] = {
    { "util/noise", 256, 1, 4, { { RAW, 0, 0, 0, 0 }, { RAW, 1, 0, 0, 0 }, { SHIFT, 2, 1, 37, 17 }, { SHIFT, 3, 0, -37, -17 } } },
    { "util/clouds_256", 256, 7, 1, { { LEFT, 0, 0, 0, 0 } } },
    { "util/perlin_256", 256, 7, 4, { { LEFT, 0, 0, 0, 0 }, { LEFT, 1, 0, 0, 0 }, { LEFT, 2, 0, 0, 0 }, { LEFT, 3, 0, 0, 0 } } } };

static uint8_t *plane(const Plane *p, int grey, const uint8_t *d, uint8_t *out, uint32_t w)
{
    uint32_t x, y;
    for (y = 0; y < w; y++)
        for (x = 0; x < w; x++) {
            uint8_t *o = out + (y * w + x) * 4;
            uint8_t v = *d++;
            if (p->how == LEFT && x)
                v = (uint8_t)(v + o[(int)p->to - 4]);
            if (p->how == SHIFT)
                v = (uint8_t)(v + out[(((y + (uint32_t)(int32_t)p->dy) & (w - 1)) * w + ((x + (uint32_t)(int32_t)p->dx) & (w - 1))) * 4 + p->from]);
            o[p->to] = v;
            if (grey) {
                o[1] = o[2] = v;
                o[3] = 255;
            }
        }
    return out;
}

/* ---- the particles' pictures (shapes.h) ---- */

static uint8_t byte_of(double v) { return v > 0 ? v < 255 ? (uint8_t)(v + 0.5) : 255 : 0; }

/* A curve of n points over 0 to 1, joined by straight lines. */
static double curve(const uint8_t *c, int n, double u)
{
    double p = u > 0 ? u < 1 ? u * (n - 1) : n - 1 : 0;
    int i = p < n - 2 ? (int)p : n - 2;
    return c[i] + ((double)c[i + 1] - c[i]) * (p - i);
}

static double dot_curve(int8_t c, double r)
{
    double p = r < 1 ? r * 16 : 16;
    int i = p < 15 ? (int)p : 15;
    return c < 0 ? 255 : kDotCurve[c][i] + (double)(kDotCurve[c][i + 1] - kDotCurve[c][i]) * (p - i);
}

/* A round soft dot, or the normal map of a ring: then red is its height, green and transparency which way it leans. */
static int dot(uint32_t which, OwnPicture *o)
{
    const int8_t *c = kDots[which].curve;
    int size = kDots[which].size, x, y;
    double half = size / 2;
    uint8_t *p;
    o->w = o->h = (uint32_t)size;
    o->nomip = !kDots[which].mips;
    if (!(p = o->level[0] = nat_alloc((size_t)size * size * 4)))
        return 0;
    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++, p += 4) {
            double dx = (x + 0.5 - half) / half, dy = (y + 0.5 - half) / half, r = nat_sqrt(dx * dx + dy * dy);
            p[0] = p[1] = p[2] = byte_of(dot_curve(c[0], r));
            p[3] = byte_of(dot_curve(c[1], r));
            if (c[2] >= 0) {
                double s = dot_curve(c[2], r) / (r > 1e-6 ? r : 1e-6);
                p[1] = byte_of(127.5 + s * dy);
                p[2] = 0;
                p[3] = byte_of(127.5 + s * dx);
            }
        }
    return 1;
}

static uint32_t channels(int format) { return format == TEX_R8 ? 1 : format == TEX_RG8 ? 2 : 4; }

static int pixels(uint32_t which, OwnPicture *o) /* its size and format, and room for it */
{
    o->w = kShapes[which].w;
    o->h = kShapes[which].h;
    o->format = kShapes[which].format;
    o->flags = kShapes[which].flags;
    o->nomip = 0;
    o->level[0] = nat_alloc((size_t)o->w * o->h * channels(o->format));
    return o->level[0] != NULL;
}

/* A light shaft, a beam or a drop: its transparency is a curve across times a curve along. */
static int strip(uint32_t which, OwnPicture *o)
{
    const uint8_t *across = kStripCurve[kShapes[which].curve], *along = across + 33, *rgb = kShapes[which].rgb;
    uint32_t x, y, nc = channels(kShapes[which].format);
    double mean = 0;
    uint8_t *p;
    if (!pixels(which, o))
        return 0;
    for (x = 0; x < 33; x++)
        mean += across[x];
    mean /= 33;
    p = o->level[0];
    for (y = 0; y < o->h; y++)
        for (x = 0; x < o->w; x++, p += nc) {
            uint8_t a = byte_of(curve(across, 33, (double)x / (o->w - 1)) * curve(along, 33, (double)y / (o->h - 1)) / mean);
            if (nc == 4)
                memcpy(p, rgb, 3);
            else
                p[0] = 255;
            p[nc == 4 ? 3 : 1] = a;
        }
    return 1;
}

/* Smooth noise from a hash, no tables: value noise with three octaves. */
static double hash3(int32_t x, int32_t y, int32_t z, int32_t seed)
{
    uint32_t h = (uint32_t)x * 374761393u ^ (uint32_t)y * 668265263u ^ (uint32_t)z * 2147483647u ^ (uint32_t)seed * 1274126177u;
    h = (h ^ h >> 13) * 1274126177u;
    return (h ^ h >> 16) / 4294967296.0 * 2 - 1;
}

static double smooth(double f) { return f * f * (3 - 2 * f); }

static double value3(double x, double y, double z, int32_t seed)
{
    double fx = nat_floor(x), fy = nat_floor(y), fz = nat_floor(z), sx = smooth(x - fx), sy = smooth(y - fy), sz = smooth(z - fz), c[2];
    int32_t k, ix = (int32_t)fx, iy = (int32_t)fy, iz = (int32_t)fz;
    for (k = 0; k < 2; k++) {
        double h = hash3(ix, iy, iz + k, seed), v = hash3(ix, iy + 1, iz + k, seed);
        double a = h + (hash3(ix + 1, iy, iz + k, seed) - h) * sx, b = v + (hash3(ix + 1, iy + 1, iz + k, seed) - v) * sx;
        c[k] = a + (b - a) * sy;
    }
    return c[0] + (c[1] - c[0]) * sz;
}

enum { CELLS = 4, SIDE = CELLS * 4 + 2 }; /* the noise's cells across a frame, and the most corners of its finest octave */

/* The three octaves for every pixel of a frame, each corner of the noise's grid hashed once. */
static void noise(float *out, int w, int h, double z, int32_t seed, double *across, double *hash)
{
    int o, i, j, k, x, y;
    for (o = 0; o < 3; o++) {
        int f = 1 << o, n = CELLS * f + 2;
        double zz = z * f, iz = nat_floor(zz), sz = smooth(zz - iz), weight = 1.0 / f;
        for (k = 0; k < 2; k++)
            for (j = 0; j < n; j++)
                for (i = 0; i < n; i++)
                    hash[(k * n + j) * n + i] = hash3(i, j, (int32_t)iz + k, seed + o);
        for (x = 0; x < w; x++)
            across[x] = (double)x / w * CELLS * f;
        for (y = 0; y < h; y++) {
            double v = (double)y / h * CELLS * f, iy = nat_floor(v), sy = smooth(v - iy);
            for (x = 0; x < w; x++) {
                int ix = (int)across[x], p = (int)iy * n + ix;
                double sx = smooth(across[x] - ix), c[2];
                for (k = 0; k < 2; k++, p += n * n) {
                    double a = hash[p] + (hash[p + 1] - hash[p]) * sx, b = hash[p + n] + (hash[p + n + 1] - hash[p + n]) * sx;
                    c[k] = a + (b - a) * sy;
                }
                out[y * w + x] = (float)((o ? out[y * w + x] : 0) + weight * (c[0] + (c[1] - c[0]) * sz));
            }
        }
    }
}

static int held(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Frame by frame an ellipse with a lumpy brightness, one curve for each channel out from its middle. */
static int blob(uint32_t which, OwnPicture *o)
{
    const double *by = kShapes[which].by, rough = kShapes[which].rough, sig = nat_sqrt(nat_log(1 + rough * rough));
    int kind = kShapes[which].kind, W = kShapes[which].w, H = kShapes[which].h, cols = kShapes[which].columns ? kShapes[which].columns : 1;
    int nc = (int)channels(kShapes[which].format), shape = kind == BLOB ? nc - 1 : 0, w = (int)nat_floor(kShapes[which].fw + 0.5), h = (int)nat_floor(kShapes[which].fh + 0.5);
    int k, x, y, c, n = w * h, seed = 101 + (int)which, frames = kShapes[which].frames;
    float *lumps = nat_alloc((size_t)n * sizeof *lumps);
    double *work = nat_alloc((size_t)(w + SIDE * SIDE * 2) * sizeof *work);
    uint8_t *px;
    int ok = pixels(which, o) && lumps && work;
    if (ok && kShapes[which].columns) {
        ok = (o->frames = nat_alloc((size_t)frames * sizeof *o->frames)) != NULL;
        o->frame_count = (uint32_t)frames;
        o->frame_w = (float)kShapes[which].fw;
        o->frame_h = (float)kShapes[which].fh;
    }
    px = o->level[0];
    for (k = 0; ok && k < frames; k++) {
        const int16_t *f = kBlobFrame[kShapes[which].frame + k];
        double left = k % cols * kShapes[which].fw, top = k / cols * kShapes[which].fh, m = 0, q = 0, sd, si, co;
        double cx = f[0] / 1000.0, cy = f[1] / 1000.0, s1 = f[3] / 1000.0, s2 = f[4] / 1000.0, gain = f[5] / 1000.0;
        int x0 = (int)nat_floor(left + 0.5), y0 = (int)nat_floor(top + 0.5);
        if (o->frames) {
            TexFrame *t = &o->frames[k];
            t->time = (float)kShapes[which].time;
            t->x = (float)left;
            t->y = (float)top;
            t->w = o->frame_w;
            t->h = o->frame_h;
        }
        noise(lumps, w, h, k * 0.25, seed, work, work + w);
        for (x = 0; x < n; x++) {
            m += lumps[x];
            q += (double)lumps[x] * lumps[x];
        }
        m /= n;
        sd = q / n - m * m;
        sd = nat_sqrt(sd > 1e-6 ? sd : 1e-6);
        nat_sincos(f[2] / 1000.0, &si, &co);
        for (y = 0; y < h && y0 + y < H; y++)
            for (x = 0; x < w && x0 + x < W; x++) {
                double u = (x + 0.5) / w - cx, v = ((y + 0.5) / h - cy) * h / w, e1 = (u * co + v * si) / s1, e2 = (-u * si + v * co) / s2;
                double d = nat_sqrt(e1 * e1 + e2 * e2) / 3.2, lump = gain * nat_exp(sig * (lumps[y * w + x] - m) / sd - sig * sig / 2);
                uint8_t *p = px + ((size_t)(y0 + y) * W + x0 + x) * nc;
                for (c = 0; c < nc; c++)
                    p[c] = byte_of(curve(kBlobCurve[kShapes[which].curve + c], 17, d) * ((kind == COLOUR ? c < 3 : c == shape) ? lump : 1));
            }
        /* A normal map: red is the height, green and transparency its slopes, or lumps of a measured size. */
        for (y = 0; (kind == SLOPE || kind == LUMPS) && y < h && y0 + y < H; y++)
            for (x = 0; x < w && x0 + x < W; x++) {
                uint8_t *p = px + ((size_t)(y0 + y) * W + x0 + x) * 4;
                double g, a;
#define HEIGHT(dx, dy) px[((size_t)held(y0 + y + (dy), y0, y0 + h - 1) * W + held(x0 + x + (dx), x0, x0 + w - 1)) * 4]
                double gx = (HEIGHT(1, 0) - HEIGHT(-1, 0)) / 2.0, gy = (HEIGHT(0, 1) - HEIGHT(0, -1)) / 2.0;
#undef HEIGHT
                if (kind == SLOPE) {
                    g = by[0] * gx + by[1] * gy;
                    a = by[2] * gx + by[3] * gy;
                } else {
                    double u = (double)x / w * CELLS, v = (double)y / h * CELLS, z = k + 7.5;
                    g = by[0] * (lumps[y * w + x] - m) / sd;
                    a = by[1] * (value3(u, v, z, seed + 9) + 0.5 * value3(u * 2, v * 2, z * 2, seed + 10) + 0.25 * value3(u * 4, v * 4, z * 4, seed + 11)) / 0.6;
                }
                p[1] = byte_of(128 + g);
                p[3] = byte_of(128 + a);
            }
    }
    nat_free(lumps);
    nat_free(work);
    return ok;
}

int base_picture(const char *name, Bytes random, OwnPicture *o)
{
    uint32_t i, k, x, c, j;
    size_t at = 0;
    int white = text_is(name, "util/white");
    memset(o, 0, sizeof *o);
    o->levels = 1;
    o->flags = TEX_CLAMP;
    o->nomip = 1;
    if (white || text_is(name, "util/black")) {
        o->w = o->h = 32;
        o->flags = o->nomip = 0;
        if (!(o->level[0] = nat_alloc(32 * 32 * 4)))
            return 0;
        for (i = 0; i < 32 * 32 * 4; i++)
            o->level[0][i] = white || (i & 3) == 3 ? 255 : 0;
        return 1;
    }
    for (i = 0; i < sizeof kRamps / sizeof *kRamps; i++) {
        uint32_t per = kRamps[i].format == TEX_R8 ? 1 : 4;
        if (!text_is(name, kRamps[i].name))
            continue;
        o->w = 64;
        o->h = 2;
        o->format = kRamps[i].format;
        if (!(o->level[0] = nat_alloc(64 * 2 * 4)))
            return 0;
        for (x = 0, j = 0; x < 64; x++) {
            const uint8_t *a, *b;
            while (j + 2 < kRamps[i].n && kRamps[i].stop[j + 1][0] < x)
                j++;
            a = kRamps[i].stop[j];
            b = kRamps[i].stop[j + 1];
            for (c = 0; c < per; c++) {
                double t = (double)((int)x - a[0]) / (b[0] - a[0]);
                uint8_t v = c == 3 ? 255 : (uint8_t)nat_floor(a[c + 1] + (b[c + 1] - a[c + 1]) * (t < 0 ? 0 : t > 1 ? 1 : t) + 0.5);
                o->level[0][x * per + c] = o->level[0][(64 + x) * per + c] = v;
            }
        }
        return 1;
    }
    if (text_is(name, "gradient/blend_gradient_reverse")) { /* a round glow in one channel */
        static const uint8_t kGlow[][2] = { { 0, 255 }, { 20, 237 }, { 38, 214 }, { 56, 187 }, { 110, 93 }, { 136, 51 }, { 161, 18 }, { 181, 0 } };
        o->w = o->h = 256;
        o->format = TEX_R8;
        if (!(o->level[0] = nat_alloc(256 * 256)))
            return 0;
        for (i = 0; i < 256 * 256; i++) {
            double dx = (i & 255) - 128.0, dy = (i >> 8) - 128.0, d = nat_sqrt(dx * dx + dy * dy), t;
            for (j = 0; j + 2 < 8 && kGlow[j + 1][0] < d; j++)
                ;
            t = (d - kGlow[j][0]) / (kGlow[j + 1][0] - kGlow[j][0]);
            o->level[0][i] = (uint8_t)nat_floor(kGlow[j][1] + (kGlow[j + 1][1] - kGlow[j][1]) * (t < 0 ? 0 : t > 1 ? 1 : t) + 0.5);
        }
        return 1;
    }
    for (i = 0; text_after(name, "particle/") && i < sizeof kDots / sizeof *kDots; i++)
        if (text_is(name + 9, kDots[i].name))
            return dot(i, o);
    for (i = 0; text_after(name, "particle/") && i < sizeof kShapes / sizeof *kShapes; i++)
        if (text_is(name + 9, kShapes[i].name))
            return kShapes[i].kind == STRIP ? strip(i, o) : blob(i, o);
    for (i = 0; i < 3; i++) {
        int mine = text_is(name, kRandom[i].name);
        for (k = 0, x = kRandom[i].size; k < kRandom[i].levels; k++, x >>= 1) {
            size_t each = (size_t)x * x;
            if (random.n < at + each * kRandom[i].planes)
                return 0;
            if (mine && !(o->level[k] = nat_alloc(each * 4)))
                return 0;
            for (c = 0; mine && c < kRandom[i].planes; c++)
                plane(&kRandom[i].plane[c], kRandom[i].planes == 1, random.p + at + each * c, o->level[k], x);
            at += each * kRandom[i].planes;
        }
        if (mine) {
            o->w = o->h = kRandom[i].size;
            o->levels = kRandom[i].levels;
            o->flags = 0;
            o->nomip = kRandom[i].levels == 1;
            return 1;
        }
    }
    return 0;
}
