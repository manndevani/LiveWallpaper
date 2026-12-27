/* scene.c - a scene as a whole: loading its layers, where each stands, the camera, and one frame.
 * As src/scene/player.js, which says where each rule was measured. */
#include "scene.h"
#include <stddef.h>
#include <string.h>

/* ---- transforms: 16 numbers, the third index of a column next to the second (column by column) ---- */

const float kIdentity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

void mul4(float *o, const float *a, const float *b)
{
    float t[16];
    int c, r, k;
    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++) {
            double sum = 0;
            for (k = 0; k < 4; k++)
                sum += (double)a[k * 4 + r] * b[c * 4 + k];
            t[c * 4 + r] = (float)sum;
        }
    memcpy(o, t, sizeof t);
}

void invert4(float *o, const float *m) /* the identity if it has none */
{
    double a[16], b[12], det, d;
    float t[16];
    int i;
    for (i = 0; i < 16; i++)
        a[i] = m[i];
    b[0] = a[0] * a[5] - a[1] * a[4];
    b[1] = a[0] * a[6] - a[2] * a[4];
    b[2] = a[0] * a[7] - a[3] * a[4];
    b[3] = a[1] * a[6] - a[2] * a[5];
    b[4] = a[1] * a[7] - a[3] * a[5];
    b[5] = a[2] * a[7] - a[3] * a[6];
    b[6] = a[8] * a[13] - a[9] * a[12];
    b[7] = a[8] * a[14] - a[10] * a[12];
    b[8] = a[8] * a[15] - a[11] * a[12];
    b[9] = a[9] * a[14] - a[10] * a[13];
    b[10] = a[9] * a[15] - a[11] * a[13];
    b[11] = a[10] * a[15] - a[11] * a[14];
    det = b[0] * b[11] - b[1] * b[10] + b[2] * b[9] + b[3] * b[8] - b[4] * b[7] + b[5] * b[6];
    if (!(det < 0 || det > 0)) {
        memcpy(o, kIdentity, sizeof kIdentity);
        return;
    }
    d = 1 / det;
    t[0] = (float)((a[5] * b[11] - a[6] * b[10] + a[7] * b[9]) * d);
    t[1] = (float)((a[2] * b[10] - a[1] * b[11] - a[3] * b[9]) * d);
    t[2] = (float)((a[13] * b[5] - a[14] * b[4] + a[15] * b[3]) * d);
    t[3] = (float)((a[10] * b[4] - a[9] * b[5] - a[11] * b[3]) * d);
    t[4] = (float)((a[6] * b[8] - a[4] * b[11] - a[7] * b[7]) * d);
    t[5] = (float)((a[0] * b[11] - a[2] * b[8] + a[3] * b[7]) * d);
    t[6] = (float)((a[14] * b[2] - a[12] * b[5] - a[15] * b[1]) * d);
    t[7] = (float)((a[8] * b[5] - a[10] * b[2] + a[11] * b[1]) * d);
    t[8] = (float)((a[4] * b[10] - a[5] * b[8] + a[7] * b[6]) * d);
    t[9] = (float)((a[1] * b[8] - a[0] * b[10] - a[3] * b[6]) * d);
    t[10] = (float)((a[12] * b[4] - a[13] * b[2] + a[15] * b[0]) * d);
    t[11] = (float)((a[9] * b[2] - a[8] * b[4] - a[11] * b[0]) * d);
    t[12] = (float)((a[5] * b[7] - a[4] * b[9] - a[6] * b[6]) * d);
    t[13] = (float)((a[0] * b[9] - a[1] * b[7] + a[2] * b[6]) * d);
    t[14] = (float)((a[13] * b[1] - a[12] * b[3] - a[14] * b[0]) * d);
    t[15] = (float)((a[8] * b[3] - a[9] * b[1] + a[10] * b[0]) * d);
    memcpy(o, t, sizeof t);
}

/* Place, turn (x, then y, then z) and size as one transform. */
void place_turn_size(float *m, const double *at, const float *turn, const float *size)
{
    double c[3], s[3], r[9];
    int i;
    for (i = 0; i < 3; i++)
        nat_sincos(turn[i], &s[i], &c[i]);
    r[0] = c[2] * c[1];
    r[1] = s[2] * c[1];
    r[2] = -s[1];
    r[3] = c[2] * s[1] * s[0] - s[2] * c[0];
    r[4] = s[2] * s[1] * s[0] + c[2] * c[0];
    r[5] = c[1] * s[0];
    r[6] = c[2] * s[1] * c[0] + s[2] * s[0];
    r[7] = s[2] * s[1] * c[0] - c[2] * s[0];
    r[8] = c[1] * c[0];
    for (i = 0; i < 9; i++)
        m[i / 3 * 4 + i % 3] = (float)(r[i] * size[i / 3]);
    m[3] = m[7] = m[11] = 0;
    for (i = 0; i < 3; i++)
        m[12 + i] = (float)at[i];
    m[15] = 1;
}

/* ---- loading ---- */

enum { MOST_MADE = 200 }; /* layers scripts may make */

typedef struct { const char *name; uint16_t at; uint8_t kind, n; float def[3]; } Field;
#define G(f) offsetof(General, f)
#define N(f) offsetof(Node, f)
static const Field kGeneral[] = {
    { "camerashake", G(shake), V_BOOL, 1, { 0 } }, { "camerashakespeed", G(shake_speed), V_NUM, 1, { 0 } },
    { "camerashakeroughness", G(shake_rough), V_NUM, 1, { 0 } }, { "camerashakeamplitude", G(shake_amount), V_NUM, 1, { 0 } },
    { "zoom", G(zoom), V_NUM, 1, { 1 } }, { "perspectiveoverridefov", G(fov), V_NUM, 1, { 95 } },
    { "clearcolor", G(clear), V_VEC, 3, { 0 } }, { "ambientcolor", G(ambient), V_VEC, 3, { 0.3f, 0.3f, 0.3f } },
    { "skylightcolor", G(skylight), V_VEC, 3, { 0.3f, 0.3f, 0.3f } },
    { "cameraparallax", G(parallax), V_BOOL, 1, { 0 } }, { "cameraparallaxamount", G(parallax_amount), V_NUM, 1, { 0.5f } },
    { "cameraparallaxmouseinfluence", G(parallax_mouse), V_NUM, 1, { 1 } }, { "cameraparallaxdelay", G(parallax_delay), V_NUM, 1, { 0 } },
    { "bloom", G(bloom), V_BOOL, 1, { 1 } }, { "hdr", G(hdr), V_BOOL, 1, { 0 } }, { "transparentsorting", G(sorted), V_BOOL, 1, { 0 } }, /* a scene without a "bloom" key gets bloom */
    { "bloomhdrstrength", G(hdr_strength), V_NUM, 1, { 2 } }, { "bloomhdrthreshold", G(hdr_threshold), V_NUM, 1, { 1 } },
    { "bloomhdrfeather", G(hdr_feather), V_NUM, 1, { 0.1f } }, { "bloomhdrscatter", G(hdr_scatter), V_NUM, 1, { 1.619f } },
    { "bloomhdriterations", G(hdr_steps), V_NUM, 1, { 8 } }, { "bloomtint", G(tint), V_VEC, 3, { 1, 1, 1 } },
    { "fov", G(fov3), V_NUM, 1, { 50 } }, { "nearz", G(near_), V_NUM, 1, { 0.1f } }, { "farz", G(far_), V_NUM, 1, { 10000 } } };
static const Field kNode[] = {
    { "origin", N(origin), V_VEC, 3, { 0 } }, { "scale", N(scale), V_VEC, 3, { 1, 1, 1 } }, { "angles", N(angles), V_VEC, 3, { 0 } },
    { "color", N(color), V_VEC, 3, { 1, 1, 1 } }, { "parallaxDepth", N(depth), V_VEC, 2, { 1, 1 } }, { "alpha", N(alpha), V_NUM, 1, { 1 } },
    { "brightness", N(brightness), V_NUM, 1, { 1 } }, { "visible", N(own), V_BOOL, 1, { 1 } }, { "zoom", N(zoom), V_NUM, 1, { 1 } },
    { "intensity", N(intensity), V_NUM, 1, { 1 } }, { "fov", N(fov), V_NUM, 1, { 50 } }, { "sortorder", N(sort), V_NUM, 1, { 0 } } };

static void fields(Scene *s, Ref o, const Field *f, uint32_t n, void *to)
{
    for (; n--; f++)
        tie(s, in(o, f->name), f->kind, f->n, (float *)((uint8_t *)to + f->at), f->def, NULL);
}

static int has(const char *text, const char *part)
{
    for (; text && *text; text++)
        if (text_after(text, part))
            return 1;
    return 0;
}

int32_t node_of(const Scene *s, double id)
{
    uint32_t i;
    for (i = 0; i < s->nodes; i++)
        if (s->node[i].id == id)
            return (int32_t)i;
    return -1;
}

static void one_node(Scene *s, Ref r)
{
    uint32_t i = s->nodes;
    Node *e = &s->node[i];
    char *a = text_of(s, value(s, in(r, "anchor")));
    e->o = r;
    e->name = text_of(s, in(r, "name"));
    if (!e->name)
        e->name = keep_text(s, "", 0);
    e->id = (int32_t)number(in(r, "id"), -1 - (double)i);
    e->camera = in(r, "camera").v != 0;
    e->perspective = (uint8_t)truth(value(s, in(r, "perspective")), 0);
    e->edge[0] = has(a, "right") ? -1 : has(a, "left") ? 1 : 0; /* tied to an edge of the screen */
    e->edge[1] = has(a, "top") ? -1 : has(a, "bottom") ? 1 : 0;
    fields(s, r, kNode, sizeof kNode / sizeof *kNode, e);
    if (e->camera)
        s->cameras[s->camera_count++] = (int32_t)i;
    s->nodes = i + 1;
}

static void find_parent(Scene *s, Node *n)
{
    Ref p = in(n->o, "parent");
    n->parent = p.v && type_of(p) != JS_NULL ? node_of(s, number(p, -1e9)) : -1;
    n->spot = type_of(in(n->o, "attachment")) == JS_STRING ? -2 : -1;
}

int32_t spot_named(const Node *n, const char *name, size_t len)
{
    return n->layer && n->layer->figure ? figure_spot(n->layer->figure, name, len) : -1;
}

static void find_spots(Scene *s) /* once the parents' figures are there: which of their points layers hang on */
{
    uint32_t i;
    for (i = 0; i < s->nodes; i++) {
        Node *n = &s->node[i];
        char *name = n->spot == -2 && n->parent >= 0 ? text_of(s, in(n->o, "attachment")) : NULL;
        if (n->spot == -2)
            n->spot = name ? spot_named(&s->node[n->parent], name, strlen(name)) : -1;
    }
}

/* Parents before their children, so that a place is worked out once. What is left is in a circle. */
void parents_first(Scene *s)
{
    uint32_t n = s->nodes, i, done = 0;
    for (i = 0; i < n; i++)
        s->node[i].at = 0;
    while (done < n) {
        uint32_t before = done;
        for (i = 0; i < n; i++) {
            Node *e = &s->node[i];
            if (!e->at && (e->parent < 0 || s->node[e->parent].at)) {
                e->at = 1;
                s->parents_first[done++] = (int32_t)i;
            }
        }
        if (done == before)
            for (i = 0; i < n; i++)
                if (!s->node[i].at)
                    s->node[i].parent = -1;
    }
}

static void first_look(Scene *s, Node *e) /* whether it shows now, and whether it ever may; its parent first */
{
    const Node *p = e->parent < 0 ? NULL : &s->node[e->parent];
    e->shown = (uint8_t)(e->own != 0 && (!p || p->shown));
    e->may_show = (uint8_t)(s->scripted || changeable(in(e->o, "visible")) || (p && p->may_show));
}

static void nodes(Scene *s, Ref list)
{
    uint32_t n = length_of(list), i;
    size_t cap = (size_t)n + (s->makes ? MOST_MADE : 0);
    Ref r = list;
    s->node_cap = (uint32_t)cap; /* values that change point into the list, so it never moves */
    s->node = keep(s, (cap + 1) * sizeof *s->node);
    s->parents_first = keep(s, (cap + 1) * sizeof *s->parents_first);
    s->cameras = keep(s, (cap + 1) * sizeof *s->cameras);
    s->order = s->scripted ? keep(s, (cap + 1) * sizeof *s->order) : NULL;
    s->turn = keep(s, (cap * 2 + 1) * sizeof *s->turn);
    if (in(in(s->scene, "general"), "transparentsorting").v)
        s->later = keep(s, (cap + 1) * sizeof *s->later);
    if (!s->node || !s->parents_first || !s->cameras || !s->turn || (s->scripted && !s->order))
        return;
    r.v = js_first(list.j, list.v);
    for (i = 0; i < n; i++, r.v = js_next(r.j, r.v))
        one_node(s, r);
    for (i = 0; i < n; i++)
        find_parent(s, &s->node[i]);
    parents_first(s);
    for (i = 0; i < n; i++)
        first_look(s, &s->node[s->parents_first[i]]);
}

/* The slot a name means for this effect: its own buffer first ("unique"), then a shared one. In the scene a
   kept buffer is named "<buffer>_<layer id>_<effect id>". */
static int16_t buffer_named(const Layer *l, const char *name, int32_t effect)
{
    uint32_t i;
    size_t n = strlen(name), k = n;
    int part;
    for (i = 0; i < l->buffers; i++)
        if (l->buffer[i].effect == effect && effect >= 0 && text_is(l->buffer[i].name, name))
            return (int16_t)i;
    for (i = 0; i < l->buffers; i++)
        if (text_is(l->buffer[i].key, name))
            return (int16_t)i;
    for (part = 0; part < 2; part++) { /* less "_<number>", then less "_<number>" or "_fullscreen" */
        size_t e = k;
        while (k && name[k - 1] >= '0' && name[k - 1] <= '9')
            k--;
        if (k == e && part && k > 10 && !memcmp(name + k - 10, "fullscreen", 10))
            k -= 10;
        if (k == e || !k || name[--k] != '_')
            return -1;
    }
    for (i = 0; i < l->buffers; i++)
        if (l->buffer[i].effect < 0 && strlen(l->buffer[i].key) == k && !memcmp(l->buffer[i].key, name, k))
            return (int16_t)i;
    return -1;
}

static int32_t layer_named(const char *name) /* "_rt_imageLayerComposite_<id>_a" -> the id, or -1 */
{
    const char *p = text_after(name, "_rt_imageLayerComposite_");
    int32_t id = 0;
    if (!p || *p < '0' || *p > '9')
        return -1;
    for (; *p >= '0' && *p <= '9'; p++)
        id = id < 100000000 ? id * 10 + *p - '0' : id;
    return *p == '_' ? id : -1;
}

static Source source(Scene *s, const char *name, const Node *n, const Layer *l, int32_t effect)
{
    Source r = { FROM_FILE, -1 };
    int32_t id = layer_named(name);
    if (text_is(name, "previous") || text_is(name, "prev") || (id >= 0 && id == n->id)) {
        r.kind = FROM_BEFORE; /* a layer naming its own picture means the one its effects are working on */
    } else if (text_is(name, "_rt_FullFrameBuffer")) {
        r.kind = FROM_SCREEN;
    } else if (text_is(name, "_rt_MipMappedFrameBuffer")) {
        r.kind = FROM_LAST;
    } else if (text_is(name, "_rt_Reflection")) {
        r.kind = FROM_MIRROR;
    } else if (id >= 0) {
        r.kind = FROM_LAYER;
        r.at = (int16_t)node_of(s, id);
    } else {
        r.kind = FROM_BUFFER;
        r.at = l ? buffer_named(l, name, effect) : -1;
        if (r.at < 0 && text_after(name, "_rt_"))
            cannot(s, "a picture of the player's own", name);
    }
    return r;
}

void sources(Scene *s, Material *m, const Node *n, const Layer *l, int32_t effect)
{
    uint32_t i;
    for (i = 0; m && i < GFX_UNITS; i++) {
        const char *u = m->unit[i];
        if (u && (text_after(u, "_rt_") || text_is(u, "previous")) && (m->p->samples >> i & 1 || text_is(u, "_rt_FullFrameBuffer") || text_is(u, "_rt_MipMappedFrameBuffer")))
            m->from[i] = source(s, u, n, l, effect);
        else if (u && text_after(u, "_alias_") && m->p->samples >> i & 1)
            cannot(s, "a picture of the player's own", u);
    }
    if (m)
        m->first = !m->unit[0] || text_is(m->unit[0], "previous") || !text_after(m->unit[0], "_rt_");
}

/* A pass's pictures: the scene's, else the material file's; a setting (the picture the user picked) replaces either. */
void pictures(Scene *s, Recipe *r, Ref first, Ref second, Ref user)
{
    uint32_t i, p;
    for (i = 0; i < GFX_UNITS; i++) {
        Ref u = item(user, i);
        char *t = text_of(s, item(first, i));
        if (!t || !*t)
            t = text_of(s, item(second, i));
        r->tex[i] = t && *t ? t : NULL;
        if (type_of(u) == JS_STRING && (t = text_of(s, u)) != NULL) {
            for (p = 0; p < s->props; p++)
                if (text_is(s->prop[p].name, t)) {
                    Ref v = s->prop[p].given.v ? s->prop[p].given : in(s->prop[p].self, "value");
                    t = text_of(s, v);
                    s->prop[p].picture = t ? t : keep_text(s, "", 0);
                    if (t && *t)
                        r->tex[i] = t;
                    break;
                }
        } else if (type_of(u) == JS_OBJECT) {
            char type[16];
            js_str(u.j, in(u, "type").v, type, sizeof type);
            if (text_is(type, "usershortcut"))
                ; /* the icon of a program the user picked; livewall has no such setting, and with none picked the file stays */
            else if (!text_is(type, "system"))
                cannot(s, "a picture of an unknown kind", NULL);
            else if (s->host.media) { /* while there is none, the slot keeps its file */
                char *name = text_of(s, in(u, "name"));
                r->song[i] = !name ? 0 : text_is(name, "$mediaThumbnail") ? 1 : text_is(name, "$mediaPreviousThumbnail") ? 2 : 0;
                s->asks |= r->song[i] != 0;
            }
        }
    }
}

static int format_named(Scene *s, Ref r)
{
    static const struct { const char *name; int format; } kFormats[] = { { "r8", TEX_R8 }, { "rg88", TEX_RG8 }, { "r16f", GFX_R16F },
        { "rg1616f", GFX_RG16F }, { "rgba16161616f", GFX_RGBA16F } };
    char t[24] = "";
    uint32_t i;
    (void)s;
    js_str(r.j, r.v, t, sizeof t);
    for (i = 0; i < 5; i++)
        if (text_is(t, kFormats[i].name))
            return kFormats[i].format;
    return TEX_RGBA8;
}

void number_text(char *out, int32_t v)
{
    char t[12];
    int n = 0, k = 0;
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    do
        t[n++] = (char)('0' + u % 10);
    while (u /= 10);
    if (v < 0)
        out[k++] = '-';
    while (n)
        out[k++] = t[--n];
    out[k] = 0;
}

/* One effect's file and what the scene changes in it. 0: it can't be shown. */
static int effect(Scene *s, Node *n, Layer *l, Effect *e, int32_t at, Ref o, Recipe *r)
{
    char *file = text_of(s, in(o, "file"));
    Ref def = scene_json(s, file ? file : ""), list = in(def, "passes");
    uint32_t i, k, count = length_of(list);
    if (!def.v) {
        cannot(s, "an effect that isn't there", file);
        return 0;
    }
    e->pass = keep(s, (count + 1) * sizeof *e->pass);
    if (!e->pass)
        return 0;
    for (i = 0; i < count; i++) {
        Ref p = item(list, i), m, own = item(in(o, "passes"), i), binds = in(p, "bind");
        Pass *q = &e->pass[i];
        char *t = text_of(s, in(p, "target"));
        q->target = t && *t ? buffer_named(l, t, at) : -1;
        q->to_buffer = t && *t;
        e->passes = i + 1;
        if (type_of(in(p, "command")) == JS_STRING) {
            char *c = text_of(s, in(p, "command")), *from = text_of(s, in(p, "source"));
            q->copy = c && text_is(c, "copy");
            q->swap = c && text_is(c, "swap");
            q->source = from ? buffer_named(l, from, at) : -1;
            if (!q->copy && !q->swap)
                cannot(s, "an effect's command", c);
            continue;
        }
        t = text_of(s, in(p, "material"));
        m = item(in(scene_json(s, t ? t : ""), "passes"), 0);
        memset(r, 0, sizeof *r);
        r->shader = text_of(s, in(m, "shader"));
        if (!r->shader) {
            cannot(s, "an effect's material that isn't there", t);
            return 0;
        }
        recipe_options(s, r, in(m, "combos"));
        recipe_options(s, r, in(own, "combos"));
        r->values[0] = in(m, "constantshadervalues");
        r->values[1] = in(own, "constantshadervalues");
        r->given = 2;
        pictures(s, r, in(own, "textures"), in(m, "textures"), in(own, "usertextures"));
        r->blend = blend_named(s, in(m, "blending"), BLEND_NORMAL);
        q->mat = material(s, r);
        if (!q->mat)
            return 0;
        sources(s, q->mat, n, l, at);
        q->binds = keep(s, (length_of(binds) + 1) * sizeof *q->binds);
        for (k = 0; q->binds && k < length_of(binds); k++) {
            Ref b = item(binds, k);
            double u = number(in(b, "index"), 0);
            char *name = text_of(s, in(b, "name"));
            if (!name || !(u >= 0 && u < GFX_UNITS) || !(q->mat->p->samples >> (int)u & 1))
                continue;
            q->binds[q->bind_count].unit = (uint8_t)u;
            q->binds[q->bind_count++].from = source(s, name, n, l, at);
        }
    }
    return 1;
}

void effects(Scene *s, Node *n, Layer *l, Recipe *r)
{
    static const float kOn = 1;
    Ref list = in(n->o, "effects");
    uint32_t count = length_of(list), i, k, b = 0, at = 0;
    l->effect = keep(s, (count + 1) * sizeof *l->effect);
    if (!l->effect)
        return;
    for (i = 0; i < count; i++) { /* first the buffers of all, since one effect may read another's */
        Ref e = item(list, i);
        char *file = text_of(s, in(e, "file"));
        if (s->scripted || truth(value(s, in(e, "visible")), 1) || changeable(in(e, "visible")))
            b += length_of(in(scene_json(s, file ? file : ""), "fbos"));
    }
    l->buffer = keep(s, (b + 1) * sizeof *l->buffer);
    if (!l->buffer)
        return;
    for (i = 0; i < count; i++) {
        Ref e = item(list, i), f;
        char *file = text_of(s, in(e, "file"));
        double id = number(in(e, "id"), 0);
        if (!s->scripted && !truth(value(s, in(e, "visible")), 1) && !changeable(in(e, "visible")))
            continue;
        f = in(scene_json(s, file ? file : ""), "fbos");
        for (k = 0; k < length_of(f) && l->buffers < b; k++) {
            Ref x = item(f, k);
            Buffer *q = &l->buffer[l->buffers];
            char tail[40], one[12], two[12];
            q->name = text_of(s, in(x, "name"));
            if (!q->name)
                continue;
            q->effect = truth(in(x, "unique"), 0) ? (int32_t)at : -1;
            q->key = q->name;
            if (q->effect >= 0) {
                number_text(one, n->id);
                number_text(two, id > -2e9 && id < 2e9 ? (int32_t)id : 0);
                text_join(tail, sizeof tail, l->fullscreen ? "fullscreen" : one, "_", two);
                q->key = keep(s, strlen(q->name) + 48);
                if (!q->key)
                    return;
                text_join(q->key, strlen(q->name) + 48, q->name, "_", tail);
            }
            q->scale = (float)number(in(x, "scale"), 1);
            q->scale = q->scale > 0 ? q->scale : 1;
            q->fit = (float)number(in(x, "fit"), 0);
            q->w = (float)number(in(x, "width"), 0);
            q->h = (float)number(in(x, "height"), 0);
            q->repeat = same_text(in(x, "uvs"), "repeat");
            q->format = format_named(s, in(x, "format"));
            l->buffers++;
        }
        at++;
    }
    for (i = 0; i < count; i++) {
        int waits = s->waits;
        Ref e = item(list, i);
        Effect *q = &l->effect[l->effects];
        if (!s->scripted && !truth(value(s, in(e, "visible")), 1) && !changeable(in(e, "visible")))
            continue;
        tie(s, in(e, "visible"), V_BOOL, 1, &q->shown, &kOn, NULL);
        q->id = (int32_t)l->effects;
        q->at = (int32_t)i;
        s->waits |= s->may_wait && q->shown == 0;
        if (!effect(s, n, l, q, (int32_t)l->effects, e, r))
            q->passes = 0; /* said why; it is left out */
        s->waits = waits;
        l->effects++;
    }
    l->kept.mark = keep(s, (l->effects + 1) * sizeof *l->kept.mark);
    l->kept.cut = -1;
}

static void anchored(Scene *s, Node *n, Layer *l) /* where the origin sits on the layer */
{
    char *a = text_of(s, value(s, in(n->o, "alignment")));
    l->ax = has(a, "left") ? 0.5f : has(a, "right") ? -0.5f : 0;
    l->ay = has(a, "top") ? -0.5f : has(a, "bottom") ? 0.5f : 0;
}

/* Wallpaper Engine draws a layer with its own material first, then runs the effects on that picture, and copies the
   result onto the scene. For its newer picture shaders the colour alone does the same; one of the scene's own and the
   older picture shaders must really be drawn first (paintsFirst in scene/player.js). */
static int lit(const Recipe *r)
{
    uint32_t i;
    for (i = 0; i < r->options; i++)
        if (r->option[i].value && (text_is(r->option[i].name, "LIGHTING") || text_is(r->option[i].name, "REFLECTION")))
            return 1;
    return 0;
}

static int paints_first(const Recipe *r)
{
    static const char kind[] = "genericimage";
    uint32_t i;
    int older = 1;
    char c;
    for (i = 0; i < sizeof kind - 1; i++)
        if (r->shader[i] != kind[i])
            return 1;
    c = r->shader[sizeof kind - 1];
    if (c && (c < '2' || c > '4' || r->shader[sizeof kind]))
        return 1;
    for (i = 0; i < r->options; i++)
        older &= !text_is(r->option[i].name, "VERSION");
    return (!c || c == '2') && older && !lit(r);
}

static void layer_recipe(Scene *s, const Layer *l, Recipe *r, Ref pass, Ref inst)
{
    memset(r, 0, sizeof *r);
    r->shader = text_of(s, in(pass, "shader"));
    recipe_options(s, r, in(pass, "combos"));
    recipe_options(s, r, in(inst, "combos"));
    pictures(s, r, in(inst, "textures").v ? in(inst, "textures") : in(pass, "textures"), in(inst, "none"),
             in(inst, "usertextures").v ? in(inst, "usertextures") : in(pass, "usertextures"));
    if (!r->tex[0] && !l->passthrough)
        r->tex[0] = keep_text(s, "util/white", 10);
    r->values[0] = in(pass, "constantshadervalues");
    r->values[1] = in(inst, "constantshadervalues");
    r->given = 2;
    r->by_setting = in(pass, "usershadervalues");
    r->blend = blend_named(s, in(pass, "blending"), BLEND_TRANSLUCENT);
}

/* A layer whose own material can't blend by "colorBlendMode": its finished picture goes on with one that can. */
static void blends_out(Scene *s, Node *n, Layer *l, Recipe *r, double blend)
{
    l->adds = (uint8_t)((l->solid || l->text) && blend == 31);
    if (!(blend > 0 && blend < 100) || (l->adds && (!l->effects || l->text))) /* a text with effects shows no "add" (measured) */
        return;
    memset(r, 0, sizeof *r);
    r->shader = "genericimage3";
    recipe_option(r, "BLENDMODE", (int32_t)blend);
    r->blend = BLEND_NORMAL;
    l->blend_out = material(s, r);
    sources(s, l->blend_out, n, l, -1);
    l->direct = 0;
}

static void image(Scene *s, Node *n, Recipe *r)
{
    Ref o = n->o, inst = in(o, "instance"), model, pass;
    char *file = text_of(s, in(o, "image")), *mat;
    double blend = number(value(s, in(o, "colorBlendMode")), 0);
    float size[2] = { 0, 0 };
    Layer *l = keep(s, sizeof *l);
    Pic *p;
    int first; /* its own look goes on before its effects */
    model = scene_json(s, file ? file : "");
    mat = text_of(s, in(model, "material"));
    pass = item(in(scene_json(s, mat ? mat : ""), "passes"), 0);
    if (!l || !pass.v) {
        cannot(s, "a layer's file that isn't there", file);
        return;
    }
    l->sheet_at = -1;
    l->fullscreen = (uint8_t)truth(in(model, "fullscreen"), 0);
    l->passthrough = (uint8_t)(l->fullscreen || truth(in(model, "passthrough"), 0));
    l->bare = (uint8_t)(l->passthrough && !l->fullscreen && !truth(value(s, in(o, "copybackground")), 1));
    l->solid = (uint8_t)truth(in(model, "solidlayer"), 0);
    l->keep = n->wanted;
    if (type_of(in(model, "puppet")) == JS_STRING && !l->passthrough) { /* those that show what is under them have none */
        l->figure = figure_open(s, text_of(s, in(model, "puppet")), in(o, "animationlayers"));
        if (!l->figure) /* its picture is shown as it is */
            cannot(s, "a jointed figure that couldn't be read", n->name);
    }
    layer_recipe(s, l, r, pass, inst);
    if (!r->shader)
        return;
    first = !l->figure && !l->passthrough && !l->solid && paints_first(r);
    l->direct = !l->figure && !l->fullscreen && !(blend > 0 && blend < 100) && (first || !lit(r));
    if (blend > 0 && blend < 100 && !l->solid) /* a solid layer's comes at the end: blends_out */
        recipe_option(r, "BLENDMODE", (int32_t)blend);
    if (l->figure) {
        r->corners = GFX_MESH;
        if (figure_bones(l->figure)) {
            recipe_option(r, "SKINNING", 1);
            recipe_option(r, "BONECOUNT", (int32_t)figure_bones(l->figure));
        }
        if (figure_shapes(l->figure))
            recipe_option(r, "MORPHING", 1);
    }
    l->base = material(s, r);
    if (!l->base)
        return; /* it is left out */
    r->corners = GFX_QUAD;
    if (l->figure && !figure_mesh(s, l->figure, l->base->p)) {
        cannot(s, "a jointed figure's mesh", n->name);
        return;
    }
    effects(s, n, l, r);
    /* A passthrough layer without effects only copies what is under it. The mouse can still be over it. */
    l->unseen = (uint8_t)(l->passthrough && !l->fullscreen && !l->effects && !l->keep && !l->bare);
    depth_of(l->base, pass);
    sources(s, l->base, n, l, -1);
    p = l->base->file[0];
    if (numbers(value(s, in(o, "size")), size, 2) >= 1) {
        l->w = size[0];
        l->h = size[1];
    } else if (number(in(model, "width"), 0) != 0) {
        l->w = (float)number(in(model, "width"), 0);
        l->h = (float)number(in(model, "height"), 0);
    } else {
        l->w = !p ? 1 : p->frame_count ? p->frame_w : (float)p->w;
        l->h = !p ? 1 : p->frame_count ? p->frame_h : (float)p->h;
    }
    if (first && l->effects) {
        l->paint = l->base;
        if (blend > 0 && blend < 100) { /* the blend mode is for its result */
            layer_recipe(s, l, r, pass, inst);
            l->paint = material(s, r);
            if (l->paint)
                sources(s, l->paint, n, l, -1);
        }
    }
    if (l->solid || ((l->passthrough || l->paint) && l->effects))
        blends_out(s, n, l, r, blend);
    anchored(s, n, l);
    n->layer = l;
}

/* A shape layer has no picture: its effect draws it. Its square is the scene's height on a side. */
static void shape(Scene *s, Node *n, Recipe *r)
{
    char *kind = text_of(s, in(n->o, "shape"));
    float size[2] = { 0, 0 };
    Layer *l = keep(s, sizeof *l);
    if (!kind || !text_is(kind, "quad")) {
        cannot(s, "a shape", kind);
        return;
    }
    if (!l)
        return;
    l->shape = 1;
    l->sheet_at = -1;
    effects(s, n, l, r);
    if (!l->effects)
        return;
    if (l->effects > 1 || l->effect[0].passes > 1)
        cannot(s, "a shape with several effects", n->name);
    l->w = l->h = s->deep ? 1080 : s->flat[1];
    if (numbers(value(s, in(n->o, "size")), size, 2) == 2) {
        l->w = size[0];
        l->h = size[1];
    }
    anchored(s, n, l);
    n->layer = l;
}

static void node(Scene *s, Node *n, Recipe *r)
{
    static const char *const kKind[] = { "sound", "light", "model" };
    int may = n->shown || n->may_show;
    Layer *l;
    uint32_t i;
    char *t;
    if (type_of(in(n->o, "particle")) == JS_STRING) {
        if (may && !parts_open(s, n, r)) {
            parts_close(n->parts); /* half made: no script may find it */
            n->parts = NULL;
        }
        if (may && !n->parts)
            cannot(s, "particles that couldn't be made", n->name);
        return;
    }
    if (in(n->o, "text").v && type_of(in(n->o, "text")) != JS_NULL) {
        if (may && (l = keep(s, sizeof *l)) != NULL) {
            l->sheet_at = -1;
            l->keep = n->wanted;
            l->direct = 1;
            if (text_open(s, n, l, r)) {
                n->layer = l;
                blends_out(s, n, l, r, number(value(s, in(n->o, "colorBlendMode")), 0));
            }
        }
        return;
    }
    for (i = 0; i < sizeof kKind / sizeof *kKind; i++) {
        Ref v = in(n->o, kKind[i]);
        if (!v.v || type_of(v) == JS_NULL || !truth(v, 0))
            continue;
        if (i == 0 && !noise_open(s, n))
            s->failed = 1;
        if (may && i == 1 && ((t = text_of(s, value(s, v))) == NULL || !light_open(s, n, t)))
            cannot(s, "a light of an unknown kind", t);
        else if (may && i == 2)
            model_open(s, n, r);
        return;
    }
    if (n->camera) {
        char *path = text_of(s, value(s, in(n->o, "path")));
        if (path && *path && length_of(in(scene_json(s, path), "paths")))
            cannot(s, "a camera's own shots", n->name);
        return;
    }
    if (in(n->o, "shape").v) {
        if (may)
            shape(s, n, r);
        return;
    }
    if (type_of(in(n->o, "image")) == JS_STRING && (may || n->wanted))
        image(s, n, r);
}

int32_t node_make(Scene *s, const char *json, size_t n)
{
    Recipe *r;
    Doc *d;
    Ref o;
    Node *e;
    Bytes b;
    if (s->nodes >= s->node_cap || !(d = keep(s, sizeof *d)) || !(d->name = keep_text(s, "", 0)))
        return -1;
    b.p = (const uint8_t *)keep_text(s, json, n);
    b.n = n;
    if (!b.p)
        return -1;
    d->ok = js_open(&d->j, b);
    d->next = s->docs;
    s->docs = d;
    o.j = &d->j;
    o.v = d->ok ? 1 : 0;
    if (type_of(o) != JS_OBJECT || !(r = nat_alloc(sizeof *r)))
        return -1;
    e = &s->node[s->nodes];
    one_node(s, o);
    find_parent(s, e);
    if (e->parent == (int32_t)(e - s->node))
        e->parent = -1;
    parents_first(s);
    first_look(s, e);
    node(s, e, r);
    find_spots(s);
    nat_free(r);
    if (!s->scene.v) { /* while it plays: what only loading needs is let go of again */
        fonts_rest(s);
        materials_loaded(s);
        values_close(s);
    }
    return (int32_t)(e - s->node);
}

/* Layers other layers read are made even when hidden. */
static void find_wanted(Scene *s)
{
    uint32_t i, k, p, t;
    for (i = 0; i < s->nodes; i++) {
        Ref list = in(s->node[i].o, "dependencies");
        for (k = 0; k < length_of(list); k++) { /* particles start on their pictures */
            char type[16];
            Ref o = item(list, k), x = in(o, "type");
            int32_t id = node_of(s, number(in(o, "id"), -1e9));
            if (type_of(x) == JS_STRING && js_str(x.j, x.v, type, sizeof type) < sizeof type && text_is(type, "emitterimage") && id >= 0)
                s->node[id].wanted = 1;
        }
        list = in(s->node[i].o, "effects");
        for (k = 0; k < length_of(list); k++)
            for (p = 0; p < length_of(in(item(list, k), "passes")); p++) {
                Ref tex = in(item(in(item(list, k), "passes"), p), "textures");
                for (t = 0; t < length_of(tex); t++) {
                    char name[80];
                    int32_t id;
                    Ref x = item(tex, t);
                    js_str(x.j, x.v, name, sizeof name);
                    id = layer_named(name);
                    id = id >= 0 ? node_of(s, id) : -1;
                    if (id >= 0)
                        s->node[id].wanted = 1;
                }
            }
    }
}

/* "auto": the scene takes the size of what is in it, the box around its picture layers. */
static void fit_flat(Scene *s)
{
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    uint32_t i;
    for (i = 0; i < s->nodes; i++) {
        const Node *n = &s->node[i];
        double w, h;
        if (!n->layer || n->layer->passthrough)
            continue;
        w = n->layer->w * n->scale[0] / 2;
        h = n->layer->h * n->scale[1] / 2;
        w = w < 0 ? -w : w;
        h = h < 0 ? -h : h;
        x0 = n->origin[0] - w < x0 ? n->origin[0] - w : x0;
        x1 = n->origin[0] + w > x1 ? n->origin[0] + w : x1;
        y0 = n->origin[1] - h < y0 ? n->origin[1] - h : y0;
        y1 = n->origin[1] + h > y1 ? n->origin[1] + h : y1;
    }
    if (x1 > x0) {
        s->flat[0] = (float)nat_floor(x1 + 0.5);
        s->flat[1] = (float)nat_floor(y1 + 0.5);
    }
}

static int under(const Scene *s, int32_t n, int32_t top)
{
    for (n = s->node[n].parent; n >= 0; n = s->node[n].parent)
        if (n == top)
            return 1;
    return 0;
}

/* The drawing order: the file's, except that the children of a composition layer (passthrough) with effects, or one that
   starts empty, come just before it. They are drawn into a picture of their own (group_start); a group turn says where
   they start. */
void turns(Scene *s)
{
    uint32_t n = 0, i, k;
    Turn *t = s->turn;
    for (i = 0; i < (s->ordered ? s->ordered : s->nodes); i++) {
        t[n].group = 0;
        t[n++].node = s->ordered ? s->order[i] : (int32_t)i;
    }
    for (i = 0; i < s->nodes; i++) {
        const Layer *l = s->node[i].layer;
        uint32_t at = 0, last;
        if (!l || !l->passthrough || l->fullscreen || !(l->effects || l->bare))
            continue;
        while (at < n && (t[at].group || t[at].node != (int32_t)i))
            at++;
        if (at == n)
            continue; /* gone */
        for (last = at, k = at + 1; k < n; k++)
            if (!t[k].group && under(s, t[k].node, (int32_t)i))
                last = k;
        if (last == at)
            continue;
        /* the group turn takes the layer's place; the layer goes behind its last child */
        for (k = n; k > last + 1; k--)
            t[k] = t[k - 1];
        t[last + 1] = t[at];
        t[at].group = 1;
        n++;
    }
    s->turns = n;
}

void look(Scene *s, const float eye[3], const float c[3], const float up[3])
{
    static const float kCenter[3] = { 0, 0, -1 };
    double d[3], len;
    int i;
    memcpy(s->eye, eye, sizeof s->eye);
    memcpy(s->center, c, sizeof s->center);
    memcpy(s->up, up, sizeof s->up);
    for (i = 0; i < 3; i++)
        d[i] = (double)c[i] - s->eye[i];
    len = nat_sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    for (i = 0; i < 3; i++)
        s->ahead[i] = len > 0 ? (float)(d[i] / len) : kCenter[i];
}

static void ahead(Scene *s)
{
    float eye[3] = { 0, 0, s->deep ? 1.0f : 0 }, center[3] = { 0, 0, s->deep ? 0 : -1.0f }, up[3] = { 0, 1, 0 };
    Ref cam = in(s->scene, "camera");
    numbers(value(s, in(cam, "eye")), eye, 3);
    numbers(value(s, in(cam, "center")), center, 3);
    numbers(value(s, in(cam, "up")), up, 3);
    look(s, eye, center, up);
    if (s->deep)
        path_open(s, cam);
}

/* A setting of the scene ("general") from a script: ours, or one of the bloom's first step. */
void general_put(Scene *s, const char *key, const double *v, uint32_t n)
{
    const Material *m = s->bloom[0];
    uint32_t i, k, at = 0;
    int half;
    for (i = 0; i < sizeof kGeneral / sizeof *kGeneral; i++)
        if (text_is(kGeneral[i].name, key)) {
            float *to = (float *)((uint8_t *)&s->general + kGeneral[i].at);
            for (k = 0; k < kGeneral[i].n && k < n; k++)
                to[k] = kGeneral[i].kind == V_BOOL ? v[k] != 0 : (float)v[k];
            return;
        }
    for (half = 0; m && half < 2; half++)
        for (i = 0; i < m->p->n[half]; i++, at++) {
            const Const *c = &m->p->c[half][i];
            if ((c->label && text_is(c->label, key)) || text_is((const char *)c->name.p, key)) {
                for (k = 0; k < n && k < 4; k++)
                    m->fixed[at].v[k] = (float)v[k];
                m->fixed[at].n = (uint8_t)k;
            }
        }
}

static int mentions(Ref r, const char *what) /* in one of the file's texts */
{
    size_t n = strlen(what), i;
    for (i = 0; i + n <= r.j->len; i++)
        if (r.j->text[i] == *what && !memcmp(r.j->text + i, what, n))
            return 1;
    return 0;
}

/* Whether a script may set a text layer's text, size or width. One that hides it better is noticed when it does
   (text_draw). */
static int sets_text(Ref r)
{
    static const char *const kWord[] = { "text", "pointsize", "maxwidth", "horizontalalign", "verticalalign", "padding", "limitwidth", "limitrows", "maxrows", "limituseellipsis", "spacing", "blockalign" }, *const kBefore[] = { ".", "'", "`", "\\\"" }, *const kAfter[] = { "", "'", "`", "\\\"" };
    char w[24];
    uint32_t i, k;
    for (i = 0; i < sizeof kWord / sizeof *kWord; i++)
        for (k = 0; k < sizeof kBefore / sizeof *kBefore; k++) {
            text_join(w, sizeof w, kBefore[k], kWord[i], kAfter[k]);
            if (mentions(r, w))
                return 1;
        }
    return 0;
}

static int has_scripts(Ref r)
{
    uint32_t i;
    for (i = 1; i + 1 < r.j->n; i++)
        if (r.j->t[i].type == JS_STRING && r.j->t[i].len == 6 && !memcmp(r.j->text + r.j->t[i].at, "script", 6) && r.j->t[i + 1].type == JS_STRING)
            return 1;
    return 0;
}

/* Ends what several threads do for a scene that opens. 0: something went wrong there. */
static int together_end(Scene *s)
{
    int ok;
    if (!s->work)
        return 1;
    ok = pictures_ready(s);
    ok &= gfx_together(s->g, NULL);
    work_close(s->work);
    s->work = NULL;
    return ok;
}

static Scene *open_scene(const SceneHost *h, int together, int *again)
{
    Scene *s = nat_alloc(sizeof *s);
    Recipe *r = nat_alloc(sizeof *r);
    Ref general, op, root;
    char *file;
    uint32_t i;
    if (!s || !r)
        goto no;
    s->host = *h;
    s->g = h->gfx;
    s->pointer[0] = s->pointer[1] = 0.5f;
    s->camera_zoom = 1;
    s->hushed = 1;
    s->w = h->w ? h->w : 1920;
    s->h = h->h ? h->h : 1080;
    s->day = h->day;
    if (!values_open(s))
        goto no;
    s->work = together ? work_open() : NULL;
    if (s->work) {
        s->opening_room = work_room();
        gfx_together(s->g, s->work);
    }
    root.j = &s->project;
    root.v = s->project.n > 1 ? 1 : 0;
    file = text_of(s, in(root, "file"));
    s->scene = scene_json(s, file && *file ? file : "scene.json");
    if (type_of(s->scene) != JS_OBJECT)
        goto no;
    general = in(s->scene, "general");
    fields(s, general, kGeneral, sizeof kGeneral / sizeof *kGeneral, &s->general);
    op = value(s, in(general, "orthogonalprojection"));
    s->deep = !op.v || type_of(op) == JS_NULL || !truth(op, 1); /* no flat view: it has a camera in space */
    s->flat[0] = s->deep ? (float)s->w : (float)number(value(s, in(op, "width")), 0);
    s->flat[1] = s->deep ? (float)s->h : (float)number(value(s, in(op, "height")), 0);
    s->scripted = has_scripts(s->scene);
    s->makes = s->scripted && (mentions(s->scene, "createLayer") || mentions(s->scene, "duplicateLayer"));
    if (s->makes)
        s->keeps_files = KEEP_ALL;
    s->new_texts = s->scripted && sets_text(s->scene);
    ahead(s);
    if (!lights_open(s) || !layers_open(s))
        goto no;
    nodes(s, in(s->scene, "objects"));
    find_wanted(s);
    /* Not when a script shows and hides layers as it plays: opening a large picture then would hold up a frame. */
    s->may_wait = !(s->scripted && mentions(s->scene, ".visible"));
    for (i = 0; i < s->nodes && !s->failed; i++) {
        s->waits = s->may_wait && !s->node[i].shown && !s->node[i].wanted;
        node(s, &s->node[i], r);
    }
    find_spots(s);
    s->may_wait = s->waits = 0;
    if (!(s->flat[0] > 0))
        fit_flat(s);
    if (!(s->flat[0] > 0 && s->flat[1] > 0)) {
        s->flat[0] = 1920;
        s->flat[1] = 1080;
    }
    turns(s);
    if (s->failed)
        goto no;
    if (s->scripted) {
        s->stamp++;
        if (!scripts_open(s, root)) {
            cannot(s, "scripts", scene_notes(s));
            scripts_close(s);
        }
        if (s->failed)
            goto no;
    }
    if (!together_end(s)) {
        *again = 1;
        goto no;
    }
    fonts_rest(s);
    materials_loaded(s);
    values_close(s);
    nat_free(r);
    return s;
no:
    nat_free(r);
    if (s && !together_end(s))
        *again = 1;
    scene_close(s);
    return NULL;
}

Scene *scene_open(const SceneHost *h)
{
    int again = 0;
    Scene *s = open_scene(h, 1, &again);
    return s || !again ? s : open_scene(h, 0, &again);
}

void scene_close(Scene *s)
{
    uint32_t i;
    Program *p;
    if (!s)
        return;
    scripts_close(s);
    noise_close(s);
    for (i = 0; s->node && i < s->nodes; i++)
        parts_close(s->node[i].parts);
    materials_loaded(s);
    values_close(s);
    js_close(&s->chosen);
    nat_free(s->chosen_text);
    js_close(&s->project);
    layers_close(s);
    for (p = s->programs; p; p = p->next)
        gfx_program_free(p->prog);
    for (i = 0; i < s->pics; i++)
        pic_free(s, s->pic[i]);
    clips_close(s->clips);
    nat_free(s->pic);
    nat_free(s->link);
    nat_free(s->anim);
    str_free(&s->cannot);
    while (s->blocks) {
        Block *b = s->blocks;
        s->blocks = b->next;
        nat_free(b);
    }
    nat_free(s);
}

const char *scene_cannot(const Scene *s) { return s->cannot.p ? s->cannot.p : ""; }

void scene_pointer(Scene *s, float x, float y)
{
    s->pointer[0] = x;
    s->pointer[1] = y;
}

void scene_button(Scene *s, int down) { s->button = down != 0; }
void scene_clock(Scene *s, double day) { s->day = day; }
void scene_ultra(Scene *s, int on) { s->host.ultra = on; }

/* ---- one frame: where everything stands ---- */

static double part(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

/* The mouse moves layers by their depth: a point in the scene follows it, and each layer without a parent is
   drawn moved by amount x (its origin - the point) x its depth. */
static void parallax(Scene *s, double dt)
{
    const General *g = &s->general;
    double c[2], k;
    int i, on = g->parallax != 0 && !s->deep;
    if (on && !s->para_on)
        for (i = 0; i < 2; i++)
            s->para[i] = s->flat[i] / 2;
    s->para_on = on;
    if (!on)
        return;
    c[0] = part(s->pointer[0]);
    c[1] = part(1 - s->pointer[1]);
    k = g->parallax_delay <= 0 ? 1 : (1 - g->parallax_delay / 3) * 10 * dt;
    k = k < 1 ? k : 1;
    for (i = 0; i < 2; i++) {
        s->para_size[i] = s->flat[i];
        s->para[i] += (float)((s->flat[i] * (0.5 + g->parallax_mouse * (c[i] - 0.5)) - s->para[i]) * k);
    }
}

/* t = speed^2 x seconds: the direction (cos t, sin 1.333 t, and in 3D sin t), its length raised to roughness^3, times the amount. */
void shake(const Scene *s, int flat, double o[3])
{
    const General *g = &s->general;
    double t = (double)g->shake_speed * g->shake_speed * s->time, r = g->shake_rough, e = r * r * r, k, none;
    int i;
    o[0] = o[1] = o[2] = 0;
    if (!g->shake)
        return;
    nat_sincos(t, &o[2], &o[0]);
    nat_sincos(1.333 * t, &o[1], &none);
    if (flat)
        o[2] = 0;
    k = flat ? 0.1 * s->flat[1] : 1;
    if (e > 0.001 && e != 1) {
        double len = nat_sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
        k = len > 0 ? k * nat_pow(len, e) / len : 0;
    }
    for (i = 0; i < 3; i++)
        o[i] *= k * g->shake_amount * 0.1;
}

static int showing(const Scene *s, int32_t i)
{
    for (; i >= 0; i = s->node[i].parent)
        if (s->node[i].own == 0)
            return 0;
    return 1;
}

static void view(Scene *s) /* how large the scene is on the screen, and what the screen crops; once a stamp */
{
    double wide = (double)s->w / s->flat[0], tall = (double)s->h / s->flat[1], z = s->general.zoom > 0 ? s->general.zoom : 1;
    uint32_t i;
    if (s->fit_stamp == s->stamp)
        return;
    s->fit_stamp = s->stamp;
    s->cam = -1;
    for (i = s->camera_count; i-- && s->cam < 0; ) /* the last camera layer that shows sets the view */
        if (showing(s, s->cameras[i]))
            s->cam = s->cameras[i];
    if (s->cam < 0)
        z *= s->camera_zoom;
    else if (s->node[s->cam].zoom > 0)
        z *= s->node[s->cam].zoom;
    s->fit = (wide > tall ? wide : tall) * z;
    s->margin[0] = (float)((s->flat[0] - s->w / s->fit) / 2);
    s->margin[1] = (float)((s->flat[1] - s->h / s->fit) / 2);
    if (s->deep)
        s->margin[0] = s->margin[1] = 0;
}

int spot_place(Scene *s, const Node *n, int32_t spot, float m[16])
{
    return n->layer && n->layer->figure ? figure_spot_place(s, n->layer->figure, spot, m) : 0;
}

static void place(Scene *s, Node *n) /* its parent's is known */
{
    const General *g = &s->general;
    double at[3];
    float own[16];
    int c;
    if (n->edge[0] || n->edge[1])
        view(s);
    for (c = 0; c < 3; c++)
        at[c] = n->origin[c];
    for (c = 0; c < 2; c++) {
        if (n->edge[c])
            at[c] += n->edge[c] * (double)s->margin[c];
        if (s->para_on && n->parent < 0 && !n->camera)
            at[c] += g->parallax_amount * (at[c] - s->para[c]) * n->depth[c];
    }
    place_turn_size(own, at, n->angles, n->scale);
    if (n->parent < 0) {
        memcpy(n->m, own, sizeof own);
    } else {
        const Node *up = &s->node[n->parent];
        float spot[16], at_spot[16];
        if (n->spot != -1 && spot_place(s, up, n->spot, spot)) {
            mul4(at_spot, up->m, spot);
            mul4(n->m, at_spot, own);
        } else {
            mul4(n->m, up->m, own);
        }
    }
    n->shown = (uint8_t)(n->own != 0 && (n->parent < 0 || s->node[n->parent].shown));
    n->stamp = s->stamp;
}

void place_of(Scene *s, int32_t i)
{
    while (s->node[i].stamp != s->stamp) { /* the topmost one that isn't known, then the next */
        int32_t k = i;
        while (s->node[k].parent >= 0 && s->node[s->node[k].parent].stamp != s->stamp)
            k = s->node[k].parent;
        place(s, &s->node[k]);
    }
}

static void moved(Scene *s, double *x, double *y) /* the view: camera shake, and the camera layer's place */
{
    double by[3];
    view(s);
    shake(s, 1, by);
    *x = by[0];
    *y = by[1];
    if (s->cam >= 0) {
        place_of(s, s->cam);
        *x += s->node[s->cam].m[12];
        *y += s->node[s->cam].m[13];
    }
}

void pointer_scene(Scene *s, double at[2])
{
    double cx, cy;
    moved(s, &cx, &cy);
    at[0] = (s->pointer[0] - 0.5) * s->w / s->fit + s->flat[0] / 2 + cx;
    at[1] = s->flat[1] / 2 - (s->pointer[1] - 0.5) * s->h / s->fit + cy;
}

static void places(Scene *s)
{
    const General *g = &s->general;
    double fit, cx, cy, sx, sy, fov, far, k;
    uint32_t i;
    float *m = s->proj;
    s->stamp++;
    view(s);
    for (i = 0; i < s->nodes; i++)
        place(s, &s->node[s->parents_first[i]]);
    moved(s, &cx, &cy);
    pointer_scene(s, s->mouse);
    fit = s->fit;
    /* The flat camera keeps what lies within 2000 in front of or behind it. Depth runs from 0 to 1 here. */
    sx = 2 * fit / s->w;
    sy = 2 * fit / s->h;
    memset(m, 0, sizeof s->proj);
    m[0] = (float)sx;
    m[5] = (float)sy;
    m[12] = (float)((-s->flat[0] / 2 - cx) * sx);
    m[13] = (float)(-(s->flat[1] / 2 + cy) * sy);
    m[15] = 1;
    k = (double)s->ahead[0] * s->eye[0] + (double)s->ahead[1] * s->eye[1] + (double)s->ahead[2] * s->eye[2];
    for (i = 0; i < 3; i++)
        m[i * 4 + 2] = s->ahead[i] / 4000;
    m[14] = (float)(-k / 4000 + 0.5);
    /* A layer marked "perspective": a camera standing where depth 0 fills the same view. */
    memcpy(s->persp, m, sizeof s->persp);
    fov = g->fov < 0.1f ? 0.1 : g->fov > 179.9f ? 179.9 : g->fov;
    fov = 2 * nat_tan(fov * 3.14159265358979323846 / 360) * fit / s->h;
    for (i = 0; i < 3; i++)
        s->persp[i * 4 + 3] = (float)(s->ahead[i] * fov);
    s->persp[15] = (float)(1 - k * fov);
    /* It sees from 5 in front of it to 15000, or 1000 behind depth 0 if that is farther (0x140177830). 1 is near here, 0 far. */
    far = 1 / fov + 1000 > 15000 ? 1 / fov + 1000 : 15000;
    for (i = 0; i < 4; i++)
        s->persp[i * 4 + 2] = (float)(((i == 3 ? far * fov : 0) - s->persp[i * 4 + 3]) * 5 / (far - 5));
}

void scene_frame(Scene *s, double t, double dt, GfxTex *out, uint32_t w, uint32_t h)
{
    if (!w || !h)
        return;
    if (!s->drew) { /* the mouse didn't just arrive from somewhere */
        s->pointer_last[0] = s->pointer[0];
        s->pointer_last[1] = s->pointer[1];
    }
    s->time = t;
    s->dt = dt;
    s->w = w;
    s->h = h;
    if (s->deep) {
        s->flat[0] = (float)w;
        s->flat[1] = (float)h;
    }
    parallax(s, dt);
    sound_step(s, dt);
    videos_step(s, dt);
    values_step(s, dt);
    noise_step(s);
    if (s->scripts) {
        s->stamp++;
        scripts_frame(s);
    }
    places(s);
    camera_frame(s);
    lights_frame(s);
    layers_draw(s, out);
    path_step(s, dt);
    s->pointer_last[0] = s->pointer[0];
    s->pointer_last[1] = s->pointer[1];
    s->drew = 1;
}
