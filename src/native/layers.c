/* layers.c - drawing a scene: each layer, its effects one after another, groups, and bloom at the end.
 * As drawLayer() and what is around it in src/scene/player.js. */
#include "scene.h"
#include <string.h>

/* ---- drawings, and effects that stand still ----
 * A layer's effects run one after the other, and many of the first ones (often all) come out the same frame
 * after frame. So a layer's drawings are first only noted down: what is to be done (Op), and one number made
 * from everything that decides how it comes out (shader, values, corners, sizes, which pictures it reads). Two
 * frames' numbers show how far the layer stands still. The picture it has there is kept, and later frames start
 * from it as long as their numbers up to there stay the same. Anything that can't be known to be unchanged (the
 * screen so far, a buffer kept from the frame before) ends the noting: from there on it is drawn at once. */

#define KEEP_AT_MOST (128u * 1024 * 1024) /* card memory for pictures kept only for this */

static uint64_t mix(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    for (; n >= 8; n -= 8, b += 8) {
        uint64_t v;
        memcpy(&v, b, 8);
        h = (h ^ v) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
    }
    while (n--)
        h = (h ^ *b++) * 1099511628211ull;
    return h ^ h >> 29;
}

static void run(Scene *s, Op *o)
{
    if (o->kind == OP_CLEAR) {
        gfx_fill(s->g, o->d.to, o->color);
    } else if (o->kind == OP_COPY) {
        gfx_copy(s->g, o->d.to, o->from);
    } else {
        o->d.values[0] = s->bytes + o->bytes[0];
        o->d.values[1] = s->bytes + o->bytes[1];
        gfx_put(s->g, &o->d);
    }
}

static void stop_taking(Scene *s) /* what was noted is drawn now, in order */
{
    uint32_t i;
    s->taking = 0;
    for (i = 0; i < s->ops; i++)
        run(s, &s->op[i]);
    s->ops = 0;
    s->bytes_n = 0;
}

static Op *new_op(Scene *s, int kind, Pic *to)
{
    Op *o;
    if (!room((void **)&s->op, &s->op_cap, s->ops + 1, sizeof *s->op))
        return NULL;
    o = &s->op[s->ops++];
    memset(o, 0, sizeof *o);
    o->kind = (uint8_t)kind;
    o->d.to = to->tex;
    return o;
}

static void note(Scene *s, Pic *to, uint64_t h)
{
    if (!room((void **)&s->note, &s->note_cap, s->notes + 1, sizeof *s->note)) {
        stop_taking(s);
        return;
    }
    s->note[s->notes++] = h;
    if (to) {
        to->notes = s->notes_id;
        to->by = s->ops;
    }
}

static void done(Scene *s) /* the drawing just made: at once, unless notes are being taken */
{
    if (!s->taking)
        stop_taking(s);
}

static void clear(Scene *s, Pic *to, const float *color)
{
    Op *o = new_op(s, OP_CLEAR, to);
    if (!o)
        return;
    memcpy(o->color, color, sizeof o->color);
    if (s->taking)
        note(s, to, mix(1, color, 16));
    done(s);
}

/* blend: -1 as the material says. */
static void draw(Scene *s, const Material *m, Pic *to, const Ctx *c, int blend, const float *quad)
{
    const Program *p = m->p;
    uint8_t *out[2];
    uint32_t need = p->size[0] + p->size[1], pieces = s->pieces, i;
    uint64_t h;
    int known = 1;
    Op *o;
    const GfxMesh *mesh = s->mesh;
    const Caster *part = s->part;
    s->pieces = 0;
    s->mesh = NULL;
    s->part = NULL;
    if (!to || !to->tex)
        return;
    if (blend < 0)
        blend = m->blend;
    if (s->bytes_cap - s->bytes_n < need && !room((void **)&s->bytes, &s->bytes_cap, s->bytes_n + need, 1))
        return;
    o = new_op(s, OP_DRAW, to);
    if (!o)
        return;
    o->bytes[0] = s->bytes_n;
    o->bytes[1] = s->bytes_n + p->size[0];
    out[0] = s->bytes + o->bytes[0];
    out[1] = s->bytes + o->bytes[1];
    s->bytes_n += need;
    constants(s, m, c, out);
    o->d.prog = p->prog;
    o->d.blend = blend == BLEND_ADDITIVE ? GFX_ADD : blend == BLEND_TRANSLUCENT ? GFX_OVER : GFX_COPY;
    o->d.alpha = (uint8_t)(to == s->screen ? s->finished && s->scene_alpha == GFX_ALPHA ? GFX_ALPHA_LARGER : s->scene_alpha : to == s->mirror ? GFX_ALPHA_STAYS : GFX_ALPHA);
    memcpy(o->d.quad, quad, sizeof o->d.quad);
    o->d.pieces = pieces;
    o->d.mesh = mesh;
    o->d.copies = m->copies;
    if (to->format == GFX_DEPTH) {
        o->d.to = NULL;
        o->d.depth = to->tex;
        o->d.state = s->state;
    } else if (s->state && (to == s->screen || to == s->mirror)) {
        o->d.depth = to == s->mirror ? s->mirror_depth->tex : s->depth ? s->depth->tex : NULL;
        o->d.state = s->state;
    }
    if (part) {
        o->d.part[0] = (uint16_t)part->x;
        o->d.part[1] = (uint16_t)part->y;
        o->d.part[2] = (uint16_t)part->w;
        o->d.part[3] = (uint16_t)part->h;
    }
    for (i = 0; i < GFX_UNITS; i++) {
        Pic *t = p->samples >> i & 1 ? (Pic *)c->tex[i] : NULL;
        if (t && t->later.p)
            picture_now(s, t);
        if (t && t->video)
            video_show(s, t);
        o->d.tex[i] = t ? t->tex : NULL;
        o->d.how[i] = t ? t->how : 0;
    }
    if (s->taking) {
        uint32_t about[4];
        about[0] = p->id;
        about[1] = o->d.blend;
        about[2] = to->w;
        about[3] = to->h;
        h = mix(mix(2, about, sizeof about), quad, 32);
        for (i = 0; i < GFX_UNITS; i++) {
            const Pic *t = o->d.tex[i] ? c->tex[i] : NULL;
            uint32_t id[2] = { 0, 0 };
            if (t && t->notes == s->notes_id)
                id[1] = t->by; /* drawn earlier in these notes */
            else if (t && t->still)
                id[0] = t->still;
            else if (t)
                known = 0;
            h = mix(h, id, sizeof id);
        }
        h = mix(h, s->bytes + o->bytes[0], need);
        /* A drawing that blends keeps some of what was there, which these notes must have put there. */
        if (!known || (o->d.blend != GFX_COPY && to->notes != s->notes_id))
            stop_taking(s);
        else
            note(s, to, h);
    } else {
        done(s);
    }
}

static const float kFull[8] = { -1, 1, 1, -1, 0, 0, 1, 1 };

static Ctx plain(void)
{
    Ctx c;
    memset(&c, 0, sizeof c);
    c.color[0] = c.color[1] = c.color[2] = c.color[3] = 1;
    c.frame[2] = c.frame[3] = 1;
    return c;
}

/* All of one picture into another, of any size. */
static void copy(Scene *s, Pic *to, Pic *from)
{
    if (!to || !from || !to->tex || !from->tex || to == from)
        return;
    if (to->w == from->w && to->h == from->h && to->format == from->format) {
        Op *o = new_op(s, OP_COPY, to);
        if (!o)
            return;
        o->from = from->tex;
        if (s->taking) {
            uint32_t about[3];
            about[0] = from->by;
            about[1] = to->w;
            about[2] = to->h;
            note(s, to, mix(3, about, sizeof about));
        }
        done(s);
    } else {
        Ctx c = plain();
        c.tex[0] = from;
        draw(s, s->copy, to, &c, BLEND_NORMAL, kFull);
    }
}

static void let_go(Pic *p) { if (p && p->target && !p->held) p->in_use = 0; }

static uint64_t bytes_of(const Pic *p) { return (uint64_t)p->w * p->h * (p->format == GFX_RGBA16F ? 8 : 4); }

/* Nothing kept any more. The layer is looked at again after 2, 4, ... 64 frames, so one that keeps moving
   costs next to nothing. */
static void forget(Scene *s, Kept *k)
{
    if (k->pic) {
        s->kept_bytes -= bytes_of(k->pic);
        k->pic->held = 0;
        let_go(k->pic);
        k->pic = NULL;
    }
    k->noted = 0;
    k->cut = -1;
    k->wait = k->misses < 5 ? 2 << k->misses : 64;
    k->misses++;
}

static int may_stand_still(Layer *l)
{
    if (l->passthrough || l->fullscreen || l->text || !l->kept.mark)
        return 0;
    if (l->kept.wait > 0) {
        l->kept.wait--;
        return 0;
    }
    return 1;
}

static const Effect *shown(const Layer *l, uint32_t i) /* the i-th effect that is on */
{
    uint32_t k;
    for (k = 0; k < l->effects; k++)
        if (l->effect[k].shown != 0 && !i--)
            return &l->effect[k];
    return NULL;
}

/* The effects from number b on don't read a buffer that only the effects before it filled. */
static int may_start_at(const Layer *l, uint32_t b)
{
    const Effect *e, *f;
    uint32_t i, k, j, q, u;
    uint64_t wrote = 0;
    if (l->buffers > 64)
        return 0;
    for (i = b; (e = shown(l, i)) != NULL; i++)
        for (k = 0; k < e->passes; k++) {
            const Pass *p = &e->pass[k];
            uint64_t reads = 0, before = 0;
            if (p->copy || p->swap) {
                if (p->source >= 0)
                    reads |= 1ull << p->source;
                if (p->swap && p->target >= 0)
                    reads |= 1ull << p->target;
            } else if (p->mat) {
                for (u = 0; u < p->bind_count; u++)
                    if (p->binds[u].from.kind == FROM_BUFFER && p->binds[u].from.at >= 0)
                        reads |= 1ull << p->binds[u].from.at;
                for (u = 0; u < GFX_UNITS; u++)
                    if (p->mat->from[u].kind == FROM_BUFFER && p->mat->from[u].at >= 0)
                        reads |= 1ull << p->mat->from[u].at;
            }
            for (j = 0; j < b && (f = shown(l, j)) != NULL; j++)
                for (q = 0; q < f->passes; q++)
                    if (f->pass[q].target >= 0)
                        before |= 1ull << f->pass[q].target;
            if (reads & before & ~wrote)
                return 0;
            if (p->target >= 0)
                wrote |= 1ull << p->target;
        }
    return 1;
}

static int same_notes(const Scene *s, const Kept *k) { return k->noted && k->n == s->notes && !memcmp(k->list, s->note, (size_t)s->notes * 8); }

static void keep_notes(Scene *s, Kept *k, uint32_t n)
{
    if (!room((void **)&k->list, &k->cap, n, sizeof *k->list)) {
        k->noted = 0;
        return;
    }
    memcpy(k->list, s->note, (size_t)n * 8);
    k->n = n;
    k->noted = 1;
}

/* After the layer's first picture (b = 0) and after each effect (1, 2, ...): the picture to go on with. */
static Pic *step_done(Scene *s, Layer *l, int32_t b, Pic *now)
{
    Kept *k = &l->kept;
    uint64_t bytes = bytes_of(now);
    int same;
    if (!s->taking)
        return now;
    if (k->cut < 0) {
        s->mark[s->marks++] = s->notes;
        return now;
    }
    if (b < k->cut)
        return now;
    same = same_notes(s, k);
    if (same && k->pic) {
        s->taking = 0;
        s->ops = 0;
        s->bytes_n = 0;
        let_go(now);
        s->reused = (uint32_t)b + 1;
        return k->pic;
    }
    stop_taking(s);
    if (!same || s->kept_bytes + bytes > KEEP_AT_MOST) {
        forget(s, k);
    } else {
        k->pic = now;
        now->held = 1;
        s->kept_bytes += bytes;
        k->misses = 0;
    }
    return now;
}

/* The layer's effects are through: what is still only noted is drawn, and two frames' notes compared. */
static void end_notes(Scene *s, Layer *l, int32_t steps)
{
    Kept *k = &l->kept;
    int open = s->taking;
    uint32_t same = 0;
    int32_t b;
    if (open)
        stop_taking(s);
    if (k->cut >= 0) {
        if (open || !k->pic)
            forget(s, k); /* never got to where it stood still */
        return;
    }
    if (!s->marks) {
        k->moves = 1;
        forget(s, k);
        return;
    }
    if (!k->noted) {
        keep_notes(s, k, s->notes);
        k->marks = s->marks;
        memcpy(k->mark, s->mark, (size_t)s->marks * sizeof *k->mark);
        return;
    }
    while (same < s->notes && same < k->n && k->list[same] == s->note[same])
        same++;
    b = (int32_t)(s->marks < k->marks ? s->marks : k->marks) - 1;
    while (b >= 0 && !(s->mark[b] == k->mark[b] && s->mark[b] <= same && may_start_at(l, (uint32_t)b)))
        b--;
    k->moves |= b < steps;
    if (b < 0) {
        forget(s, k);
        return;
    }
    k->cut = b;
    keep_notes(s, k, s->mark[b]);
}

/* ---- the pictures a drawing reads ---- */

static int same_size(Scene *s, Pic **p, uint32_t w, uint32_t h, int format, int how) /* a picture kept from frame to frame, made again when its size changes */
{
    if (!*p || (*p)->w != w || (*p)->h != h) {
        if (*p)
            pic_free(s, *p);
        let_go(*p);
        *p = target(s, w, h, format, how);
    }
    return *p != NULL;
}

static Pic *screen_copy(Scene *s) /* the screen so far */
{
    if (!s->behind || s->behind->w != s->w || s->behind->h != s->h || s->behind->format != s->screen->format) {
        if (s->behind)
            pic_free(s, s->behind);
        let_go(s->behind);
        s->behind = target(s, s->w, s->h, s->screen->format, 0);
        s->copied = 0;
    }
    if (!s->copied && s->behind)
        gfx_copy(s->g, s->behind->tex, s->screen->tex);
    s->copied = 1;
    return s->behind;
}

/* The last finished frame (before bloom) with its smaller copies: reflections show the frame before. The first
   frame has none and takes the screen so far. */
static Pic *last_frame(Scene *s)
{
    if (!s->last || s->last->w != s->w || s->last->h != s->h || s->last->format != s->screen->format) {
        uint32_t m = s->w > s->h ? s->w : s->h, levels = 0;
        for (; m; m >>= 1)
            levels++;
        if (s->last)
            pic_free(s, s->last);
        let_go(s->last);
        s->last = target(s, s->w, s->h, s->screen->format, GFX_MAKE_MIPS);
        if (!s->last)
            return NULL;
        s->last->mips = levels > 6 ? (int)levels - 5 : 1;
        gfx_copy(s->g, s->last->tex, s->screen->tex);
        gfx_make_mips(s->g, s->last->tex);
    }
    s->last_used = 1;
    return s->last;
}

static Pic *from(Scene *s, Source x, const Layer *l, Pic *before, Pic *input)
{
    switch (x.kind) {
    case FROM_BEFORE: return input ? input : before;
    case FROM_SCREEN: return screen_copy(s);
    case FROM_LAST: return last_frame(s);
    case FROM_MIRROR: return s->mirrors ? s->mirror : NULL;
    case FROM_LAYER: return x.at >= 0 && s->node[x.at].layer ? s->node[x.at].layer->composite : NULL;
    case FROM_BUFFER: return x.at >= 0 && l ? l->buffer[x.at].pic : NULL;
    }
    return NULL;
}

static void textures(Scene *s, const Material *m, const Layer *l, Pic *before, const Pass *p, Pic *input, Ctx *c)
{
    uint32_t i;
    for (i = 0; i < GFX_UNITS; i++) {
        int used = m->p->samples >> i & 1;
        Pic *song = used && m->song[i] ? cover(s, m->song[i]) : NULL;
        c->tex[i] = song ? song : m->file[i];
        if (song || m->from[i].kind == FROM_FILE)
            continue;
        if (used)
            c->tex[i] = from(s, m->from[i], l, before, input);
        else if (m->from[i].kind == FROM_SCREEN || m->from[i].kind == FROM_LAST)
            c->tex[i] = &s->screen_size; /* not read, but the shader asks for its size: no copy is made for that */
    }
    if (m->p->shadowed)
        c->tex[6] = s->shadow;
    if (before && m->first)
        c->tex[0] = before;
    for (i = 0; p && i < p->bind_count; i++)
        c->tex[p->binds[i].unit] = from(s, p->binds[i].from, l, before, input);
}

/* ---- groups ---- */

/* The children of a composition layer are drawn into a picture of their own, which its effects work on: the screen so
   far is put aside. It starts as the screen was, or empty with "copybackground": false (measured in Wallpaper Engine,
   2026-12-27; FINDINGS.md "See-through in pictures"). */
static void group_start(Scene *s, int32_t top)
{
    static const float kClear[4] = { 0, 0, 0, 0 };
    const Node *n = &s->node[top];
    Group *g = &s->group[s->groups];
    if (s->groups == sizeof s->group / sizeof *s->group)
        return;
    s->groups++;
    g->node = top;
    g->behind = NULL;
    g->alpha = (uint8_t)s->scene_alpha;
    if (!n->shown || !(n->layer->bare || shown(n->layer, 0))) /* hidden, or no effect on: the children are drawn on the screen as usual */
        return;
    g->behind = target(s, s->w, s->h, s->screen->format, 0);
    if (!g->behind)
        return;
    gfx_copy(s->g, g->behind->tex, s->screen->tex);
    if (n->layer->bare)
        gfx_fill(s->g, s->screen->tex, kClear);
    s->scene_alpha = n->layer->bare ? GFX_ALPHA_LARGER : GFX_ALPHA;
    s->copied = 0;
}

static void group_end(Scene *s, const Layer *l)
{
    Group *g = s->groups ? &s->group[s->groups - 1] : NULL;
    if (!g || s->node[g->node].layer != l)
        return;
    s->groups--;
    if (g->behind) {
        gfx_copy(s->g, s->screen->tex, g->behind->tex);
        let_go(g->behind);
        s->scene_alpha = g->alpha;
        s->copied = 0;
    }
}

/* ---- one layer ---- */

static void over(Ctx *c, int what, uint32_t n, float a, float b, float d, float e)
{
    Over *o = &c->over[c->overs++];
    o->what = (int16_t)what;
    o->n = (uint8_t)n;
    o->v[0] = a;
    o->v[1] = b;
    o->v[2] = d;
    o->v[3] = e;
}

static void text_values(const Text *t, Ctx *c)
{
    const float *v = t ? text_vars(t) : NULL;
    int i;
    for (i = 0; v && i < 4; i++, v += 4)
        over(c, E_RENDER0 + i, 4, v[0], v[1], v[2], v[3]);
}

static double abs_of(double x) { return x < 0 ? -x : x; }
static double larger(double a, double b) { return a > b ? a : b; }
static double rounded(double x) { return x >= 1 ? nat_floor(x + 0.5) : 1; }

/* A shape: its effect draws straight onto the scene and adds its colour times its alpha. */
static void draw_shape(Scene *s, const Node *n, const Layer *l, const float *q, Ctx *c)
{
    uint32_t i, k;
    if (n->brightness != 1)
        over(c, E_BRIGHTNESS, 1, n->brightness, 0, 0, 0);
    if (n->alpha != 1)
        over(c, E_USER_ALPHA, 1, n->alpha, 0, 0, 0);
    for (i = 0; i < l->effects; i++)
        for (k = 0; l->effect[i].shown != 0 && k < l->effect[i].passes; k++) {
            const Pass *p = &l->effect[i].pass[k];
            if (!p->mat || p->to_buffer)
                continue;
            textures(s, p->mat, l, NULL, p, NULL, c);
            draw(s, p->mat, s->screen, c, BLEND_ADDITIVE, q);
        }
    s->copied = 0;
}

/* What a layer's effects work in: with Ultra, colours past white go through them too. */
static int fx_format(const Scene *s) { return s->screen_hdr ? GFX_RGBA16F : TEX_RGBA8; }

static void one_pass(Scene *s, Layer *l, const Pass *p, const Pass *last, Pic **now, Pic *input, const double size[4], int point, Ctx *c, int blend)
{
    const float px[8] = { (float)(-size[0] / 2), (float)(size[1] / 2), (float)(size[0] / 2), (float)(-size[1] / 2), 0, 0, 1, 1 };
    const float in_pixels[16] = { (float)(2 / size[0]), 0, 0, 0, 0, (float)(2 / size[1]), 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    float placed[16];
    int straight = blend >= 0 && p == last;
    Pic *to;
    if (p->copy || p->swap) {
        Buffer *a = p->source >= 0 ? &l->buffer[p->source] : NULL, *b = p->target >= 0 ? &l->buffer[p->target] : NULL;
        if (!a || !b || !a->pic || !b->pic)
            return;
        /* A swap carries buffers over to the next frame; a copy is noted when these notes made its source. */
        if (s->taking && (p->swap || a->pic->notes != s->notes_id))
            stop_taking(s);
        if (p->swap) {
            Pic *t = a->pic;
            a->pic = b->pic;
            b->pic = t;
        } else {
            copy(s, b->pic, a->pic);
        }
        return;
    }
    if (!p->mat)
        return;
    if (p->to_buffer)
        to = p->target >= 0 ? l->buffer[p->target].pic : NULL;
    else if (straight)
        to = s->screen;
    else
        to = target(s, p == last ? size[2] : size[0], p == last ? size[3] : size[1], fx_format(s), 0);
    if (!to)
        return;
    if (!p->to_buffer && !straight)
        to->how = (uint8_t)(GFX_CLAMP | (point ? GFX_POINT : 0));
    /* A shader that uses the matrix gets corners in pixels (skew and perspective move them by the picture's
       size); one that writes the position straight out needs them in -1..1. */
    c->mvp = p->mat->p->in_pixels ? in_pixels : NULL;
    if (straight) {
        mul4(placed, c->fx, in_pixels);
        c->mvp = placed;
    }
    textures(s, p->mat, l, *now, p, input, c);
    draw(s, p->mat, to, c, straight ? blend : BLEND_NORMAL, p->mat->p->in_pixels ? px : kFull);
    if (!p->to_buffer && !straight) {
        if (*now != input)
            let_go(*now);
        *now = to;
    }
}

/* A figure's mesh in the layer's place; its anchor moves it as it moves a picture. uv: a sprite sheet's frame,
   which the mesh's texture positions are within. */
static void draw_figure(Scene *s, const Layer *l, Ctx *c)
{
    float shift[16], mvp[16], model[16];
    memcpy(shift, kIdentity, sizeof shift);
    shift[12] = l->ax * l->w;
    shift[13] = l->ay * l->h;
    mul4(mvp, c->mvp, shift);
    mul4(model, c->model, shift);
    c->mvp = mvp;
    c->model = model;
    figure_values(s, l->figure, c);
    draw(s, l->base, s->screen, c, -1, kFull);
}

/* How large a layer's box is on the screen, in pixels: its longer sides. 0: a corner is behind the camera. */
static int on_screen(const Scene *s, const float *m, double x0, double y0, double x1, double y1, double *w, double *h)
{
    double p[4][2], side[4];
    int i;
    for (i = 0; i < 4; i++) { /* round the box */
        const double x = i == 1 || i == 2 ? x1 : x0, y = i < 2 ? y0 : y1, d = m[3] * x + m[7] * y + m[15];
        if (d <= 0)
            return 0;
        p[i][0] = (m[0] * x + m[4] * y + m[12]) / d * s->w / 2;
        p[i][1] = (m[1] * x + m[5] * y + m[13]) / d * s->h / 2;
    }
    for (i = 0; i < 4; i++) {
        const double x = p[(i + 1) & 3][0] - p[i][0], y = p[(i + 1) & 3][1] - p[i][1];
        side[i] = nat_sqrt(x * x + y * y);
    }
    *w = larger(side[0], side[2]);
    *h = larger(side[1], side[3]);
    return 1;
}

static void draw_layer(Scene *s, Node *n)
{
    static const float kClear[4] = { 0, 0, 0, 0 };
    Layer *l = n->layer;
    const float *proj = s->proj;
    float model[16], mvp[16], box[16], fx[16], fx_back[16], q[8], uv[4];
    float back_color[4], bright = 1, inner[2];
    const Material *back = NULL;
    const Pass *last = NULL;
    Pic *file, *now, *input;
    Ctx c = plain();
    double bw, bh, k, size[4], x0, x1, y0, y1, w = 0, h = 0;
    uint32_t i, j;
    int32_t steps = 0, on = 0;
    int straight = -1; /* or the blending its last pass goes straight onto the scene with */
    int point, noted, seen = 0, large = 0, any = shown(l, 0) != NULL;
    const Group *top = s->groups ? &s->group[s->groups - 1] : NULL;
    const int grouped = top && top->behind && s->node[top->node].layer == l; /* its children are in, on a picture of its own */
    if ((!n->shown && !l->keep) || l->unseen)
        return;
    if (l->text) {
        text_draw(s, l);
        back = text_back(l->text, back_color, &bright, inner);
    }
    /* The flat camera sees a layer's own z = 0 plane: one tilted in x or y is drawn foreshortened. */
    memcpy(model, n->m, sizeof model);
    s->state = 0;
    if (s->deep) { /* in space, it stands where it is */
        proj = s->shot.vp;
        s->state = l->base ? l->base->state & (GFX_NEARER | GFX_MARKS) : 0;
    } else {
        model[2] = model[3] = model[6] = model[7] = model[8] = model[9] = model[11] = model[14] = 0;
        model[10] = model[15] = 1;
    }
    if (n->perspective && !s->deep) {
        model[14] = n->m[14];
        proj = s->persp;
    }
    mul4(mvp, proj, model);
    x0 = -l->w / 2 + (double)l->ax * l->w;
    x1 = l->w / 2 + (double)l->ax * l->w;
    y0 = l->h / 2 + (double)l->ay * l->h;
    y1 = -l->h / 2 + (double)l->ay * l->h;
    q[0] = (float)x0;
    q[1] = (float)y0;
    q[2] = (float)x1;
    q[3] = (float)y1;
    q[4] = q[5] = 0;
    q[6] = q[7] = 1;
    c.mvp = mvp;
    c.model = model;
    c.vp = proj;
    if (l->shape) {
        draw_shape(s, n, l, q, &c);
        return;
    }
    /* With Ultra the brightness goes into the colour before the effects, so it can pass white. Text has none
       (measured in Wallpaper Engine, 2026-12-27). */
    k = s->screen_hdr && !l->text ? n->brightness : 1;
    for (i = 0; i < 3; i++)
        c.color[i] = (float)(n->color[i] * k);
    c.color[3] = n->alpha;
    for (i = 0; back && i < 3; i++)
        back_color[i] *= s->screen_hdr ? bright : 1;
    back_color[3] = n->alpha;
    file = l->base->file[0];
    if (!any && !l->keep && !grouped && !(l->blend_out && !l->adds && (l->solid || l->text))) { /* the plain case: straight onto the scene */
        if (l->passthrough && !l->fullscreen && !grouped)
            return; /* only a copy of what is under it */
        if (back) {
            const float x = (float)((x0 + x1) / 2), y = (float)((y0 + y1) / 2);
            const float r[8] = { x - inner[0] / 2, y + inner[1] / 2, x + inner[0] / 2, y - inner[1] / 2, 0, 0, 1, 1 };
            Ctx d = plain();
            d.mvp = mvp;
            d.model = model;
            d.vp = proj;
            memcpy(d.color, back_color, sizeof d.color);
            draw(s, back, s->screen, &d, l->adds ? BLEND_ADDITIVE : -1, r);
        }
        textures(s, l->base, l, NULL, NULL, NULL, &c);
        sheet_frame(s, file, l->sheet_at, uv);
        text_values(l->text, &c);
        if (l->figure) {
            if (file && file->frame_count)
                memcpy(c.frame, uv, sizeof uv);
            draw_figure(s, l, &c);
        } else if (l->fullscreen) {
            c.mvp = NULL;
            draw(s, l->base, s->screen, &c, -1, kFull);
        } else {
            memcpy(q + 4, uv, sizeof uv);
            draw(s, l->base, s->screen, &c, l->adds ? BLEND_ADDITIVE : -1, q);
        }
        s->copied = 0;
        return;
    }
    /* With effects: they work on the layer's own picture; its material then puts the result on the scene. */
    if (l->fullscreen) {
        bw = s->w;
        bh = s->h;
    } else if (l->passthrough || l->text || !file) {
        bw = abs_of(l->w);
        bh = abs_of(l->h);
    } else {
        bw = file->frame_count ? file->frame_w : file->w;
        bh = file->frame_count ? file->frame_h : file->h;
    }
    k = larger(bw, bh) > 4096 ? 4096 / larger(bw, bh) : 1;
    bw = rounded(bw * k);
    bh = rounded(bh * k);
    point = file && file->flags & TEX_NEAREST; /* "no smoothing" goes on through its effect pictures */
    if (l->fullscreen) {
        memcpy(fx, kIdentity, sizeof fx);
    } else {
        memset(box, 0, sizeof box); /* from -1..1 to the layer's own units */
        box[0] = (float)((x1 - x0) / 2);
        box[5] = (float)((y0 - y1) / 2);
        box[10] = box[15] = 1;
        box[12] = (float)((x0 + x1) / 2);
        box[13] = (float)((y0 + y1) / 2);
        mul4(fx, mvp, box);
    }
    now = target(s, bw, bh, fx_format(s), 0);
    if (!now)
        return;
    now->how = (uint8_t)(GFX_CLAMP | (point ? GFX_POINT : 0));
    s->reused = 0;
    noted = may_stand_still(l) && room((void **)&s->mark, &s->mark_cap, l->effects + 1, sizeof *s->mark);
    if (noted) {
        uint32_t about[3];
        about[0] = (uint32_t)bw;
        about[1] = (uint32_t)bh;
        about[2] = n->shown;
        s->notes = s->marks = 0;
        s->notes_id++;
        s->taking = 1;
        note(s, NULL, mix(4, about, sizeof about));
    }
    clear(s, now, kClear);
    if (l->bare && !grouped) {
        /* "copybackground": false: its effects start from nothing, as in Wallpaper Engine (its children still go in) */
    } else if (l->fullscreen || l->solid || l->passthrough) {
        Ctx d = plain();
        const float *corners = kFull;
        textures(s, l->base, l, NULL, NULL, NULL, &d);
        if (l->passthrough && !l->fullscreen) {
            d.mvp = mvp;
            d.model = model;
            d.vp = proj;
            corners = q;
        } else if (l->solid && !l->fullscreen) { /* a solid layer's colour is what the effects work on */
            memcpy(d.color, c.color, sizeof d.color);
        }
        draw(s, l->base, now, &d, BLEND_NORMAL, corners);
        if (l->passthrough && !l->fullscreen)
            group_end(s, l); /* a group: its children are taken in, the screen comes back */
    } else if (l->text) {
        /* The letters, coloured, over the background or over what is on the screen under them (its colour alone,
           with no alpha), as Wallpaper Engine starts them (checked there; FINDINGS.md "Text layers with effects"). */
        Ctx d = plain();
        if (back) {
            clear(s, now, back_color);
        } else {
            d.fx = fx;
            d.tex[0] = screen_copy(s);
            draw(s, s->under, now, &d, BLEND_NORMAL, kFull);
            d = plain();
        }
        d.tex[0] = file;
        memcpy(d.color, c.color, sizeof d.color);
        text_values(l->text, &d);
        draw(s, l->base, now, &d, BLEND_TRANSLUCENT, kFull);
    } else if (l->paint) { /* its own material first (paints_first): the result is copied */
        Ctx d = plain();
        float r[8], out[16];
        invert4(out, box);
        d.mvp = out;
        d.model = model;
        d.vp = proj;
        memcpy(r, q, 4 * sizeof *r);
        sheet_frame(s, file, l->sheet_at, r + 4);
        memcpy(d.color, c.color, sizeof d.color);
        textures(s, l->paint, l, NULL, NULL, NULL, &d);
        draw(s, l->paint, now, &d, BLEND_NORMAL, r);
    } else if (file) {
        /* The layer's colour and opacity go on the picture before the effects; what puts the result on the scene
           has white and full opacity. */
        Ctx d = plain();
        float r[8];
        memcpy(r, kFull, sizeof r);
        sheet_frame(s, file, l->sheet_at, r + 4);
        d.tex[0] = file;
        memcpy(d.color, c.color, sizeof d.color);
        draw(s, s->tinted, now, &d, BLEND_NORMAL, r);
    }
    invert4(fx_back, fx);
    /* Wallpaper Engine draws the last pass straight onto the screen, with the layer's place and blending, unless
       others read the layer (read from its program; FINDINGS.md 2026-12-26). So does this, except for a layer that
       stands still, whose finished picture is kept: that one is made at the layer's size on the screen, where that
       is larger. */
    size[0] = size[2] = bw;
    size[1] = size[3] = bh;
    if (n->shown && !l->keep && !l->fullscreen) {
        const Effect *e = NULL;
        /* A finished picture much larger than the screen, or of a layer that reaches behind the camera, isn't worth
           making. A little larger is common (room to move with the mouse) and does pay off. */
        seen = on_screen(s, mvp, x0, y0, x1, y1, &w, &h);
        large = !seen || w * h > 2.0 * s->w * s->h;
        for (i = 0; i < l->effects; i++)
            if (l->effect[i].shown != 0) {
                e = &l->effect[i];
                on++;
            }
        last = e && e->passes ? &e->pass[e->passes - 1] : NULL;
        if (l->direct && last && last->mat && !last->to_buffer && last->mat->p->in_pixels &&
            (!noted || l->kept.moves || large) && !(noted && l->kept.cut == on))
            straight = l->solid || l->text ? BLEND_TRANSLUCENT : l->base->blend;
        else
            last = NULL;
    }
    if (straight < 0 && seen) {
        for (i = 0; i < l->effects; i++)
            for (j = 0; l->effect[i].shown != 0 && j < l->effect[i].passes; j++)
                if (l->effect[i].pass[j].mat && !l->effect[i].pass[j].to_buffer)
                    last = &l->effect[i].pass[j];
        k = large ? nat_sqrt(2.0 * s->w * s->h / (w * h)) : 1;
        size[2] = larger(bw, nat_floor(w * k + 0.5));
        size[3] = larger(bh, nat_floor(h * k + 0.5));
    }
    now = step_done(s, l, steps, now);
    for (i = 0; i < l->effects; i++) {
        const Effect *e = &l->effect[i];
        if (e->shown == 0)
            continue;
        for (j = 0; j < l->buffers; j++) {
            Buffer *b = &l->buffer[j];
            w = bw / b->scale;
            h = bh / b->scale;
            if (b->pic || (b->effect >= 0 && b->effect != (int32_t)i))
                continue;
            if (b->fit > 0) {
                w = bw * b->fit / larger(bw, bh);
                h = bh * b->fit / larger(bw, bh);
            }
            if (b->w > 0 && b->h > 0) {
                w = b->w;
                h = b->h;
            }
            b->pic = target(s, w, h, b->format, 0);
            if (b->pic) {
                b->pic->how = b->repeat ? 0 : GFX_CLAMP;
                gfx_fill(s->g, b->pic->tex, kClear);
            }
        }
        input = now;
        {
            Ctx d = plain();
            d.model = model;
            d.vp = proj;
            d.fx = fx;
            d.fx_back = fx_back;
            for (j = 0; j < e->passes; j++)
                one_pass(s, l, &e->pass[j], last, &now, input, size, point, &d, straight);
        }
        if (now != input)
            let_go(input);
        steps++;
        if (straight < 0 || steps < on)
            now = step_done(s, l, steps, now);
    }
    if (noted)
        end_notes(s, l, steps);
    if (l->keep) {
        Pic *p = l->composite;
        if (!p || p->w != (uint32_t)bw || p->h != (uint32_t)bh || p->format != fx_format(s)) {
            if (p) {
                pic_free(s, p);
                let_go(p);
            }
            l->composite = p = target(s, bw, bh, fx_format(s), 0);
            s->reused = 0;
        }
        if (p && !(s->reused && s->reused == (uint32_t)steps + 1)) {
            copy(s, p, now);
            p->still = ++s->stills; /* a new picture for whoever reads it */
        }
    }
    if (straight >= 0) {
        s->copied = 0;
    } else if (n->shown) {
        Ctx d = plain();
        d.mvp = l->fullscreen ? NULL : mvp;
        d.tex[0] = now;
        if (l->blend_out) {
            d.model = model;
            d.vp = proj;
            textures(s, l->blend_out, l, now, NULL, NULL, &d);
            d.tex[0] = now;
            draw(s, l->blend_out, s->screen, &d, -1, l->fullscreen ? kFull : q);
        } else if (l->passthrough || l->paint) {
            draw(s, s->copy, s->screen, &d, l->base->blend, l->fullscreen ? kFull : q);
        } else if (l->solid || l->text) { /* their material only paints a colour: the result is copied */
            draw(s, s->copy, s->screen, &d, BLEND_TRANSLUCENT, q);
        } else {
            d.model = model;
            d.vp = proj;
            textures(s, l->base, l, now, NULL, NULL, &d);
            if (l->figure)
                draw_figure(s, l, &d);
            else
                draw(s, l->base, s->screen, &d, -1, q);
        }
        s->copied = 0;
    }
    let_go(now);
}

/* ---- particles ---- */

static int see_through(const Material *m) { return m->blend == BLEND_TRANSLUCENT || m->blend == BLEND_ADDITIVE; }

static void draw_parts(Scene *s, Node *n, int part) /* part: as for draw_model */
{
    const float *proj = s->deep ? s->shot.vp : n->perspective ? s->persp : s->proj;
    Flock f;
    if (!n->shown)
        return;
    if (part != 1)
        parts_step(n->parts, n->m, s->mouse);
    memset(&f, 0, sizeof f);
    while (parts_next(n->parts, &f)) {
        float mvp[16], face[3][3];
        int i;
        Ctx c = plain();
        if (part >= 0 && see_through(f.mat) != part)
            continue;
        mul4(mvp, proj, f.model);
        c.mvp = mvp;
        c.model = f.model;
        c.vp = proj;
        c.eye = 1e5f;
        if (s->deep) {
            c.at = s->shot.at;
            c.shot = &s->shot;
        }
        s->state = s->deep ? f.mat->state & (GFX_NEARER | GFX_MARKS) : 0;
        over(&c, E_RENDER0, 4, f.trail[0], f.trail[1], f.trail[2], f.trail[3]);
        over(&c, E_RENDER1, 4, f.sheet[0], f.sheet[1], f.sheet[2], f.sheet[3]);
        faces(s, f.facing, f.model, face);
        for (i = 0; i < 3; i++)
            over(&c, E_FACE_RIGHT + i, 3, face[i][0], face[i][1], face[i][2], 0);
        textures(s, f.mat, NULL, NULL, NULL, NULL, &c);
        while (f.quads) {
            uint32_t k = f.quads < GFX_PIECES ? f.quads : GFX_PIECES;
            float *to = gfx_corners(s->g, f.corners, k);
            if (!to)
                break;
            parts_corners(&f, to, k);
            f.quads -= k;
            s->pieces = k;
            draw(s, f.mat, s->screen, &c, -1, kFull);
        }
    }
    s->copied = 0;
}

/* ---- 3D models ---- */

/* part: 0 what nothing is seen through, 1 the rest (in space it comes after), -1 all, as the file has them. */
static void draw_model(Scene *s, const Node *n, int part, const float *vp, Pic *to)
{
    const GfxMesh *mesh, *bare;
    const Material *m;
    float mvp[16];
    uint32_t i;
    mul4(mvp, vp, n->m);
    for (i = 0; (m = model_piece(n->model, i, &mesh, &bare)) != NULL; i++) {
        Ctx c = plain();
        if (part >= 0 && see_through(m) != part)
            continue;
        c.mvp = mvp;
        c.model = n->m;
        c.vp = vp;
        c.at = s->shot.at;
        memcpy(c.color, n->color, sizeof n->color);
        c.color[3] = n->alpha;
        over(&c, E_TEXEL, 2, 1.0f / s->w, 1.0f / s->h, 0, 0);
        textures(s, m, NULL, NULL, NULL, NULL, &c);
        s->state = s->deep ? m->state : m->state & GFX_FRONT;
        s->mesh = mesh;
        draw(s, m, to, &c, -1, kFull);
        s->copied = 0;
    }
    s->state = 0;
}

static void draw_whole_model(Scene *s, const Node *n, const float *vp, Pic *to)
{
    if (!s->deep) {
        draw_model(s, n, -1, vp, to);
        return;
    }
    draw_model(s, n, 0, vp, to);
    draw_model(s, n, 1, vp, to);
}

static const Node *model_turn(const Scene *s, uint32_t i) /* the i-th to draw, when it is a model that shows */
{
    const Node *n = &s->node[s->turn[i].node];
    return !s->turn[i].group && n->model && n->shown && !n->dead ? n : NULL;
}

/* What the lights see that cast shadows: each into its part of one picture that holds only how far away things are. */
static void draw_shadows(Scene *s)
{
    uint32_t casters, i, k, j, w, h;
    const Caster *c = shadow_casters(s, &casters);
    if (!s->deep || !s->caster || !shadow_size(s, &w, &h) || !same_size(s, &s->shadow, w, h, GFX_DEPTH, 0))
        return;
    s->shadow->how = GFX_COMPARE;
    gfx_fill(s->g, s->shadow->tex, NULL);
    for (i = 0; i < casters; i++)
        for (k = 0; k < s->turns; k++) {
            const Node *n = model_turn(s, k);
            const GfxMesh *mesh, *bare;
            const Material *m;
            float mvp[16];
            if (!n || !model_casts(n->model))
                continue;
            mul4(mvp, c[i].vp, n->m);
            for (j = 0; (m = model_piece(n->model, j, &mesh, &bare)) != NULL; j++) {
                Ctx x = plain();
                int cut = m->blend == BLEND_COVERAGE && !m->copies; /* fur casts the shadow of all of its mesh */
                x.mvp = mvp;
                x.color[3] = cut ? 0.0f : 1.0f;
                x.tex[0] = cut ? m->file[0] : NULL;
                s->state = (uint8_t)(GFX_NEARER | GFX_MARKS | GFX_SLOPE | (m->state & GFX_FRONT));
                s->mesh = bare;
                s->part = &c[i];
                draw(s, s->caster, s->shadow, &x, -1, kFull);
            }
        }
    s->state = 0;
}

/* The scene from below the floor, for what mirrors it: before the scene itself. */
static void draw_mirror(Scene *s, const float *clear_to)
{
    uint32_t i;
    if (!s->deep || !s->mirrors || !same_size(s, &s->mirror, s->w, s->h, TEX_RGBA8, 0) || !same_size(s, &s->mirror_depth, s->w, s->h, GFX_DEPTH, 0))
        return;
    gfx_fill(s->g, s->mirror->tex, clear_to);
    gfx_fill(s->g, s->mirror_depth->tex, NULL);
    for (i = 0; i < s->turns; i++) {
        const Node *n = model_turn(s, i);
        if (n && model_mirrored(n->model))
            draw_whole_model(s, n, s->shot.mirror, s->mirror);
    }
}

/* ---- bloom: the scene's bright parts, blurred and added back ---- */

static void draw_bloom(Scene *s, Pic *out)
{
    Pic *a = target(s, s->w / 4.0, s->h / 4.0, TEX_RGBA8, 0), *b = target(s, s->w / 8.0, s->h / 8.0, TEX_RGBA8, 0);
    Pic *d = target(s, s->w / 8.0, s->h / 8.0, TEX_RGBA8, 0);
    Ctx c = plain();
    if (a && b && d) {
        over(&c, E_TEXEL, 2, 1.0f / s->w, 1.0f / s->h, 0, 0); /* one pixel of the frame, in every pass */
        c.tex[0] = s->screen;
        draw(s, s->bloom[0], a, &c, -1, kFull);
        c.tex[0] = a;
        draw(s, s->bloom[1], b, &c, -1, kFull);
        c.tex[0] = b;
        draw(s, s->bloom[2], d, &c, -1, kFull);
        c.tex[0] = s->screen;
        c.tex[1] = d;
        draw(s, s->bloom[3], out, &c, -1, kFull);
    }
    let_go(a);
    let_go(b);
    let_go(d);
}

static void draw_hdr_bloom(Scene *s, Pic *out)
{
    const General *g = &s->general;
    double t = g->hdr_threshold, k = g->hdr_feather;
    float x = 1.0f / s->w, y = 1.0f / s->h;
    uint32_t m = (s->w < s->h ? s->w : s->h) >> 1;
    int levels = 0, count, i;
    Pic *l[8] = { 0 };
    Ctx c;
    for (; m && levels < 8; m >>= 1)
        levels++;
    count = g->hdr_steps < 1 ? 1 : g->hdr_steps < levels ? (int)g->hdr_steps : levels > 0 ? levels : 1;
    for (i = 0; i < count; i++)
        if (!(l[i] = target(s, s->w >> (i + 1), s->h >> (i + 1), GFX_RGBA16F, 0)))
            goto done;
#define FOUR_WAYS(n) over(&c, E_RENDER0, 4, x * (n), y * (n), -x * (n), -y * (n)) /* the four sample offsets */
    c = plain();
    c.tex[0] = s->screen;
    FOUR_WAYS(1);
    over(&c, E_BLOOM_STRENGTH, 1, (float)(g->hdr_strength / (nat_pow(g->hdr_scatter, (count > 2 ? count : 2) - 2) + 1)), 0, 0, 0);
    over(&c, E_BLOOM_TINT, 3, g->tint[0], g->tint[1], g->tint[2], 0);
    over(&c, E_BLOOM_PARAMS, 4, (float)t, (float)(t - t * k), (float)(2 * t * k), (float)(0.25 / (t * k + 1e-5)));
    draw(s, s->hdr[0], l[0], &c, -1, kFull);
    for (i = 1; i < count; i++) {
        c = plain();
        c.tex[0] = l[i - 1];
        FOUR_WAYS((float)(1 << i));
        draw(s, s->hdr[1], l[i], &c, -1, kFull);
    }
    for (i = count - 1; i > 0; i--) { /* the two smallest steps use the smoother filter */
        c = plain();
        c.tex[0] = l[i];
        FOUR_WAYS((float)(1 << i));
        over(&c, E_BLOOM_SCATTER, 1, g->hdr_scatter, 0, 0, 0);
        draw(s, s->hdr[i < count - 2 ? 2 : 3], l[i - 1], &c, -1, kFull);
    }
#undef FOUR_WAYS
    c = plain();
    c.tex[0] = s->screen;
    c.tex[1] = l[0];
    draw(s, s->hdr[4], out, &c, -1, kFull);
done:
    for (i = 0; i < 8; i++)
        let_go(l[i]);
}

/* ---- the frame ---- */

/* Our own small shaders: a picture as it is, and one times a colour. */
static Bytes own_shader(void *with, const char *name, size_t len)
{
    static const char kVert[] = "attribute vec3 a_Position;\nattribute vec2 a_TexCoord;\nuniform mat4 g_ModelViewProjectionMatrix;\nvarying vec2 v_TexCoord;\n"
        "void main() { v_TexCoord = a_TexCoord; gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix); }\n";
    static const char kCopy[] = "uniform sampler2D g_Texture0;\nvarying vec2 v_TexCoord;\nvoid main() { gl_FragColor = texSample2D(g_Texture0, v_TexCoord); }\n";
    static const char kTint[] = "uniform sampler2D g_Texture0;\nuniform vec4 g_Color4;\nvarying vec2 v_TexCoord;\n"
        "void main() { gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * g_Color4; }\n";
    /* what is on the screen under a layer, into its effect picture: colour only */
    static const char kUnder[] = "attribute vec3 a_Position;\nattribute vec2 a_TexCoord;\nuniform mat4 g_EffectTextureProjectionMatrix;\nvarying vec4 v_Screen;\n"
        "void main() { v_Screen = mul(vec4(a_Position.xy, 0.0, 1.0), g_EffectTextureProjectionMatrix); gl_Position = vec4(a_Position.xy, 0.0, 1.0); }\n";
    static const char kUnderPixel[] = "uniform sampler2D g_Texture0;\nvarying vec4 v_Screen;\nvoid main() { vec2 at = v_Screen.xy / v_Screen.w * 0.5;\n"
        "gl_FragColor = vec4(texSample2D(g_Texture0, vec2(at.x + 0.5, 0.5 - at.y)).rgb, 0.0); }\n";
    /* into a shadow picture; with an alpha of 0, only where the material's picture is there */
    static const char kShadowPixel[] = "uniform sampler2D g_Texture0;\nuniform vec4 g_Color4;\nvarying vec2 v_TexCoord;\nvoid main() { float a = texSample2D(g_Texture0, v_TexCoord).a;\n"
        "a = max(g_Color4.a, (a - 0.5) / max(fwidth(a), 0.0001) + 0.5); if (a < 0.5) discard; gl_FragColor = CAST4(1.0); }\n";
    static const struct { const char *name, *text; size_t n; } kOwn[] = { { "shaders/livewall-copy.vert", kVert, sizeof kVert - 1 },
        { "shaders/livewall-tint.vert", kVert, sizeof kVert - 1 }, { "shaders/livewall-copy.frag", kCopy, sizeof kCopy - 1 },
        { "shaders/livewall-tint.frag", kTint, sizeof kTint - 1 }, { "shaders/livewall-under.vert", kUnder, sizeof kUnder - 1 },
        { "shaders/livewall-under.frag", kUnderPixel, sizeof kUnderPixel - 1 }, { "shaders/livewall-shadow.vert", kVert, sizeof kVert - 1 },
        { "shaders/livewall-shadow.frag", kShadowPixel, sizeof kShadowPixel - 1 } };
    Bytes b = { 0 };
    uint32_t i;
    (void)with;
    for (i = 0; i < sizeof kOwn / sizeof *kOwn; i++)
        if (strlen(kOwn[i].name) == len && !memcmp(kOwn[i].name, name, len)) {
            b.p = (const uint8_t *)kOwn[i].text;
            b.n = kOwn[i].n;
        }
    return b;
}

static Material *own(Scene *s, const char *name, int corners)
{
    Recipe *r = nat_alloc(sizeof *r);
    FindFile theirs = s->host.find;
    Material *m = NULL;
    if (r) {
        r->shader = name;
        r->blend = BLEND_TRANSLUCENT;
        r->corners = (uint8_t)corners;
        s->host.find = own_shader;
        m = material(s, r);
        s->host.find = theirs;
    }
    nat_free(r);
    return m;
}

int layers_open(Scene *s)
{
    static const char *const kBloom[4] = { "materials/util/downsample_quarter_bloom.json", "materials/util/downsample_eighth_blur_v.json",
        "materials/util/blur_h_bloom.json", "materials/util/combine.json" };
    static const char *const kHdr[5] = { "materials/util/hdr_downsample_bloom.json", "materials/util/hdr_downsample.json", "materials/util/hdr_upsample.json",
        "materials/util/hdr_upsample_cubic.json", "materials/util/combine_hdr_upsample_linear.json" };
    Ref g = in(s->scene, "general"), none = { 0 };
    int i;
    s->copy = own(s, "livewall-copy", GFX_QUAD);
    s->tinted = own(s, "livewall-tint", GFX_QUAD);
    s->under = own(s, "livewall-under", GFX_QUAD);
    s->caster = lights_shadow(s) ? own(s, "livewall-shadow", GFX_MESH) : NULL;
    if (!s->copy || !s->tinted || !s->under)
        return 0;
    if (!s->general.bloom && !changeable(in(g, "bloom")))
        return 1;
    for (i = 0; i < 4; i++) /* the scene's bloom settings go straight to the first step's */
        if (!(s->bloom[i] = material_file(s, kBloom[i], i ? none : g))) {
            cannot(s, "bloom", kBloom[i]);
            s->no_bloom = 1;
        }
    for (i = 0; s->general.hdr != 0 && i < 5; i++)
        if (!(s->hdr[i] = material_file(s, kHdr[i], none))) {
            cannot(s, "HDR bloom", kHdr[i]);
            s->no_hdr_bloom = 1;
        }
    return 1;
}

static int layer_through(const Layer *l) { return l->passthrough || !l->base || see_through(l->base); }

/* part: 0 what nothing is seen through, 1 the rest, -1 both. */
static void draw_turn(Scene *s, uint32_t i, int part)
{
    Node *n = &s->node[s->turn[i].node];
    if (s->turn[i].group) {
        group_start(s, s->turn[i].node);
        return;
    }
    if (n->parts)
        draw_parts(s, n, part);
    if (model_turn(s, i)) {
        if (part < 0)
            draw_whole_model(s, n, s->shot.vp, s->screen);
        else
            draw_model(s, n, part, s->shot.vp, s->screen);
    }
    s->state = 0;
    if (n->layer && (part < 0 || layer_through(n->layer) == part)) {
        s->finished = shown(n->layer, 0) != NULL;
        draw_layer(s, n);
        s->state = 0;
        s->finished = 0;
        group_end(s, n->layer); /* hidden, or drew nothing */
    }
}

/* "transparentsorting", in space: first all that nothing is seen through, in the file's order; then the rest, from far
   to near by the layers' own places, and what fills the screen last (Wallpaper Engine, 0x140174FFA and 0x1401798A0).
   A composition layer with its children counts as one. */
static uint32_t turn_end(const Scene *s, uint32_t i) /* where the next one starts */
{
    uint32_t k = i;
    while (s->turn[i].group && ++k < s->turns && s->turn[k].node != s->turn[i].node)
        ;
    return k < s->turns ? k + 1 : k;
}

static void draw_sorted(Scene *s)
{
    uint32_t n = 0, i, k;
    for (i = 0; i < s->turns; i = turn_end(s, i)) {
        const Node *a = &s->node[s->turn[i].node];
        const float *at = a->origin, *v = s->shot.ahead;
        Later x;
        if (!a->layer && !a->model && !a->parts)
            continue;
        if (!s->turn[i].group)
            draw_turn(s, i, 0);
        x.turn = i;
        x.order = a->sort;
        x.away = a->layer && a->layer->fullscreen ? -1e30f : at[0] * v[0] + at[1] * v[1] + at[2] * v[2];
        for (k = n++; k && (s->later[k - 1].order > x.order || (s->later[k - 1].order == x.order && s->later[k - 1].away < x.away)); k--)
            s->later[k] = s->later[k - 1];
        s->later[k] = x;
    }
    for (k = 0; k < n; k++) {
        const uint32_t from = s->later[k].turn, end = turn_end(s, from);
        for (i = from; i < end; i++)
            draw_turn(s, i, s->turn[from].group ? -1 : 1);
    }
}

void layers_draw(Scene *s, GfxTex *out)
{
    const General *g = &s->general;
    float cc[4];
    int hdr = g->hdr != 0, bloom = g->bloom != 0, chain;
    uint32_t i;
    chain = bloom && hdr && s->hdr[4] && !s->no_hdr_bloom ? 2 : bloom && !hdr && s->bloom[3] && !s->no_bloom ? 1 : 0;
    s->screen_hdr = s->host.ultra && hdr && bloom; /* a scene without bloom is never HDR in Wallpaper Engine */
    s->out.tex = out;
    s->out.w = s->w;
    s->out.h = s->h;
    s->out.format = TEX_RGBA8;
    s->out.res[0] = s->out.res[2] = (float)s->w;
    s->out.res[1] = s->out.res[3] = (float)s->h;
    s->out.how = GFX_CLAMP;
    s->screen_size = s->out;
    s->screen_size.tex = NULL;
    /* Without bloom a flat scene is drawn straight into the finished picture. A 3D one has the edges of its models smoothed. */
    s->screen = chain || s->screen_hdr || s->deep ? target(s, s->w, s->h, s->screen_hdr ? GFX_RGBA16F : TEX_RGBA8, s->deep ? GFX_SMOOTH : 0) : &s->out;
    if (!s->screen)
        return;
    memcpy(cc, g->clear, sizeof g->clear);
    cc[3] = 1;
    if (s->deep && !same_size(s, &s->depth, s->w, s->h, GFX_DEPTH, GFX_SMOOTH))
        return;
    draw_shadows(s);
    draw_mirror(s, cc);
    gfx_fill(s->g, s->screen->tex, cc);
    if (s->deep)
        gfx_fill(s->g, s->depth->tex, NULL);
    s->copied = s->last_used = 0;
    s->scene_alpha = GFX_ALPHA_STAYS;
    if (s->deep && s->later && g->sorted != 0)
        draw_sorted(s);
    else
        for (i = 0; i < s->turns; i++)
            draw_turn(s, i, -1);
    while (s->groups)
        group_end(s, s->node[s->group[s->groups - 1].node].layer);
    if (s->last_used && s->last) {
        gfx_copy(s->g, s->last->tex, s->screen->tex);
        gfx_make_mips(s->g, s->last->tex);
    }
    if (chain == 2) {
        draw_hdr_bloom(s, &s->out);
    } else if (chain == 1) {
        draw_bloom(s, &s->out);
    } else if (s->screen != &s->out) {
        copy(s, &s->out, s->screen);
    }
    let_go(s->screen);
    targets_unused(s);
}

void layers_close(Scene *s)
{
    uint32_t i;
    for (i = 0; i < s->nodes; i++)
        if (s->node && s->node[i].layer) {
            nat_free(s->node[i].layer->kept.list);
            text_close(s->node[i].layer->text);
            figure_close(s->node[i].layer->figure);
        }
    for (i = 0; i < s->nodes; i++)
        if (s->node && s->node[i].model)
            model_close(s->node[i].model);
    fonts_close(s);
    nat_free(s->op);
    nat_free(s->bytes);
    nat_free(s->note);
    nat_free(s->mark);
    s->op = NULL;
    s->bytes = NULL;
    s->note = NULL;
    s->mark = NULL;
}
