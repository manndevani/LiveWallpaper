/* base.c - livewall's own small pictures that scenes take from Wallpaper Engine's folder, made in code as in
 * src/scene/base.js (which says how each was measured). The particles' pictures come with the particles. */
#include "scene.h"
#include <string.h>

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

int base_picture(const char *name, Bytes random, uint8_t *level[8], uint32_t *w, uint32_t *h, uint32_t *levels, int *format, int *flags, int *nomip)
{
    uint32_t i, k, x, c, j;
    size_t at = 0;
    int white = text_is(name, "util/white");
    *levels = 1;
    *format = TEX_RGBA8;
    *flags = TEX_CLAMP;
    *nomip = 1;
    if (white || text_is(name, "util/black")) {
        *w = *h = 32;
        *flags = *nomip = 0;
        if (!(level[0] = nat_alloc(32 * 32 * 4)))
            return 0;
        for (i = 0; i < 32 * 32 * 4; i++)
            level[0][i] = white || (i & 3) == 3 ? 255 : 0;
        return 1;
    }
    for (i = 0; i < sizeof kRamps / sizeof *kRamps; i++) {
        uint32_t per = kRamps[i].format == TEX_R8 ? 1 : 4;
        if (!text_is(name, kRamps[i].name))
            continue;
        *w = 64;
        *h = 2;
        *format = kRamps[i].format;
        if (!(level[0] = nat_alloc(64 * 2 * 4)))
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
                level[0][x * per + c] = level[0][(64 + x) * per + c] = v;
            }
        }
        return 1;
    }
    if (text_is(name, "gradient/blend_gradient_reverse")) { /* a round glow in one channel */
        static const uint8_t kGlow[][2] = { { 0, 255 }, { 20, 237 }, { 38, 214 }, { 56, 187 }, { 110, 93 }, { 136, 51 }, { 161, 18 }, { 181, 0 } };
        *w = *h = 256;
        *format = TEX_R8;
        if (!(level[0] = nat_alloc(256 * 256)))
            return 0;
        for (i = 0; i < 256 * 256; i++) {
            double dx = (i & 255) - 128.0, dy = (i >> 8) - 128.0, d = nat_sqrt(dx * dx + dy * dy), t;
            for (j = 0; j + 2 < 8 && kGlow[j + 1][0] < d; j++)
                ;
            t = (d - kGlow[j][0]) / (kGlow[j + 1][0] - kGlow[j][0]);
            level[0][i] = (uint8_t)nat_floor(kGlow[j][1] + (kGlow[j + 1][1] - kGlow[j][1]) * (t < 0 ? 0 : t > 1 ? 1 : t) + 0.5);
        }
        return 1;
    }
    for (i = 0; i < 3; i++) {
        int mine = text_is(name, kRandom[i].name);
        for (k = 0, x = kRandom[i].size; k < kRandom[i].levels; k++, x >>= 1) {
            size_t each = (size_t)x * x;
            if (random.n < at + each * kRandom[i].planes)
                return 0;
            if (mine && !(level[k] = nat_alloc(each * 4)))
                return 0;
            for (c = 0; mine && c < kRandom[i].planes; c++)
                plane(&kRandom[i].plane[c], kRandom[i].planes == 1, random.p + at + each * c, level[k], x);
            at += each * kRandom[i].planes;
        }
        if (mine) {
            *w = *h = kRandom[i].size;
            *levels = kRandom[i].levels;
            *flags = 0;
            *nomip = kRandom[i].levels == 1;
            return 1;
        }
    }
    return 0;
}
