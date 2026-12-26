/* anim.c - keyframed values: { "value", "animation": { "c0": [keys] ... "c3", "options": { "fps", "length",
 * "mode", "wraploop" }, "relative" } }. As in src/scene/animation.js, which read the rules from Wallpaper
 * Engine's program: each channel is worked out on whole frames along a cubic Bezier curve, and a moment
 * between two frames is a straight blend of the two. */
#include "scene.h"
#include <string.h>

/* x of a handle is in half the frames to the next (or previous) key, y is added to the value. */
typedef struct { int32_t frame; double value, bx, by, fx, fy; int step, front; } Key;

static void handle(Ref h, double *x, double *y, int *on)
{
    int yes = type_of(in(h, "enabled")) == JS_TRUE;
    *x = yes ? number(in(h, "x"), 0) : 0;
    *y = yes ? number(in(h, "y"), 0) : 0;
    if (on)
        *on = yes;
}

static double at_frame(const Key *k, uint32_t n, int32_t f)
{
    const Key *a, *b;
    double span, x1, x2, t = 0, s = 0.999, u;
    uint32_t i;
    if (!n)
        return 0;
    if (f <= k[0].frame)
        return k[0].value;
    for (i = 1; i < n && k[i].frame <= f; i++)
        ;
    if (i == n)
        return k[n - 1].value;
    a = &k[i - 1];
    b = &k[i];
    if (a->frame == f || b->step)
        return a->value;
    span = b->frame - a->frame;
    x1 = a->frame + a->fx * span * 0.5;
    x2 = b->frame + b->bx * span * 0.5;
    for (i = 0; i < 1000; i++) { /* the curve's t for this frame: halving steps, as the program does */
        double x, d;
        u = 1 - t;
        x = u * u * u * a->frame + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * b->frame;
        d = x - f;
        if (d < 0.01 && d > -0.01)
            break;
        s *= 0.5;
        t += d > 0 ? -s : s;
    }
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    u = 1 - t;
    return u * u * u * a->value + 3 * u * u * t * (a->value + a->fy) + 3 * u * t * t * (b->value + b->by) + t * t * t * b->value;
}

static int channel(Scene *s, Anim *a, Ref list, double add, int wrap)
{
    uint32_t n = length_of(list), i, m = 0;
    int32_t last = -1;
    float *t = keep(s, ((size_t)a->length + 1) * sizeof *t);
    Key *k = nat_alloc(((size_t)n + 2) * sizeof *k);
    Ref r = list;
    if (!t || !k) {
        nat_free(k);
        s->failed = 1;
        return 0;
    }
    r.v = js_first(list.j, list.v);
    for (i = 0; i < n; i++, r.v = js_next(r.j, r.v)) {
        Key *e = &k[m];
        double f = number(in(r, "frame"), 0);
        e->frame = f > -1e9 && f < 1e9 ? (int32_t)f : 0;
        if (e->frame <= last)
            continue;
        last = e->frame;
        e->value = number(in(r, "value"), 0) + add;
        e->step = type_of(in(r, "step")) == JS_TRUE;
        handle(in(r, "back"), &e->bx, &e->by, NULL);
        handle(in(r, "front"), &e->fx, &e->fy, &e->front);
        m++;
    }
    /* "wraploop": keys past the end go, and a key at the end takes the first key's value and mirrored
       handle, so the loop has no seam. */
    if (wrap && m > 1) {
        while (m && k[m - 1].frame > (int32_t)a->length)
            m--;
        if (m) {
            Key *e = &k[m - 1];
            if (e->frame != (int32_t)a->length) {
                e = &k[m++];
                memset(e, 0, sizeof *e);
                e->frame = (int32_t)a->length;
            }
            e->value = k[0].value;
            e->bx = k[0].front ? -k[0].fx : 0;
            e->by = k[0].front ? -k[0].fy : 0;
        }
    }
    for (i = 0; i <= a->length; i++)
        t[i] = (float)at_frame(k, m, (int32_t)i);
    nat_free(k);
    a->table[a->channels++] = t;
    return 1;
}

/* "parent": { "key" } names another value of the same layer, whose clock this one goes by. As in the
   program, only an animation without a parent of its own can lead. */
static int32_t leader(Scene *s, Ref r, Ref options)
{
    Ref p = in(options, "parent"), k = in(p, "key"), o = r;
    char key[64];
    if (type_of(k) != JS_STRING || js_str(k.j, k.v, key, sizeof key) >= sizeof key)
        return -1;
    while (--o.v && !(type_of(o) == JS_OBJECT && js_next(o.j, o.v) > r.v)) /* what holds the value */
        ;
    r = in(o, key);
    p = in(r, "animation");
    if (type_of(p) != JS_OBJECT || type_of(in(in(in(p, "options"), "parent"), "key")) == JS_STRING)
        return -1;
    return anim_make(s, r, p);
}

int32_t anim_make(Scene *s, Ref r, Ref a)
{
    static const char kName[4][3] = { "c0", "c1", "c2", "c3" };
    Ref o = in(a, "options");
    char mode[8];
    double length = number(in(o, "length"), 0);
    Anim n;
    uint32_t i;
    for (i = 0; i < s->anims; i++)
        if (s->anim[i].of.j == r.j && s->anim[i].of.v == r.v)
            return (int32_t)i;
    memset(&n, 0, sizeof n);
    n.lead = leader(s, r, o);
    n.of = r;
    n.fps = number(in(o, "fps"), 0);
    if (!(n.fps > 0) || !(length >= 1)) /* the program ignores it too */
        return -1;
    if (length > 200000) {
        cannot(s, "a very long animation", NULL);
        return -1;
    }
    n.length = (uint32_t)length;
    n.duration = n.length / n.fps;
    n.spf = 1 / n.fps;
    js_str(o.j, in(o, "mode").v, mode, sizeof mode);
    n.mode = text_is(mode, "mirror") ? ANIM_MIRROR : text_is(mode, "single") ? ANIM_SINGLE : ANIM_LOOP;
    n.rate = number(in(o, "rate"), 1);
    n.playing = type_of(in(o, "startpaused")) != JS_TRUE;
    n.base_n = type_of(in(r, "value")) == JS_NUMBER ? (numbers(in(r, "value"), n.base, 1), 1) : numbers(in(r, "value"), n.base, 4);
    for (i = 0; i < 4 && type_of(in(a, kName[i])) == JS_ARRAY; i++)
        if (!channel(s, &n, in(a, kName[i]), type_of(in(a, "relative")) == JS_TRUE ? n.base[i] : 0, type_of(in(o, "wraploop")) == JS_TRUE))
            return -1;
    if (!n.channels)
        return -1;
    if (n.base_n < n.channels)
        n.base_n = n.channels;
    if (!room((void **)&s->anim, &s->anim_cap, s->anims + 1, sizeof n)) {
        s->failed = 1;
        return -1;
    }
    s->anim[s->anims] = n;
    return (int32_t)s->anims++;
}

static double rest(double x, double d) { return x - nat_floor(x / d) * d; } /* x and d of 0 and more */

/* "single" stops at the end, a loop wraps round, "mirror" turns at each end. */
static void passes(Anim *a, double from, double to)
{
    if (a->passes < 2) {
        a->passed[a->passes * 2] = from;
        a->passed[a->passes++ * 2 + 1] = to;
    }
}

void anim_step(Anim *a, double dt)
{
    double d = a->duration, was = a->time;
    a->passes = 0;
    if (!a->playing || a->done)
        return;
    dt *= a->rate;
    if (a->mode == ANIM_SINGLE) {
        a->time += dt;
        if (a->time >= d) {
            a->time = d;
            a->done = 1;
        }
        passes(a, was, a->time);
    } else if (a->mode == ANIM_MIRROR) {
        a->time += a->back ? -dt : dt;
        if (a->back && a->time <= 0) {
            passes(a, 0, was);
            a->time = rest(-a->time, d);
            a->back = 0;
            passes(a, 0, a->time);
        } else if (!a->back && a->time >= d) {
            passes(a, was, d);
            a->time = d - rest(a->time, d);
            a->back = 1;
            passes(a, a->time, d);
        } else if (a->back) {
            passes(a, a->time, was);
        } else {
            passes(a, was, a->time);
        }
    } else {
        a->time = rest(a->time + dt, d);
        if (was + dt >= d) {
            passes(a, was, d);
            passes(a, -1, a->time);
        } else if (a->time >= was) {
            passes(a, was, a->time);
        }
    }
}

void anim_follow(Anim *a, const Anim *lead) /* the same frame, and the last one once past its own end */
{
    double t = lead->fps == a->fps ? lead->time : lead->time * lead->fps / a->fps;
    a->time = t < a->duration ? t : a->duration;
    memcpy(a->passed, lead->passed, sizeof a->passed);
    a->passes = lead->passes;
}

void anim_read(const Anim *a, float *out)
{
    double f = nat_floor(a->time / a->spf), k = rest(a->time, a->spf) / a->spf;
    uint32_t i = f < 0 ? 0 : f > a->length - 1 ? a->length - 1 : (uint32_t)f, c;
    memcpy(out, a->base, sizeof a->base);
    for (c = 0; c < a->channels; c++)
        out[c] = (float)(a->table[c][i + 1] * k + a->table[c][i] * (1 - k));
}
