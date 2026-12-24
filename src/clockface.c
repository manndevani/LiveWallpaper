/* clockface.c - see clockface.h. */
#ifdef _WIN32
#include "common.h"
#include <xmmintrin.h>
static float fsqrt(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); }
void *clock_alloc(unsigned long long n) { return mem_alloc((SIZE_T)n); }
void clock_free(void *p) { mem_free(p); }
#else
#include <stdlib.h>
#include <string.h>
static float fsqrt(float x) { return __builtin_sqrtf(x); }
void *clock_alloc(unsigned long long n) { return calloc(1, (size_t)n); }
void clock_free(void *p) { free(p); }
#endif
#include "clockface.h"

/* How each style looks. Sizes are in thousandths of the screen's shorter side
   at 100 %, places in thousandths of the screen. */
static const struct {
    int size;       /* the digits' font size; the dial's width for Hands */
    int date;       /* the date's font size */
    int x, y;       /* where it is until the user moves it */
} kStyle[CLOCK_STYLES] = {
    {0, 0, 0, 0},
    {200, 34, 500, 180},  /* Bold */
    {200, 32, 120, 360},  /* Thin */
    {380, 0, 500, 420},   /* Hands */
    {72, 25, 900, 90},    /* Small */
};

#define EDGE 20             /* thousandths of the shorter side kept free at the screen's edge */
#define WHITE_A 0.95f
#define SHADOW_A 0.42f     /* the soft, wide shadow */
#define EDGE_A 0.50f       /* a narrow one that keeps thin letters readable on white */
#define ORANGE_R 255
#define ORANGE_G 159
#define ORANGE_B 67

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int iclamp(int v, int lo, int hi) { return v > hi ? imax(hi, lo) : v < lo ? lo : v; }

typedef struct {
    unsigned char *white, *orange;
    int w, h;
} Ink;

static void put_text(Ink *k, const ClockText *t, int x, int y)
{
    int i, j;
    for (j = imax(0, -y); j < t->h && y + j < k->h; j++)
        for (i = imax(0, -x); i < t->w && x + i < k->w; i++) {
            unsigned char *d = &k->white[(y + j) * k->w + x + i], c = t->px[j * t->w + i];
            if (c > *d)
                *d = c;
        }
}

/* A line with round ends and edges blended over one pixel. */
static void put_line(unsigned char *plane, int w, int h, float x0, float y0, float x1, float y1, float r, float a)
{
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    int l = imax(0, (int)((x0 < x1 ? x0 : x1) - r - 2)), t = imax(0, (int)((y0 < y1 ? y0 : y1) - r - 2));
    int rt = imin(w, (int)((x0 > x1 ? x0 : x1) + r + 3)), b = imin(h, (int)((y0 > y1 ? y0 : y1) + r + 3));
    int i, j;
    for (j = t; j < b; j++)
        for (i = l; i < rt; i++) {
            float px = i + 0.5f - x0, py = j + 0.5f - y0, u = len2 > 0 ? (px * dx + py * dy) / len2 : 0, c;
            u = u < 0 ? 0 : u > 1 ? 1 : u;
            px -= u * dx;
            py -= u * dy;
            c = r + 0.5f - fsqrt(px * px + py * py);
            c = (c < 0 ? 0 : c > 1 ? 1 : c) * a * 255.0f + 0.5f;
            if (c > plane[j * w + i])
                plane[j * w + i] = (unsigned char)c;
        }
}

/* One pass of a box blur along each row, written turned on its side: twice
   gives back the picture the right way round. */
static void blur_turn(const unsigned char *in, unsigned char *out, int w, int h, int r)
{
    int i, j, n = 2 * r + 1;
    for (j = 0; j < h; j++) {
        const unsigned char *row = in + (long long)j * w;
        int sum = 0;
        for (i = 0; i <= r && i < w; i++)
            sum += row[i];
        for (i = 0; i < w; i++) {
            out[(long long)i * h + j] = (unsigned char)(sum / n);
            if (i + r + 1 < w) sum += row[i + r + 1];
            if (i - r >= 0) sum -= row[i - r];
        }
    }
}

/* The hands and marks of a dial of this diameter. */
static void dial(Ink *k, float cx, float cy, float dia, const ClockLook *l)
{
    /* One 60th of a turn: sine and cosine are carried on from it. */
    static const float ks = 0.10452846f, kc = 0.99452190f;
    float s[60], c[60], R = dia / 2, u = R / 94.0f;
    int i, a;
    s[0] = 0;
    c[0] = 1;
    for (i = 1; i < 60; i++) {
        s[i] = s[i - 1] * kc + c[i - 1] * ks;
        c[i] = c[i - 1] * kc - s[i - 1] * ks;
    }
    for (i = 0; i < 60; i++) {
        float r = i % 5 ? 0.4f * u : 1.0f * u, in = i % 5 ? 91 * u : 84 * u;
        if (r < 0.5f)
            r = 0.5f; /* never thinner than a pixel */
        put_line(k->white, k->w, k->h, cx + s[i] * (R - r), cy - c[i] * (R - r), cx + s[i] * in, cy - c[i] * in, r, i % 5 ? 0.5f : 1.0f);
    }
    /* The hour hand moves on every 12 minutes, which is one of the 60 steps. */
    a = (l->hour % 12) * 5 + l->minute / 12;
    put_line(k->white, k->w, k->h, cx, cy, cx + s[a] * 46 * u, cy - c[a] * 46 * u, 2.5f * u, 1);
    a = l->minute % 60;
    put_line(k->white, k->w, k->h, cx, cy, cx + s[a] * 72 * u, cy - c[a] * 72 * u, 1.7f * u, 1);
    a = l->second % 60;
    put_line(k->orange, k->w, k->h, cx - s[a] * 14 * u, cy + c[a] * 14 * u, cx + s[a] * 80 * u, cy - c[a] * 80 * u,
             0.6f * u < 0.6f ? 0.6f : 0.6f * u, 1);
    put_line(k->orange, k->w, k->h, cx, cy, cx, cy, 3.6f * u, 1);
}

void clock_place(const ClockLook *l, int *x, int *y)
{
    int st = l->style > CLOCK_OFF && l->style < CLOCK_STYLES ? l->style : CLOCK_BOLD;
    *x = l->x >= 0 && l->x <= 1000 ? l->x : kStyle[st].x;
    *y = l->y >= 0 && l->y <= 1000 ? l->y : kStyle[st].y;
}

int clock_face(const ClockLook *l, int sw, int sh, ClockTextFn text, void *ctx, ClockPic *out)
{
    int side = imin(sw, sh), size, date, pad, blur, w = 0, h = 0, n = 0, i, x, y, align, edge;
    struct { ClockText t; int y; } line[3];
    unsigned char *mem;
    long long px;
    Ink k;
    float R = 0;

    memset(out, 0, sizeof *out);
    memset(line, 0, sizeof line);
    if (l->style <= CLOCK_OFF || l->style >= CLOCK_STYLES || side < 40 || sw > 32767 || sh > 32767)
        return 0;
    size = imax(8, (int)((long long)side * kStyle[l->style].size * l->size / 100000));
    date = imax(5, (int)((long long)side * kStyle[l->style].date * l->size / 100000));
    clock_place(l, &x, &y);
    /* Lines keep to the side of the screen the clock is on. */
    align = x < 333 ? 0 : x > 667 ? 2 : 1;

#define LINE(what, weight, px_, gap)                                    \
    do {                                                                \
        if (!text(ctx, what, weight, px_, &line[n].t))                  \
            goto fail;                                                  \
        h += (n ? (gap) : 0) + line[n].t.cap;                           \
        line[n].y = h; /* the row it stands on */                       \
        w = imax(w, line[n].t.w);                                       \
        n++;                                                            \
    } while (0)

    switch (l->style) {
    case CLOCK_BOLD:
        LINE(CLOCK_DATE, CLOCK_SEMIBOLD, date, 0);
        LINE(CLOCK_TIME, CLOCK_SEMIBOLD, size, size * 17 / 100);
        break;
    case CLOCK_THIN:
        LINE(CLOCK_HOUR, CLOCK_LIGHT, size, 0);
        LINE(CLOCK_MINUTE, CLOCK_LIGHT, size, size * 15 / 100);
        LINE(CLOCK_DATE_SHORT, CLOCK_REGULAR, date, size * 22 / 100);
        break;
    case CLOCK_SMALL:
        LINE(CLOCK_TIME, CLOCK_REGULAR, size, 0);
        LINE(CLOCK_DATE, CLOCK_REGULAR, date, size * 28 / 100);
        break;
    default:
        w = h = size;
        R = (float)size;
    }

    blur = imax(1, imin(side / 90, imax(size, date) / 14));
    pad = 2 * blur + 2 + (R > 0 ? 0 : date / 2); /* room for the shadow and for tails below the last line */
    out->cx = out->cy = pad;
    out->cw = w;
    out->ch = h;
    k.w = out->w = w + 2 * pad;
    k.h = out->h = h + 2 * pad;
    px = (long long)k.w * k.h;
    mem = (unsigned char *)clock_alloc((unsigned long long)px * 5);
    out->px = (unsigned *)clock_alloc((unsigned long long)px * 4);
    if (!mem || !out->px) {
        clock_free(mem);
        goto fail;
    }
    k.white = mem;
    k.orange = mem + px;
    if (R > 0)
        dial(&k, pad + R / 2, pad + R / 2, R, l);
    for (i = 0; i < n; i++)
        put_text(&k, &line[i].t, pad + (align == 0 ? 0 : align == 2 ? w - line[i].t.w : (w - line[i].t.w) / 2),
                 pad + line[i].y - line[i].t.base);

    { /* a soft shadow, so it can be read on a bright wallpaper too */
        unsigned char *a = mem + 2 * px, *b = mem + 3 * px, *c = mem + 4 * px;
        int tight = imax(1, imin(blur / 3, side / 540));
        long long p;
        for (p = 0; p < px; p++)
            a[p] = c[p] = k.white[p] > k.orange[p] ? k.white[p] : k.orange[p];
        for (i = 0; i < 2; i++) {
            blur_turn(a, b, k.w, k.h, blur);
            blur_turn(b, a, k.h, k.w, blur);
        }
        blur_turn(c, b, k.w, k.h, tight);
        blur_turn(b, c, k.h, k.w, tight);
        for (p = 0; p < px; p++) {
            float sh_ = p >= k.w ? a[p - k.w] / 255.0f * SHADOW_A : 0, e = c[p] / 255.0f * EDGE_A; /* the soft one a pixel lower */
            float wa = k.white[p] / 255.0f * WHITE_A, oa = k.orange[p] / 255.0f, r, g, bl, al;
            sh_ = sh_ + e - sh_ * e;
            if (!k.white[p] && !k.orange[p] && sh_ <= 0)
                continue;
            al = sh_ * (1 - wa) + wa;
            r = g = bl = wa * 255.0f;
            r = r * (1 - oa) + ORANGE_R * oa;
            g = g * (1 - oa) + ORANGE_G * oa;
            bl = bl * (1 - oa) + ORANGE_B * oa;
            al = al * (1 - oa) + oa;
            out->px[p] = (unsigned)(al * 255.0f + 0.5f) << 24 | (unsigned)(r + 0.5f) << 16 | (unsigned)(g + 0.5f) << 8 |
                         (unsigned)(bl + 0.5f);
        }
    }
    clock_free(mem);
    for (i = 0; i < n; i++)
        clock_free(line[i].t.px);

    edge = side * EDGE / 1000;
    out->x = iclamp(x * sw / 1000 - w / 2, edge, sw - edge - w) - pad;
    out->y = iclamp(y * sh / 1000 - h / 2, edge, sh - edge - h) - pad;
    return 1;

fail:
    for (i = 0; i < 3; i++)
        clock_free(line[i].t.px);
    clock_free(out->px);
    memset(out, 0, sizeof *out);
    return 0;
}
