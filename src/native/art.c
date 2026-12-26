/* art.c - the particle pictures that need a real shape: leaves and petals, a bubble, smoke and fog. base.c gives where each
 * frame's picture is, how far it spreads and how it is turned (measured, src/scene/base.js); the shapes, the veins and the
 * curls are our own. */
#include "scene.h"
#include <string.h>
#include "art.h"

enum { TILE = 128, LEAF = 192, PUFFS = 60, DUST = 40000, JETS = 6, LAYERS = 3, WARM = 30 };

struct Art {
    int kind, seed;
    double turn, sx, sy, mx, my; /* leaf: the last frame's turn; its spreads and middle */
    int across;                  /* leaf: it is wider than long */
    float tile[TILE * TILE];     /* smooth noise that repeats, about -1 to 1 */
    float *flow, *dust;          /* the air's movement at each of the tile's pixels; where each speck is, x and y */
    float *leaf;                 /* LEAF x LEAF x 4: brightness, vein, blush, cover */
};

static double chance(int i, int j, int seed)
{
    uint32_t h = (uint32_t)i * 374761393u ^ (uint32_t)j * 668265263u ^ (uint32_t)seed * 1274126177u;
    h = (h ^ h >> 13) * 1274126177u;
    return (h ^ h >> 16) / 4294967296.0;
}

static double held(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static double step(double a, double b, double v) { v = held((v - a) / (b - a), 0, 1); return v * v * (3 - 2 * v); }

/* Gradient noise: no blocks, so that lines drawn where it is zero curl. */
static void make_tile(struct Art *a)
{
    int x, y, o, i, j;
    for (y = 0; y < TILE; y++)
        for (x = 0; x < TILE; x++) {
            double sum = 0;
            for (o = 0; o < 3; o++) {
                int n = 8 << o;
                double u = (double)x * n / TILE, v = (double)y * n / TILE, c[2][2], sx, sy;
                int ix = (int)u, iy = (int)v;
                u -= ix, v -= iy;
                for (j = 0; j < 2; j++)
                    for (i = 0; i < 2; i++) {
                        double gx, gy;
                        nat_sincos(chance((ix + i) % n, (iy + j) % n, a->seed * 7 + o) * 6.2831853, &gy, &gx);
                        c[j][i] = gx * (u - i) + gy * (v - j);
                    }
                sx = u * u * u * (u * (u * 6 - 15) + 10), sy = v * v * v * (v * (v * 6 - 15) + 10);
                c[0][0] += (c[0][1] - c[0][0]) * sx;
                c[1][0] += (c[1][1] - c[1][0]) * sx;
                sum += (c[0][0] + (c[1][0] - c[0][0]) * sy) / (1 << o);
            }
            a->tile[y * TILE + x] = (float)(sum * 1.6);
        }
}

/* One unit is an eighth of the tile: about one swell of the noise. */
static double noise(const struct Art *a, double x, double y)
{
    double u = x * (TILE / 8) + 4096, v = y * (TILE / 8) + 4096;
    int ix = (int)u, iy = (int)v;
    const float *p = a->tile + (iy & (TILE - 1)) * TILE, *q = a->tile + ((iy + 1) & (TILE - 1)) * TILE;
    double fx = u - ix, fy = v - iy, s, t;
    int l = ix & (TILE - 1), r = (ix + 1) & (TILE - 1);
    s = p[l] + (p[r] - p[l]) * fx;
    t = q[l] + (q[r] - q[l]) * fx;
    return s + (t - s) * fy;
}

/* ---- leaves and petals ---- */

/* Half an outline, from where the stem starts to the tip: along, aside, in hundredths. */
static const int8_t kMaple[][2] = { { 0, 0 }, { -8, 12 }, { -20, 26 }, { -30, 46 }, { -18, 44 }, { -22, 62 }, { -8, 60 }, { 2, 56 }, { 0, 72 }, { 10, 90 }, { 20, 80 }, { 32, 94 }, { 38, 80 },
    { 54, 84 }, { 52, 66 }, { 48, 52 }, { 52, 44 }, { 62, 48 }, { 70, 60 }, { 78, 48 }, { 92, 48 }, { 90, 34 }, { 106, 26 }, { 102, 16 }, { 112, 10 }, { 126, 0 } };
static const int8_t kPetal[][2] = { { -54, 0 }, { -53, 6 }, { -49, 13 }, { -42, 21 }, { -33, 29 }, { -22, 37 }, { -10, 44 }, { 3, 50 }, { 16, 53 }, { 29, 53 }, { 40, 50 }, { 49, 43 }, { 55, 34 }, { 58, 24 }, { 58, 14 }, { 56, 6 }, { 55, 0 } };

static int inside(const int8_t (*p)[2], int n, double x, double y)
{
    int i, in = 0;
    y = y < 0 ? -y : y;
    for (i = 0; i + 1 < n; i++) {
        double ax = p[i][0], ay = p[i][1], bx = p[i + 1][0], by = p[i + 1][1];
        if ((ay > y) != (by > y) && x < (bx - ax) * (y - ay) / (by - ay) + ax)
            in = !in;
    }
    return in;
}

/* An oak leaf's lobes: where each starts on the middle vein, where it ends, how round. */
static const double kLobe[][4] = { { -0.72, -0.62, 0.3, 0.13 }, { -0.42, -0.2, 0.5, 0.14 }, { -0.05, 0.2, 0.62, 0.15 }, { 0.32, 0.56, 0.48, 0.14 }, { 0.55, 0.86, 0.2, 0.17 } };

static int oak(double x, double y)
{
    int i;
    if (y < 0) /* the two sides differ a little */
        x -= 0.07, y = -y * 1.06;
    if (y < 0.42 * nat_sqrt(held(1 - x * x, 0, 1)) * (0.75 + 0.45 * x) || (x < -0.8 && x > -1.25 && y < 0.02))
        return 1;
    for (i = 0; i < (int)(sizeof kLobe / sizeof *kLobe); i++) {
        const double *l = kLobe[i];
        double dx = l[1] - l[0], t = held(((x - l[0]) * dx + y * l[2]) / (dx * dx + l[2] * l[2]), 0, 1), ex = x - l[0] - dx * t, ey = y - l[2] * t, r = l[3] * (0.8 + 0.35 * t);
        if (ex * ex + ey * ey < r * r)
            return 1;
    }
    return 0;
}

/* How far aside an oak leaf or a plain toothed one reaches, at x from -1 (stem) to 1 (tip). */
static double reach(int kind, double x)
{
    double t = (x + 1) / 2, s, c, body;
    if (t <= 0 || t >= 1)
        return 0;
    if (kind == ART_OAK) {
        body = 1.16 * nat_pow(t, 0.8) * nat_pow(1 - t, 0.36);
        nat_sincos(nat_pow(t, 0.85) * 6.2831853 * 3.7 - 0.4, &s, &c);
        return body * (0.74 + 0.27 * s + 0.05 * c * s);
    }
    body = 0.92 * nat_pow(t, 0.6) * nat_pow(1 - t, 0.72);
    s = t * 11;
    return body * (1 + 0.05 * (1 - (s - nat_floor(s))));
}

static double line_at(double x, double y, double ax, double ay, double bx, double by, double wide)
{
    double dx = bx - ax, dy = by - ay, t = held(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1), ex = x - ax - dx * t, ey = y - ay - dy * t;
    return 1 - step(wide * (1 - 0.7 * t) * 0.4, wide * (1 - 0.7 * t) * 1.6, nat_sqrt(ex * ex + ey * ey));
}

static double veins(int kind, double x, double y)
{
    static const int8_t kLobes[][2] = { { 116, 0 }, { 36, 88 }, { -30, 36 }, { 78, 34 }, { 52, 70 }, { 14, 70 } };
    static const int8_t kFrom[][2] = { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 34, 0 }, { 20, 44 }, { 9, 20 } };
    double v = 0, w;
    int i;
    y = y < 0 ? -y : y;
    if (kind == ART_MAPLE) {
        for (i = 0; i < 6; i++) {
            w = line_at(x, y, kFrom[i][0] / 100.0, kFrom[i][1] / 100.0, kLobes[i][0] / 100.0, kLobes[i][1] / 100.0, i < 3 ? 0.022 : 0.012);
            v = w > v ? w : v;
        }
        return v;
    }
    if (kind == ART_PETAL)
        return 0;
    v = line_at(x, y, -1, 0, 1, 0, 0.024);
    for (i = 0; i < 7; i++) {
        double at = -0.8 + i * 0.24, far = reach(kind, at + 0.3) * 0.9;
        w = 0.7 * line_at(x, y, at, 0, at + 0.3, far, 0.014);
        v = w > v ? w : v;
    }
    return v;
}

static int covered(int kind, double x, double y)
{
    double a = y < 0 ? -y : y;
    if (kind == ART_MAPLE)
        return inside(kMaple, sizeof kMaple / sizeof *kMaple, x * 100, y * 100) || (x < 0.02 && x > -0.5 && y < x * x * 0.3 + 0.014 && y > x * x * 0.3 - 0.014);
    if (kind == ART_PETAL)
        return inside(kPetal, sizeof kPetal / sizeof *kPetal, x * 100, y * 100 * (1 + 0.12 * (y > 0 ? x : -x)));
    if (kind == ART_OAK)
        return oak(x, y);
    return a < reach(kind, x) || (x < -0.9 && x > -1.2 && a < 0.018);
}

/* The leaf lying flat, once; every frame shows it turned. */
static int make_leaf(struct Art *a)
{
    double n = 0, mx = 0, my = 0, xx = 0, yy = 0;
    int i, j, k;
    if (!(a->leaf = nat_alloc(LEAF * LEAF * 4 * sizeof *a->leaf)))
        return 0;
    for (j = 0; j < LEAF; j++)
        for (i = 0; i < LEAF; i++) {
            double x = (i + 0.5) / LEAF * 2.6 - 1.3, y = (j + 0.5) / LEAF * 2.6 - 1.3, in = 0, light;
            float *p = a->leaf + (j * LEAF + i) * 4;
            for (k = 0; k < 4; k++)
                in += covered(a->kind, x + ((k & 1) - 0.5) * 1.3 / LEAF, y + ((k >> 1) - 0.5) * 1.3 / LEAF) * 0.25;
            light = 1 + 0.24 * noise(a, x * 1.2 + 3, y * 1.2) + 0.13 * noise(a, x * 4, y * 4 + 5) + (y > 0 ? 0.07 : -0.05);
            if (a->kind == ART_PETAL)
                light = 1 + 0.07 * noise(a, x * 1.5, y * 1.5) - 0.06 * x;
            p[0] = (float)light;
            p[1] = (float)veins(a->kind, x, y);
            p[2] = (float)(0.5 + 0.5 * noise(a, x * 0.8 + 9, y * 0.8 + 2));
            p[3] = (float)in;
            n += in, mx += in * x, my += in * y, xx += in * x * x, yy += in * y * y;
        }
    a->mx = mx / n, a->my = my / n;
    a->sx = nat_sqrt(xx / n - a->mx * a->mx), a->sy = nat_sqrt(yy / n - a->my * a->my);
    a->across = a->sy > a->sx;
    return 1;
}

static void leaf_at(const struct Art *a, double x, double y, float o[4])
{
    double u = (x + 1.3) / 2.6 * LEAF - 0.5, v = (y + 1.3) / 2.6 * LEAF - 0.5;
    int i, ix = (int)nat_floor(u), iy = (int)nat_floor(v);
    const float *p;
    if (ix < 0 || iy < 0 || ix >= LEAF - 1 || iy >= LEAF - 1) {
        memset(o, 0, 4 * sizeof *o);
        return;
    }
    p = a->leaf + (iy * LEAF + ix) * 4;
    u -= ix, v -= iy;
    for (i = 0; i < 4; i++) {
        double s = p[i] + (p[4 + i] - p[i]) * u, t = p[LEAF * 4 + i] + (p[LEAF * 4 + 4 + i] - p[LEAF * 4 + i]) * u;
        o[i] = (float)(s + (t - s) * v);
    }
}

static void leaf_frame(struct Art *a, const ArtFrame *f)
{
    double turn = f->turn, bend, si, co;
    int x, y, k, c;
    while (f->frame && turn - a->turn > 1.5707963) /* the measured turn can't tell front from back: go on from the last frame */
        turn -= 3.14159265;
    while (f->frame && a->turn - turn > 1.5707963)
        turn += 3.14159265;
    a->turn = turn;
    bend = a->kind == ART_PETAL || a->kind == ART_TOOTHED ? held(0.62 - f->thin / f->wide, 0, 0.4) * 1.6 : 0; /* seen from the side it curls */
    nat_sincos(turn, &si, &co);
    for (y = 0; y < f->h; y++)
        for (x = 0; x < f->w; x++) {
            double lit = 0, vein = 0, blush = 0, in = 0;
            uint8_t *p = f->out + (y * f->row + x) * f->channels;
            for (k = 0; k < 4; k++) {
                double u = (x + 0.25 + 0.5 * (k & 1)) / f->w - f->x, v = ((y + 0.25 + 0.5 * (k >> 1)) / f->h - f->y) * f->h / f->w;
                double e = (u * co + v * si) / f->wide, g = (v * co - u * si) / f->thin;
                float o[4];
                g += bend * (e * e - 1), e *= 1 + 0.12 * bend;
                if (a->across)
                    leaf_at(a, a->mx - g * a->sx, a->my + e * a->sy, o);
                else
                    leaf_at(a, a->mx + e * a->sx, a->my + g * a->sy, o);
                lit += o[0] * o[3], vein += o[1] * o[3], blush += o[2] * o[3], in += o[3];
            }
            if (in > 0)
                lit /= in, vein /= in, blush /= in;
            for (c = 0; c < 3; c++) {
                double m = f->rgb[c], v = in > 0 ? m * lit : m;
                v += (255 - v) * vein * (a->kind == ART_MAPLE ? 0.24 : 0.14);
                if (a->kind == ART_MAPLE && c)
                    v += (blush - 0.62) * 110;
                else if (c == 1 && a->kind != ART_PETAL)
                    v += (blush - 0.5) * 34;
                p[c] = (uint8_t)held(v + 0.5, 0, 255);
            }
            p[3] = (uint8_t)held(in / 4 * 255 + 0.5, 0, 255);
        }
}

/* ---- a bubble: clear, a bright rim, light from above ---- */

static void bubble_frame(const ArtFrame *f)
{
    double si, co, mx = f->x + 0.04, my = f->y + 0.09; /* its light pulls the measured middle up */
    int x, y;
    nat_sincos(f->turn, &si, &co);
    for (y = 0; y < f->h; y++)
        for (x = 0; x < f->w; x++) {
            double u = (x + 0.5) / f->w - mx, v = ((y + 0.5) / f->h - my) * f->h / f->w, e = (u * co + v * si) / f->wide, g = (v * co - u * si) / f->thin;
            double r = nat_sqrt(e * e + g * g) / 1.86, X = u / f->wide / 1.86, Y = v / f->wide / 1.86, spot, low, a, edge = 1 - step(0.975, 1.02, r);
            uint8_t *p = f->out + (y * f->row + x) * f->channels;
            spot = nat_exp(-((X - 0.06) * (X - 0.06) + (Y + 0.6) * (Y + 0.6)) * 10);
            low = 0.12 * step(0.35, 0.9, r) * step(-0.2, 0.8, Y);
            a = 0.02 + 0.76 * nat_pow(held(r, 0, 1), 8) + 0.14 * nat_pow(held(r, 0, 1), 3) + 0.82 * spot + low;
            p[0] = (uint8_t)held(236 + 14 * X + 10 * spot, 0, 255);
            p[1] = (uint8_t)held(240 - 12 * X * X + 10 * spot + 8 * Y, 0, 255);
            p[2] = (uint8_t)held(240 - 16 * Y + 10 * spot, 0, 255);
            p[3] = (uint8_t)held(held(a, 0, 1) * edge * 255 + 0.5, 0, 255);
        }
}

/* ---- smoke: round puffs that swell and drift; fog and flames: threads that curl ---- */

/* 0 at the frame's edge, 1 a little further in, so that nothing is cut off there. */
static double inward(const ArtFrame *f, int x, int y)
{
    int a = x < f->w - 1 - x ? x : f->w - 1 - x, b = y < f->h - 1 - y ? y : f->h - 1 - y;
    return step(0, 0.08 * f->w, a < b ? a : b);
}

static void put_grey(const ArtFrame *f, uint8_t *p, double grey, double cover)
{
    if (f->channels == 1)
        p[0] = (uint8_t)held(cover + 0.5, 0, 255);
    else {
        p[0] = (uint8_t)held(grey + 0.5, 0, 255);
        p[1] = (uint8_t)held(cover + 0.5, 0, 255);
    }
}

static void puffs_frame(const struct Art *a, const ArtFrame *f)
{
    enum { PATCH = 8 };
    struct { float x, y, z, r; } ball[PUFFS];
    uint8_t reach_it[PUFFS];
    double si, co, time = (double)f->frame / f->frames, soft = 1.4 / (f->wide * f->w);
    double patch = PATCH * 0.75 / f->w / (f->thin < f->wide ? f->thin : f->wide) + soft + 0.25;
    int i, j, n, x, y, px, py;
    nat_sincos(f->turn, &si, &co);
    for (i = 0; i < PUFFS; i++) {
        double at = chance(i, 1, a->seed) * 6.2831853 + (chance(i, 5, a->seed) - 0.5) * time * 0.5, s, c, size = i < 9 ? 0.85 : 0.42 + 0.45 * chance(i, 2, a->seed) * chance(i, 7, a->seed), away;
        away = i < PUFFS - 5 ? nat_sqrt(chance(i, 3, a->seed)) * (2.05 - size) : 2.1 - size * 0.62;
        if (i >= PUFFS - 5)
            size *= 0.62;
        nat_sincos(at, &s, &c);
        ball[i].x = (float)(c * away * (1 + 0.08 * time));
        ball[i].y = (float)(s * away * (1 + 0.08 * time));
        ball[i].z = (float)(chance(i, 4, a->seed) * 0.8 + 0.6 * (1.4 - away));
        ball[i].r = (float)(size * (0.92 + 0.16 * time));
    }
    for (py = 0; py < f->h; py += PATCH)
        for (px = 0; px < f->w; px += PATCH) { /* patch by patch, with only the puffs that reach it */
            double pu = (px + PATCH / 2.0) / f->w - f->x, pv = ((py + PATCH / 2.0) / f->h - f->y) * f->h / f->w, pe = (pu * co + pv * si) / f->wide, pg = (pv * co - pu * si) / f->thin;
            for (i = n = 0; i < PUFFS; i++) {
                double dx = pe - ball[i].x, dy = pg - ball[i].y, r = ball[i].r + patch;
                if (dx * dx + dy * dy < r * r)
                    reach_it[n++] = (uint8_t)i;
            }
            for (y = py; y < py + PATCH && y < f->h; y++)
                for (x = px; x < px + PATCH && x < f->w; x++) {
                    double u = (x + 0.5) / f->w - f->x, v = ((y + 0.5) / f->h - f->y) * f->h / f->w, e = (u * co + v * si) / f->wide, g = (v * co - u * si) / f->thin;
                    double top = 0, cover = 0, grey = 0, fine, rag;
                    uint8_t *p = f->out + (y * f->row + x) * f->channels;
                    if (!n || e * e + g * g > 9) {
                        put_grey(f, p, f->rgb[0], 0);
                        continue;
                    }
                    fine = noise(a, e * 2.2 + time * 0.6, g * 2.2) * 0.07 + noise(a, e * 5, g * 5 - time) * 0.05;
                    rag = noise(a, e * 2.6 - time * 0.5, g * 2.6 + 7);
                    for (j = 0; j < n; j++) {
                        double dx = e - ball[i = reach_it[j]].x, dy = g - ball[i].y, q = dx * dx + dy * dy, r = ball[i].r + fine, z, d;
                        if (r <= 0 || q > (r + soft) * (r + soft))
                            continue;
                        d = nat_sqrt(q);
                        z = q < r * r ? nat_sqrt(r * r - q) : 0;
                        cover += (1 - cover) * step(0, 0.55 * r + soft, r - d) * (0.8 + 0.2 * rag);
                        z = held(ball[i].z + z + 0.8, 0, 4), z *= z, z *= z * z; /* the nearest counts most, so no seam shows */
                        top += z;
                        grey += z * held(0.5 + (-0.45 * dx - 0.5 * dy + 0.45 * nat_sqrt(held(r * r - q, 0, 9))) / r * 0.6, 0, 1);
                    }
                    grey = top > 0 ? held(grey / top * (1 + 3 * fine), 0, 1) : 0;
                    put_grey(f, p, a->kind == ART_LIT ? held(26 + 232 * grey * step(-3.2, 0.6, -e * 0.9 - g * 0.6 + grey), 0, 255) : f->rgb[0] * (0.93 + 0.09 * grey), cover * f->most * inward(f, x, y));
                }
        }
}

/* Dust carried by swirling air, thrown out in a few jets: where it gathers there are threads and folds, and from frame to
 * frame it only drifts on. */
static int make_dust(struct Art *a)
{
    int x, y, i;
    a->flow = nat_alloc(TILE * TILE * 2 * sizeof *a->flow);
    a->dust = nat_alloc(DUST * 2 * sizeof *a->dust);
    if (!a->flow || !a->dust)
        return 0;
    for (y = 0; y < TILE; y++)
        for (x = 0; x < TILE; x++) { /* across the slope of the noise: it swirls and never piles up */
            float *p = a->flow + (y * TILE + x) * 2;
            p[0] = (a->tile[((y + 1) & (TILE - 1)) * TILE + x] - a->tile[((y - 1) & (TILE - 1)) * TILE + x]) * 8;
            p[1] = (a->tile[y * TILE + ((x - 1) & (TILE - 1))] - a->tile[y * TILE + ((x + 1) & (TILE - 1))]) * 8;
        }
    for (i = 0; i < DUST; i++) {
        double u = i * 0.754877666, v = i * 0.569840291, s, c, at, far; /* spread evenly, so that it doesn't look like grain */
        int jet = i * JETS / DUST;
        u -= nat_floor(u), v -= nat_floor(v);
        at = (jet + 0.5 * chance(jet, 1, a->seed)) / JETS * 6.2831853 + (u - 0.5) * (0.45 + 0.85 * chance(jet, 2, a->seed));
        far = 0.28 + (0.6 + 1.1 * chance(jet, 3, a->seed)) * v;
        nat_sincos(at, &s, &c);
        a->dust[i * 2] = (float)(c * far);
        a->dust[i * 2 + 1] = (float)(s * far);
    }
    return 1;
}

static void blow(struct Art *a, int age)
{
    static const float SWIRL = 0.005f, FOLD = 0.0026f;
    float out = 0.02f * 20 / (20 + age);
    int i;
    for (i = 0; i < DUST; i++) {
        float *d = a->dust + i * 2, u = d[0] * (TILE / 13.0f) + TILE * 16 + age * 0.21f + i % LAYERS * 37, v = d[1] * (TILE / 13.0f) + TILE * 16 - age * 0.13f + i % LAYERS * 11, U, V;
        int ix = (int)u, iy = (int)v, l = ix & (TILE - 1), r = (ix + 1) & (TILE - 1), w = (iy & (TILE - 1)) * TILE, z = ((iy + 1) & (TILE - 1)) * TILE;
        const float *p = a->flow + (w + l) * 2, *q = a->flow + (w + r) * 2, *m = a->flow + (z + l) * 2, *n = a->flow + (z + r) * 2;
        u -= ix, v -= iy;
        U = (p[0] + (q[0] - p[0]) * u) * (1 - v) + (m[0] + (n[0] - m[0]) * u) * v;
        V = (p[1] + (q[1] - p[1]) * u) * (1 - v) + (m[1] + (n[1] - m[1]) * u) * v;
        d[0] += out * d[0] + SWIRL * U + FOLD * V; /* the folding: smoke is deep, and here seen flat */
        d[1] += out * d[1] + SWIRL * V - FOLD * U;
        d[0] = d[0] < -100 ? -100 : d[0] > 100 ? 100 : d[0];
        d[1] = d[1] < -100 ? -100 : d[1] > 100 ? 100 : d[1];
    }
}

static void threads_frame(struct Art *a, const ArtFrame *f)
{
    double si, co, mx = 0, my = 0, xx = 0, yy = 0, sum = 0, want = 0, gain;
    float ax, ay, bx, by, ox, oy;
    int i, x, y;
    if (!f->frame)
        for (i = 0; i < WARM; i++)
            blow(a, i);
    blow(a, WARM + f->frame);
    for (i = 0; i < DUST; i++) {
        double u = a->dust[i * 2], v = a->dust[i * 2 + 1];
        mx += u, my += v, xx += u * u, yy += v * v;
    }
    mx /= DUST, my /= DUST;
    xx = nat_sqrt(xx / DUST - mx * mx) + 1e-6, yy = nat_sqrt(yy / DUST - my * my) + 1e-6;
    nat_sincos(f->turn, &si, &co);
    ax = (float)(co * f->wide / xx * f->w), ay = (float)(-si * f->thin / yy * f->w); /* as wide as measured */
    bx = (float)(si * f->wide / xx * f->w), by = (float)(co * f->thin / yy * f->w);
    ox = (float)(f->x * f->w - 0.5), oy = (float)(f->y * f->h - 0.5);
    memset(f->room, 0, (size_t)f->w * f->h * sizeof *f->room);
    for (i = 0; i < DUST; i++) {
        float u = a->dust[i * 2] - (float)mx, v = a->dust[i * 2 + 1] - (float)my, X = ax * u + ay * v + ox, Y = bx * u + by * v + oy;
        float *p;
        if (!(X >= 0 && Y >= 0 && X < f->w - 1 && Y < f->h - 1))
            continue;
        x = (int)X, y = (int)Y;
        X -= x, Y -= y;
        p = f->room + y * f->w + x;
        p[0] += (1 - X) * (1 - Y), p[1] += X * (1 - Y), p[f->w] += (1 - X) * Y, p[f->w + 1] += X * Y;
    }
    for (y = 0; y < f->h; y++)
        for (x = 0; x < f->w; x++) {
            double u = (x + 0.5) / f->w - f->x, v = ((y + 0.5) / f->h - f->y) * f->h / f->w, e = (u * co + v * si) / f->wide, g = (v * co - u * si) / f->thin;
            want += f->curve(f->with, nat_sqrt(e * e + g * g) / 3.2);
            sum += f->room[y * f->w + x];
        }
    gain = sum > 1 ? want / sum * f->gain * 255 : 0;
    for (y = 0; y < f->h; y++)
        for (x = 0; x < f->w; x++) {
            const float *p = f->room + y * f->w + x;
            double v = p[0];
            if (x && y && x < f->w - 1 && y < f->h - 1) /* a little softer: no grain */
                v = (12 * v + 2 * (p[-1] + p[1] + p[-f->w] + p[f->w]) + p[-f->w - 1] + p[-f->w + 1] + p[f->w - 1] + p[f->w + 1]) / 24;
            v *= gain * inward(f, x, y);
            put_grey(f, f->out + (y * f->row + x) * f->channels, f->rgb[0], v < 120 ? v : 255 - 135 * nat_exp((120 - v) / 135)); /* the brightest folds don't burn out */
        }
}

/* ---- a shard, sparkles, a flake of frost ---- */

static void shard_frame(const struct Art *a, const ArtFrame *f)
{
    double si, co, side[7][3];
    int i, x, y, k, c;
    nat_sincos(f->turn, &si, &co);
    for (i = 0; i < 7; i++) {
        nat_sincos((i + 0.8 * chance(i, f->frame, a->seed)) / 7 * 6.2831853, &side[i][1], &side[i][0]);
        side[i][2] = 1.45 + 0.6 * chance(i, f->frame, a->seed + 1);
    }
    for (y = 0; y < f->h; y++)
        for (x = 0; x < f->w; x++) {
            int in = 0;
            uint8_t *p = f->out + (y * f->row + x) * f->channels;
            for (k = 0; k < 4; k++) {
                double u = (x + 0.25 + 0.5 * (k & 1)) / f->w - f->x, v = ((y + 0.25 + 0.5 * (k >> 1)) / f->h - f->y) * f->h / f->w, e = (u * co + v * si) / f->wide, g = (v * co - u * si) / f->thin;
                for (i = 0; i < 7 && e * side[i][0] + g * side[i][1] < side[i][2]; i++) {}
                in += i == 7;
            }
            for (c = 0; c < f->channels; c++)
                p[c] = (uint8_t)(c == f->channels - 1 ? in * 255 / 4 : held(f->rgb[c < 3 ? c : 0], 0, 255));
        }
}

static void glints_frame(const struct Art *a, const ArtFrame *f)
{
    double si, co, time = (double)f->frame / f->frames;
    int x, y, c;
    nat_sincos(f->turn, &si, &co);
    for (y = 0; y < f->h; y++)
        for (x = 0; x < f->w; x++) {
            double u = (x + 0.5) / f->w - f->x, v = ((y + 0.5) / f->h - f->y) * f->h / f->w, e = (u * co + v * si) / f->wide, g = (v * co - u * si) / f->thin;
            double d = nat_sqrt(e * e + g * g) / 3.2, s = noise(a, u * 22 + time * 3, v * 52) + 0.35 * noise(a, u * 9 + 3, v * 14 + time * 2);
            uint8_t *p = f->out + (y * f->row + x) * f->channels;
            s = held(s - 0.36, 0, 1) * 9 * f->gain * step(1.6, 0.7, d);
            d *= 0.55; /* its few bright glints pull the measured spread in */
            for (c = 0; c < f->channels; c++)
                p[c] = (uint8_t)held(255 * f->curve((const uint8_t *)f->with + 17 * c, d) * (c < 3 ? s : 1) + 0.5, 0, 255);
        }
}

static void frost_frame(const struct Art *a, const ArtFrame *f)
{
    enum { ARMS = 11 };
    double arm[ARMS][3], si, co;
    int i, x, y;
    nat_sincos(f->turn, &si, &co);
    for (i = 0; i < ARMS; i++) {
        nat_sincos((i + 0.7 * chance(i, f->frame, a->seed)) / ARMS * 6.2831853, &arm[i][1], &arm[i][0]);
        arm[i][2] = 1.5 + 1.5 * chance(i, f->frame, a->seed + 1);
    }
    for (y = 0; y < f->h; y++)
        for (x = 0; x < f->w; x++) {
            double u = (x + 0.5) / f->w - f->x, v = ((y + 0.5) / f->h - f->y) * f->h / f->w, e = (u * co + v * si) / f->wide, g = (v * co - u * si) / f->thin, best = 0;
            for (i = 0; i < ARMS; i++) {
                double s = e * arm[i][0] + g * arm[i][1], b = g * arm[i][0] - e * arm[i][1], w, q;
                b = b < 0 ? -b : b;
                if (s < 0 || s > arm[i][2] || b > 0.3 * (arm[i][2] - s) + 0.04)
                    continue;
                q = (s - b * 0.9) * 7 + i * 0.37, q -= nat_floor(q); /* its needles lean forward */
                w = b < 0.05 ? 1 : step(0.42, 0.2, q < 0.5 ? 0.5 - q : q - 0.5);
                best = w > best ? w : best;
            }
            best *= held(0.72 + 1.1 * noise(a, u * 26, v * 26 + f->frame * 3), 0, 1);
            put_grey(f, f->out + (y * f->row + x) * f->channels, f->rgb[0], best * 255);
        }
}

struct Art *art_open(int kind, int seed)
{
    struct Art *a = nat_alloc(sizeof *a);
    if (!a)
        return NULL;
    memset(a, 0, sizeof *a);
    a->kind = kind;
    a->seed = seed;
    make_tile(a);
    if ((kind <= ART_PETAL && !make_leaf(a)) || (kind == ART_THREADS && !make_dust(a))) {
        art_close(a);
        return NULL;
    }
    return a;
}

void art_frame(struct Art *a, const ArtFrame *f)
{
    if (a->kind <= ART_PETAL)
        leaf_frame(a, f);
    else if (a->kind == ART_BUBBLE)
        bubble_frame(f);
    else if (a->kind == ART_SHARD)
        shard_frame(a, f);
    else if (a->kind == ART_GLINTS)
        glints_frame(a, f);
    else if (a->kind == ART_FROST)
        frost_frame(a, f);
    else if (a->kind == ART_THREADS)
        threads_frame(a, f);
    else
        puffs_frame(a, f);
}

void art_close(struct Art *a)
{
    if (!a)
        return;
    nat_free(a->leaf);
    nat_free(a->flow);
    nat_free(a->dust);
    nat_free(a);
}
