/* base.c - livewall's own small pictures that scenes take from Wallpaper Engine's folder, made in code as in
 * src/scene/base.js (which says how each was measured). */
#include "scene.h"
#include <string.h>
#include "art.h"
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
static const uint8_t kFire2[][4] = { { 0, 255, 255, 255 }, { 2, 255, 255, 255 }, { 3, 0, 0, 0 }, { 21, 0, 0, 0 }, { 22, 52, 33, 16 },
    { 23, 149, 96, 46 }, { 24, 233, 149, 71 }, { 25, 255, 161, 77 }, { 26, 248, 152, 72 }, { 27, 225, 133, 62 }, { 29, 164, 85, 38 },
    { 30, 142, 66, 28 }, { 31, 135, 60, 25 }, { 36, 135, 60, 22 }, { 48, 166, 66, 23 }, { 56, 166, 66, 22 }, { 58, 148, 59, 19 },
    { 61, 101, 40, 13 }, { 62, 79, 31, 10 }, { 63, 32, 12, 4 } };
static const uint8_t kFire3[][4] = { { 0, 18, 10, 10 }, { 8, 26, 6, 6 }, { 11, 36, 5, 5 }, { 13, 54, 6, 6 }, { 16, 102, 10, 10 }, { 18, 127, 14, 14 },
    { 19, 133, 15, 15 }, { 25, 134, 23, 23 }, { 27, 162, 13, 18 }, { 29, 203, 0, 8 }, { 32, 253, 0, 0 }, { 34, 255, 14, 1 }, { 36, 255, 39, 2 },
    { 44, 254, 167, 19 }, { 47, 250, 202, 32 }, { 48, 248, 219, 56 }, { 49, 245, 225, 101 }, { 50, 243, 225, 145 }, { 51, 241, 225, 169 },
    { 52, 244, 215, 108 }, { 53, 250, 204, 34 }, { 54, 251, 206, 39 }, { 56, 252, 212, 64 }, { 61, 254, 236, 167 }, { 63, 255, 243, 200 } };
static const uint8_t kGhostFlame[][4] = { { 0, 0, 0, 0 }, { 12, 2, 0, 1 }, { 13, 44, 6, 26 }, { 15, 164, 22, 99 }, { 16, 209, 28, 126 },
    { 17, 183, 24, 110 }, { 18, 191, 25, 115 }, { 21, 21, 3, 13 }, { 22, 0, 0, 0 }, { 39, 0, 0, 0 }, { 40, 19, 2, 20 }, { 41, 72, 3, 75 },
    { 42, 139, 7, 144 }, { 43, 201, 26, 207 }, { 44, 231, 60, 235 }, { 45, 253, 109, 247 }, { 46, 255, 165, 252 }, { 47, 255, 216, 253 },
    { 48, 223, 226, 252 }, { 49, 216, 255, 255 }, { 51, 77, 255, 255 }, { 52, 25, 244, 255 }, { 53, 0, 220, 247 }, { 54, 0, 183, 206 },
    { 55, 0, 134, 152 }, { 56, 0, 103, 117 }, { 60, 0, 42, 47 }, { 63, 0, 8, 9 } };
static const uint8_t kNeon[][4] = { { 0, 0, 186, 255 }, { 6, 0, 186, 255 }, { 10, 24, 167, 255 }, { 17, 89, 111, 255 }, { 27, 196, 27, 255 },
    { 31, 230, 6, 255 }, { 35, 255, 0, 252 }, { 38, 255, 7, 236 }, { 42, 255, 31, 203 }, { 45, 255, 56, 174 }, { 56, 255, 170, 58 },
    { 60, 255, 205, 24 }, { 63, 255, 224, 5 } };
static const uint8_t kSwamp[][4] = { { 0, 60, 36, 50 }, { 14, 60, 39, 53 }, { 19, 55, 59, 76 }, { 32, 42, 135, 159 }, { 38, 40, 161, 181 },
    { 45, 46, 176, 179 }, { 63, 76, 182, 121 } };
static const uint8_t kSwipeDual[][4] = { { 0, 0, 0, 0 }, { 2, 0, 0, 0 }, { 3, 31, 31, 31 }, { 7, 224, 224, 224 }, { 8, 255, 255, 255 },
    { 9, 255, 255, 255 }, { 10, 0, 0, 0 }, { 11, 0, 0, 0 }, { 12, 245, 245, 245 }, { 15, 226, 226, 226 }, { 20, 183, 183, 183 }, { 34, 45, 45, 45 },
    { 40, 4, 4, 5 }, { 41, 0, 0, 0 }, { 63, 0, 0, 0 } };
static const uint8_t kSwipeWide[][4] = { { 0, 0, 0, 0 }, { 2, 0, 0, 0 }, { 3, 255, 255, 255 }, { 5, 251, 251, 251 }, { 11, 210, 210, 210 },
    { 28, 45, 45, 45 }, { 34, 4, 4, 5 }, { 35, 0, 0, 0 }, { 63, 0, 0, 0 } };
static const uint8_t kHard[][4] = { { 0, 0 }, { 39, 0 }, { 40, 255 }, { 63, 255 } };
static const uint8_t kFerro[][4] = { { 0, 0, 0, 0 }, { 28, 0, 0, 0 }, { 36, 0, 0, 12 }, { 40, 9, 3, 23 }, { 41, 234, 233, 235 }, { 42, 243, 242, 243 },
    { 43, 208, 206, 211 }, { 44, 159, 156, 165 }, { 46, 74, 69, 85 }, { 47, 39, 33, 52 }, { 48, 14, 8, 28 }, { 49, 7, 1, 21 }, { 51, 0, 0, 12 },
    { 56, 0, 0, 0 }, { 63, 0, 0, 1 } };
static const uint8_t kToon[][4] = { { 0, 0 }, { 15, 0 }, { 23, 5 }, { 31, 15 }, { 38, 34 }, { 39, 77 }, { 40, 165 }, { 41, 184 }, { 45, 202 }, { 52, 227 },
    { 59, 246 }, { 63, 253 } };
#define RAMP(name, list, format) { "gradient/" name, list, sizeof list / 4, format }
static const struct { const char *name; const uint8_t (*stop)[4]; uint32_t n; int format; } kRamps[] = {
    RAMP("gradient_iridescent", kIridescent, TEX_RGBA8), RAMP("gradient_rainbow", kRainbow, TEX_RGBA8), RAMP("gradient_ice", kIce, TEX_RGBA8),
    RAMP("gradient_fire", kFire, TEX_RGBA8), 
    RAMP("gradient_fire_2", kFire2, TEX_RGBA8), RAMP("gradient_fire_3", kFire3, TEX_RGBA8), RAMP("gradient_ghost_flame", kGhostFlame, TEX_RGBA8), RAMP("gradient_neon", kNeon, TEX_RGBA8), RAMP("gradient_swamp", kSwamp, TEX_RGBA8), RAMP("gradient_swipe_dual", kSwipeDual, TEX_RGBA8), RAMP("gradient_swipe_wide", kSwipeWide, TEX_RGBA8), RAMP("gradient_toon", kHard, TEX_R8),
    RAMP("gradient_ferro_fluid", kFerro, TEX_RGBA8), RAMP("gradient_toon_smooth", kToon, TEX_R8) };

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
            if (kDots[which].split) { /* red a little to the left, green and blue to the right */
                double by = kDots[which].split / 100.0;
                p[0] = byte_of(dot_curve(c[0], nat_sqrt((dx + by) * (dx + by) + dy * dy)));
                p[1] = p[2] = byte_of(dot_curve(c[0], nat_sqrt((dx - by) * (dx - by) + dy * dy)));
            }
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

static double smooth(double f) { return f * f * (3 - 2 * f); }

/* A light shaft, a beam or a drop: its transparency is a curve across times a curve along. */
static int strip(uint32_t which, OwnPicture *o)
{
    const uint8_t *across = kStripCurve[kShapes[which].curve], *along = across + 33, *rgb = kShapes[which].rgb;
    uint32_t x, y, nc = channels(kShapes[which].format);
    const double *by = kShapes[which].by; /* its width at the top and the bottom, how long it is at the left and the right; or 0 */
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
            double u = (double)x / (o->w - 1), v = (double)y / (o->h - 1), size = by[0] ? by[0] + (by[1] - by[0]) * v : 1;
            double s = (u - 0.5) / size + 0.5, end = by[2] ? by[2] + (by[3] - by[2]) * smooth(s < 0 ? 0 : s > 1 ? 1 : s) : 1;
            uint8_t a = byte_of(s < 0 || s > 1 || v > end ? 0 : curve(across, 33, s) * curve(along, 33, v / end) / mean / size);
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

static double cover_at(const void *with, double d) { return curve(with, 17, d) / 255; }

/* Frame by frame an ellipse with a lumpy brightness, one curve for each channel out from its middle. */
static int blob(uint32_t which, OwnPicture *o)
{
    const double *by = kShapes[which].by, rough = kShapes[which].rough, sig = nat_sqrt(nat_log(1 + rough * rough));
    int kind = kShapes[which].kind, W = kShapes[which].w, H = kShapes[which].h, cols = kShapes[which].columns ? kShapes[which].columns : 1;
    int nc = (int)channels(kShapes[which].format), shape = kind == BLOB ? nc - 1 : 0, w = (int)nat_floor(kShapes[which].fw + 0.5), h = (int)nat_floor(kShapes[which].fh + 0.5);
    int k, x, y, c, n = w * h, seed = kShapes[which].seed, frames = kShapes[which].frames, every = kShapes[which].every;
    float *lumps = nat_alloc((size_t)n * sizeof *lumps);
    double *work = nat_alloc((size_t)(w + SIDE * SIDE * 2) * sizeof *work);
    uint8_t *px;
    struct Art *art = kShapes[which].art ? art_open(kShapes[which].art, seed) : NULL;
    int ok = pixels(which, o) && lumps && work && (art || !kShapes[which].art);
    if (ok && kShapes[which].columns) {
        ok = (o->frames = nat_alloc((size_t)frames * sizeof *o->frames)) != NULL;
        o->frame_count = (uint32_t)frames;
        o->frame_w = (float)kShapes[which].fw;
        o->frame_h = (float)kShapes[which].fh;
    }
    px = o->level[0];
    for (k = 0; ok && k < frames; k++) {
        const int16_t *here = kBlobFrame[kShapes[which].frame + k / every], *next = k % every ? here + 6 : here;
        double f[6], part = (double)(k % every) / every;
        double left = k % cols * kShapes[which].fw, top = k / cols * kShapes[which].fh, m = 0, q = 0, sd, si, co;
        double cx, cy, s1, s2, gain;
        int x0 = (int)nat_floor(left + 0.5), y0 = (int)nat_floor(top + 0.5);
        for (c = 0; c < 6; c++)
            f[c] = here[c] / 1000.0 + (next[c] / 1000.0 - here[c] / 1000.0) * part;
        cx = f[0], cy = f[1], s1 = f[3], s2 = f[4], gain = f[5];
        if (o->frames) {
            TexFrame *t = &o->frames[k];
            t->time = (float)kShapes[which].time;
            t->x = (float)left;
            t->y = (float)top;
            t->w = o->frame_w;
            t->h = o->frame_h;
        }
        if (art) {
            const uint8_t(*of)[17] = &kBlobCurve[kShapes[which].curve];
            ArtFrame a = { px + ((size_t)y0 * W + x0) * nc, W, held(w, 1, W - x0), held(h, 1, H - y0), nc, k, frames, cx, cy, f[2], s1, s2, gain, of[shape][2],
                { of[0][4], of[nc > 2][4], of[nc > 2 ? 2 : 0][4] }, cover_at, of[shape], lumps };
            art_frame(art, &a);
            continue;
        }
        noise(lumps, w, h, k * 0.25, seed, work, work + w);
        for (x = 0; x < n; x++) {
            m += lumps[x];
            q += (double)lumps[x] * lumps[x];
        }
        m /= n;
        sd = q / n - m * m;
        sd = nat_sqrt(sd > 1e-6 ? sd : 1e-6);
        nat_sincos(f[2], &si, &co);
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
    art_close(art);
    nat_free(lumps);
    nat_free(work);
    return ok;
}

/* ---- shapes, strokes and cells (baseField, baseDraw and baseCells in base.js: the same sums in the same order) ---- */

static double stops(Stops c, double d)
{
    const int16_t *p = kStop + c.at;
    double t;
    uint32_t n = c.n;
    if (n < 2)
        return p[1];
    for (; n > 2 && p[2] < d; n--)
        p += 2;
    t = (d - p[0]) / (p[2] - p[0]);
    return p[1] + (p[3] - p[1]) * (t < 0 ? 0 : t > 1 ? 1 : t);
}

static double size_of(double v) { return v < 0 ? -v : v; }

static int blank(OwnPicture *o, uint32_t w, uint32_t h, int format, int flags)
{
    o->w = w;
    o->h = h;
    o->format = format;
    o->flags = flags;
    o->nomip = 0;
    return (o->level[0] = nat_alloc((size_t)w * h * channels(format))) != NULL;
}

static int field(uint32_t which, OwnPicture *o)
{
    const double *f = kFields[which].field, *m = kFields[which].by, pi = 3.14159265358979323846, part = f[0] < 0 ? 2 * pi / -f[0] : 1;
    const uint8_t *round = kFields[which].around >= 0 ? kAround[kFields[which].around] : NULL;
    uint32_t x, y, c, nc = kFields[which].channels;
    double co, si, v[4];
    uint8_t *px;
    if (!blank(o, kFields[which].w, kFields[which].h, kFields[which].format, kFields[which].flags))
        return 0;
    nat_sincos(f[1], &si, &co);
    px = o->level[0];
    for (y = 0; y < o->h; y++)
        for (x = 0; x < o->w; x++, px += nc) {
            double X = (x + 0.5) / o->w * 2 - 1 - f[3], Y = (y + 0.5) / o->h * 2 - 1 - f[4], u = X * co + Y * si, w = (Y * co - X * si) / f[2];
            double r = nat_sqrt(u * u + w * w), a = round || f[0] < 0 ? nat_atan2(w, u) : 0, d, by = 1;
            if (f[0] == 0)
                d = size_of(u);
            else if (f[0] == 2)
                d = r;
            else if (f[0] > 0)
                d = nat_pow(nat_pow(size_of(u), f[0]) + nat_pow(size_of(w), f[0]), 1 / f[0]);
            else {
                double s, t = a - nat_floor(a / part + 0.5) * part;
                nat_sincos(t, &s, &t);
                d = r * t;
            }
            d *= 1000;
            if (round) {
                double p = (a / (2 * pi) + 1) * 64, k = nat_floor(p);
                uint32_t i = (uint32_t)k;
                by = (round[i & 63] + ((double)round[(i + 1) & 63] - round[i & 63]) * (p - k)) / 100;
            }
            for (c = 0; c < nc; c++)
                v[c] = stops(kFields[which].curve[c], d) * (kFields[which].curve[c].n > 1 ? by : 1);
            if (kFields[which].lean.n) {
                double q = stops(kFields[which].lean, d), e = r > 1e-6 ? r : 1e-6;
                double dx = f[0] == 0 ? u > 0 ? 1 : u < 0 ? -1 : 0 : u / e, dy = f[0] == 0 ? 0 : w / e;
                v[1] = 128 + q * (m[0] * dx + m[1] * dy);
                v[3] = 128 + q * (m[2] * dx + m[3] * dy);
            }
            for (c = 0; c < nc; c++)
                px[c] = byte_of(v[c]);
        }
    return 1;
}

typedef struct { /* what a frame is drawn on */
    double *light, big;
    int w, h, turn, frame, seed;
} Paper;

static double chance(Paper *p) { return hash3(p->turn++, 0, p->frame, p->seed) * 0.5 + 0.5; }

static double least(double a, double b) { return a < b ? a : b; }
static double most(double a, double b) { return a > b ? a : b; }

/* The pixels a mark can reach: the box around it, and how soft its edge is. */
typedef struct { int x0, y0, x1, y1; double soft; } Box;

static Box box(const Paper *p, double ax, double ay, double bx, double by, double reach, double soft)
{
    Box b;
    double r;
    b.soft = most(soft, 1.5);
    r = reach + b.soft;
    b.x0 = (int)most(0, nat_floor(least(ax, bx) - r));
    b.y0 = (int)most(0, nat_floor(least(ay, by) - r));
    b.x1 = (int)least(p->w - 1, -nat_floor(-most(ax, bx) - r));
    b.y1 = (int)least(p->h - 1, -nat_floor(-most(ay, by) - r));
    return b;
}

static void mark(Paper *p, int x, int y, double away, double soft, double v)
{
    double t = 0.5 - away / soft, *l = &p->light[y * p->w + x];
    if (t <= 0)
        return;
    t = smooth(t < 1 ? t : 1);
    if (v < 0)
        *l *= 1 - t * -v / 255;
    else if (t * v > *l)
        *l = t * v;
}

static double across(const Paper *p, double x) { return p->w / 2.0 + x * p->big; }
static double down(const Paper *p, double y) { return p->h / 2.0 + y * p->big; }

static void stroke(Paper *p, double ax, double ay, double bx, double by, double wa, double wb, double soft, double v)
{
    double dx, dy, q;
    Box b;
    int x, y;
    ax = across(p, ax), ay = down(p, ay), bx = across(p, bx), by = down(p, by);
    wa *= p->big;
    wb *= p->big;
    dx = bx - ax, dy = by - ay, q = dx * dx + dy * dy;
    b = box(p, ax, ay, bx, by, most(wa, wb), soft * p->big);
    for (y = b.y0; y <= b.y1; y++)
        for (x = b.x0; x <= b.x1; x++) {
            double X = x + 0.5, Y = y + 0.5, t = q > 0 ? most(0, least(1, ((X - ax) * dx + (Y - ay) * dy) / q)) : 0, ex = X - ax - dx * t, ey = Y - ay - dy * t;
            mark(p, x, y, nat_sqrt(ex * ex + ey * ey) - (wa + (wb - wa) * t), b.soft, v);
        }
}

static void ring(Paper *p, const double *a)
{
    double cx = across(p, a[0]), cy = down(p, a[1]), r = a[2] * p->big, half = a[3] * p->big;
    Box b = box(p, cx, cy, cx, cy, r + half, a[4] * p->big);
    int x, y;
    for (y = b.y0; y <= b.y1; y++)
        for (x = b.x0; x <= b.x1; x++) {
            double X = x + 0.5 - cx, Y = y + 0.5 - cy, at;
            if (a[7] - a[6] < 360) {
                at = nat_atan2(Y, X) / (3.14159265358979323846 / 180);
                while (at < a[6])
                    at += 360;
                if (at > a[7])
                    continue;
            }
            mark(p, x, y, size_of(nat_sqrt(X * X + Y * Y) - r) - half, b.soft, a[5]);
        }
}

static void bolt(Paper *p, const double *a)
{
    enum { PARTS = 24 };
    double px = a[0], py = a[1], from = 0, to = chance(p) * 2 - 1, lx = a[2] - a[0], ly = a[3] - a[1], len = nat_sqrt(lx * lx + ly * ly);
    int j;
    for (j = 1; j <= PARTS; j++) {
        double t = (double)j / PARTS, f = (j & 3) / 4.0, off = 0, qx, qy;
        if (!(j & 3)) {
            from = to;
            to = chance(p) * 2 - 1;
        }
        if (j < PARTS)
            off = a[4] * (from + (to - from) * f + (chance(p) - 0.5) * 0.7);
        qx = a[0] + lx * t - ly / len * off;
        qy = a[1] + ly * t + lx / len * off;
        stroke(p, px, py, qx, qy, a[5], a[5], a[6], a[7]);
        px = qx;
        py = qy;
    }
}

static void polygon(Paper *p, const double *a)
{
    double px[24], py[24], x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    int m = (int)a[1], j, k, x, y;
    Box b;
    if (m > 24)
        m = 24;
    for (j = 0; j < m; j++) {
        px[j] = across(p, a[2 + j * 2]);
        py[j] = down(p, a[3 + j * 2]);
        x0 = least(x0, px[j]), x1 = most(x1, px[j]), y0 = least(y0, py[j]), y1 = most(y1, py[j]);
    }
    b = box(p, x0, y0, x1, y1, 0, 0);
    for (y = b.y0; y <= b.y1; y++)
        for (x = b.x0; x <= b.x1; x++) {
            double X = x + 0.5, Y = y + 0.5, d = 1e9;
            int inside = 0;
            for (j = 0, k = m - 1; j < m; k = j++) {
                double dx = px[k] - px[j], dy = py[k] - py[j], t = most(0, least(1, ((X - px[j]) * dx + (Y - py[j]) * dy) / (dx * dx + dy * dy)));
                double ex = X - px[j] - dx * t, ey = Y - py[j] - dy * t;
                d = least(d, ex * ex + ey * ey);
                if ((py[j] > Y) != (py[k] > Y) && X < dx * (Y - py[j]) / dy + px[j])
                    inside = !inside;
            }
            mark(p, x, y, inside ? -nat_sqrt(d) : nat_sqrt(d), b.soft, a[0]);
        }
}

/* The strokes that are many of a kind. */
static void many(Paper *p, int op, const double *a)
{
    const double pi = 3.14159265358979323846, rad = pi / 180;
    int j, q, n = (int)a[0];
    double co, si, c2, s2;
    for (j = 0; j < n; j++) {
        if (op == DRAW_SPARKS) {
            double at = chance(p) * 2 * pi, r = a[3] * nat_sqrt(chance(p)), z = chance(p), size = a[4] * (0.3 + 0.7 * z * z), x, y;
            nat_sincos(at, &si, &co);
            x = a[1] + r * co, y = a[2] + r * si;
            stroke(p, x, y, x, y, size, size, a[5], a[6]);
        } else if (op == DRAW_STREAKS) {
            double at = chance(p) * 2 * pi, r = a[1] * nat_sqrt(chance(p)), z = chance(p), half = a[2] * (0.4 + 0.6 * chance(p)), x, y;
            nat_sincos(at, &si, &co);
            x = r * co, y = r * si;
            stroke(p, x, y - half, x, y + half, a[3] * 0.4, a[3], a[4], a[5] * (0.2 + 0.8 * z * z));
        } else if (op == DRAW_RUNES) {
            nat_sincos(2 * pi * j / n, &si, &co);
            for (q = 0; q < 3; q++) {
                double u = nat_floor(chance(p) * 3) - 1, v = nat_floor(chance(p) * 3) - 1, U = u, V = v;
                if (chance(p) < 0.5)
                    V = v > 0 ? -1 : 1;
                else
                    U = u > 0 ? -1 : 1;
#define SPOT(u, v) co * (a[1] + (v) * a[2]) - si * (u) * a[2] * 0.6, si * (a[1] + (v) * a[2]) + co * (u) * a[2] * 0.6
                stroke(p, SPOT(u, v), SPOT(U, V), a[3], a[3], 0, a[4]);
#undef SPOT
            }
        } else if (op == DRAW_RAYS) {
            double at = (a[3] + a[4] * (j + (a[9] != 0 ? chance(p) - 0.5 : 0)) / a[0]) * rad, far = a[6] + (a[5] - a[6]) * a[9] / 100 * chance(p);
            nat_sincos(at, &si, &co);
            stroke(p, a[1] + co * a[5], a[2] + si * a[5], a[1] + co * far, a[2] + si * far, a[7], 0, a[8], a[10]);
        } else {
            nat_sincos((a[2] + 360.0 * j / n) * rad, &si, &co);
            nat_sincos((a[2] + 360 * (j + a[3]) / n) * rad, &s2, &c2);
            stroke(p, a[1] * co, a[1] * si, a[1] * c2, a[1] * s2, a[4], a[4], a[5], a[6]);
        }
    }
}

static int drawn(uint32_t which, OwnPicture *o)
{
    int k, x, y, i, n = kDrawn[which].frames, cols = kDrawn[which].columns ? kDrawn[which].columns : 1, nc = (int)channels(kDrawn[which].format);
    const double *a = kDraw + kDrawn[which].at;
    Paper p;
    int ok = blank(o, kDrawn[which].w, kDrawn[which].h, kDrawn[which].format, kDrawn[which].flags);
    p.w = (int)kDrawn[which].fw;
    p.h = (int)kDrawn[which].fh;
    p.seed = kDrawn[which].seed;
    p.light = nat_alloc((size_t)p.w * p.h * sizeof *p.light);
    ok = ok && p.light;
    if (ok && kDrawn[which].columns) {
        ok = (o->frames = nat_alloc((size_t)n * sizeof *o->frames)) != NULL;
        o->frame_count = (uint32_t)n;
        o->frame_w = (float)kDrawn[which].fw;
        o->frame_h = (float)kDrawn[which].fh;
    }
    for (k = 0; ok && k < n; k++) {
        double left = k % cols * kDrawn[which].fw, top = k / cols * kDrawn[which].fh;
        int x0 = (int)nat_floor(left + 0.5), y0 = (int)nat_floor(top + 0.5);
        if (o->frames) {
            TexFrame *t = &o->frames[k];
            t->time = (float)kDrawn[which].time;
            t->x = (float)left;
            t->y = (float)top;
            t->w = o->frame_w;
            t->h = o->frame_h;
        }
        p.big = (p.w < p.h ? p.w : p.h) / 2.0 / 1000 * (kDrawn[which].grow ? (k + 1.0) / n : 1);
        p.frame = k;
        p.turn = 0;
        memset(p.light, 0, (size_t)p.w * p.h * sizeof *p.light);
        for (i = 0; i < kDrawn[which].n;) {
            const double *b = a + i + 1;
            int op = (int)a[i];
            i += 1 + (op == DRAW_POLY ? 2 + (int)b[1] * 2 : kDrawArgs[op]);
            if (op == DRAW_DOT)
                stroke(&p, b[0], b[1], b[0], b[1], b[2], b[2], b[3], b[4]);
            else if (op == DRAW_LINE)
                stroke(&p, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
            else if (op == DRAW_RING)
                ring(&p, b);
            else if (op == DRAW_BOLT)
                bolt(&p, b);
            else if (op == DRAW_POLY)
                polygon(&p, b);
            else
                many(&p, op, b);
        }
        for (y = 0; y < p.h && y0 + y < (int)o->h; y++)
            for (x = 0; x < p.w && x0 + x < (int)o->w; x++) {
                uint8_t *q = o->level[0] + ((size_t)(y0 + y) * o->w + x0 + x) * nc;
                if (nc == 4)
                    memcpy(q, kDrawn[which].rgb, 3);
                else if (nc == 2)
                    q[0] = 255;
                q[nc - 1] = byte_of(p.light[y * p.w + x]);
            }
    }
    nat_free(p.light);
    return ok;
}

/* Plain, noise and cell pictures. */
enum { PLAIN, SPREAD, FUR, FUR_CELLS, NEAR, LINES };
static const struct { const char *name; uint16_t size; uint8_t kind, cells, nomip, rgba[4]; int16_t seed; } kCells[] = {
    { "util/noflow", 32, PLAIN, 0, 1, { 127, 127, 0, 255 }, 0 }, { "util/flatnormal", 16, PLAIN, 0, 1, { 255, 126, 0, 127 }, 0 },
    { "util/uniform_256", 256, SPREAD, 0, 0, { 0, 0, 0, 0 }, 301 }, { "util/fur", 128, FUR, 0, 1, { 0, 0, 0, 0 }, 302 },
    { "util/fur_voronoi", 256, FUR_CELLS, 32, 1, { 0, 0, 0, 255 }, 303 }, { "pattern/voronoi", 256, NEAR, 6, 0, { 0, 0, 0, 255 }, 304 },
    { "pattern/voronoi_local", 256, LINES, 6, 0, { 0, 0, 0, 255 }, 304 } };

static double share(int32_t x, int32_t y, int32_t z, int32_t seed) { return hash3(x, y, z, seed) * 0.5 + 0.5; }

static int cells(uint32_t which, OwnPicture *o)
{
    static const int16_t kFur[][2] = { { 0, 0 }, { 100, 17 }, { 250, 26 }, { 500, 94 }, { 750, 218 }, { 900, 240 }, { 1000, 255 } };
    int kind = kCells[which].kind, size = kCells[which].size, n = kCells[which].cells, seed = kCells[which].seed, x, y, c, i, j;
    double side = n ? (double)size / n : 1;
    uint8_t *p;
    if (!blank(o, (uint32_t)size, (uint32_t)size, kind == FUR ? TEX_R8 : TEX_RGBA8, 0))
        return 0;
    o->nomip = kCells[which].nomip;
    p = o->level[0];
    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++, p += kind == FUR ? 1 : 4) {
            double best = 1e9, next = 1e9, g;
            int gx = 0, gy = 0, cx = (int)((x + 0.5) / side), cy = (int)((y + 0.5) / side);
            if (kind == FUR) {
                double u = share(x, y, 0, seed) * 1000;
                for (i = 0; i < 5 && kFur[i + 1][0] < u; i++)
                    ;
                *p = byte_of(kFur[i][1] + (kFur[i + 1][1] - kFur[i][1]) * (u - kFur[i][0]) / (kFur[i + 1][0] - kFur[i][0]));
                continue;
            }
            memcpy(p, kCells[which].rgba, 4);
            for (c = 0; kind == SPREAD && c < 4; c++)
                p[c] = byte_of(share(x, y, c, seed) * 510 - 255);
            if (!n)
                continue;
            for (j = cy - 2; j <= cy + 2; j++)
                for (i = cx - 2; i <= cx + 2; i++) {
                    int wx = (i + n) % n, wy = (j + n) % n;
                    double dx = (i + share(wx, wy, 0, seed)) * side - x - 0.5, dy = (j + share(wx, wy, 1, seed)) * side - y - 0.5, d = nat_sqrt(dx * dx + dy * dy);
                    if (d < best) {
                        next = best;
                        best = d;
                        gx = wx;
                        gy = wy;
                    } else if (d < next)
                        next = d;
                }
            if (kind == FUR_CELLS) {
                double edge = least(1, (next - best) / 5);
                p[0] = byte_of(220 * edge * (1 - best / 14));
                p[1] = byte_of(85 + 85 * share(gx, gy, 2, seed) * (0.5 + 0.5 * edge));
                p[2] = byte_of(235 * share(gx, gy, 3, seed));
            } else {
                g = kind == NEAR ? best * 3.2 : 230 * nat_pow(most(0, 1 - (next - best) / 16), 2.2);
                p[0] = p[1] = p[2] = byte_of(g);
            }
        }
    return 1;
}

int base_picture(const char *name, Bytes random, OwnPicture *o)
{
    uint32_t i, k, x, c, j;
    size_t at = 0;
    int away, white = text_is(name, "util/white");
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
    if ((away = text_is(name, "gradient/blend_gradient_reverse")) != 0 || text_is(name, "gradient/blend_gradient")) { /* a round glow in one channel, or its opposite */
        static const uint8_t kGlows[2][9][2] = { { { 0, 0 }, { 20, 18 }, { 38, 40 }, { 56, 67 }, { 80, 108 }, { 110, 160 }, { 136, 203 }, { 161, 235 }, { 181, 254 } },
            { { 0, 255 }, { 20, 237 }, { 38, 214 }, { 56, 187 }, { 110, 93 }, { 136, 51 }, { 161, 18 }, { 181, 0 }, { 255, 0 } } };
        const uint8_t (*kGlow)[2] = kGlows[away];
        o->w = o->h = 256;
        o->format = TEX_R8;
        if (!(o->level[0] = nat_alloc(256 * 256)))
            return 0;
        for (i = 0; i < 256 * 256; i++) {
            double dx = (i & 255) - 128.0, dy = (i >> 8) - 128.0, d = nat_sqrt(dx * dx + dy * dy), t;
            for (j = 0; j + 2 < 9 && kGlow[j + 1][0] < d; j++)
                ;
            t = (d - kGlow[j][0]) / (kGlow[j + 1][0] - kGlow[j][0]);
            o->level[0][i] = (uint8_t)nat_floor(kGlow[j][1] + (kGlow[j + 1][1] - kGlow[j][1]) * (t < 0 ? 0 : t > 1 ? 1 : t) + 0.5);
        }
        return 1;
    }
    for (i = 0; text_after(name, "particle/") && i < sizeof kDots / sizeof *kDots; i++)
        if (text_is(name + 9, kDots[i].name))
            return dot(i, o);
    for (i = 0; i < sizeof kShapes / sizeof *kShapes; i++)
        if (text_is(name, kShapes[i].name))
            return kShapes[i].kind == STRIP ? strip(i, o) : blob(i, o);
    for (i = 0; i < sizeof kFields / sizeof *kFields; i++)
        if (text_is(name, kFields[i].name))
            return field(i, o);
    for (i = 0; i < sizeof kDrawn / sizeof *kDrawn; i++)
        if (text_is(name, kDrawn[i].name))
            return drawn(i, o);
    for (i = 0; i < sizeof kCells / sizeof *kCells; i++)
        if (text_is(name, kCells[i].name))
            return cells(i, o);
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
