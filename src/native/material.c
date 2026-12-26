/* material.c - a scene's pictures and materials: which options a shader is made with, which pictures it reads
 * and what every constant of it gets. As material(), texture() and engineValue() in src/scene/player.js. */
#include "scene.h"
#include <string.h>

typedef struct Opened { /* a shader's text and what is written behind its uniforms, while the scene loads */
    struct Opened *next;
    char *name;
    ShaderFile f;
    Js *about;
    int ok;
} Opened;

/* ---- pictures ---- */

Pic *new_pic(Scene *s)
{
    Pic *p = keep(s, sizeof *p);
    if (!p || !room((void **)&s->pic, &s->pic_cap, s->pics + 1, sizeof *s->pic)) {
        s->failed = 1;
        return NULL;
    }
    s->pic[s->pics++] = p;
    return p;
}

void pic_free(Scene *s, Pic *p)
{
    uint32_t i;
    (void)s;
    if (!p)
        return;
    if (p->video) {
        clip_close(p->video->clip); /* and its picture */
        p->video = NULL;
    } else if (p->pages)
        for (i = 0; i < p->page_count; i++)
            gfx_drop(p->pages[i]);
    else
        gfx_drop(p->tex);
    p->tex = NULL;
    p->page_count = 0;
    nat_free((void *)p->later.p);
    p->later.p = NULL;
}

static uint32_t side(double v) { return v >= 1 ? v > 16384 ? 16384 : (uint32_t)nat_floor(v + 0.5) : 1; }

void sized(Pic *p, uint32_t w, uint32_t h)
{
    p->w = w;
    p->h = h;
    p->res[0] = p->res[2] = (float)w;
    p->res[1] = p->res[3] = (float)h;
    p->u = p->v = 1;
}

/* Once a frame: working pictures no frame has used for a while are freed. A layer that grows is drawn at a new
   size in every frame, and would leave one behind for each size it ever had. */
#define UNUSED_FRAMES 2
void targets_unused(Scene *s)
{
    uint32_t i;
    for (i = 0; i < s->pics; i++) {
        Pic *p = s->pic[i];
        if (p->target && p->tex && !p->in_use && ++p->unused > UNUSED_FRAMES)
            pic_free(s, p);
    }
}

/* A picture to draw into. One that was let go of is used again when its size fits. */
Pic *target(Scene *s, double w, double h, int format, int how)
{
    uint32_t x = side(w), y = side(h), i;
    Pic *p, *empty = NULL;
    for (i = 0; i < s->pics; i++) {
        p = s->pic[i];
        if (!p->target || p->in_use)
            continue;
        if (!p->tex)
            empty = p;
        else if (p->w == x && p->h == y && p->format == format && p->flags == how)
            goto have;
    }
    p = empty ? empty : new_pic(s);
    if (!p)
        return NULL;
    p->target = 1;
    p->tex = gfx_texture(s->g, x, y, format, NULL, 0, GFX_TARGET | how);
    if (!p->tex)
        return NULL;
    sized(p, x, y);
    p->format = format;
    p->flags = how;
    p->mips = 1;
have:
    p->in_use = 1;
    p->unused = 0;
    p->still = 0;
    p->notes = 0;
    p->how = GFX_CLAMP;
    return p;
}

/* A picture of a file, opened: in memory, or already on the graphics card. */
typedef struct {
    uint8_t *mine[15];       /* what was made for it here */
    const uint8_t *px[15];
    uint32_t w, h, n;        /* n: sizes, each half the one before; 0: it can't be opened */
    int format, how, levels; /* levels: with those the graphics card makes */
    GfxTex *tex;
} Page;

static void page_free(Page *o)
{
    uint32_t i;
    for (i = 0; i < 15; i++) {
        nat_free(o->mine[i]);
        o->mine[i] = NULL;
    }
}

/* Each size is a whole PNG or JPEG. */
static void whole_file(Gfx *g, const TexMip *mips, uint32_t n, int nomip, Page *o)
{
    uint32_t i, x = 0, y = 0;
    if (nomip)
        n = 1;
    for (i = 0; i < n && i < 15; i++) {
        uint8_t *open = mips[i].unpacked ? nat_alloc(mips[i].unpacked) : NULL;
        Bytes b = mips[i].raw;
        if (open && tex_unpack(&mips[i], open)) {
            b.p = open;
            b.n = mips[i].unpacked;
        }
        o->px[i] = o->mine[i] = !mips[i].unpacked || b.p == open ? gfx_decode(g, b, 16384, &x, &y) : NULL;
        nat_free(open);
        if (!i) {
            o->w = x;
            o->h = y;
        }
        if (!o->px[i] || x != (o->w >> i ? o->w >> i : 1) || y != (o->h >> i ? o->h >> i : 1))
            break;
    }
    o->n = i;
    o->format = TEX_RGBA8;
    o->how = !nomip && n == 1 ? GFX_MAKE_MIPS : 0;
    o->levels = nomip ? 1 : n == 1 ? 2 : (int)i;
}

static void raw_pixels(const Tex *f, const TexMip *mips, uint32_t n, Page *o)
{
    uint32_t i, w = mips[0].w, h = mips[0].h;
    for (i = 0; i < n && i < 15; i++) {
        if (mips[i].w != (w >> i ? w >> i : 1) || mips[i].h != (h >> i ? h >> i : 1))
            break;
        o->px[i] = mips[i].raw.p;
        if (!mips[i].unpacked)
            continue;
        o->px[i] = o->mine[i] = nat_alloc(mips[i].unpacked);
        if (!o->px[i] || !tex_unpack(&mips[i], o->mine[i]))
            break;
    }
    o->w = w;
    o->h = h;
    o->n = f->format < GFX_R16F ? i : 0; /* a file can say any number; ours from there on have no length check */
    o->format = f->format;
    o->levels = (int)i;
}

static void page_open(Gfx *g, const Tex *t, uint32_t i, Page *o)
{
    const TexMip *m = &t->mips[t->first[i]];
    uint32_t n = t->first[i + 1] - t->first[i];
    if (n && t->file != -1)
        whole_file(g, m, n, 0, o);
    else if (n)
        raw_pixels(t, m, n, o);
}

static GfxTex *page_put(Gfx *g, Page *o) /* onto the graphics card */
{
    if (o->n && !o->tex)
        o->tex = gfx_texture(g, o->w, o->h, o->format, o->px, o->n, o->how);
    page_free(o);
    return o->tex;
}

/* What the file says of a picture whose first page is w x h. */
static void about_file(Pic *p, const Tex *t, uint32_t w, uint32_t h)
{
    sized(p, w, h);
    p->res[2] = (float)t->img_w;
    p->res[3] = (float)t->img_h;
    p->u = (float)t->img_w / w;
    p->v = (float)t->img_h / h;
    p->w = t->img_w;
    p->h = t->img_h;
    p->format = t->file != -1 ? TEX_RGBA8 : t->format;
    p->flags = t->flags;
    p->how = (uint8_t)((t->flags & TEX_NEAREST ? GFX_POINT : GFX_ANISO) | (t->flags & TEX_CLAMP ? GFX_CLAMP : 0));
}

/* A sprite sheet's frames, and room for the pictures they are on. */
static int sheet_of(Scene *s, Pic *p, const Tex *t)
{
    uint32_t i;
    if (!t->frame_count || p->frames)
        return 1;
    p->pages = keep(s, t->images * sizeof *p->pages);
    p->sizes = keep(s, t->images * sizeof *p->sizes);
    p->frames = keep(s, t->frame_count * sizeof *p->frames);
    if (!p->pages || !p->sizes || !p->frames)
        return 0;
    for (i = 0; i < t->frame_count; i++) {
        p->frames[i] = t->frames[i];
        p->total += t->frames[i].time;
        if (p->frames[i].image >= t->images)
            p->frames[i].image = 0;
    }
    p->frame_count = t->frame_count;
    p->frame_w = t->frame_w;
    p->frame_h = t->frame_h;
    return 1;
}

static uint32_t pages_of(const Tex *t) { return t->frame_count ? t->images : 1; } /* a texture made from a GIF holds several pictures of frames */

static void page_give(Pic *p, const Tex *t, uint32_t i, const Page *o)
{
    if (p->pages) {
        p->pages[p->page_count++] = o->tex;
        p->sizes[i][0] = (float)o->w;
        p->sizes[i][1] = (float)o->h;
    }
    if (!i) {
        p->tex = o->tex;
        about_file(p, t, o->w, o->h);
        p->mips = o->levels;
    }
}

static int tex_file(Scene *s, Pic *p, Bytes file)
{
    Tex t;
    uint32_t i, pages;
    int ok = 0;
    if (!tex_open(&t, file)) {
        cannot(s, "a damaged or unknown texture", p->name);
        return 0;
    }
    if (t.flags & 0x40) {
        cannot(s, "a colour table texture", p->name);
        goto done;
    }
    if (t.video) {
        ok = video_open(s, p, &t);
        if (!ok)
            cannot(s, "a video that can't be played", p->name);
        goto done;
    }
    pages = pages_of(&t);
    if (!sheet_of(s, p, &t))
        goto done;
    for (i = 0; i < pages; i++) {
        Page o = { 0 };
        page_open(s->g, &t, i, &o);
        if (!page_put(s->g, &o)) {
            cannot(s, "a texture that couldn't be made", p->name);
            goto done;
        }
        page_give(p, &t, i, &o);
    }
    p->still = p->page_count > 1 ? 0 : ++s->stills;
    ok = 1;
done:
    tex_close(&t);
    return ok;
}

/* While a scene opens, its pictures are opened by several threads (work.h). What their files say of them is known at
   once; the picture itself comes with picture_finish. If a file turns out to say something else, or can't be opened,
   the whole scene is opened again one after the other (scene_open), so that never makes a difference. */
typedef struct {
    Job job;
    PicJob *of;
    uint32_t i;
    size_t held;             /* about how much memory it takes until it is on the graphics card */
    Page page;
} PageJob;
struct PicJob {
    PicJob *next;
    Gfx *g;
    Pic *p;
    Bytes file;
    int mine;                /* `file` is a copy, to be freed */
    Tex t;
    uint32_t pages, put;     /* put: the first so many are on the graphics card */
    PageJob page[1];         /* `pages` of them */
};

static void open_there(Job *j)
{
    PageJob *a = (PageJob *)j;
    page_open(a->of->g, &a->of->t, a->i, &a->page);
    if (!a->page.how && gfx_anywhere(a->of->g))
        page_put(a->of->g, &a->page);
}

static void page_finish(Scene *s, PicJob *q) /* its next page */
{
    PageJob *j = &q->page[q->put++];
    Page *o = &j->page;
    const TexMip *m = &q->t.mips[q->t.first[j->i]];
    work_wait(s->work, &j->job);
    if (!page_put(s->g, o) || o->w != m->w || o->h != m->h || (!j->i && o->levels != q->p->mips))
        s->one_by_one = 1;
    page_give(q->p, &q->t, j->i, o);
    s->opening_held -= j->held;
}

static void picture_finish(Scene *s, Pic *p)
{
    PicJob *q = p->job, **at = &s->opening;
    if (!q)
        return;
    while (q->put < q->pages)
        page_finish(s, q);
    while (*at != q)
        at = &(*at)->next;
    *at = q->next;
    p->job = NULL;
    tex_close(&q->t);
    if (q->mine)
        nat_free((void *)q->file.p);
    nat_free(q);
}

int pictures_ready(Scene *s)
{
    while (s->opening)
        picture_finish(s, s->opening->p);
    return !s->one_by_one;
}

/* What its file says of a picture, before that is opened. 0: it doesn't say enough. */
static int foretold(Scene *s, Pic *p, const Tex *t)
{
    uint32_t i, pages = pages_of(t);
    if (t->video || t->flags & 0x40 || !t->images || pages > t->images)
        return 0;
    for (i = 0; i < pages; i++)
        if (t->first[i] >= t->first[i + 1] || !t->mips[t->first[i]].w || !t->mips[t->first[i]].h)
            return 0;
    if (!sheet_of(s, p, t))
        return 0;
    about_file(p, t, t->mips->w, t->mips->h);
    for (i = 0; i < pages && p->sizes; i++) {
        p->sizes[i][0] = (float)t->mips[t->first[i]].w;
        p->sizes[i][1] = (float)t->mips[t->first[i]].h;
    }
    p->mips = t->file != -1 && t->first[1] == 1 ? 2 : (int)t->first[1];
    return 1;
}

/* 1: its file is being opened. mine: `file` is a copy, which is freed then. */
static int picture_there(Scene *s, Pic *p, Bytes file, int mine)
{
    Tex t;
    PicJob *q;
    uint32_t i, k;
    if (!s->work || !tex_open(&t, file))
        return 0;
    q = foretold(s, p, &t) ? nat_alloc(sizeof *q + pages_of(&t) * sizeof *q->page) : NULL;
    if (!q) {
        tex_close(&t);
        return 0;
    }
    q->g = s->g;
    q->p = p;
    q->file = file;
    q->mine = mine;
    q->t = t;
    q->pages = pages_of(&t);
    p->still = q->pages > 1 ? 0 : ++s->stills;
    p->job = q;
    if (s->opening)
        s->opening_last->next = q;
    else
        s->opening = q;
    s->opening_last = q;
    for (i = 0; i < q->pages; i++) {
        PageJob *j = &q->page[i];
        j->job.run = open_there;
        j->of = q;
        j->i = i;
        for (k = t.first[i]; k < t.first[i + 1]; k++)
            j->held += t.file != -1 ? (size_t)t.mips[k].w * t.mips[k].h * 4 : t.mips[k].unpacked;
        while (s->opening_held && s->opening_held + j->held > s->opening_room) /* what waits longest goes first */
            if (s->opening == q)
                page_finish(s, q);
            else
                picture_finish(s, s->opening->p);
        s->opening_held += j->held;
        work_add(s->work, &j->job);
    }
    return 1;
}

/* A picture only hidden layers use (the scene's other eyes, say, when the user chose these): what is known without
   opening it, and a copy of its file, packed as it is. It goes to the graphics card when something shows it. */
static int picture_later(Scene *s, Pic *p, Bytes file)
{
    Tex t;
    uint8_t *copy = NULL;
    if (!tex_open(&t, file))
        return 0;
    if (foretold(s, p, &t) && (copy = nat_alloc(file.n)) != NULL) {
        memcpy(copy, file.p, file.n);
        p->later.p = copy;
        p->later.n = file.n;
    }
    tex_close(&t);
    return copy != NULL;
}

void picture_now(Scene *s, Pic *p)
{
    Bytes file = p->later;
    p->later.p = NULL;
    p->later.n = 0;
    if (!file.p || picture_there(s, p, file, 1))
        return;
    tex_file(s, p, file);
    nat_free((void *)file.p);
}

/* A texture Wallpaper Engine has not compiled: its source picture, with the settings beside it. */
static int loose_file(Scene *s, Pic *p)
{
    static const char kEnds[3][6] = { ".png", ".jpg", ".jpeg" };
    char path[300];
    uint32_t i;
    for (i = 0; i < 3; i++) {
        TexMip m = { 0 };
        Page o = { 0 };
        Ref j;
        int nomip;
        text_join(path, sizeof path, "materials/", p->name, kEnds[i]);
        m.raw = scene_file(s, path);
        if (!m.raw.p)
            continue;
        text_join(path, sizeof path, "materials/", p->name, ".tex-json");
        j = scene_json(s, path);
        nomip = truth(in(j, "nomip"), 0);
        p->flags = (truth(in(j, "nointerpolation"), 0) ? TEX_NEAREST : 0) | (truth(in(j, "clampuvs"), 0) ? TEX_CLAMP : 0);
        whole_file(s->g, &m, 1, nomip, &o);
        p->tex = page_put(s->g, &o);
        if (!p->tex)
            return 0;
        p->mips = o.levels;
        sized(p, o.w, o.h);
        p->how = (uint8_t)((p->flags & TEX_NEAREST ? GFX_POINT : GFX_ANISO) | (p->flags & TEX_CLAMP ? GFX_CLAMP : 0));
        p->still = ++s->stills;
        return 1;
    }
    return 0;
}

static int own_picture(Scene *s, Pic *p)
{
    OwnPicture o;
    uint32_t i;
    int ok = base_picture(p->name, s->host.random, &o);
    if (ok) {
        p->tex = gfx_texture(s->g, o.w, o.h, o.format, (const uint8_t *const *)o.level, o.levels, o.levels == 1 && !o.nomip ? GFX_MAKE_MIPS : 0);
        ok = p->tex != NULL;
        sized(p, o.w, o.h);
        p->format = o.format;
        p->flags = o.flags;
        for (p->mips = 1; !o.nomip && o.levels == 1 && (o.w | o.h) >> p->mips; p->mips++)
            ;
        if (o.levels > 1)
            p->mips = (int)o.levels;
        p->how = p->flags & TEX_CLAMP ? GFX_CLAMP : 0;
        p->still = ++s->stills;
        if (ok && o.frames) {
            p->pages = keep(s, sizeof *p->pages);
            p->sizes = keep(s, sizeof *p->sizes);
            p->frames = keep(s, o.frame_count * sizeof *p->frames);
            ok = p->pages && p->sizes && p->frames;
        }
        if (ok && o.frames) {
            p->pages[p->page_count++] = p->tex;
            p->sizes[0][0] = (float)o.w;
            p->sizes[0][1] = (float)o.h;
            memcpy(p->frames, o.frames, o.frame_count * sizeof *p->frames);
            for (i = 0; i < o.frame_count; i++)
                p->total += o.frames[i].time;
            p->frame_count = o.frame_count;
            p->frame_w = o.frame_w;
            p->frame_h = o.frame_h;
        }
    }
    for (i = 0; i < 8; i++)
        nat_free(o.level[i]);
    nat_free(o.frames);
    return ok;
}

static Pic *picture(Scene *s, const char *name)
{
    char path[300];
    Bytes b;
    Pic *p;
    uint32_t i;
    for (i = 0; i < s->pics; i++)
        if (s->pic[i]->name && text_is(s->pic[i]->name, name)) {
            if (!s->waits)
                picture_now(s, s->pic[i]);
            return s->pic[i]->tex || s->pic[i]->job || s->pic[i]->later.p ? s->pic[i] : NULL;
        }
    p = new_pic(s);
    if (!p || !(p->name = keep_text(s, name, strlen(name))))
        return NULL;
    text_join(path, sizeof path, "materials/", name, ".tex");
    b = scene_file(s, path);
    if (b.p && (s->waits ? picture_later(s, p, b) : picture_there(s, p, b, 0)))
        return p;
    if (b.p ? !tex_file(s, p, b) : !loose_file(s, p) && !own_picture(s, p)) {
        pic_free(s, p);
        if (!b.p)
            cannot(s, "a texture that isn't there", name);
        return NULL;
    }
    return p;
}

/* The part of a texture to show: all of the picture, or a sprite sheet's frame at the scene's time. */
void sheet_frame(Scene *s, Pic *p, double at, float uv[4])
{
    double k;
    const TexFrame *f;
    const float *size;
    uint32_t i;
    uv[0] = uv[1] = 0;
    uv[2] = p ? p->u : 1;
    uv[3] = p ? p->v : 1;
    if (!p || !p->frame_count)
        return;
    picture_now(s, p); /* before one of its pictures is chosen */
    k = at >= 0 ? at : p->total > 0 ? s->time - nat_floor(s->time / p->total) * p->total : 0;
    f = p->frames;
    for (i = 0; i < p->frame_count; i++) {
        if (k < p->frames[i].time) {
            f = &p->frames[i];
            break;
        }
        k -= p->frames[i].time;
    }
    p->tex = p->pages[f->image];
    size = p->sizes[f->image];
    uv[0] = f->x / size[0];
    uv[1] = f->y / size[1];
    uv[2] = (f->x + f->w) / size[0];
    uv[3] = (f->y + f->h) / size[1];
}

/* ---- what a material is made from ---- */

void recipe_option(Recipe *r, const char *name, int32_t v)
{
    Option *o;
    uint32_t i, k;
    char n[60];
    for (k = 0; name[k] && k < sizeof n - 1; k++) { /* as a name only: what isn't one can't be an option */
        char c = name[k];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        if (!((c >= 'A' && c <= 'Z') || c == '_' || (k && c >= '0' && c <= '9')))
            return;
        n[k] = c;
    }
    n[k] = 0;
    for (i = 0; i < r->options && !text_is(r->option[i].name, n); i++)
        ;
    if (i == sizeof r->option / sizeof *r->option || !k)
        return;
    o = &r->option[i];
    memcpy(o->name, n, sizeof n);
    o->value = v;
    if (i == r->options)
        r->options++;
}

void recipe_options(Scene *s, Recipe *r, Ref o)
{
    uint32_t i, n = length_of(o);
    Ref k = o;
    k.v = js_first(o.j, o.v);
    for (i = 0; type_of(o) == JS_OBJECT && i < n; i++) {
        char name[60];
        Ref v = k;
        double d;
        v.v = js_next(k.j, k.v);
        d = number(value(s, v), 0);
        if (js_str(k.j, k.v, name, sizeof name) < sizeof name)
            recipe_option(r, name, d > -2e9 && d < 2e9 ? (int32_t)d : 0);
        k.v = js_next(v.j, v.v);
    }
}

uint8_t blend_named(Scene *s, Ref r, uint8_t def)
{
    static const char *const kNames[] = { "normal", "translucent", "additive", "alphatocoverage" };
    char t[24];
    uint8_t i;
    (void)s;
    if (type_of(r) != JS_STRING)
        return def;
    js_str(r.j, r.v, t, sizeof t);
    for (i = 0; i < 4 && !text_is(t, kNames[i]); i++)
        ;
    return i; /* 4 is BLEND_OTHER */
}

static int is(Bytes a, const char *b)
{
    size_t i;
    for (i = 0; i < a.n; i++)
        if (!b[i] || a.p[i] != (uint8_t)b[i])
            return 0;
    return !b[a.n];
}

/* "g_Texture3" -> 3, or -1; *rest is what follows the number. */
static int unit_in(Bytes n, Bytes *rest)
{
    uint32_t i = 9, u = 0;
    if (n.n < 10 || memcmp(n.p, "g_Texture", 9) || n.p[9] < '0' || n.p[9] > '9')
        return is(n, "g_TextureShadowAtlas") ? 6 : is(n, "g_TextureLightCookie") ? 7 : -1;
    for (; i < n.n && n.p[i] >= '0' && n.p[i] <= '9'; i++)
        u = u < 100 ? u * 10 + n.p[i] - '0' : u;
    if (rest) {
        rest->p = n.p + i;
        rest->n = n.n - i;
    } else if (i < n.n) {
        return -1;
    }
    return u < GFX_UNITS ? (int)u : -1;
}

static Opened *open_shader(Scene *s, const char *name)
{
    Opened *o;
    uint32_t i;
    for (o = s->opened; o; o = o->next)
        if (text_is(o->name, name))
            return o->ok ? o : NULL;
    o = keep(s, sizeof *o);
    if (!o || !(o->name = keep_text(s, name, strlen(name))))
        return NULL;
    o->next = s->opened;
    s->opened = o;
    if (!shader_open(&o->f, name, s->host.find, s->host.with, NULL)) {
        cannot(s, "a shader that isn't there", name);
        return NULL;
    }
    o->about = keep(s, (o->f.setting_count + 1) * sizeof *o->about);
    if (!o->about)
        return NULL;
    for (i = 0; i < o->f.setting_count; i++)
        if (o->f.settings[i].about.p)
            js_open(&o->about[i], o->f.settings[i].about);
    o->ok = 1;
    return o;
}

static Ref about(const Opened *o, uint32_t i)
{
    Ref r;
    r.j = &o->about[i];
    r.v = o->about[i].n > 1 ? 1 : 0;
    return r;
}

/* What is written behind a uniform; of two with one name the last counts. */
static Ref about_named(const Opened *o, Bytes name)
{
    Ref r = { 0 };
    uint32_t i;
    for (i = 0; i < o->f.setting_count; i++)
        if (o->f.settings[i].name.n == name.n && !memcmp(o->f.settings[i].name.p, name.p, name.n) && about(o, i).v)
            r = about(o, i);
    return r;
}

/* The value the scene, the effect or the material's file gives under this name. */
static Ref given(Scene *s, const Recipe *r, const char *name)
{
    Ref v = { 0 }, k;
    uint32_t i, n;
    for (i = r->given; i--; ) {
        v = in(r->values[i], name);
        if (v.v)
            return v;
    }
    /* Older scenes tie a shader value to a setting by name: {"<setting>": "<value>"}. */
    k = r->by_setting;
    n = type_of(k) == JS_OBJECT ? length_of(k) : 0;
    k.v = n ? js_first(k.j, k.v) : 0;
    for (i = 0; i < n; i++) {
        Ref what = k;
        char t[128];
        uint32_t p;
        what.v = js_next(k.j, k.v);
        js_str(what.j, what.v, t, sizeof t);
        if (type_of(what) == JS_STRING && text_is(t, name)) {
            js_str(k.j, k.v, t, sizeof t);
            for (p = 0; p < s->props; p++)
                if (text_is(s->prop[p].name, t))
                    return s->prop[p].self;
        }
        k.v = js_next(what.j, what.v);
    }
    v.v = 0;
    return v;
}

static int may_be_numbers(Ref r) /* a text that is no list of numbers sets nothing */
{
    uint32_t i;
    const char *p;
    if (type_of(r) != JS_STRING)
        return type_of(r) == JS_NUMBER || type_of(r) == JS_TRUE || type_of(r) == JS_FALSE;
    p = r.j->text + r.j->t[r.v].at;
    for (i = 0; i < r.j->t[r.v].len; i++)
        if (!((p[i] >= '0' && p[i] <= '9') || p[i] == '-' || p[i] == '.' || p[i] == ' ' || p[i] == 'e'))
            return 0;
    return i > 0;
}

static int32_t chosen(const Recipe *r, const char *name)
{
    uint32_t i;
    for (i = 0; i < r->options; i++)
        if (text_is(r->option[i].name, name))
            return r->option[i].value;
    return 0;
}

static Program *program(Scene *s, Opened *o, const Recipe *r)
{
    ShaderFile lit = { 0 }; /* its text must live as long as `sh`, whose names point into it */
    Str defines = { 0 }, why = { 0 };
    Shader sh;
    Program *p = NULL;
    uint64_t key = 14695981039346656037ull;
    uint32_t i, k;
    int half, with_light = 0, made;
    for (i = 0; i < r->options; i++) {
        str_z(&defines, "#define ");
        str_z(&defines, r->option[i].name);
        str_z(&defines, " ");
        str_int(&defines, r->option[i].value);
        str_z(&defines, "\n");
    }
    if (defines.bad)
        goto done;
    for (i = 0; i < defines.n; i++)
        key = (key ^ (uint8_t)defines.p[i]) * 1099511628211ull;
    key ^= (uint64_t)(uintptr_t)o * 0x9E3779B97F4A7C15ull + r->corners;
    for (p = s->programs; p; p = p->next)
        if (p->key == key)
            goto done;
    with_light = light_into(s, &o->f, chosen(r, "PUPPET_VIRTUAL_DEPTH") != 0, &lit) == 1;
    if (with_light && lights_shadow(s))
        str_z(&defines, "#define LIGHTS_SHADOW_MAPPING 1\n#define LIGHTS_SHADOW_MAPPING_QUALITY 4\n");
    made = shader_make(&sh, with_light ? &lit : &o->f, defines.p ? defines.p : "");
    if (!made) {
#ifdef NAT_GLES
        cannot(s, sh.why.n ? sh.why.p : "a shader that couldn't be read", o->name);
        shader_free(&sh);
#else
        cannot(s, "a shader that couldn't be read", o->name);
#endif
        goto done;
    }
    if (sh.needs_light) {
        cannot(s, "lights", o->name);
        goto close;
    }
    p = keep(s, sizeof *p);
    if (!p)
        goto close;
    p->prog = gfx_program(s->g, &sh, r->corners, &why);
    if (!p->prog) {
        cannot(s, "a shader that couldn't be made", o->name);
        if (why.p)
            cannot(s, "  why", why.p);
        p = NULL;
        goto close;
    }
    p->key = key;
    p->id = ++s->program_count;
    if (r->corners == GFX_MESH)
        mesh_lay(&sh, p->mesh);
    for (half = 0; half < 2; half++) {
        const ShaderHalf *h = half ? &sh.fs : &sh.vs;
        p->n[half] = h->const_count;
        p->size[half] = (h->const_size + 15) & ~15u;
        p->c[half] = keep(s, (h->const_count + 1) * sizeof(Const));
        if (!p->c[half])
            break;
        for (k = 0; k < h->const_count; k++) {
            const ShaderConst *c = &h->consts[k];
            Const *d = &p->c[half][k];
            char *name = keep_text(s, (const char *)c->name.p, c->name.n);
            d->name.p = (const uint8_t *)name;
            d->name.n = name ? c->name.n : 0;
            d->type = c->type;
            d->cols = c->cols;
            d->rows = c->rows;
            d->count = (uint16_t)(c->count > 1024 ? 1024 : c->count);
            d->at = (uint16_t)c->at;
            d->engine = engine_named(d->name, &d->unit);
            s->hears |= d->engine == E_SOUND;
            if (is(d->name, "g_ModelViewProjectionMatrix"))
                p->in_pixels = 1;
        }
        for (k = 0; k < h->texture_count; k++)
            if (h->textures[k].unit < GFX_UNITS && !h->textures[k].cube3d) {
                p->samples |= (uint16_t)(1 << h->textures[k].unit);
                p->shadowed |= h->textures[k].compare;
            }
    }
    p->next = s->programs;
    s->programs = p;
close:
    shader_free(&sh);
done:
    str_free(&lit.vs);
    str_free(&lit.fs);
    str_free(&defines);
    str_free(&why);
    return p;
}

/* How a 3D scene's depth and a mesh's far sides are treated: "depthtest", "depthwrite" and "cullmode". What can be
   seen through doesn't hide what is behind it. */
void depth_of(Material *m, Ref pass)
{
    static const struct { const char *key, *off; uint8_t bit; } kWord[] = { { "depthtest", "disabled", GFX_NEARER }, { "depthwrite", "disabled", GFX_MARKS }, { "cullmode", "nocull", GFX_FRONT } };
    uint32_t i;
    for (i = 0; m && i < 3; i++) {
        char t[16] = "";
        Ref v = in(pass, kWord[i].key);
        if (type_of(v) == JS_STRING)
            js_str(v.j, v.v, t, sizeof t);
        if (!text_is(t, kWord[i].off) && !(kWord[i].bit == GFX_MARKS && (m->blend == BLEND_TRANSLUCENT || m->blend == BLEND_ADDITIVE)))
            m->state |= kWord[i].bit;
    }
}

Material *material(Scene *s, const Recipe *recipe)
{
    Recipe *r = nat_alloc(sizeof *r); /* too big for the stack */
    Opened *o = open_shader(s, recipe->shader);
    Material *m = keep(s, sizeof *m);
    uint32_t i, k, at;
    int half;
    if (!r || !o || !m)
        goto no;
    *r = *recipe;
    r->options = 0;
    for (i = 0; i < o->f.option_count; i++) {
        char name[60];
        if (o->f.options[i].name.n >= sizeof name)
            continue;
        memcpy(name, o->f.options[i].name.p, o->f.options[i].name.n);
        name[o->f.options[i].name.n] = 0;
        recipe_option(r, name, o->f.options[i].value);
    }
    for (i = 0; i < recipe->options; i++)
        recipe_option(r, recipe->option[i].name, recipe->option[i].value);
    m->blend = r->blend;
    memcpy(m->song, r->song, sizeof m->song);
    for (i = 0; i < o->f.setting_count; i++) { /* pictures the shader asks for by itself */
        int u = unit_in(o->f.settings[i].name, NULL);
        if (u >= 0 && o->f.settings[i].name.p[9] <= '9' && type_of(in(about(o, i), "default")) == JS_STRING) /* g_Texture0 to 15 */
            m->unit[u] = text_of(s, in(about(o, i), "default"));
    }
    for (i = 0; i < GFX_UNITS; i++) {
        if (r->tex[i])
            m->unit[i] = r->tex[i];
        if (m->unit[i] && !m->unit[i][0])
            m->unit[i] = NULL;
    }
    for (i = 0; i < o->f.setting_count; i++) { /* a picture that is there switches its option on */
        int u = unit_in(o->f.settings[i].name, NULL);
        char name[60];
        Ref c = in(about(o, i), "combo");
        if (u >= 0 && m->unit[u] && type_of(c) == JS_STRING && js_str(c.j, c.v, name, sizeof name) < sizeof name)
            recipe_option(r, name, 1);
    }
    for (i = 0; i < GFX_UNITS; i++) {
        char name[16] = "TEX0FORMAT";
        const char *n = m->unit[i];
        if (!n || text_after(n, "_rt_") || text_after(n, "_alias_") || text_is(n, "previous"))
            continue;
        m->file[i] = picture(s, n);
        if (!m->file[i])
            continue;
        text_join(name, sizeof name, i > 9 ? "TEX1" : "TEX", (char[2]){ (char)('0' + i % 10), 0 }, "FORMAT");
        recipe_option(r, name, m->file[i]->format);
    }
    for (i = 0; i < o->f.setting_count; i++) { /* a picture made of parts: an option for each part painted */
        int u = unit_in(o->f.settings[i].name, NULL);
        Ref parts = in(about(o, i), "components");
        for (k = 0; u >= 0 && m->file[u] && k < length_of(parts) && k < 11; k++) {
            char name[60];
            Ref c = in(item(parts, k), "combo");
            if (m->file[u]->flags & (0x100000 << k) && type_of(c) == JS_STRING && js_str(c.j, c.v, name, sizeof name) < sizeof name)
                recipe_option(r, name, 1);
        }
    }
    if (r->sheet && m->file[0] && m->file[0]->frame_count) {
        recipe_option(r, "SPRITESHEET", 1);
        recipe_option(r, "SPRITESHEETBLEND", r->sheet == 2);
        recipe_option(r, "SPRITESHEETBLENDNPOT", m->file[0]->w != (uint32_t)m->file[0]->res[0]);
    }
    if (m->blend == BLEND_COVERAGE)
        recipe_option(r, "ALPHATOCOVERAGE", 1);
    if (m->blend == BLEND_ADDITIVE || m->blend == BLEND_COVERAGE)
        recipe_option(r, "NATIVEBLENDPREP", m->blend == BLEND_ADDITIVE ? 1 : 2);
    i = (uint32_t)chosen(r, "INSTANCECOUNT");
    m->copies = (uint16_t)(i < 1000 ? i : 0);
    m->p = program(s, o, r);
    if (!m->p || !m->p->c[1])
        goto no;
    m->fixed = keep(s, (m->p->n[0] + m->p->n[1] + 1) * sizeof *m->fixed);
    if (!m->fixed)
        goto no;
    for (half = 0, at = 0; half < 2; half++)
        for (k = 0; k < m->p->n[half]; k++, at++) {
            const Const *c = &m->p->c[half][k];
            Ref a = about_named(o, c->name), v = { 0 }, key = in(a, "material");
            char name[128];
            if (!c->name.p)
                goto no;
            if (c->engine != E_NONE && c->engine < E_BRIGHTNESS)
                continue; /* livewall's own, every frame */
            if (type_of(key) == JS_STRING && js_str(key.j, key.v, name, sizeof name) < sizeof name) {
                v = given(s, r, name);
                if (s->scripted && !c->label)
                    m->p->c[half][k].label = keep_text(s, name, strlen(name));
            }
            if (!v.v || type_of(v) == JS_NULL)
                v = given(s, r, (const char *)c->name.p);
            if (!v.v || type_of(v) == JS_NULL)
                v = in(a, "default");
            if (v.v && (changeable(v) || may_be_numbers(value(s, v))))
                tie(s, v, V_VEC, 4, m->fixed[at].v, NULL, &m->fixed[at].n);
        }
    nat_free(r);
    return m;
no:
    nat_free(r);
    return NULL;
}

Material *material_file(Scene *s, const char *path, Ref values)
{
    Recipe *r = nat_alloc(sizeof *r);
    Ref pass = item(in(scene_json(s, path), "passes"), 0);
    Material *m = NULL;
    if (r && pass.v && (r->shader = text_of(s, in(pass, "shader"))) != NULL) {
        recipe_options(s, r, in(pass, "combos"));
        r->values[0] = values;
        r->given = values.v ? 1 : 0;
        r->blend = blend_named(s, in(pass, "blending"), BLEND_NORMAL);
        m = material(s, r);
    }
    nat_free(r);
    return m;
}

void materials_loaded(Scene *s)
{
    Opened *o;
    uint32_t i;
    for (o = s->opened; o; o = o->next) {
        for (i = 0; o->about && i < o->f.setting_count; i++)
            js_close(&o->about[i]);
        shader_close(&o->f);
    }
    s->opened = NULL;
}

/* ---- what the player itself puts into a shader's constants ---- */

enum { E_HALF_TEXEL = 2, E_TIME, E_FRAMETIME, E_BUTTON, E_FX, E_FX_BACK, E_FX_SCREEN, E_IDENTITY, E_MVP, E_MVP_BACK, E_MODEL, E_MODEL_BACK, E_NORMAL, E_VP, E_ONE,
    E_SCREEN, E_POINTER, E_POINTER_LAST, E_PARALLAX, E_EYE, E_UP, E_RIGHT, E_TURN, E_MOVE, E_COLOR4, E_COLOR, E_ALPHA, E_AMBIENT, E_SKYLIGHT,
    E_MIPS, E_RESOLUTION, E_TEXEL4, E_LIGHT };
static const struct { const char *name; int16_t what; } kEngine[] = {
    { "g_Time", E_TIME }, { "g_Frametime", E_FRAMETIME }, { "g_PointerState", E_BUTTON },
    /* From the effect picture's -1..1 space (y up) to the screen's: how effects find the mouse on the layer. */
    { "g_EffectTextureProjectionMatrix", E_FX }, { "g_EffectTextureProjectionMatrixInverse", E_FX_BACK },
    { "g_EffectModelViewProjectionMatrixInverse", E_IDENTITY }, { "g_EffectModelViewProjectionMatrix", E_FX_SCREEN }, { "g_EffectModelMatrix", E_MODEL },
    { "g_ModelViewProjectionMatrix", E_MVP }, { "g_ModelViewProjectionMatrixInverse", E_MVP_BACK },
    { "g_ModelMatrix", E_MODEL }, { "g_LayerModelMatrix", E_MODEL }, { "g_ModelViewMatrix", E_MODEL }, { "g_NormalModelMatrix", E_NORMAL }, { "g_ModelMatrixInverse", E_MODEL_BACK },
    { "g_ViewProjectionMatrix", E_VP }, { "g_TextureReductionScale", E_ONE }, { "g_Screen", E_SCREEN },
    { "g_PointerPosition", E_POINTER }, { "g_PointerPositionLast", E_POINTER_LAST }, { "g_ParallaxPosition", E_PARALLAX }, { "g_EyePosition", E_EYE },
    { "g_ViewUp", E_UP }, { "g_OrientationUp", E_FACE_UP }, { "g_ViewRight", E_RIGHT }, { "g_OrientationRight", E_FACE_RIGHT }, { "g_OrientationForward", E_FACE_TO },
    { "g_Texture0Rotation", E_TURN }, { "g_Texture0Translation", E_MOVE }, { "g_TexelSize", E_TEXEL }, { "g_TexelSizeHalf", E_HALF_TEXEL },
    { "g_Color4", E_COLOR4 }, { "g_Color", E_COLOR }, { "g_Alpha", E_ALPHA }, { "g_LightAmbientColor", E_AMBIENT }, { "g_LightSkylightColor", E_SKYLIGHT },
    { "g_Texture3MipMapInfo", E_MIPS },
    { "g_Brightness", E_BRIGHTNESS }, { "g_UserAlpha", E_USER_ALPHA }, { "g_RenderVar0", E_RENDER0 }, { "g_RenderVar1", E_RENDER1 }, { "g_RenderVar2", E_RENDER2 }, { "g_RenderVar3", E_RENDER3 }, { "g_BloomStrength", E_BLOOM_STRENGTH },
    { "g_BloomTint", E_BLOOM_TINT }, { "g_BloomBlendParams", E_BLOOM_PARAMS }, { "g_BloomScatter", E_BLOOM_SCATTER },
    { "g_Bones", E_BONES }, { "g_MorphTargetCount", E_SHAPE_COUNT }, { "g_MorphPositionScale", E_SHAPE_SCALE }, { "g_MorphOffsets", E_SHAPE_OFFSETS },
    { "g_MorphWeights", E_SHAPE_WEIGHTS } };

int16_t engine_named(Bytes name, int16_t *unit)
{
    uint32_t i;
    Bytes rest = { 0 };
    int u;
    *unit = 0;
    for (i = 0; i < sizeof kEngine / sizeof *kEngine; i++)
        if (is(name, kEngine[i].name))
            return kEngine[i].what;
    if (name.n > 15 && !memcmp(name.p, "g_AudioSpectrum", 15)) {
        rest.p = name.p + 15;
        rest.n = name.n - 15;
        u = sound_named(rest);
        *unit = (int16_t)u;
        return u < 0 ? E_NONE : E_SOUND;
    }
    u = light_named(name);
    if (u >= 0) {
        *unit = (int16_t)u;
        return E_LIGHT;
    }
    if (is(name, "g_TextureShadowAtlasTexel")) {
        *unit = 6;
        return E_TEXEL4;
    }
    u = unit_in(name, &rest);
    if (u >= 0 && (is(rest, "Resolution") || is(rest, "Texel"))) {
        *unit = (int16_t)u;
        return is(rest, "Texel") ? E_TEXEL4 : E_RESOLUTION;
    }
    return E_NONE;
}

static float held(double x) { return (float)(x < 0 ? 0 : x > 1 ? 1 : x); }

/* Fills v and says how many numbers it has; *p points at them. */
static uint32_t engine(Scene *s, const Ctx *c, const Const *k, float *v, const float **p)
{
    const General *g = &s->general;
    const float *m = NULL;
    uint32_t i, n = 0;
    *p = v;
#define ONE(a) (v[0] = (float)(a), 1)
#define TWO(a, b) (v[0] = (float)(a), v[1] = (float)(b), 2)
#define THREE(a, b, d) (v[0] = (float)(a), v[1] = (float)(b), v[2] = (float)(d), 3)
#define FOUR(a, b, d, e) (v[0] = (float)(a), v[1] = (float)(b), v[2] = (float)(d), v[3] = (float)(e), 4)
    switch (k->engine) {
    case E_TIME: return ONE(s->time);
    case E_FRAMETIME: return ONE(s->dt);
    case E_ONE: return ONE(1);
    case E_FX: m = c->fx; break;
    case E_FX_BACK: m = c->fx_back; break;
    case E_FX_SCREEN: /* where a point an effect draws ends up on the screen */
        if (c->fx && c->mvp) {
            mul4(v, c->fx, c->mvp);
            return 16;
        }
        m = c->fx ? c->fx : c->mvp;
        break;
    case E_IDENTITY: break;
    case E_MVP: m = c->mvp; break;
    case E_MODEL: m = c->model; break;
    case E_VP: m = c->vp; break;
    case E_MVP_BACK:
        invert4(v, c->mvp ? c->mvp : kIdentity);
        return 16;
    case E_MODEL_BACK:
        invert4(v, c->model ? c->model : kIdentity);
        return 16;
    case E_NORMAL: { /* turns normals with the model: the inverse transpose of its 3x3 part */
        float b[16];
        uint32_t r;
        invert4(b, c->model ? c->model : kIdentity);
        for (i = 0; i < 3; i++)
            for (r = 0; r < 3; r++)
                v[i * 3 + r] = b[r * 4 + i];
        return 9;
    }
    case E_SCREEN: return THREE(s->w, s->h, (double)s->w / s->h);
    case E_POINTER: return TWO(s->pointer[0], s->pointer[1]);
    /* As Wallpaper Engine keeps it: where the mouse was a frame ago (cursor ripple and fluids work with how far it moved),
       and in the third value whether the left button is held. */
    case E_POINTER_LAST: return TWO(s->pointer_last[0], s->pointer_last[1]);
    case E_BUTTON: return FOUR(0, 0, s->button, 0);
    case E_PARALLAX: /* the mouse, y up, held inside the window */
        return s->para_on ? TWO(held(s->para[0] / s->para_size[0]), held(s->para[1] / s->para_size[1])) : TWO(held(s->pointer[0]), 1 - held(s->pointer[1]));
    case E_EYE:
        if (c->at) {
            *p = c->at;
            return 3;
        }
        return THREE(0, 0, c->eye != 0 ? c->eye : 1);
    case E_UP: case E_FACE_UP: return c->shot ? THREE(c->shot->up[0], c->shot->up[1], c->shot->up[2]) : THREE(0, 1, 0);
    case E_RIGHT: case E_FACE_RIGHT: return c->shot ? THREE(c->shot->right[0], c->shot->right[1], c->shot->right[2]) : THREE(1, 0, 0);
    case E_FACE_TO: return c->shot ? THREE(-c->shot->ahead[0], -c->shot->ahead[1], -c->shot->ahead[2]) : THREE(0, 0, 1);
    case E_LIGHT:
        *p = light_values(s, k->unit, &n);
        return n;
    case E_TURN: return FOUR(c->frame[2] - c->frame[0], 0, 0, c->frame[3] - c->frame[1]);
    case E_MOVE: return TWO(c->frame[0], c->frame[1]);
    case E_TEXEL: return c->tex[0] ? TWO(1.0 / c->tex[0]->res[0], 1.0 / c->tex[0]->res[1]) : TWO(1, 1);
    case E_HALF_TEXEL: return c->tex[0] ? TWO(0.5 / c->tex[0]->res[0], 0.5 / c->tex[0]->res[1]) : TWO(0.5, 0.5);
    case E_COLOR4: *p = c->color; return 4;
    case E_COLOR: *p = c->color; return 3;
    case E_ALPHA: return ONE(c->color[3]);
    case E_AMBIENT: *p = g->ambient; return 3;
    case E_SKYLIGHT: *p = g->skylight; return 3;
    case E_MIPS: return ONE(c->tex[3] ? c->tex[3]->mips : 1);
    case E_RESOLUTION:
        if (c->tex[k->unit]) {
            *p = c->tex[k->unit]->res;
            n = 4;
        }
        return n;
    case E_TEXEL4:
        if (c->tex[k->unit]) {
            const float *r = c->tex[k->unit]->res;
            n = FOUR(1.0 / r[0], 1.0 / r[1], r[0], r[1]);
        }
        return n;
    case E_SOUND: /* unit: how many bands, and 1 more for the right */
        *p = sound_bands(s, k->unit & 1, k->unit & ~1);
        return (uint32_t)(k->unit & ~1);
    default: return 0;
    }
#undef ONE
#undef TWO
#undef THREE
#undef FOUR
    *p = m ? m : kIdentity;
    return 16;
}

static int32_t whole(float x) { return x > -2e9f && x < 2e9f ? (int32_t)nat_floor(x + 0.5) : 0; }

void constants(Scene *s, const Material *m, const Ctx *c, uint8_t *out[2])
{
    const Fixed *f = m->fixed;
    int half;
    uint32_t i, k, r, q;
    for (half = 0; half < 2; half++) {
        if (m->p->size[half])
            memset(out[half], 0, m->p->size[half]);
        for (i = 0; i < m->p->n[half]; i++, f++) {
            const Const *d = &m->p->c[half][i];
            float buf[16];
            const float *v = f->v;
            uint32_t n = f->n, rows = (uint32_t)d->rows * (d->count ? d->count : 1);
            if (d->engine != E_NONE && d->engine < E_BRIGHTNESS)
                n = engine(s, c, d, buf, &v);
            for (k = 0; d->engine != E_NONE && k < c->overs; k++)
                if (c->over[k].what == d->engine) {
                    v = c->over[k].list ? c->over[k].list : c->over[k].v;
                    n = c->over[k].n;
                }
            for (r = 0; r < rows && r * d->cols < n; r++) {
                if (d->type == SV_FLOAT && (r + 1) * d->cols <= n) {
                    if (d->at + r * 16 + d->cols * 4u > m->p->size[half])
                        return;
                    memcpy(out[half] + d->at + r * 16, v + r * d->cols, d->cols * 4u);
                    continue;
                }
                for (q = 0; q < d->cols && r * d->cols + q < n; q++) {
                    uint8_t *to = out[half] + d->at + r * 16 + q * 4;
                    float x = v[r * d->cols + q];
                    int32_t w;
                    if (to + 4 > out[half] + m->p->size[half])
                        return;
                    if (d->type == SV_FLOAT) {
                        memcpy(to, &x, 4);
                        continue;
                    }
                    w = whole(x);
                    w = d->type == SV_BOOL ? w != 0 : d->type == SV_UINT && w < 0 && d->engine != E_SHAPE_OFFSETS ? 0 : w;
                    memcpy(to, &w, 4);
                }
            }
        }
    }
}
