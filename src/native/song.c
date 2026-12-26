/* song.c - what another app plays on this PC, for scenes that show it: the cover as two pictures a pass can read,
 * its colours, and each change told to the scripts. As setCover and coverColours in src/scene. The cover is a file
 * of a stranger; it is only ever read here, in the locked-in helper. */
#include "scene.h"
#include <string.h>

#define COVER_SIDE 4096 /* a larger one is not shown */

int scene_asks(const Scene *s) { return s->asks; }

static uint64_t sum(const uint8_t *p, size_t n)
{
    uint64_t h = 14695981039346656037ull;
    while (n--)
        h = (h ^ *p++) * 1099511628211ull;
    return h | 1; /* 0: nothing yet */
}

/* After a pause everything is told again from the start. What is still the same then isn't news to the scene; a new
   song's cover always is, also when it is the last one's. 1: skip it. */
static int known(Scene *s, int kind, Bytes b)
{
    uint64_t now = sum(b.p, b.n);
    int again = s->song_again >> kind & 1, same = s->song_had[kind] == now;
    if (kind == SONG_STATUS)
        s->song_again = s->song_had[SONG_STATUS] ? (1 << SONG_KINDS) - 1 : 0;
    s->song_again &= (uint8_t)~(1 << kind);
    s->song_had[kind] = now;
    if (kind == SONG_STATUS)
        return same;
    if (kind == SONG_PROPERTIES && !same)
        s->song_again &= (uint8_t)~(1 << SONG_COVER);
    return again && same;
}

void scene_song(Scene *s, int kind, Bytes json)
{
    if (kind < 0 || kind >= SONG_COVER || !json.p || known(s, kind, json))
        return;
    scripts_song(s, json);
}

/* ---- its colours (how, and where they were read: coverColours in src/scene/scripts.js) ---- */

typedef struct { float s[360], v[360]; double score[360], count[360]; } Bins;

static double apart(int a, int b) { int d = a > b ? a - b : b - a; return d > 180 ? 360 - d : d; }

/* The hue that weighs most; first, second: those picked before, whose distance counts. -1: a picture without colours. */
static int pick(const Bins *b, int nth, int first, int second)
{
    double best = 0;
    int i, at = -1;
    for (i = 0; i < 360; i++) {
        double w = b->score[i];
        if (nth == 1)
            w = w * apart(first, i) / 180;
        else if (nth == 2) {
            double d = apart(first, i) / 180 * apart(second, i) / 180;
            w *= d * d;
        }
        if (w > best) {
            best = nat_floor(w);
            at = i;
        }
    }
    return at;
}

static double size(double x) { return x < 0 ? -x : x; }

static void colour(const Bins *b, int i, uint8_t out[3])
{
    float h, s, v, c, k, x, m, r[3] = { 0, 0, 0 };
    int n;
    memset(out, 0, 3);
    if (i < 0)
        return;
    h = (float)(i / 360.0);
    s = (float)(b->s[i] / b->count[i]);
    v = (float)(b->v[i] / b->count[i]);
    c = (float)((double)v * s);
    k = (float)((double)h * 6);
    x = (float)(c * (1 - size(k - 2 * nat_floor(k / 2) - 1)));
    m = (float)((double)v - c);
    n = k < 1 ? 0 : k < 2 ? 1 : k < 3 ? 2 : k < 4 ? 3 : k < 5 ? 4 : 5;
    r[((n + 1) / 2) % 3] = c;             /* 0 r, 1 g, 2 g, 3 b, 4 b, 5 r */
    r[n % 3 == 0 ? 1 : n % 3 == 1 ? 0 : 2] = x; /* 0 g, 1 r, 2 b, 3 g, 4 r, 5 b */
    for (n = 0; n < 3; n++) {
        float t = (float)((float)((double)r[n] + m) * 255.0);
        out[n] = (uint8_t)(t < 0 ? 0 : t > 255 ? 255 : (int)t);
    }
}

static double light(const uint8_t c[3])
{
    static const double part[3] = { 0.2126, 0.7152, 0.0722 };
    double l = 0;
    int i;
    for (i = 0; i < 3; i++) {
        double x = c[i] / 255.0;
        l += part[i] * (x <= 0.03928 ? x / 12.92 : nat_pow((x + 0.055) / 1.055, 2.4));
    }
    return l;
}

static double contrast(const uint8_t a[3], const uint8_t b[3])
{
    double p = light(a), q = light(b);
    return p > q ? (p + 0.05) / (q + 0.05) : (q + 0.05) / (p + 0.05);
}

/* out: primary, secondary, tertiary, text, high contrast */
static int colours(const uint8_t *px, size_t pixels, uint8_t out[5][3])
{
    static const uint8_t black[3] = { 0, 0, 0 };
    Bins *b = nat_alloc(sizeof *b);
    double c2, c3;
    int first, second;
    if (!b)
        return 0;
    for (; pixels; pixels--, px += 4) {
        double r = px[0] / 255.0, g = px[1] / 255.0, a = px[2] / 255.0, mx = r > g ? r : g, mn = r < g ? r : g, d, s, h;
        int i;
        mx = mx > a ? mx : a;
        mn = mn < a ? mn : a;
        d = mx - mn;
        if (px[3] < 16 || d < 1e-5)
            continue;
        s = d / mx;
        h = r >= mx ? (g - a) / d : g >= mx ? (a - r) / d + 2 : (r - g) / d + 4;
        h /= 6;
        if (h < 0)
            h += 1;
        i = (int)(h * 360);
        i = i > 359 ? 359 : i;
        b->s[i] = (float)(b->s[i] + s);
        b->v[i] = (float)(b->v[i] + mx);
        b->score[i] += (int)(s * mx * 100);
        b->count[i]++;
    }
    first = pick(b, 0, 0, 0);
    second = pick(b, 1, first, 0);
    colour(b, first, out[0]);
    colour(b, second, out[1]);
    colour(b, pick(b, 2, first, second), out[2]);
    nat_free(b);
    memset(out[4], contrast(out[0], black) >= 2.5 ? 0 : 255, 3);
    c2 = contrast(out[0], out[1]);
    c3 = contrast(out[0], out[2]);
    memcpy(out[3], c2 >= 2.5 && c2 > c3 ? out[1] : c3 >= 2.5 ? out[2] : out[4], 3);
    return 1;
}

/* ---- the cover ---- */

/* A cover's picture for a pass, or NULL: then the slot keeps its file. */
Pic *cover(Scene *s, int which)
{
    Pic *p = which > 0 && which <= 2 ? s->cover[which - 1] : NULL;
    return p && p->tex ? p : NULL;
}

/* file.n 0: this song has none. The one before is kept: scenes fade from it (0x1401A3D6B). */
void scene_cover(Scene *s, Bytes file)
{
    static const char *const kName[5] = { "primary", "secondary", "tertiary", "text", "highContrast" };
    uint8_t col[5][3];
    uint32_t w = 0, h = 0;
    uint8_t *px;
    Pic *p;
    Str t = { 0 };
    int i, k, ok = 0;
    if (known(s, SONG_COVER, file))
        return;
    for (i = 0; i < 2; i++)
        if (!s->cover[i] && !(s->cover[i] = new_pic(s)))
            return;
    p = s->cover[1];
    pic_free(s, p);
    s->cover[1] = s->cover[0];
    s->cover[0] = p;
    px = file.n ? gfx_decode(s->g, file, COVER_SIDE, &w, &h) : NULL;
    if (px && colours(px, (size_t)w * h, col)) {
        p->tex = gfx_texture(s->g, w, h, TEX_RGBA8, (const uint8_t *const *)&px, 1, 0);
        ok = p->tex != NULL;
    }
    nat_free(px);
    if (ok) {
        sized(p, w, h);
        p->format = TEX_RGBA8;
        p->mips = 1;
        p->how = GFX_CLAMP;
        p->still = ++s->stills;
    }
    str_z(&t, ok ? "{\"kind\":\"thumbnail\",\"done\":true,\"hasThumbnail\":true" : "{\"kind\":\"thumbnail\",\"done\":true,\"hasThumbnail\":false");
    for (i = 0; ok && i < 5; i++) {
        str_z(&t, ",\"");
        str_z(&t, kName[i]);
        str_z(&t, "\":");
        for (k = 0; k < 3; k++) {
            str_z(&t, k ? "," : "[");
            str_int(&t, col[i][k]);
        }
        str_z(&t, "]");
    }
    str_z(&t, "}");
    if (t.p) {
        Bytes b;
        b.p = (const uint8_t *)t.p;
        b.n = t.n;
        scripts_song(s, b);
    }
    str_free(&t);
}
