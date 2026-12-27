/* script.c - a scene's scripts. The rules are in src/scene/scripts.js and values.js,
 * run by a small JavaScript engine (third_party/quickjs) with host.js around them, which reaches what the player in
 * C holds through the functions here. The scripts come from strangers: they get no files, no network and no clock but
 * the scene's, a limit on memory, on nesting and on the time a frame may take, and every number they hand over is
 * checked here. */
#include "scene.h"
enum { T_TRUE = JS_TRUE, T_FALSE = JS_FALSE }; /* quickjs.h has other uses for these names */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4100 4244)
#include "../../third_party/quickjs/quickjs.h"
#pragma warning(pop)
#else
#include "../../third_party/quickjs/quickjs.h"
#endif
#include <stddef.h>
#include <string.h>
#ifdef _WIN32
#include "../../third_party/quickjs/sys/time.h"
__declspec(dllimport) void __stdcall GetSystemTimePreciseAsFileTime(uint32_t t[2]);
int gettimeofday(struct timeval *t, void *zone) /* for QuickJS too; since 1970 */
{
    uint32_t f[2];
    uint64_t us;
    (void)zone;
    GetSystemTimePreciseAsFileTime(f);
    us = ((uint64_t)f[1] << 32 | f[0]) / 10 - 11644473600000000ull;
    t->tv_sec = (long)(us / 1000000);
    t->tv_usec = (long)(us % 1000000);
    return 0;
}
__declspec(dllimport) int __stdcall QueryUnbiasedInterruptTime(uint64_t *t);
#else
#include <time.h>
#endif

enum { PLACES = 11, FIRST_SLOT = 1 << 24, MEMORY = 128 << 20, STACK = 400 << 10, JOBS = 10000 };
static const double kLoadTime = 20, kFrameTime = 5; /* seconds; a script that takes longer is one that never ends */

typedef struct { void *to; uint8_t *count, kind, n; } Slot;
struct Scripts {
    Scene *s;
    JSRuntime *rt;
    JSContext *c;
    JSValue frame, settings, said, song, scene, props;
    JSAtom anim;
    Slot *slot;
    uint32_t slots, slot_cap;
    const Material **mat;
    uint32_t mats, mat_cap;
    double until;
    int loading, stopped, late;
    char *notes;
};

static double now_s(void) /* only runs forward: not the time of day, and a PC that slept has not been busy */
{
#ifdef _WIN32
    uint64_t t = 0;
    QueryUnbiasedInterruptTime(&t);
    return t * 1e-7;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
#endif
}

static int too_long(JSRuntime *rt, void *with)
{
    Scripts *q = with;
    (void)rt;
    q->late |= now_s() > q->until;
    return q->late;
}

static Scripts *of(JSContext *c) { return JS_GetContextOpaque(c); }

static void hurry(Scripts *q, double seconds)
{
    q->until = now_s() + seconds;
    q->late = 0;
}

/* The end of every function a script can call: reading a number may run the script's own code, and when that ran out
   of time the script has to stop here too. */
static JSValue done(JSContext *c, JSValue r)
{
    if (!of(c)->late || JS_IsException(r))
        return r;
    JS_FreeValue(c, r);
    r = JS_ThrowInternalError(c, "the scripts took too long");
    JS_SetUncatchableException(c, 1);
    return r;
}

/* ---- between the two ---- */

static double num(JSContext *c, JSValueConst v) /* 0 when it is none */
{
    double d = 0;
    if (JS_ToFloat64(c, &d, v)) {
        JS_FreeValue(c, JS_GetException(c));
        return 0;
    }
    return d;
}

static uint32_t nums(JSContext *c, JSValueConst v, double *out, uint32_t n) /* a number, or the first n of an array */
{
    uint32_t i;
    if (!JS_IsObject(v)) {
        out[0] = num(c, v);
        return 1;
    }
    for (i = 0; i < n; i++) {
        JSValue x = JS_GetPropertyUint32(c, v, i);
        int none = JS_IsUndefined(x) || JS_IsException(x);
        if (JS_IsException(x))
            JS_FreeValue(c, JS_GetException(c));
        if (none)
            break;
        out[i] = num(c, x);
        JS_FreeValue(c, x);
    }
    return i;
}

static JSValue array(JSContext *c, const double *d, uint32_t n)
{
    JSValue a = JS_NewArray(c);
    uint32_t i;
    for (i = 0; i < n && !JS_IsException(a); i++)
        JS_SetPropertyUint32(c, a, i, JS_NewFloat64(c, d[i]));
    return a;
}

static JSValue array_of_floats(JSContext *c, const float *f, uint32_t n)
{
    double d[16];
    uint32_t i;
    for (i = 0; i < n && i < 16; i++)
        d[i] = f[i];
    return array(c, d, i);
}

static Node *node_at(JSContext *c, JSValueConst v)
{
    Scene *s = of(c)->s;
    double d = num(c, v);
    return d >= 0 && d < s->nodes ? &s->node[(uint32_t)d] : NULL;
}

/* ---- places a script can write to ---- */

static int32_t slot_new(Scripts *q, void *to, int kind, uint32_t n, uint8_t *count)
{
    Slot *t;
    if (!room((void **)&q->slot, &q->slot_cap, q->slots + 1, sizeof *q->slot))
        return -1;
    t = &q->slot[q->slots];
    t->to = to;
    t->kind = (uint8_t)kind;
    t->n = (uint8_t)n;
    t->count = count;
    return (int32_t)(FIRST_SLOT + q->slots++);
}

static int slot_at(JSContext *c, JSValueConst v, Slot *o)
{
    static const struct { uint16_t at; uint8_t kind, n; } kPlace[PLACES] = { { offsetof(Node, origin), V_VEC, 3 }, { offsetof(Node, scale), V_VEC, 3 },
        { offsetof(Node, angles), V_VEC, 3 }, { offsetof(Node, color), V_VEC, 3 }, { offsetof(Node, depth), V_VEC, 2 }, { offsetof(Node, alpha), V_NUM, 1 },
        { offsetof(Node, brightness), V_NUM, 1 }, { offsetof(Node, own), V_BOOL, 1 }, { offsetof(Node, zoom), V_NUM, 1 },
        { offsetof(Node, intensity), V_NUM, 1 }, { offsetof(Node, fov), V_NUM, 1 } };
    Scripts *q = of(c);
    double d = num(c, v);
    uint32_t i;
    if (!(d >= 0 && d < 4e9))
        return 0;
    i = (uint32_t)d;
    if (i >= FIRST_SLOT) {
        if (i - FIRST_SLOT >= q->slots)
            return 0;
        *o = q->slot[i - FIRST_SLOT];
        return 1;
    }
    if (i / PLACES >= q->s->nodes)
        return 0;
    o->to = (uint8_t *)&q->s->node[i / PLACES] + kPlace[i % PLACES].at;
    o->kind = kPlace[i % PLACES].kind;
    o->n = kPlace[i % PLACES].n;
    o->count = NULL;
    return 1;
}

#define NATIVE(name) \
    static JSValue name##_do(JSContext *c, JSValueConst self, int argc, JSValueConst *v); \
    static JSValue name(JSContext *c, JSValueConst self, int argc, JSValueConst *v) { return done(c, name##_do(c, self, argc, v)); } \
    static JSValue name##_do(JSContext *c, JSValueConst self, int argc, JSValueConst *v)
#define UNUSED ((void)self, (void)argc)

NATIVE(put)
{
    Slot t;
    double d[4];
    uint32_t i, n;
    UNUSED;
    if (!slot_at(c, v[0], &t))
        return JS_UNDEFINED;
    n = nums(c, v[1], d, t.n);
    for (i = 0; i < n; i++) {
        double x = t.kind == V_BOOL ? d[i] != 0 : d[i];
        if (t.kind == V_EXACT)
            ((double *)t.to)[i] = x;
        else
            ((float *)t.to)[i] = (float)x;
    }
    if (t.count)
        *t.count = (uint8_t)n;
    return JS_UNDEFINED;
}

NATIVE(get)
{
    Slot t;
    double d[4];
    uint32_t i, n;
    UNUSED;
    if (!slot_at(c, v[0], &t))
        return JS_UNDEFINED;
    n = t.count ? *t.count : t.n;
    if (!n)
        return JS_UNDEFINED;
    for (i = 0; i < n && i < 4; i++)
        d[i] = t.kind == V_EXACT ? ((double *)t.to)[i] : ((float *)t.to)[i];
    return t.count || t.n > 1 ? array(c, d, i) : JS_NewFloat64(c, d[0]);
}

/* ---- the scene's files, as objects ---- */

static JSValue text_value(JSContext *c, const Js *j, uint32_t v)
{
    char small[200], *p = small;
    size_t n = js_str(j, v, small, sizeof small);
    JSValue r;
    if (n >= sizeof small) {
        p = nat_alloc(n + 1);
        if (!p)
            return JS_ThrowOutOfMemory(c);
        js_str(j, v, p, n + 1);
    }
    r = JS_NewStringLen(c, p, n);
    if (p != small)
        nat_free(p);
    return r;
}

/* The scripts themselves: scenes have the same one in hundreds of places, which then share one text. */
static JSValue shared_text(JSContext *c, JSValue v)
{
    JSAtom a = JS_ValueToAtom(c, v);
    JSValue r = a == JS_ATOM_NULL ? JS_EXCEPTION : JS_AtomToString(c, a);
    JS_FreeAtom(c, a);
    JS_FreeValue(c, v);
    return r;
}

/* An object with an animation says which one it is (__anim), where nothing that lists or copies it sees it. */
static JSValue to_js(Scripts *q, const Js *j, uint32_t v, int depth)
{
    JSContext *c = q->c;
    const JsTok *t = &j->t[v];
    uint32_t i, k;
    JSValue o;
    if (depth > 100 || !v || v >= j->n)
        return JS_NULL;
    switch (t->type) {
    case T_TRUE: return JS_TRUE;
    case T_FALSE: return JS_FALSE;
    case JS_NUMBER: return JS_NewFloat64(c, js_num(j, v, 0));
    case JS_STRING: return text_value(c, j, v);
    case JS_ARRAY:
        o = JS_NewArray(c);
        for (i = 0, k = js_first(j, v); i < t->count && !JS_IsException(o); i++, k = js_next(j, k))
            JS_SetPropertyUint32(c, o, i, to_js(q, j, k, depth + 1));
        return o;
    case JS_OBJECT:
        o = JS_NewObject(c);
        for (i = 0, k = js_first(j, v); i < t->count && !JS_IsException(o); i++) {
            JSValue name = text_value(c, j, k), x;
            JSAtom a = JS_ValueToAtom(c, name);
            int script = j->t[k].len == 6 && !memcmp(j->text + j->t[k].at, "script", 6);
            JS_FreeValue(c, name);
            k = js_next(j, k);
            x = to_js(q, j, k, depth + 1);
            if (a != JS_ATOM_NULL)
                JS_DefinePropertyValue(c, o, a, script && JS_IsString(x) ? shared_text(c, x) : x, JS_PROP_C_W_E);
            else
                JS_FreeValue(c, x);
            JS_FreeAtom(c, a);
            k = js_next(j, k);
        }
        for (i = 0; i < q->s->anims; i++)
            if (q->s->anim[i].of.j == j && q->s->anim[i].of.v == v)
                JS_DefinePropertyValue(c, o, q->anim, JS_NewUint32(c, i), JS_PROP_CONFIGURABLE);
        return o;
    }
    return JS_NULL;
}

NATIVE(file)
{
    Scene *s = of(c)->s;
    const char *name = JS_ToCString(c, v[0]);
    Bytes b = { 0 };
    UNUSED;
    if (name && (of(c)->loading || s->keeps_files == KEEP_ALL))
        b = scene_file(s, name);
    JS_FreeCString(c, name);
    return b.p ? JS_NewStringLen(c, (const char *)b.p, b.n) : JS_NULL;
}

NATIVE(has)
{
    const char *name = JS_ToCString(c, v[0]);
    Bytes b = { 0 };
    UNUSED;
    if (name && (of(c)->loading || of(c)->s->keeps_files == KEEP_ALL))
        b = scene_file(of(c)->s, name);
    JS_FreeCString(c, name);
    return JS_NewBool(c, b.p != NULL);
}

/* What scripts can't have here: how long a sound lasts while it isn't heard. */
NATIVE(beyond) { UNUSED; (void)v; cannot(of(c)->s, "a script that asks whether a sound has ended", NULL); return JS_UNDEFINED; }

/* A sound layer: whether it plays, after doing this to it. */
NATIVE(noise)
{
    int32_t at = -1, what = NOISE_ASK;
    UNUSED;
    JS_ToInt32(c, &at, v[0]);
    JS_ToInt32(c, &what, v[1]);
    return JS_NewBool(c, noise_tell(of(c)->s, at, what));
}
NATIVE(loud)
{
    int32_t at = -1;
    double d = 0;
    UNUSED;
    JS_ToInt32(c, &at, v[0]);
    JS_ToFloat64(c, &d, v[1]);
    noise_volume(of(c)->s, at, d);
    return JS_UNDEFINED;
}

NATIVE(asks) { UNUSED; (void)v; of(c)->s->asks |= of(c)->s->host.media; return JS_UNDEFINED; } /* it follows the playing song */

/* ---- layers ---- */

NATIVE(hears) { UNUSED; (void)v; of(c)->s->hears = 1; return JS_UNDEFINED; }

NATIVE(pointer) /* in a 3D scene: where the line from the eye through it meets the far end of the view */
{
    Scene *s = of(c)->s;
    const Shot *e = &s->shot;
    double d[3], x, y;
    int i;
    UNUSED;
    (void)v;
    if (!s->deep) {
        pointer_scene(s, d);
        return array(c, d, 2);
    }
    x = (2.0 * s->pointer[0] - 1) * e->lens[0];
    y = (1 - 2.0 * s->pointer[1]) * e->lens[1];
    for (i = 0; i < 3; i++)
        d[i] = e->eye[i] + s->general.far_ * (e->ahead[i] + x * e->right[i] + y * e->up[i]);
    return array(c, d, 3);
}

NATIVE(on_layer) /* where on a flat layer the mouse is, as a camera sees it, or null: behind it or edge on */
{
    Scene *s = of(c)->s;
    Node *n = node_at(c, v[0]);
    double x = 2.0 * s->pointer[0] - 1, y = 1 - 2.0 * s->pointer[1], a[3], b[3], o[3], d[2], det, w;
    float m[16];
    int i;
    UNUSED;
    if (!n)
        return JS_NULL;
    place_of(s, (int32_t)(n - s->node));
    mul4(m, s->deep ? s->shot.vp : n->perspective ? s->persp : s->proj, n->m);
    for (i = 0; i < 3; i++) { /* m (px, py, 0, 1) = w (x, y, z, 1): two equations for px and py */
        const float *q = m + (i < 2 ? i * 4 : 12);
        double *to = i == 0 ? a : i == 1 ? b : o;
        to[0] = q[0] - x * q[3];
        to[1] = q[1] - y * q[3];
        to[2] = q[3];
    }
    det = a[0] * b[1] - a[1] * b[0];
    if (!(det > 1e-30 || det < -1e-30))
        return JS_NULL;
    d[0] = (b[0] * o[1] - b[1] * o[0]) / det;
    d[1] = (a[1] * o[0] - a[0] * o[1]) / det;
    w = a[2] * d[0] + b[2] * d[1] + o[2];
    return w > 0 ? array(c, d, 2) : JS_NULL;
}

NATIVE(world)
{
    Scene *s = of(c)->s;
    const Node *n = node_at(c, v[0]);
    JSValue r = JS_NewArray(c);
    UNUSED;
    if (n)
        place_of(s, (int32_t)(n - s->node));
    JS_SetPropertyUint32(c, r, 0, array_of_floats(c, n ? n->m : kIdentity, 16));
    JS_SetPropertyUint32(c, r, 1, JS_NewBool(c, n && n->shown));
    return r;
}

NATIVE(parent)
{
    Scene *s = of(c)->s;
    Node *n = node_at(c, v[0]);
    const Node *p = node_at(c, v[1]);
    int32_t i;
    UNUSED;
    if (!n)
        return JS_UNDEFINED;
    for (i = p ? (int32_t)(p - s->node) : -1; i >= 0; i = s->node[i].parent)
        if (&s->node[i] == n)
            return JS_UNDEFINED; /* its own child: no */
    n->parent = p && !p->dead ? (int32_t)(p - s->node) : -1;
    n->spot = -1;
    parents_first(s);
    return JS_UNDEFINED;
}

static int32_t spot_asked(JSContext *c, const Node *n, JSValueConst which)
{
    size_t len;
    const char *t;
    int32_t i;
    if (!JS_IsString(which)) {
        double d = num(c, which);
        return d >= 0 && d < 65536 ? (int32_t)d : -1;
    }
    if (!(t = JS_ToCStringLen(c, &len, which)))
        return -1;
    i = spot_named(n, t, len);
    JS_FreeCString(c, t);
    return i;
}

NATIVE(spot) /* (layer, name or number): which of its figure's named points that is, or -1 */
{
    const Node *n = node_at(c, v[0]);
    UNUSED;
    return JS_NewInt32(c, n ? spot_asked(c, n, v[1]) : -1);
}

NATIVE(spot_set) /* (layer, number): the layer hangs on that point of its parent */
{
    Node *n = node_at(c, v[0]);
    double d = num(c, v[1]);
    UNUSED;
    if (n)
        n->spot = d >= 0 && d < 65536 ? (int32_t)d : -1;
    return JS_UNDEFINED;
}

NATIVE(spot_where) /* (layer, name or number): where that point is in the layer; (layer): the one the layer hangs on, in its parent */
{
    Scene *s = of(c)->s;
    const Node *n = node_at(c, v[0]);
    float m[16];
    int32_t i = -1;
    UNUSED;
    if (n && JS_IsUndefined(v[1])) {
        i = n->spot;
        n = n->parent >= 0 ? &s->node[n->parent] : NULL;
    } else if (n) {
        i = spot_asked(c, n, v[1]);
    }
    return n && spot_place(s, n, i, m) ? array_of_floats(c, m, 16) : JS_NULL;
}

NATIVE(leave)
{
    Scene *s = of(c)->s;
    Node *n = node_at(c, v[0]);
    uint32_t i;
    UNUSED;
    if (!n)
        return JS_UNDEFINED;
    n->dead = 1;
    n->own = 0;
    for (i = 0; i < s->nodes; i++)
        if (s->node[i].parent == (int32_t)(n - s->node))
            s->node[i].parent = -1;
    parents_first(s);
    return JS_UNDEFINED;
}

NATIVE(make)
{
    Scripts *q = of(c);
    size_t n;
    const char *text = JS_ToCStringLen(c, &n, v[0]);
    int32_t at;
    UNUSED;
    if (!text)
        return JS_EXCEPTION;
    at = node_make(q->s, text, n);
    if (at < 0)
        cannot(q->s, "a layer its scripts make", NULL);
    JS_FreeCString(c, text);
    return JS_NewInt32(c, at);
}

NATIVE(order)
{
    Scene *s = of(c)->s;
    uint32_t i, n = 0;
    JSValue l = JS_GetPropertyStr(c, v[0], "length");
    double len = num(c, l);
    UNUSED;
    JS_FreeValue(c, l);
    for (i = 0; i < s->nodes; i++)
        s->node[i].at = -1;
    len = len < s->node_cap ? len : s->node_cap;
    for (i = 0; i < len && n < s->node_cap; i++) {
        JSValue x = JS_GetPropertyUint32(c, v[0], i);
        Node *e = node_at(c, x);
        JS_FreeValue(c, x);
        if (e && e->at < 0 && !e->dead) {
            e->at = (int32_t)n;
            s->order[n++] = (int32_t)(e - s->node);
        }
    }
    s->ordered = n;
    turns(s);
    return JS_UNDEFINED;
}

NATIVE(size)
{
    const Node *n = node_at(c, v[0]);
    double d[4] = { 0 };
    UNUSED;
    if (n && n->layer) {
        d[0] = n->layer->w;
        d[1] = n->layer->h;
        d[2] = n->layer->ax;
        d[3] = n->layer->ay;
    }
    return array(c, d, 4);
}

NATIVE(sheet)
{
    Node *n = node_at(c, v[0]);
    double d = num(c, v[1]);
    UNUSED;
    if (n && n->layer)
        n->layer->sheet_at = d >= 0 && d < 1e9 ? d : -1;
    return JS_UNDEFINED;
}

NATIVE(text)
{
    Node *n = node_at(c, v[0]);
    size_t len;
    const char *t = JS_ToCStringLen(c, &len, v[1]);
    UNUSED;
    if (!t)
        return JS_EXCEPTION;
    if (n && n->layer && n->layer->text)
        text_set(n->layer->text, t, len);
    JS_FreeCString(c, t);
    return JS_UNDEFINED;
}

NATIVE(text_points)
{
    Node *n = node_at(c, v[0]);
    UNUSED;
    if (n && n->layer && n->layer->text)
        text_size(n->layer->text, num(c, v[1]));
    return JS_UNDEFINED;
}

NATIVE(text_looks)
{
    Node *n = node_at(c, v[0]);
    const double to[3] = { num(c, v[2]), num(c, v[3]), num(c, v[4]) };
    UNUSED;
    if (n && n->layer && n->layer->text)
        text_look(n->layer->text, (uint32_t)num(c, v[1]), to);
    return JS_UNDEFINED;
}

NATIVE(text_most)
{
    Node *n = node_at(c, v[0]);
    UNUSED;
    if (n && n->layer && n->layer->text)
        text_width(n->layer->text, num(c, v[1]));
    return JS_UNDEFINED;
}

static int32_t mat_new(Scripts *q, const Material *m)
{
    if (!m || !room((void **)&q->mat, &q->mat_cap, q->mats + 1, sizeof *q->mat))
        return -1;
    q->mat[q->mats] = m;
    return (int32_t)q->mats++;
}

NATIVE(layer)
{
    Scripts *q = of(c);
    Node *n = node_at(c, v[0]);
    Layer *l = n ? n->layer : NULL;
    const Material *m;
    const GfxMesh *mesh, *bare;
    JSValue o, a, e, p;
    uint32_t i, k;
    UNUSED;
    if (!n || (!l && !n->parts && !n->model))
        return JS_NULL;
    o = JS_NewObject(c);
    if (n->model) {
        const float *box = model_box(n->model);
        double d[6];
        for (i = 0; box && i < 6; i++)
            d[i] = box[i];
        JS_SetPropertyStr(c, o, "model", box ? array(c, d, 6) : JS_NULL);
        a = JS_NewArray(c);
        for (i = 0; (m = model_piece(n->model, i, &mesh, &bare)) != NULL; i++) {
            Ref r = model_values(n->model, i);
            e = JS_NewArray(c);
            JS_SetPropertyUint32(c, e, 0, JS_NewInt32(c, mat_new(q, m)));
            JS_SetPropertyUint32(c, e, 1, type_of(r) == JS_OBJECT ? to_js(q, r.j, r.v, 0) : JS_NewObject(c));
            JS_SetPropertyUint32(c, a, i, e);
        }
        JS_SetPropertyStr(c, o, "materials", a);
        return o;
    }
    if (n->parts) {
        int32_t first = -1;
        for (i = 0; i < 24; i++) {
            uint32_t many;
            double *to = parts_change(n->parts, i, &many);
            int32_t at = slot_new(q, to, V_EXACT, many, NULL);
            first = i ? first : at;
            if (at < 0)
                return JS_ThrowOutOfMemory(c);
        }
        JS_SetPropertyStr(c, o, "parts", JS_NewInt32(c, first));
        return o;
    }
    JS_SetPropertyStr(c, o, "parts", JS_NewInt32(c, -1));
    JS_SetPropertyStr(c, o, "fullscreen", JS_NewBool(c, l->fullscreen));
    JS_SetPropertyStr(c, o, "video", JS_NewBool(c, video_of(of(c)->s, (int32_t)(n - of(c)->s->node)) != NULL));
    JS_SetPropertyStr(c, o, "text", JS_NewBool(c, l->text != NULL));
    a = JS_NewArray(c);
    for (i = 0; i < l->effects; i++) {
        e = JS_NewArray(c);
        JS_SetPropertyUint32(c, e, 0, JS_NewInt32(c, l->effect[i].at));
        JS_SetPropertyUint32(c, e, 1, JS_NewInt32(c, slot_new(q, &l->effect[i].shown, V_BOOL, 1, NULL)));
        p = JS_NewArray(c);
        for (k = 0; k < l->effect[i].passes; k++)
            JS_SetPropertyUint32(c, p, k, JS_NewInt32(c, mat_new(q, l->effect[i].pass[k].mat)));
        JS_SetPropertyUint32(c, e, 2, p);
        JS_SetPropertyUint32(c, a, i, e);
    }
    JS_SetPropertyStr(c, o, "effects", a);
    if (l->base && l->base->file[0] && l->base->file[0]->frame_count) {
        const Pic *f = l->base->file[0];
        a = JS_NewArray(c);
        for (i = 0; i < f->frame_count; i++)
            JS_SetPropertyUint32(c, a, i, JS_NewFloat64(c, f->frames[i].time));
        JS_SetPropertyStr(c, o, "sheet", a);
    }
    if (l->figure) {
        FigureLayer f;
        a = JS_NewArray(c);
        for (i = 0; figure_layer(l->figure, i, &f); i++) {
            e = JS_NewArray(c);
            JS_SetPropertyUint32(c, e, 0, JS_NewInt32(c, slot_new(q, f.blend, V_NUM, 1, NULL)));
            JS_SetPropertyUint32(c, e, 1, JS_NewInt32(c, slot_new(q, f.shown, V_BOOL, 1, NULL)));
            JS_SetPropertyUint32(c, e, 2, JS_NewInt32(c, slot_new(q, f.additive, V_BOOL, 1, NULL)));
            JS_SetPropertyUint32(c, e, 3, JS_NewFloat64(c, f.fps));
            JS_SetPropertyUint32(c, e, 4, JS_NewUint32(c, f.length));
            JS_SetPropertyUint32(c, e, 5, JS_NewString(c, f.mode == ANIM_SINGLE ? "single" : f.mode == ANIM_MIRROR ? "mirror" : "loop"));
            JS_SetPropertyUint32(c, a, i, e);
        }
        JS_SetPropertyStr(c, o, "layers", a);
    }
    return o;
}

NATIVE(clock_of)
{
    Node *n = node_at(c, v[0]);
    double i = num(c, v[1]);
    UNUSED;
    if (n && n->layer && n->layer->figure && i >= 0 && i < 1e6)
        figure_clock(n->layer->figure, (uint32_t)i, num(c, v[2]), num(c, v[3]), num(c, v[4]), num(c, v[5]));
    return JS_UNDEFINED;
}

/* A material's values, three for each: the shader's name for it, the name a person sees, and its place. */
NATIVE(material_of)
{
    Scripts *q = of(c);
    double d = num(c, v[0]);
    JSValue a = JS_NewArray(c);
    uint32_t i, k = 0, n = 0;
    int half;
    UNUSED;
    if (!(d >= 0 && d < q->mats))
        return a;
    for (half = 0; half < 2; half++) {
        const Material *m = q->mat[(uint32_t)d];
        for (i = 0; i < m->p->n[half]; i++, n++) {
            const Const *t = &m->p->c[half][i];
            if (t->engine != E_NONE && t->engine < E_BRIGHTNESS)
                continue;
            JS_SetPropertyUint32(c, a, k++, JS_NewStringLen(c, (const char *)t->name.p, t->name.n));
            JS_SetPropertyUint32(c, a, k++, t->label ? JS_NewString(c, t->label) : JS_NULL);
            JS_SetPropertyUint32(c, a, k++, JS_NewInt32(c, slot_new(q, m->fixed[n].v, V_VEC, 4, &m->fixed[n].n)));
        }
    }
    return a;
}

/* ---- particles ---- */

static Parts *parts_at(JSContext *c, JSValueConst v)
{
    Node *n = node_at(c, v);
    return n ? n->parts : NULL;
}

NATIVE(parts_was_set)
{
    Parts *p = parts_at(c, v[0]);
    UNUSED;
    if (p)
        parts_given(p, (int)num(c, v[1]), (int)num(c, v[2]) & 7);
    return JS_UNDEFINED;
}

NATIVE(parts_tint)
{
    Parts *p = parts_at(c, v[0]);
    double d[3] = { 1, 1, 1 };
    UNUSED;
    if (p)
        parts_color(p, d);
    return array(c, d, 3);
}

NATIVE(parts_where)
{
    Parts *p = parts_at(c, v[0]);
    double d[3] = { 0 };
    UNUSED;
    if (p)
        parts_point(p, (int)num(c, v[1]) & 7, d);
    return array(c, d, 3);
}

NATIVE(parts_more) /* -1: go on, -2: pause, else so many now */
{
    Parts *p = parts_at(c, v[0]);
    double n = num(c, v[1]);
    UNUSED;
    if (p && n < 0)
        parts_pause(p, n < -1.5);
    else if (p)
        parts_burst(p, n < 1e6 ? (uint32_t)n : 1000000);
    return JS_UNDEFINED;
}

NATIVE(parts_over) { Parts *p = parts_at(c, v[0]); UNUSED; if (p) parts_again(p); return JS_UNDEFINED; }
NATIVE(parts_none) { Parts *p = parts_at(c, v[0]); UNUSED; if (p) parts_clear(p); return JS_UNDEFINED; }

/* ---- keyframes ---- */

static Anim *anim_at(JSContext *c, JSValueConst v)
{
    Scene *s = of(c)->s;
    double d = num(c, v);
    return d >= 0 && d < s->anims ? &s->anim[(uint32_t)d] : NULL;
}

NATIVE(anim)
{
    int what = (int)num(c, v[1]);
    double d = argc > 2 ? num(c, v[2]) : 0;
    Anim *a = anim_at(c, v[0]); /* last: reading a number can make a layer, which moves the list */
    uint8_t *yes;
    (void)self;
    if (!a)
        return JS_NewInt32(c, 0);
    if (what == 0 || what == 4) {
        double *to = what ? &a->rate : &a->time;
        if (argc > 2 && d > -1e9 && d < 1e9)
            *to = what || d >= 0 ? d : 0;
        return JS_NewFloat64(c, *to);
    }
    yes = what == 1 ? &a->playing : what == 2 ? &a->done : &a->back;
    if (argc > 2)
        *yes = d != 0;
    return JS_NewInt32(c, *yes);
}

NATIVE(anim_now)
{
    Anim *a = anim_at(c, v[0]);
    float f[4];
    UNUSED;
    if (!a)
        return JS_NULL;
    anim_read(a, f);
    return array_of_floats(c, f, a->base_n);
}

NATIVE(anim_passed)
{
    Anim *a = anim_at(c, v[0]);
    UNUSED;
    return a ? array(c, a->passed, a->passes * 2u) : JS_NewArray(c);
}

/* ---- the scene itself ---- */

NATIVE(general_set)
{
    const char *key = JS_ToCString(c, v[0]);
    double d[4] = { 0 };
    uint32_t n = nums(c, v[1], d, 4);
    UNUSED;
    if (key)
        general_put(of(c)->s, key, d, n);
    JS_FreeCString(c, key);
    return JS_UNDEFINED;
}

NATIVE(camera_set)
{
    double eye[3] = { 0 }, at[3] = { 0, 0, -1 }, up[3] = { 0, 1, 0 };
    float e[3], a[3], u[3];
    int i;
    UNUSED;
    nums(c, v[0], eye, 3);
    nums(c, v[1], at, 3);
    nums(c, v[2], up, 3);
    for (i = 0; i < 3; i++) {
        e[i] = (float)eye[i];
        a[i] = (float)at[i];
        u[i] = (float)up[i];
    }
    look(of(c)->s, e, a, u);
    return JS_UNDEFINED;
}

NATIVE(camera_view) /* the view and depth of the frame before, for what is under the mouse */
{
    double d[16];
    int i;
    (void)v;
    UNUSED;
    for (i = 0; i < 16; i++)
        d[i] = i % 4 == 2 ? 2.0 * of(c)->s->shot.vp[i] - of(c)->s->shot.vp[i + 1] : of(c)->s->shot.vp[i]; /* depth from -1 to 1, as the scripts' side has it */
    return array(c, d, 16);
}

NATIVE(invert)
{
    double d[16] = { 0 };
    float m[16];
    int i;
    UNUSED;
    nums(c, v[0], d, 16);
    for (i = 0; i < 16; i++)
        m[i] = (float)d[i];
    invert4(m, m);
    return array_of_floats(c, m, 16);
}

NATIVE(camera_zoom) { double d = num(c, v[0]); UNUSED; of(c)->s->camera_zoom = d > 0 && d < 1e6 ? d : 1; return JS_UNDEFINED; }

NATIVE(video) /* one of a layer's video's numbers, set first when there is a second */
{
    Video *f = video_of(of(c)->s, (int32_t)num(c, v[0]));
    int what = (int)num(c, v[1]);
    double to = argc > 2 ? num(c, v[2]) : 0;
    (void)self;
    if (!f)
        return JS_UNDEFINED;
    if (argc > 2 && to == to)
        switch (what) {
        case 0: f->time = to > 0 ? f->length > 0 && to > f->length ? f->length : to : 0; break;
        case 2: f->rate = (float)(to > 0 && to < 100 ? to : 1); break;
        case 3:
            if (to != 0 && !f->playing && f->length > 0 && f->time >= f->length)
                f->time = 0; /* from its start again */
            f->playing = to != 0;
            break;
        case 4: f->once = to != 0; break;
        }
    return JS_NewFloat64(c, what == 0 ? f->time : what == 1 ? f->length : what == 2 ? f->rate : what == 3 ? f->playing : what == 4 ? f->once : f->ended);
}

NATIVE(store)
{
    Scene *s = of(c)->s;
    size_t n;
    const char *t = JS_ToCStringLen(c, &n, v[0]);
    UNUSED;
    if (t && s->host.store)
        s->host.store(s->host.with, t, n);
    JS_FreeCString(c, t);
    return JS_UNDEFINED;
}

/* ---- the engine ---- */

static const JSCFunctionListEntry kNative[] = { JS_CFUNC_DEF("put", 2, put), JS_CFUNC_DEF("get", 1, get), JS_CFUNC_DEF("file", 1, file),
    JS_CFUNC_DEF("has", 1, has), JS_CFUNC_DEF("beyond", 0, beyond), JS_CFUNC_DEF("asks", 0, asks),
    JS_CFUNC_DEF("noise", 2, noise), JS_CFUNC_DEF("loud", 2, loud),
    JS_CFUNC_DEF("hears", 0, hears), JS_CFUNC_DEF("pointer", 0, pointer), JS_CFUNC_DEF("onLayer", 1, on_layer), JS_CFUNC_DEF("world", 1, world), JS_CFUNC_DEF("parent", 2, parent),
    JS_CFUNC_DEF("spot", 2, spot), JS_CFUNC_DEF("spotSet", 2, spot_set), JS_CFUNC_DEF("spotPlace", 2, spot_where),
    JS_CFUNC_DEF("remove", 1, leave), JS_CFUNC_DEF("make", 1, make), JS_CFUNC_DEF("order", 1, order), JS_CFUNC_DEF("size", 1, size),
    JS_CFUNC_DEF("sheet", 2, sheet), JS_CFUNC_DEF("text", 2, text), JS_CFUNC_DEF("textSize", 2, text_points), JS_CFUNC_DEF("textWidth", 2, text_most), JS_CFUNC_DEF("textLook", 5, text_looks),
    JS_CFUNC_DEF("layer", 1, layer), JS_CFUNC_DEF("clock", 6, clock_of), JS_CFUNC_DEF("material", 1, material_of), JS_CFUNC_DEF("partsSet", 3, parts_was_set),
    JS_CFUNC_DEF("partsColor", 1, parts_tint), JS_CFUNC_DEF("partsPoint", 2, parts_where), JS_CFUNC_DEF("partsEmit", 2, parts_more),
    JS_CFUNC_DEF("partsReset", 1, parts_over), JS_CFUNC_DEF("partsClear", 1, parts_none), JS_CFUNC_DEF("anim", 3, anim), JS_CFUNC_DEF("animNow", 1, anim_now),
    JS_CFUNC_DEF("animPassed", 1, anim_passed), JS_CFUNC_DEF("general", 2, general_set), JS_CFUNC_DEF("camera", 3, camera_set),
    JS_CFUNC_DEF("view", 0, camera_view), JS_CFUNC_DEF("invert", 1, invert),
    JS_CFUNC_DEF("cameraZoom", 1, camera_zoom), JS_CFUNC_DEF("store", 1, store), JS_CFUNC_DEF("video", 3, video) };

static void note(Scripts *q, const char *t)
{
    size_t n = strlen(t);
    nat_free(q->notes);
    q->notes = nat_alloc(n + 1);
    if (q->notes)
        memcpy(q->notes, t, n);
}

static void engine_close(Scripts *q)
{
    if (q->c) {
        JS_FreeValue(q->c, q->frame);
        JS_FreeValue(q->c, q->settings);
        JS_FreeValue(q->c, q->said);
        JS_FreeValue(q->c, q->song);
        JS_FreeAtom(q->c, q->anim);
        JS_FreeContext(q->c);
    }
    if (q->rt)
        JS_FreeRuntime(q->rt);
    q->c = NULL;
    q->rt = NULL;
    nat_free(q->slot);
    nat_free((void *)q->mat);
    q->slot = NULL;
    q->mat = NULL;
    q->slots = q->slot_cap = q->mats = q->mat_cap = 0;
}

/* What went wrong. Only a script that never ends is not asked again: any other mistake costs a frame. */
static void failed(Scripts *q)
{
    JSValue e = JS_GetException(q->c);
    const char *t = JS_ToCString(q->c, e);
    note(q, t ? t : "the scripts stopped");
    JS_FreeCString(q->c, t);
    JS_FreeValue(q->c, e);
    q->stopped = q->late;
}

/* Runs f; its value is given up unless `out` asks for it. */
static int run(Scripts *q, JSValueConst f, int n, JSValue *v, JSValue *out)
{
    JSValue r = JS_Call(q->c, f, JS_UNDEFINED, n, v);
    int i, ok = !JS_IsException(r);
    for (i = 0; i < n; i++)
        JS_FreeValue(q->c, v[i]);
    if (!ok)
        failed(q);
    if (out && ok)
        *out = r;
    else
        JS_FreeValue(q->c, r);
    return ok;
}

/* What the scripts left for later (promises). 0: that never ended. */
static int jobs(Scripts *q)
{
    JSContext *any;
    int n = 0, r;
    while (!q->late && n++ < JOBS && (r = JS_ExecutePendingJob(q->rt, &any)) != 0)
        if (r < 0)
            JS_FreeValue(any, JS_GetException(any));
    if (q->late) {
        note(q, "the scripts took too long");
        q->stopped = 1;
    }
    return !q->late;
}

/* Every keyframed value has its animation, also one that C draws nothing with: a script may ask for it. */
static void animations(Scene *s)
{
    static const char *const kValue[] = { "origin", "scale", "angles", "alpha", "color", "brightness", "visible", "text", "volume", "zoom", "fov", "intensity", "maxwidth" };
    Ref list = in(s->scene, "objects"), g = in(s->scene, "general"), o, r, e, p;
    uint32_t i, k, m, x;
#define EACH(of) \
    for (x = 0, r = of, r.v = js_first(r.j, r.v); type_of(of) == JS_OBJECT && x < length_of(of); x++, r.v = js_next(r.j, r.v)) { \
        r.v = js_next(r.j, r.v); \
        if (type_of(in(r, "animation")) == JS_OBJECT) \
            anim_make(s, r, in(r, "animation")); \
    }
    EACH(g)
    o = list;
    for (i = 0, o.v = js_first(o.j, o.v); type_of(list) == JS_ARRAY && i < length_of(list); i++, o.v = js_next(o.j, o.v)) {
        Ref over = in(o, "instanceoverride"), fx = in(o, "effects"), own = in(in(o, "instance"), "constantshadervalues");
        for (k = 0; k < sizeof kValue / sizeof *kValue; k++) {
            r = in(o, kValue[k]);
            if (type_of(in(r, "animation")) == JS_OBJECT)
                anim_make(s, r, in(r, "animation"));
        }
        EACH(over)
        EACH(own)
        e = fx;
        for (k = 0, e.v = js_first(e.j, e.v); type_of(fx) == JS_ARRAY && k < length_of(fx); k++, e.v = js_next(e.j, e.v)) {
            Ref passes = in(e, "passes");
            p = passes;
            for (m = 0, p.v = js_first(p.j, p.v); type_of(passes) == JS_ARRAY && m < length_of(passes); m++, p.v = js_next(p.j, p.v)) {
                Ref own2 = in(p, "constantshadervalues");
                EACH(own2)
            }
        }
    }
#undef EACH
}

/* What the PC plays: three sets, the arrays being the very numbers sound.c works out. */
static void not_ours(JSRuntime *rt, void *with, void *p) { (void)rt; (void)with; (void)p; } /* a script can move the numbers elsewhere */

static JSValue sound(Scripts *q)
{
    static const char *const kSide[3] = { "left", "right", "average" };
    JSContext *c = q->c;
    Sound *a = &q->s->sound;
    JSValue all = JS_NewObject(c), memory = JS_NewArrayBuffer(c, (uint8_t *)a->band, sizeof a->band, not_ours, NULL, 0);
    int n, side;
    for (n = 16; n <= 64; n *= 2) {
        JSValue set = JS_NewObject(c);
        for (side = 0; side < 3; side++) {
            JSValue v[3];
            v[0] = JS_DupValue(c, memory);
            v[1] = JS_NewInt32(c, (int32_t)((const uint8_t *)sound_bands(q->s, side, n) - (const uint8_t *)a->band));
            v[2] = JS_NewInt32(c, n);
            JS_SetPropertyStr(c, set, kSide[side], JS_NewTypedArray(c, 3, v, JS_TYPED_ARRAY_FLOAT32));
            JS_FreeValue(c, v[0]);
        }
        JS_SetPropertyStr(c, set, "resolution", JS_NewInt32(c, n));
        JS_SetPropertyUint32(c, all, (uint32_t)n, set);
    }
    JS_FreeValue(c, memory);
    return all;
}

int scripts_open(Scene *s, Ref root)
{
    Bytes code = scene_file(s, "livewall/scripts.js");
    Scripts *q = nat_alloc(sizeof *q);
    JSContext *c;
    JSValue f, n, start;
    Ref r;
    char *text;
    int i;
    s->scripts = q;
    if (!q || !code.p)
        return 0;
    q->s = s;
    q->loading = 1;
    hurry(q, kLoadTime);
    q->rt = JS_NewRuntime();
    if (!q->rt)
        return 0;
    JS_SetMemoryLimit(q->rt, MEMORY);
    JS_SetMaxStackSize(q->rt, STACK);
    JS_SetInterruptHandler(q->rt, too_long, q);
    q->c = c = JS_NewContextRaw(q->rt);
    if (!c)
        return 0;
    JS_SetContextOpaque(c, q);
    q->frame = q->settings = q->said = q->song = JS_UNDEFINED;
    if (JS_AddIntrinsicBaseObjects(c) || JS_AddIntrinsicDate(c) || JS_AddIntrinsicEval(c) || JS_AddIntrinsicStringNormalize(c) || JS_AddIntrinsicRegExp(c) ||
        JS_AddIntrinsicJSON(c) || JS_AddIntrinsicProxy(c) || JS_AddIntrinsicMapSet(c) || JS_AddIntrinsicTypedArrays(c) || JS_AddIntrinsicPromise(c) || JS_AddIntrinsicWeakRef(c))
        return 0;
    q->anim = JS_NewAtom(c, "__anim");
    animations(s);
    n = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, n, kNative, sizeof kNative / sizeof *kNative);
    JS_SetPropertyStr(c, n, "scene", to_js(q, s->scene.j, s->scene.v, 0));
    r = in(in(root, "general"), "properties");
    JS_SetPropertyStr(c, n, "props", type_of(r) == JS_OBJECT ? to_js(q, r.j, r.v, 0) : JS_NewObject(c));
    JS_SetPropertyStr(c, n, "chosen", s->chosen.n > 1 && s->chosen.t[1].type == JS_OBJECT ? to_js(q, &s->chosen, 1, 0) : JS_NewObject(c));
    JS_SetPropertyStr(c, n, "stored", JS_NewString(c, s->host.stored ? s->host.stored : "{}"));
    JS_SetPropertyStr(c, n, "sound", sound(q));
    JS_SetPropertyStr(c, n, "aloud", JS_NewBool(c, s->host.aloud));
    JS_SetPropertyStr(c, n, "media", JS_NewBool(c, s->host.media));
    JS_SetStripInfo(q->rt, JS_STRIP_SOURCE); /* else each of our functions keeps its text, and that of those in it */
    text = nat_alloc(code.n + 1); /* JS_Eval wants a 0 after the last letter */
    if (text)
        memcpy(text, code.p, code.n);
    f = text ? JS_Eval(c, text, code.n, "scripts.js", JS_EVAL_TYPE_GLOBAL) : JS_ThrowOutOfMemory(c);
    nat_free(text);
    JS_SetStripInfo(q->rt, 0); /* the scene's keep it: some look at their own text, and never end when it isn't there */
    if (JS_IsException(f)) {
        failed(q);
        JS_FreeValue(c, n);
        return 0;
    }
    start = JS_UNDEFINED;
    i = run(q, f, 1, &n, &start);
    JS_FreeValue(c, f);
    if (!i)
        return 0;
    q->frame = JS_GetPropertyStr(c, start, "frame");
    q->settings = JS_GetPropertyStr(c, start, "settings");
    q->said = JS_GetPropertyStr(c, start, "said");
    q->song = JS_GetPropertyStr(c, start, "song");
    f = JS_GetPropertyStr(c, start, "start");
    n = JS_GetPropertyStr(c, start, "clock");
    JS_FreeValue(c, start);
    {
        JSValue v[7];
        v[0] = JS_NewFloat64(c, 0);
        v[1] = JS_NewFloat64(c, 0);
        v[2] = JS_NewFloat64(c, s->day);
        v[3] = JS_NewUint32(c, s->w);
        v[4] = JS_NewUint32(c, s->h);
        v[5] = JS_NewFloat64(c, s->pointer[0]);
        v[6] = JS_NewFloat64(c, s->pointer[1]);
        i = run(q, n, 7, v, NULL) && run(q, f, 0, NULL, NULL);
    }
    JS_FreeValue(c, n);
    JS_FreeValue(c, f);
    i = i && jobs(q);
    q->loading = 0;
    JS_RunGC(q->rt);
    return i;
}

void scripts_frame(Scene *s)
{
    Scripts *q = s->scripts;
    JSValue v[9];
    if (!q || !q->c || q->stopped)
        return;
    hurry(q, kFrameTime);
    v[0] = JS_NewFloat64(q->c, s->dt);
    v[1] = JS_NewFloat64(q->c, s->time);
    v[2] = JS_NewFloat64(q->c, s->time * 1000);
    v[3] = JS_NewFloat64(q->c, s->day);
    v[4] = JS_NewUint32(q->c, s->w);
    v[5] = JS_NewUint32(q->c, s->h);
    v[6] = JS_NewFloat64(q->c, s->pointer[0]);
    v[7] = JS_NewFloat64(q->c, s->pointer[1]);
    v[8] = JS_NewBool(q->c, s->button);
    run(q, q->frame, 9, v, NULL);
    jobs(q);
    if (q->stopped) {
        engine_close(q); /* what they held is let go of; the scene goes on without them */
    }
}

void scripts_set(Scene *s, const Js *now)
{
    Scripts *q = s->scripts;
    JSValue v;
    if (!q || !q->c || q->stopped)
        return;
    hurry(q, kFrameTime);
    v = to_js(q, now, 1, 0);
    if (!run(q, q->settings, 1, &v, NULL) && q->stopped)
        engine_close(q);
}

/* A change of the playing song. */
void scripts_song(Scene *s, Bytes json)
{
    Scripts *q = s->scripts;
    JSValue v;
    if (!q || !q->c || q->stopped)
        return;
    hurry(q, kFrameTime);
    v = JS_NewStringLen(q->c, (const char *)json.p, json.n);
    run(q, q->song, 1, &v, NULL);
    jobs(q);
    if (q->stopped)
        engine_close(q);
}

const char *scene_notes(Scene *s)
{
    Scripts *q = s->scripts;
    JSValue r = JS_UNDEFINED;
    if (!q)
        return "";
    if (q->c && !q->stopped)
        hurry(q, kFrameTime);
    if (q->c && !q->stopped && run(q, q->said, 0, NULL, &r)) {
        const char *t = JS_ToCString(q->c, r);
        note(q, t ? t : "");
        JS_FreeCString(q->c, t);
        JS_FreeValue(q->c, r);
    }
    return q->notes ? q->notes : "";
}

size_t scripts_memory(const Scene *s)
{
    JSMemoryUsage u;
    if (!s->scripts || !s->scripts->rt)
        return 0;
    JS_ComputeMemoryUsage(s->scripts->rt, &u);
    return (size_t)u.malloc_size;
}

void scripts_close(Scene *s)
{
    Scripts *q = s->scripts;
    if (!q)
        return;
    engine_close(q);
    nat_free(q->notes);
    nat_free(q);
    s->scripts = NULL;
}
