/* glbdec.c - the 3D model helper: see model.h. Runs sandboxed.
 *
 * Reads glTF 2.0's binary form (.glb), after the Khronos specification:
 * meshes, their nodes' places, skins (without an animation in the pose the file rests in),
 * materials and textures, and animations (find_animation says which). Not
 * read: cameras, lights, points and lines.
 *
 * Linux builds this file too; what it needs of the system is at its end, and in linux/modelread.c. */
#include "common.h"
#include "model.h"
#ifdef _WIN32
#include <wincodec.h>
#include <intrin.h>
#endif

#define MAX_DEPTH 64          /* of nested JSON, and of nodes inside nodes */
#define MAX_DRAWS 100000u     /* nodes visited: a file can point at the same one again and again */

typedef struct { float m[16]; } Mat; /* columns, as glTF has them */

/* ---- JSON --------------------------------------------------------------- */

enum { J_NONE, J_OBJECT, J_ARRAY, J_STRING, J_PLAIN };
typedef struct {
    UINT at, len;  /* the text (a string without its quotes) */
    UINT next;     /* the token after this one and everything in it */
    UINT count;    /* members (an object: keys) */
    BYTE type;
} Tok;

typedef struct { UINT *tok, count; } List; /* a top-level array, by number */

typedef struct {
    const BYTE *p;
    UINT count, stride, type, parts; /* type: glTF's componentType */
    BOOL normalized;
} View;

/* How a node is placed, when an animation may change it. */
typedef struct { float move[3], turn[4], size[3]; } Place;

enum { WAY_LINEAR, WAY_STEP, WAY_CUBIC };
#define WEIGHTS 10 /* Channel.first: not a place, but how much there is of each of `parts` shapes */
/* One thing an animation changes: a node's place, turn or size over time. */
typedef struct {
    UINT node, first, parts; /* first number in Place, how many */
    UINT way, key;           /* key: the last one before the moment looked at */
    UINT clip;               /* the animation it is from */
    UINT next;               /* another one for the same node, + 1; 0: none */
    View time, value;
} Channel;

/* What a shape adds to each corner. Often only the few corners that change are written down (at: which, to: what). */
typedef struct { View base, at, to; } Delta;

typedef struct { UINT node; LONG skin; UINT joint; } Bone; /* skin -1: the node itself */

static struct {
    ModelShare *sh;
    const BYTE *file;
    UINT64 size;
    const char *js;
    UINT js_len;
    const BYTE *bin;
    UINT64 bin_len;
    Tok *t;
    UINT nt, cap;
    LONG why;

    List buffers, views, accessors, nodes, meshes, skins, materials, textures, images, animations;
    Mat *local, *world; /* per node */
    LONG *parent;      /* per node; -1: none */
    UINT *order, reached; /* the scene's nodes, parents first */
    BYTE *visited;     /* on the way down to this node now */
    UINT visits;

    /* Filled twice: first counted, then (out set) written. */
    ModelPart *parts;
    ModelVertex *verts;
    ModelSkin *skin;
    UINT *index;
    UINT np, nv, ni;

    /* The animation. channels 0: nothing moves. */
    Channel *channel;
    UINT channels;
    struct Clip { float from, length; } *clip; /* per animation, seconds */
    float length;        /* the longest one's */
    UINT *taken;         /* per node: the first of its channels, + 1; 0: no animation places it */
    BYTE *moves;         /* per node: it, or one it hangs on, moves */
    LONG *node_bone, *skin_bone; /* per node, per skin (its first joint): 0, none yet */
    Bone *bone;
    UINT bones, frames;
    BOOL too_many;       /* bones */
    UINT *shaping;       /* per node: the channel that changes its mesh's shape, + 1; 0: none */
    struct Slot { UINT channel, target; } *slot; /* per shape that is ever used */
    UINT slots, deltas;
    ModelDelta *delta;
    struct { Delta *pos, *nor; float *much; UINT count; } form; /* the shapes of what is being written; much: for good */
    BOOL writing;

    struct Tex {
        LONG image, shade;   /* shade: the picture whose red goes into the shade of ORM */
        UINT role;
        BOOL alpha;          /* some material looks through it */
    } tex[MODEL_MAX_TEXTURES];
    ModelTexture desc[MODEL_MAX_TEXTURES];
    UINT ntex;
} g;

static BOOL no(LONG why)
{
    if (!g.why)
        g.why = why;
    return FALSE;
}

static UINT tok_new(BYTE type, UINT at)
{
    if (g.nt == g.cap) {
        UINT cap = g.cap ? g.cap * 2 : 4096;
        Tok *t = (Tok *)mem_alloc((SIZE_T)cap * sizeof(Tok));
        if (!t) {
            no(MODEL_WHY_MEMORY);
            return 0;
        }
        if (g.t)
            memcpy(t, g.t, (SIZE_T)g.nt * sizeof(Tok));
        mem_free(g.t);
        g.t = t;
        g.cap = cap;
    }
    g.t[g.nt].type = type;
    g.t[g.nt].at = at;
    return g.nt++;
}

static UINT blank(UINT i)
{
    while (i < g.js_len && (g.js[i] == ' ' || g.js[i] == '\t' || g.js[i] == '\r' || g.js[i] == '\n'))
        i++;
    return i;
}

/* Reads one value at *pos into tokens. Token 0 is a stand-in for "nothing". */
static BOOL js_value(UINT *pos, int depth)
{
    UINT i = blank(*pos), me;
    char c;
    if (i >= g.js_len || depth > MAX_DEPTH)
        return no(MODEL_WHY_DAMAGED);
    c = g.js[i];
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        me = tok_new(c == '{' ? J_OBJECT : J_ARRAY, i);
        if (!me)
            return FALSE;
        i = blank(i + 1);
        if (i < g.js_len && g.js[i] == close) {
            i++;
        } else {
            for (;;) {
                if (c == '{') {
                    i = blank(i);
                    if (i >= g.js_len || g.js[i] != '"' || !js_value(&i, depth + 1))
                        return no(MODEL_WHY_DAMAGED);
                    i = blank(i);
                    if (i >= g.js_len || g.js[i++] != ':')
                        return no(MODEL_WHY_DAMAGED);
                }
                if (!js_value(&i, depth + 1))
                    return FALSE;
                g.t[me].count++;
                i = blank(i);
                if (i >= g.js_len)
                    return no(MODEL_WHY_DAMAGED);
                if (g.js[i] == close) {
                    i++;
                    break;
                }
                if (g.js[i++] != ',')
                    return no(MODEL_WHY_DAMAGED);
            }
        }
    } else if (c == '"') {
        me = tok_new(J_STRING, ++i);
        if (!me)
            return FALSE;
        while (i < g.js_len && g.js[i] != '"')
            i += g.js[i] == '\\' ? 2 : 1;
        if (i >= g.js_len)
            return no(MODEL_WHY_DAMAGED);
        g.t[me].len = i - g.t[me].at;
        i++;
    } else {
        UINT from = i;
        while (i < g.js_len && g.js[i] != ',' && g.js[i] != '}' && g.js[i] != ']' && (BYTE)g.js[i] > ' ')
            i++;
        if (i == from)
            return no(MODEL_WHY_DAMAGED);
        me = tok_new(J_PLAIN, from);
        if (!me)
            return FALSE;
        g.t[me].len = i - from;
    }
    g.t[me].next = g.nt;
    *pos = i;
    return TRUE;
}

static BOOL is(UINT tok, const char *s)
{
    UINT n = 0;
    while (s[n])
        n++;
    return g.t[tok].len == n && !memcmp(g.js + g.t[tok].at, s, n);
}

static BOOL begins(UINT tok, const char *s)
{
    UINT n = 0;
    while (s[n])
        n++;
    return g.t[tok].len >= n && !memcmp(g.js + g.t[tok].at, s, n);
}

/* A member of an object; 0 if there is none (or obj isn't an object). */
static UINT get(UINT obj, const char *key)
{
    UINT i, k;
    if (g.t[obj].type != J_OBJECT)
        return 0;
    for (i = 0, k = obj + 1; i < g.t[obj].count; i++, k = g.t[k + 1].next)
        if (is(k, key))
            return k + 1;
    return 0;
}

static double num(UINT tok, double def)
{
    const char *s = g.js + g.t[tok].at, *e = s + g.t[tok].len;
    double v = 0, scale = 1;
    BOOL neg = FALSE, eneg = FALSE;
    int ex = 0;
    if (g.t[tok].type != J_PLAIN || !((*s >= '0' && *s <= '9') || *s == '-'))
        return def;
    if (*s == '-') {
        neg = TRUE;
        s++;
    }
    for (; s < e && *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (*s - '0');
    if (s < e && *s == '.')
        for (s++; s < e && *s >= '0' && *s <= '9'; s++) {
            scale *= 0.1;
            v += (*s - '0') * scale;
        }
    if (s < e && (*s == 'e' || *s == 'E')) {
        s++;
        if (s < e && (*s == '-' || *s == '+'))
            eneg = *s++ == '-';
        for (; s < e && *s >= '0' && *s <= '9' && ex < 400; s++)
            ex = ex * 10 + (*s - '0');
        for (; ex > 0; ex--)
            v = eneg ? v * 0.1 : v * 10;
    }
    return neg ? -v : v;
}

static float fnum(UINT obj, const char *key, float def) { return (float)num(get(obj, key), def); }

/* A whole number 0..2^53, or def. */
static UINT64 unum(UINT obj, const char *key, UINT64 def)
{
    double v = num(get(obj, key), -1);
    return v >= 0 && v < 9.0e15 ? (UINT64)v : def;
}

/* The number of something in a list, or -1. */
static LONG ref(UINT obj, const char *key, const List *in)
{
    UINT64 v = unum(obj, key, ~(UINT64)0);
    return v < in->count ? (LONG)v : -1;
}

static UINT numbers(UINT arr, float *out, UINT n)
{
    UINT i, k;
    if (g.t[arr].type != J_ARRAY || g.t[arr].count < n)
        return 0;
    for (i = 0, k = arr + 1; i < n; i++, k = g.t[k].next)
        out[i] = (float)num(k, 0);
    return n;
}

static BOOL list(List *l, const char *key)
{
    UINT arr = get(1, key), i, k;
    if (g.t[arr].type != J_ARRAY || !g.t[arr].count)
        return TRUE;
    l->tok = (UINT *)mem_alloc((SIZE_T)g.t[arr].count * sizeof(UINT));
    if (!l->tok)
        return no(MODEL_WHY_MEMORY);
    l->count = g.t[arr].count;
    for (i = 0, k = arr + 1; i < l->count; i++, k = g.t[k].next)
        l->tok[i] = k;
    return TRUE;
}

/* ---- numbers in the file ------------------------------------------------- */

/* A bufferView's bytes; FALSE if they aren't in the file. */
static BOOL view_bytes(LONG view, const BYTE **p, UINT64 *len, UINT *stride)
{
    UINT v;
    UINT64 at, n;
    if (view < 0)
        return FALSE;
    v = g.views.tok[view];
    at = unum(v, "byteOffset", 0);
    n = unum(v, "byteLength", 0);
    if (unum(v, "buffer", 0) != 0 || get(g.buffers.tok[0], "uri"))
        return no(MODEL_WHY_OUTSIDE);
    if (at > g.bin_len || n > g.bin_len - at)
        return no(MODEL_WHY_DAMAGED);
    *p = g.bin + at;
    *len = n;
    if (stride)
        *stride = (UINT)min(unum(v, "byteStride", 0), 65536);
    return TRUE;
}

static UINT type_size(UINT t)
{
    return t == 5120 || t == 5121 ? 1 : t == 5122 || t == 5123 ? 2 : t == 5125 || t == 5126 ? 4 : 0;
}

/* Whether count of what o describes are inside len bytes, from `at` on. */
static BOOL lies(View *o, UINT64 at, UINT64 len, UINT64 count)
{
    UINT size = type_size(o->type) * o->parts;
    if (!size || !count || count > 0x7FFFFFFF)
        return no(MODEL_WHY_DAMAGED);
    if (!o->stride)
        o->stride = size;
    if (at > len || size > len - at || (count - 1) * o->stride > len - at - size)
        return no(MODEL_WHY_DAMAGED);
    o->p += at;
    o->count = (UINT)count;
    return TRUE;
}

/* An accessor with at least `parts` numbers each. FALSE without a reason when
   there is none; every element is inside the file when TRUE. */
static BOOL view_of(LONG accessor, UINT parts, View *o)
{
    static const struct { const char *name; UINT n; } kTypes[] = {
        {"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
    UINT a, i, ty;
    UINT64 len;
    memset(o, 0, sizeof *o);
    if (accessor < 0 || !g.buffers.count)
        return FALSE;
    a = g.accessors.tok[accessor];
    if (get(a, "sparse") || !view_bytes(ref(a, "bufferView", &g.views), &o->p, &len, &o->stride))
        return FALSE;
    ty = get(a, "type");
    for (i = 0; i < sizeof kTypes / sizeof kTypes[0]; i++)
        if (is(ty, kTypes[i].name))
            o->parts = kTypes[i].n;
    o->type = (UINT)unum(a, "componentType", 0);
    o->normalized = is(get(a, "normalized"), "true");
    if (o->parts < parts)
        return no(MODEL_WHY_DAMAGED);
    return lies(o, unum(a, "byteOffset", 0), len, unum(a, "count", 0));
}

/* A shape's accessor, also one that names only what differs. What is broken in it adds nothing. */
static void delta_of(LONG accessor, Delta *d)
{
    UINT a = accessor < 0 ? 0 : g.accessors.tok[accessor], sparse = get(a, "sparse"), at = get(sparse, "indices"), to = get(sparse, "values");
    UINT64 len, count = unum(sparse, "count", 0);
    LONG why = g.why;
    memset(d, 0, sizeof *d);
    if (!sparse) {
        if (!view_of(accessor, 3, &d->base))
            memset(&d->base, 0, sizeof d->base);
    } else if (is(get(a, "type"), "VEC3")) {
        BOOL norm = is(get(a, "normalized"), "true");
        UINT type = (UINT)unum(a, "componentType", 0);
        d->base.type = d->to.type = type;
        d->base.normalized = d->to.normalized = norm;
        d->base.parts = d->to.parts = 3;
        d->at.type = (UINT)unum(at, "componentType", 0);
        d->at.parts = 1;
        if (!view_bytes(ref(a, "bufferView", &g.views), &d->base.p, &len, &d->base.stride) ||
            !lies(&d->base, unum(a, "byteOffset", 0), len, unum(a, "count", 0)))
            memset(&d->base, 0, sizeof d->base);
        if ((d->at.type != 5121 && d->at.type != 5123 && d->at.type != 5125) ||
            !view_bytes(ref(at, "bufferView", &g.views), &d->at.p, &len, &d->at.stride) ||
            !lies(&d->at, unum(at, "byteOffset", 0), len, count) ||
            !view_bytes(ref(to, "bufferView", &g.views), &d->to.p, &len, &d->to.stride) ||
            !lies(&d->to, unum(to, "byteOffset", 0), len, count))
            d->at.count = 0;
    }
    g.why = why;
}

static float component(const View *v, UINT i, UINT c)
{
    const BYTE *p = v->p + (SIZE_T)i * v->stride + (SIZE_T)c * type_size(v->type);
    union { float f; UINT u; } x;
    unsigned short s;
    float f;
    if (i >= v->count || c >= v->parts)
        return 0;
    switch (v->type) {
    case 5120: f = (float)(signed char)*p; return v->normalized ? max(f / 127.0f, -1.0f) : f;
    case 5121: f = (float)*p; return v->normalized ? f / 255.0f : f;
    case 5122: memcpy(&s, p, 2); f = (float)(short)s; return v->normalized ? max(f / 32767.0f, -1.0f) : f;
    case 5123: memcpy(&s, p, 2); f = (float)s; return v->normalized ? f / 65535.0f : f;
    case 5125: memcpy(&x.u, p, 4); return (float)x.u;
    }
    memcpy(&x.u, p, 4);
    return (x.u & 0x7F800000) == 0x7F800000 ? 0 : x.f; /* no infinities, no NaN */
}

static UINT whole(const View *v, UINT i, UINT c)
{
    const BYTE *p = v->p + (SIZE_T)i * v->stride + (SIZE_T)c * type_size(v->type);
    unsigned short s;
    UINT u;
    if (i >= v->count || c >= v->parts)
        return 0;
    if (type_size(v->type) == 1)
        return *p;
    if (type_size(v->type) == 2) {
        memcpy(&s, p, 2);
        return s;
    }
    memcpy(&u, p, 4);
    return u;
}

static void delta_at(const Delta *d, UINT i, float o[3])
{
    const View *v = &d->base;
    UINT k, lo = 0, hi = d->at.count;
    while (lo < hi) { /* they are in order */
        UINT mid = (lo + hi) / 2;
        if (whole(&d->at, mid, 0) < i)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo < d->at.count && whole(&d->at, lo, 0) == i) {
        v = &d->to;
        i = lo;
    }
    for (k = 0; k < 3; k++)
        o[k] = v->p ? component(v, i, k) : 0;
}

/* ---- places --------------------------------------------------------------- */

static const Mat kSame = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};

static Mat times(const Mat *a, const Mat *b)
{
    Mat r;
    int c, i;
    for (c = 0; c < 4; c++)
        for (i = 0; i < 4; i++)
            r.m[c * 4 + i] = a->m[i] * b->m[c * 4] + a->m[4 + i] * b->m[c * 4 + 1] + a->m[8 + i] * b->m[c * 4 + 2] +
                             a->m[12 + i] * b->m[c * 4 + 3];
    return r;
}

#ifdef _WIN32
static float root(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x > 0 ? x : 0))); }
#else
static float root(float x) { return sqrtf(x > 0 ? x : 0); }
#endif

static void unit(float v[3])
{
    float l = root(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-20f) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    } else {
        v[0] = v[2] = 0;
        v[1] = 1;
    }
}

static void cross(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

static Mat place_matrix(const Place *p)
{
    Mat m = kSame;
    const float *s = p->size;
    float x = p->turn[0], y = p->turn[1], z = p->turn[2], w = p->turn[3];
    m.m[0] = (1 - 2 * (y * y + z * z)) * s[0];
    m.m[1] = 2 * (x * y + z * w) * s[0];
    m.m[2] = 2 * (x * z - y * w) * s[0];
    m.m[4] = 2 * (x * y - z * w) * s[1];
    m.m[5] = (1 - 2 * (x * x + z * z)) * s[1];
    m.m[6] = 2 * (y * z + x * w) * s[1];
    m.m[8] = 2 * (x * z + y * w) * s[2];
    m.m[9] = 2 * (y * z - x * w) * s[2];
    m.m[10] = (1 - 2 * (x * x + y * y)) * s[2];
    m.m[12] = p->move[0];
    m.m[13] = p->move[1];
    m.m[14] = p->move[2];
    return m;
}

static Place node_parts(UINT node)
{
    Place p = {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};
    numbers(get(node, "translation"), p.move, 3);
    numbers(get(node, "rotation"), p.turn, 4);
    numbers(get(node, "scale"), p.size, 3);
    return p;
}

static Mat node_place(UINT node)
{
    Mat m = kSame;
    Place p;
    if (numbers(get(node, "matrix"), m.m, 16))
        return m;
    p = node_parts(node);
    return place_matrix(&p);
}

/* ---- animations ------------------------------------------------------------ */

static void unit4(float q[4])
{
    float l = root(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    UINT k;
    for (k = 0; k < 4; k++)
        q[k] = l > 1e-20f ? q[k] / l : k == 3 ? 1.0f : 0.0f;
}

/* From a to b along the shorter arc, evenly (glTF's "slerp"). The point halfway
   along an arc is just a + b made length 1, so the arc is halved until what is
   left is as good as straight: no sines needed. */
static void turn_between(const float a[4], const float b[4], float t, float o[4])
{
    float lo[4], hi[4], mid[4], d = 0;
    UINT i, k;
    memcpy(lo, a, sizeof lo);
    memcpy(hi, b, sizeof hi);
    unit4(lo);
    unit4(hi);
    for (k = 0; k < 4; k++)
        d += lo[k] * hi[k];
    if (d < 0)
        for (k = 0; k < 4; k++)
            hi[k] = -hi[k];
    for (i = 0; i < 6; i++) {
        for (k = 0; k < 4; k++)
            mid[k] = lo[k] + hi[k];
        unit4(mid);
        t *= 2;
        if (t < 1) {
            memcpy(hi, mid, sizeof hi);
        } else {
            t -= 1;
            memcpy(lo, mid, sizeof lo);
        }
    }
    for (k = 0; k < 4; k++)
        o[k] = lo[k] + (hi[k] - lo[k]) * t;
    unit4(o);
}

/* The two keys around a moment, how far it is between them (0..1), and how many seconds they are apart. */
static float key_at(Channel *c, float when, UINT *from, UINT *to, float *apart)
{
    float t0, t1;
    const struct Clip *clip = &g.clip[c->clip];
    if (when > clip->length) /* a shorter one starts over while the longest plays */
        when -= clip->length * (float)(UINT)(when / clip->length);
    when += clip->from;
    if (when < component(&c->time, c->key, 0))
        c->key = 0;
    while (c->key + 1 < c->time.count && component(&c->time, c->key + 1, 0) <= when)
        c->key++;
    *from = c->key;
    *to = min(c->key + 1, c->time.count - 1);
    t0 = component(&c->time, *from, 0);
    t1 = component(&c->time, *to, 0);
    *apart = t1 - t0;
    return when > t0 && t1 > t0 ? (when - t0) / (t1 - t0) : 0;
}

/* Between a and b as a cubic goes, with their slopes. */
static float curve(float a, float out, float b, float in, float t, float d)
{
    float t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * a + (t3 - 2 * t2 + t) * d * out + (3 * t2 - 2 * t3) * b + (t3 - t2) * d * in;
}

/* What the channel says at a moment, into the node's place. */
static void channel_at(Channel *c, float when, Place *p)
{
    float *o = (float *)p + c->first, a[4], b[4], d, t;
    UINT k, i, next, per = c->way == WAY_CUBIC ? 3 : 1, at = c->way == WAY_CUBIC ? 1 : 0;
    t = key_at(c, when, &i, &next, &d);
    for (k = 0; k < c->parts; k++) {
        a[k] = component(&c->value, i * per + at, k);
        b[k] = component(&c->value, next * per + at, k);
    }
    if (c->way == WAY_STEP || t <= 0) {
        memcpy(o, a, c->parts * sizeof(float));
    } else if (c->way == WAY_CUBIC) {
        for (k = 0; k < c->parts; k++)
            o[k] = curve(a[k], component(&c->value, i * 3 + 2, k), b[k], component(&c->value, next * 3, k), t, d);
    } else if (c->parts == 4) {
        turn_between(a, b, t, o);
    } else {
        for (k = 0; k < c->parts; k++)
            o[k] = a[k] + (b[k] - a[k]) * t;
    }
    if (c->parts == 4)
        unit4(o);
}

/* How much there is of shape k at a moment. Its numbers lie one after the other, all shapes of a key together. */
static float weight_at(Channel *c, UINT k, float when)
{
    UINT i, next, per = c->way == WAY_CUBIC ? 3 : 1, at = c->way == WAY_CUBIC ? 1 : 0;
    float d, t = key_at(c, when, &i, &next, &d), a, b;
    a = component(&c->value, (i * per + at) * c->parts + k, 0);
    b = component(&c->value, (next * per + at) * c->parts + k, 0);
    if (c->way == WAY_STEP || t <= 0)
        return a;
    if (c->way == WAY_CUBIC)
        return curve(a, component(&c->value, (i * 3 + 2) * c->parts + k, 0), b, component(&c->value, next * 3 * c->parts + k, 0), t, d);
    return a + (b - a) * t;
}

/* Many files write down every joint though few move. */
static BOOL channel_moves(const Channel *c)
{
    UINT i, k;
    if (c->first == WEIGHTS) {
        for (i = 0; i < c->value.count; i++)
            if (component(&c->value, i, 0) != component(&c->value, i % c->parts, 0))
                return TRUE;
        return FALSE;
    }
    for (i = 0; i < c->value.count; i++)
        for (k = 0; k < c->parts; k++) {
            float v = component(&c->value, i, k), first = 0, d;
            if (c->way != WAY_CUBIC || i % 3 == 1)
                first = component(&c->value, c->way == WAY_CUBIC ? 1 : 0, k);
            d = v - first; /* a cubic's slopes: against 0 */
            if (d > 1e-5f || d < -1e-5f)
                return TRUE;
        }
    return FALSE;
}

/* Every animated node at a moment, seconds from the start. */
static void pose_at(float when)
{
    UINT i, k;
    for (i = 0; i < g.channels; i++) {
        UINT node = g.channel[i].node;
        if (g.taken[node] == i + 1) {
            Place p = node_parts(g.nodes.tok[node]);
            for (k = i + 1; k; k = g.channel[k - 1].next)
                channel_at(&g.channel[k - 1], when, &p);
            g.local[node] = place_matrix(&p);
        }
    }
}

static const struct { const char *path; UINT first, parts; } kPath[] = {
    {"translation", 0, 3}, {"rotation", 3, 4}, {"scale", 7, 3}};

/* How many shapes a node's mesh has, besides its own. */
static UINT shapes_of(UINT node)
{
    LONG mesh = ref(g.nodes.tok[node], "mesh", &g.meshes);
    UINT prims = mesh < 0 ? 0 : get(g.meshes.tok[mesh], "primitives"), t;
    if (g.t[prims].type != J_ARRAY || !g.t[prims].count)
        return 0;
    t = get(prims + 1, "targets");
    return g.t[t].type == J_ARRAY && g.t[t].count <= MODEL_MAX_SHAPES ? g.t[t].count : 0;
}

/* What a channel changes: a number in kPath and the node; 3: its shape; 4: nothing livewall moves. */
static UINT target_of(UINT channel, LONG *node)
{
    UINT target = get(channel, "target"), path = get(target, "path"), j;
    *node = ref(target, "node", &g.nodes);
    for (j = 0; j < 3 && !is(path, kPath[j].path); j++)
        ;
    return *node < 0 || (j == 3 && (!is(path, "weights") || !shapes_of((UINT)*node))) ? 4 : j;
}

/* Adds one animation's channels to what plays. What is broken in it is left
   out; the model shows all the same. */
static void read_animation(UINT number)
{
    UINT anim = g.animations.tok[number], chans = get(anim, "channels"), samplers = get(anim, "samplers"), i, k, j;
    UINT before = g.channels;
    float from = 1e30f, to = -1e30f;
    BOOL moves = FALSE;
    LONG node;
    UINT *sampler;
    if (g.t[chans].type != J_ARRAY || g.t[samplers].type != J_ARRAY || !g.t[samplers].count)
        return;
    for (i = 0, k = chans + 1; i < g.t[chans].count; i++, k = g.t[k].next)
        if ((j = target_of(k, &node)) < 4 && (j < 3 ? g.taken : g.shaping)[node])
            return; /* another way for the same thing to move */
    sampler = (UINT *)mem_alloc((SIZE_T)g.t[samplers].count * sizeof(UINT));
    if (!sampler)
        return;
    for (i = 0, k = samplers + 1; i < g.t[samplers].count; i++, k = g.t[k].next)
        sampler[i] = k;
    for (i = 0, k = chans + 1; i < g.t[chans].count; i++, k = g.t[k].next) {
        UINT s, way;
        UINT64 which = unum(k, "sampler", ~(UINT64)0);
        Channel c;
        j = target_of(k, &node);
        if (j == 4 || which >= g.t[samplers].count)
            continue;
        memset(&c, 0, sizeof c);
        s = sampler[which];
        way = get(s, "interpolation");
        c.node = (UINT)node;
        c.first = j == 3 ? WEIGHTS : kPath[j].first;
        c.parts = j == 3 ? shapes_of(c.node) : kPath[j].parts;
        c.clip = number;
        c.way = is(way, "STEP") ? WAY_STEP : is(way, "CUBICSPLINE") ? WAY_CUBIC : WAY_LINEAR;
        if (!view_of(ref(s, "input", &g.accessors), 1, &c.time) ||
            !view_of(ref(s, "output", &g.accessors), j == 3 ? 1 : c.parts, &c.value) ||
            c.value.count / (j == 3 ? c.parts : 1) / (c.way == WAY_CUBIC ? 3 : 1) < c.time.count) {
            g.why = 0;
            continue;
        }
        from = min(from, component(&c.time, 0, 0));
        to = max(to, component(&c.time, c.time.count - 1, 0));
        moves = moves || channel_moves(&c);
        g.channel[g.channels++] = c;
    }
    mem_free(sampler);
    if (!(moves && to - from > 0.01f && to - from < 36000.0f)) {
        g.channels = before;
        return;
    }
    g.clip[number].from = from;
    g.clip[number].length = to - from;
    g.length = max(g.length, to - from);
    for (i = before; i < g.channels; i++) {
        Channel *c = &g.channel[i];
        if (c->first == WEIGHTS) {
            g.shaping[c->node] = i + 1;
            continue;
        }
        c->next = g.taken[c->node];
        g.taken[c->node] = i + 1;
        if (channel_moves(c))
            g.moves[c->node] = 1;
    }
}

static void no_animation(void)
{
    g.channels = g.frames = 0;
    g.length = 0;
    memset(g.moves, 0, g.nodes.count);
    memset(g.shaping, 0, (SIZE_T)g.nodes.count * sizeof(UINT));
}

/* The first animation plays, and with it every later one that moves only what
   no other does: some programs save one for each object. Others move the same
   thing another way (a walk and a run), and stay out. */
static void find_animation(void)
{
    UINT i;
    UINT64 all = 0;
    for (i = 0; i < g.animations.count; i++)
        all += g.t[get(g.animations.tok[i], "channels")].count;
    if (!all)
        return;
    g.channel = (Channel *)mem_alloc((SIZE_T)all * sizeof(Channel));
    g.clip = (struct Clip *)mem_alloc((SIZE_T)g.animations.count * sizeof(struct Clip));
    g.taken = (UINT *)mem_alloc((SIZE_T)g.nodes.count * sizeof(UINT));
    g.slot = (struct Slot *)mem_alloc(MODEL_MAX_SHAPES * sizeof(struct Slot));
    for (i = 0; g.channel && g.clip && g.taken && g.slot && i < g.animations.count; i++)
        read_animation(i);
}

/* The number of the bone for a node, or for a skin's first joint; 0: too many. */
static UINT bones_for(LONG node, LONG skin, UINT count)
{
    LONG *known = skin >= 0 ? &g.skin_bone[skin] : &g.node_bone[node];
    UINT i, k, joints = skin >= 0 ? get(g.skins.tok[skin], "joints") : 0;
    if (*known)
        return (UINT)*known;
    if (!g.bones)
        g.bones = 1; /* number 0: stands still */
    if (count > MODEL_MAX_BONES - g.bones)
        return 0;
    *known = (LONG)g.bones;
    for (i = 0, k = joints + 1; i < count; i++) {
        Bone *b = &g.bone[g.bones++];
        double n = skin >= 0 ? num(k, -1) : node;
        b->node = n >= 0 && n < g.nodes.count ? (UINT)n : ~0u;
        b->skin = skin;
        b->joint = i;
        if (skin >= 0)
            k = g.t[k].next;
    }
    return (UINT)*known;
}

/* The shapes of a node's mesh that are ever used get their numbers. Returns how many. */
static UINT shapes_for(UINT node)
{
    UINT number = g.shaping[node], first = g.slots, i, k;
    const Channel *c = &g.channel[number - 1];
    for (k = 0; k < c->parts; k++) {
        for (i = k; i < c->value.count && component(&c->value, i, 0) == 0; i += c->parts)
            ;
        if (i >= c->value.count)
            continue;
        if (g.slots == MODEL_MAX_SHAPES) {
            g.slots = first;
            return 0;
        }
        g.slot[g.slots].channel = number - 1;
        g.slot[g.slots++].target = k;
    }
    if (g.slots > first && !g.bones)
        g.bones = 1; /* it moves, if only its corners do */
    return g.slots - first;
}

/* How many frames are kept; 0: more than fits, even with few a second. */
static UINT plan_frames(void)
{
    UINT most = MODEL_MOVES_BUDGET / (g.bones * (UINT)sizeof(ModelBone) + g.slots * (UINT)sizeof(float)), n = (UINT)(g.length * MODEL_MOVES_FPS) + 2;
    n = min(n, most);
    if (n < 2 || (float)n < g.length * MODEL_MOVES_MIN_FPS || (UINT64)n * (g.reached + g.channels + g.slots) > 100000000)
        return 0;
    return n;
}

/* Plays the animation through and writes where each bone is, and how much of each shape there is. */
static BOOL write_moves(ModelBone *o, float *much)
{
    Mat *bind = (Mat *)mem_alloc((SIZE_T)g.bones * sizeof(Mat));
    UINT f, i, r, c;
    if (!bind)
        return no(MODEL_WHY_MEMORY);
    for (i = 1; i < g.bones; i++) {
        View inv;
        bind[i] = kSame;
        if (g.bone[i].skin >= 0 &&
            view_of(ref(g.skins.tok[g.bone[i].skin], "inverseBindMatrices", &g.accessors), 16, &inv))
            for (c = 0; c < 16; c++)
                bind[i].m[c] = component(&inv, g.bone[i].joint, c);
    }
    for (f = 0; f < g.frames && !g.sh->quit; f++) {
        float when = g.length * (float)f / (float)(g.frames - 1);
        pose_at(when);
        for (i = 0; i < g.slots; i++)
            *much++ = max(-1000.0f, min(1000.0f, weight_at(&g.channel[g.slot[i].channel], g.slot[i].target, when)));
        for (i = 0; i < g.reached; i++) {
            UINT n = g.order[i];
            g.world[n] = g.parent[n] < 0 ? g.local[n] : times(&g.world[g.parent[n]], &g.local[n]);
        }
        for (i = 0; i < g.bones; i++, o++) {
            Mat m = kSame;
            if (i && g.bone[i].node != ~0u)
                m = times(&g.world[g.bone[i].node], &bind[i]);
            for (r = 0; r < 3; r++)
                for (c = 0; c < 4; c++) {
                    float x = m.m[c * 4 + r];
                    o->m[r * 4 + c] = x > -1e30f && x < 1e30f ? x : 0;
                }
        }
    }
    mem_free(bind);
    return TRUE;
}

/* ---- materials ------------------------------------------------------------ */

#define GLASS_SPREAD 0.6f /* a file that doesn't say: between window glass and crystal */

/* The picture a texture shows: its number, or -1. */
static LONG image_of(UINT info)
{
    LONG t = ref(info, "index", &g.textures), i;
    if (t < 0)
        return -1;
    i = ref(g.textures.tok[t], "source", &g.images);
    if (i < 0) /* only in a newer format, which Windows may know too */
        i = ref(get(get(g.textures.tok[t], "extensions"), "EXT_texture_webp"), "source", &g.images);
    return i;
}

static LONG texture(LONG image, LONG shade, UINT role)
{
    UINT i;
    if (image < 0 && shade < 0)
        return -1;
    for (i = 0; i < g.ntex; i++)
        if (g.tex[i].image == image && g.tex[i].shade == shade && g.tex[i].role == role)
            return (LONG)i;
    if (g.ntex == MODEL_MAX_TEXTURES)
        return -1;
    g.tex[i].image = image;
    g.tex[i].shade = shade;
    g.tex[i].role = role;
    g.ntex++;
    return (LONG)i;
}

/* Fills in p; returns the base texture's place info (for uv). */
static UINT material(LONG n, ModelPart *p)
{
    UINT m = n < 0 ? 0 : g.materials.tok[n], pbr, ext, base, i, spec, glass;
    float strength;
    for (i = 0; i < 4; i++)
        p->color[i] = 1;
    p->rough = p->metal = p->bump = 1;
    p->cutoff = 0.5f;
    for (i = 0; i < MODEL_SLOTS; i++)
        p->tex[i] = -1;
    if (n < 0) {
        p->metal = 0;
        p->rough = 0.6f;
        return 0;
    }
    ext = get(m, "extensions");
    pbr = get(m, "pbrMetallicRoughness");
    base = get(pbr, "baseColorTexture");
    numbers(get(pbr, "baseColorFactor"), p->color, 4);
    p->rough = fnum(pbr, "roughnessFactor", 1);
    p->metal = fnum(pbr, "metallicFactor", 1);
    spec = get(ext, "KHR_materials_pbrSpecularGlossiness"); /* the older way to describe a material */
    if (spec) {
        base = get(spec, "diffuseTexture");
        numbers(get(spec, "diffuseFactor"), p->color, 4);
        p->metal = 0;
        p->rough = 1 - fnum(spec, "glossinessFactor", 1);
        if (get(spec, "specularGlossinessTexture"))
            p->rough = max(p->rough, 0.5f);
    } else {
        UINT occ = get(m, "occlusionTexture");
        p->tex[MODEL_ORM] = texture(image_of(get(pbr, "metallicRoughnessTexture")),
                                    unum(occ, "texCoord", 0) ? -1 : image_of(occ), MODEL_ORM);
    }
    p->tex[MODEL_BASE] = texture(image_of(base), -1, MODEL_BASE);
    p->tex[MODEL_NORMAL] = texture(image_of(get(m, "normalTexture")), -1, MODEL_NORMAL);
    p->bump = fnum(get(m, "normalTexture"), "scale", 1);
    p->tex[MODEL_GLOW] = texture(image_of(get(m, "emissiveTexture")), -1, MODEL_GLOW);
    strength = fnum(get(ext, "KHR_materials_emissive_strength"), "emissiveStrength", 1);
    if (numbers(get(m, "emissiveFactor"), p->glow, 3))
        for (i = 0; i < 3; i++)
            p->glow[i] *= strength;
    if (is(get(m, "alphaMode"), "BLEND"))
        p->flags |= MODEL_BLEND;
    if (is(get(m, "alphaMode"), "MASK")) {
        p->flags |= MODEL_CUTOUT;
        p->cutoff = fnum(m, "alphaCutoff", 0.5f);
    }
    p->bend = fnum(get(ext, "KHR_materials_ior"), "ior", 1.5f);
    p->bend = p->bend >= 1 && p->bend <= 3 ? p->bend : 1.5f;
    p->spread = fnum(get(ext, "KHR_materials_dispersion"), "dispersion", GLASS_SPREAD);
    p->spread = p->spread >= 0 && p->spread <= 10 ? p->spread : GLASS_SPREAD;
    for (i = 0; i < 3; i++)
        p->stain[i] = 1;
    glass = get(ext, "KHR_materials_transmission");
    p->clear = min(fnum(glass, "transmissionFactor", 0), 1);
    if (p->clear > 0.05f && !(p->flags & MODEL_CUTOUT)) { /* glass: light goes through it */
        UINT volume = get(ext, "KHR_materials_volume");
        p->flags = (p->flags & ~(UINT)MODEL_BLEND) | MODEL_GLASS;
        p->tex[MODEL_CLEAR] = texture(image_of(get(glass, "transmissionTexture")), -1, MODEL_CLEAR);
        numbers(get(volume, "attenuationColor"), p->stain, 3);
        p->reach = fnum(volume, "attenuationDistance", 0);
        p->thick = fnum(volume, "thicknessFactor", 0);
    }
    if (is(get(m, "doubleSided"), "true"))
        p->flags |= MODEL_TWO_SIDED;
    if (p->tex[MODEL_BASE] >= 0 && (p->flags & (MODEL_BLEND | MODEL_CUTOUT)))
        g.tex[p->tex[MODEL_BASE]].alpha = TRUE;
    if (get(ext, "KHR_materials_unlit"))
        p->flags |= MODEL_UNLIT;
    return base;
}

/* ---- meshes ---------------------------------------------------------------- */

typedef struct {
    Mat *bones;
    UINT count;
} Pose;

static short snorm(float x) { return (short)(x < -1 ? -32767 : x > 1 ? 32767 : x * 32767); }
static BYTE byte1(float x) { return (BYTE)(x < 0 ? 0 : x > 1 ? 255 : x * 255 + 0.5f); }

/* Three corners of triangle k, for triangles, strips and fans. */
static void corners(UINT mode, UINT k, UINT o[3])
{
    if (mode == 4) {
        o[0] = k * 3, o[1] = k * 3 + 1, o[2] = k * 3 + 2;
    } else if (mode == 5) {
        o[0] = k, o[1] = k + 1 + (k & 1), o[2] = k + 2 - (k & 1);
    } else {
        o[0] = 0, o[1] = k + 1, o[2] = k + 2;
    }
}

/* -2..2 in 10 bits; 0 stays exactly 0. */
static UINT bits10(float x) { return (UINT)(511 + (int)((x < -2 ? -2 : x > 2 ? 2 : x) * 255.5f + (x < 0 ? -0.5f : 0.5f))); }

/* d: where its shapes go, if they change (g.form). */
static void write_vertex(ModelVertex *o, ModelDelta *d, UINT i, const Mat *place, const Pose *pose, const View *pos, const View *nor,
                         const View *uv, const View *col, const View *bones, const View *weights, const float uvm[6])
{
    Mat m = *place;
    float p[3], n[3], a[3], b[3], c[3], u, v, total = 0;
    UINT k, e;
    if (pose->count && bones->p && weights->p) { /* where the skeleton puts it */
        Mat sum;
        memset(&sum, 0, sizeof sum);
        for (k = 0; k < 4; k++) {
            float w = component(weights, i, k);
            UINT bone = whole(bones, i, k);
            if (w <= 0 || bone >= pose->count)
                continue;
            total += w;
            for (e = 0; e < 16; e++)
                sum.m[e] += w * pose->bones[bone].m[e];
        }
        if (total > 1e-6f) {
            for (e = 0; e < 16; e++)
                sum.m[e] /= total;
            m = sum;
        }
    }
    for (k = 0; k < 3; k++) {
        p[k] = component(pos, i, k);
        n[k] = nor->p ? component(nor, i, k) : 0;
    }
    for (e = 0; e < g.form.count && g.form.much; e++) { /* a shape it always has */
        delta_at(&g.form.pos[e], i, a);
        delta_at(&g.form.nor[e], i, b);
        for (k = 0; k < 3; k++) {
            p[k] += a[k] * g.form.much[e];
            n[k] += nor->p ? b[k] * g.form.much[e] : 0;
        }
    }
    for (k = 0; k < 3; k++)
        o->pos[k] = m.m[k] * p[0] + m.m[4 + k] * p[1] + m.m[8 + k] * p[2] + m.m[12 + k];
    /* A normal turns with the cofactors, right for stretched places too. */
    cross(m.m + 4, m.m + 8, a);
    cross(m.m + 8, m.m, b);
    cross(m.m, m.m + 4, c);
    {
        float r[3], size;
        float side = m.m[0] * a[0] + m.m[1] * a[1] + m.m[2] * a[2] < 0 ? -1.0f : 1.0f; /* mirrored */
        for (k = 0; k < 3; k++)
            r[k] = (a[k] * n[0] + b[k] * n[1] + c[k] * n[2]) * side;
        size = root(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        unit(r);
        for (k = 0; k < 3; k++)
            o->normal[k] = snorm(r[k]);
        for (e = 0; d && e < g.form.count; e++, d++) { /* turned as the corner is */
            float s[3], t[3] = {0, 0, 0};
            delta_at(&g.form.pos[e], i, s);
            for (k = 0; k < 3; k++) {
                float x = m.m[k] * s[0] + m.m[4 + k] * s[1] + m.m[8 + k] * s[2];
                d->pos[k] = x > -1e15f && x < 1e15f ? x : 0;
            }
            if (nor->p && size > 1e-20f)
                delta_at(&g.form.nor[e], i, t);
            for (k = 0; k < 3; k++)
                r[k] = size > 1e-20f ? (a[k] * t[0] + b[k] * t[1] + c[k] * t[2]) * side / size : 0;
            d->normal = bits10(r[0]) | bits10(r[1]) << 10 | bits10(r[2]) << 20;
        }
    }
    u = component(uv, i, 0);
    v = component(uv, i, 1);
    o->uv[0] = uvm[0] * u + uvm[1] * v + uvm[2];
    o->uv[1] = uvm[3] * u + uvm[4] * v + uvm[5];
    for (k = 0; k < 4; k++)
        o->color[k] = col->p && k < col->parts ? byte1(component(col, i, k)) : 255;
}

/* What vertex i of a skeleton's skin hangs on; FALSE: on nothing. */
static BOOL skin_of(ModelSkin *o, UINT i, const View *bones, const View *weights, UINT first, UINT count)
{
    float w[4], total = 0;
    UINT k, best = 0, left = 255;
    for (k = 0; k < 4; k++) {
        UINT bone = whole(bones, i, k);
        w[k] = component(weights, i, k);
        if (w[k] <= 0 || bone >= count)
            w[k] = 0;
        else
            o->bone[k] = (unsigned short)(first + bone);
        total += w[k];
        if (w[k] > w[best])
            best = k;
    }
    if (total <= 1e-6f)
        return FALSE;
    for (k = 0; k < 4; k++) {
        UINT b = min((UINT)(w[k] / total * 255 + 0.5f), left);
        o->weight[k] = (BYTE)b;
        left -= b;
    }
    o->weight[best] = (BYTE)(o->weight[best] + left); /* together exactly 255 */
    return TRUE;
}

/* Says what vertex number `at` (i in the file) hangs on. Returns where to put it:
   a moving one stays as it is in the file, its bone does the rest. */
static const Mat *hang(UINT at, UINT i, const Mat *place, const View *bones, const View *weights, UINT bone, UINT joints)
{
    ModelSkin *o;
    if (!g.bones)
        return place;
    o = &g.skin[at];
    memset(o, 0, sizeof *o);
    if (joints && bones->p && weights->p && skin_of(o, i, bones, weights, bone, joints))
        return &kSame;
    memset(o, 0, sizeof *o);
    o->weight[0] = 255;
    if (!bone || joints)
        return place;
    o->bone[0] = (unsigned short)bone;
    return &kSame;
}

/* Whether triangles close all around, with their outsides out: every edge is
   then walked once each way. Each walk adds a number made from its two ends,
   and the walk back takes the same one away, so nothing is left at the end. */
static UINT64 end_number(const float p[3])
{
    UINT64 h = 0x9E3779B97F4A7C15;
    UINT i, k;
    for (i = 0; i < 3; i++) {
        memcpy(&k, &p[i], 4);
        k = k << 1 ? k : 0; /* -0 is 0 */
        h = (h ^ k) * 0xBF58476D1CE4E5B9;
        h ^= h >> 29;
    }
    return h;
}

static BOOL is_closed(const UINT *index, UINT count)
{
    UINT64 sum = 0;
    double inside = 0;
    const float *o = g.verts[index[0]].pos;
    UINT i, k;
    for (i = 0; i < count; i += 3) {
        const float *p[3];
        UINT64 e[3];
        float a[3], b[3], c[3], n[3];
        for (k = 0; k < 3; k++) {
            p[k] = g.verts[index[i + k]].pos;
            e[k] = end_number(p[k]);
        }
        for (k = 0; k < 3; k++) {
            UINT64 from = e[k], to = e[(k + 1) % 3];
            sum += (from ^ (to << 23 | to >> 41)) * 0x94D049BB133111EB - (to ^ (from << 23 | from >> 41)) * 0x94D049BB133111EB;
            a[k] = p[0][k] - o[k], b[k] = p[1][k] - o[k], c[k] = p[2][k] - o[k];
        }
        cross(b, c, n);
        inside += (double)a[0] * n[0] + (double)a[1] * n[1] + (double)a[2] * n[2];
    }
    return !sum && inside > 0;
}

/* Glass that has an inside, and what is drawn half see-through but is glass by all signs: solid, smooth, one colour. */
static void look_for_glass(ModelPart *p, const Mat *place)
{
    float size = 0;
    UINT i;
    BOOL plain = (p->flags & (MODEL_BLEND | MODEL_UNLIT)) == MODEL_BLEND && p->tex[MODEL_BASE] < 0 && p->color[3] < 0.6f &&
                 p->rough < 0.4f && p->metal < 0.5f;
    if (!(p->flags & MODEL_GLASS) && !plain)
        return;
    if (is_closed(g.index + p->first, p->count))
        p->flags |= MODEL_SOLID;
    else if (plain)
        return;
    if (plain) { /* as dark and as coloured as it was */
        p->flags = (p->flags & ~(UINT)MODEL_BLEND) | MODEL_GLASS;
        p->clear = 1;
        for (i = 0; i < 3; i++)
            p->color[i] = 1 + (p->color[i] - 1) * p->color[3];
    }
    for (i = 0; i < 3; i++)
        size = max(size, place->m[i] * place->m[i] + place->m[4 + i] * place->m[4 + i] + place->m[8 + i] * place->m[8 + i]);
    p->thick *= root(size); /* the file has it in the part's own units; reach is in the scene's already */
}

/* place: where the mesh is now. bone: the first one it hangs on, 0 if it stands
   still; joints: how many, 0 if it moves as a whole. */
static BOOL primitive_as_is(UINT prim, const Mat *place, const Pose *pose, UINT bone, UINT joints, UINT shape, UINT shapes);

/* Its shapes, before it is written: the `shapes` from number `shape` on, that change; or, if there are none, what the
   file says it always has of each (much). */
static BOOL primitive(UINT prim, const Mat *place, const Pose *pose, UINT bone, UINT joints, UINT shape, UINT shapes, UINT much)
{
    UINT targets = get(prim, "targets"), i, k, n = 0, all = g.t[targets].type == J_ARRAY ? min(g.t[targets].count, MODEL_MAX_SHAPES) : 0;
    BOOL ok;
    memset(&g.form, 0, sizeof g.form);
    if (!all)
        shapes = 0;
    if (g.writing && all && (shapes || (g.t[much].type == J_ARRAY && g.t[much].count))) {
        UINT most = shapes ? shapes : all, at = much + 1;
        g.form.pos = (Delta *)mem_alloc((SIZE_T)most * 2 * sizeof(Delta));
        g.form.much = shapes ? NULL : (float *)mem_alloc((SIZE_T)most * sizeof(float));
        if (!g.form.pos || (!shapes && !g.form.much)) {
            mem_free(g.form.pos);
            return no(MODEL_WHY_MEMORY);
        }
        g.form.nor = g.form.pos + most;
        for (i = 0, k = targets + 1; i < all; i++, k = g.t[k].next) {
            UINT to = 0;
            if (shapes) { /* they are in order */
                if (n == shapes || g.slot[shape + n].target != i)
                    continue;
                to = n++;
            } else {
                float w;
                if (i >= g.t[much].count)
                    break;
                w = (float)num(at, 0);
                at = g.t[at].next;
                if (!(w > 1e-5f && w < 1000) && !(w < -1e-5f && w > -1000))
                    continue;
                to = n++;
                g.form.much[to] = w;
            }
            delta_of(ref(k, "POSITION", &g.accessors), &g.form.pos[to]);
            delta_of(ref(k, "NORMAL", &g.accessors), &g.form.nor[to]);
        }
        g.form.count = shapes ? shapes : n;
    }
    ok = primitive_as_is(prim, place, pose, bone, joints, shape, shapes);
    mem_free(g.form.pos);
    mem_free(g.form.much);
    memset(&g.form, 0, sizeof g.form);
    return ok;
}

static BOOL primitive_as_is(UINT prim, const Mat *place, const Pose *pose, UINT bone, UINT joints, UINT shape, UINT shapes)
{
    static const char *const kUv[] = {"TEXCOORD_0", "TEXCOORD_1"};
    UINT at = get(prim, "attributes"), mode = (UINT)unum(prim, "mode", 4), n, tris, k, j, base, shift, set;
    View pos, nor, uv, col, bones, weights, idx;
    ModelPart part;
    BOOL flip, flat;
    float uvm[6] = {1, 0, 0, 0, 1, 0}, off[2] = {0, 0}, sc[2] = {1, 1}, a[3];
    if (mode < 4 || mode > 6)
        return TRUE; /* points and lines */
    if (!view_of(ref(at, "POSITION", &g.accessors), 3, &pos)) /* packed (Draco) or sparse: not here */
        return !g.why;
    memset(&idx, 0, sizeof idx);
    if (get(prim, "indices") && !view_of(ref(prim, "indices", &g.accessors), 1, &idx))
        return !g.why;
    if (idx.p && (idx.type == 5126 || idx.type == 5120 || idx.type == 5122))
        return no(MODEL_WHY_DAMAGED);
    n = idx.p ? idx.count : pos.count;
    tris = mode == 4 ? n / 3 : n >= 3 ? n - 2 : 0;
    if (!tris)
        return TRUE;
    if (tris > MODEL_MAX_TRIANGLES || g.ni / 3 + tris > MODEL_MAX_TRIANGLES || pos.count > MODEL_MAX_TRIANGLES * 3 ||
        g.np == MODEL_MAX_PARTS)
        return no(MODEL_WHY_TRIANGLES);
    flat = !view_of(ref(at, "NORMAL", &g.accessors), 3, &nor); /* none: each triangle gets its own, as glTF asks */
    if (g.why)
        return FALSE;
    if (flat)
        memset(&nor, 0, sizeof nor);
    n = flat ? tris * 3 : pos.count;
    if (g.nv + (UINT64)n > (UINT64)MODEL_MAX_TRIANGLES * 4)
        return no(MODEL_WHY_TRIANGLES);
    memset(&part, 0, sizeof part);
    base = material(ref(prim, "material", &g.materials), &part);
    shift = get(get(base, "extensions"), "KHR_texture_transform");
    set = (UINT)unum(shift, "texCoord", unum(base, "texCoord", 0));
    view_of(ref(at, kUv[set == 1], &g.accessors), 2, &uv);
    view_of(ref(at, "COLOR_0", &g.accessors), 3, &col);
    view_of(ref(at, "JOINTS_0", &g.accessors), 4, &bones);
    view_of(ref(at, "WEIGHTS_0", &g.accessors), 4, &weights);
    if (g.why)
        return FALSE;
    part.corner = g.nv;
    part.corners = n;
    if (shapes && (UINT64)n * shapes <= MODEL_MAX_DELTAS - g.deltas) {
        part.shape = shape;
        part.shapes = shapes;
        part.delta = g.deltas;
        g.deltas += n * shapes;
    }
    if (!g.writing) {
        g.np++;
        g.nv += n;
        g.ni += tris * 3;
        return TRUE;
    }
    if (shift) { /* turned ones are rare: only moved and scaled here */
        numbers(get(shift, "offset"), off, 2);
        numbers(get(shift, "scale"), sc, 2);
        uvm[0] = sc[0], uvm[4] = sc[1], uvm[2] = off[0], uvm[5] = off[1];
    }
    cross(place->m + 4, place->m + 8, a);
    flip = !pose->count && !joints && place->m[0] * a[0] + place->m[1] * a[1] + place->m[2] * a[2] < 0; /* mirrored */
    part.first = g.ni;
    part.count = tris * 3;
    if (!flat)
        for (k = 0; k < pos.count; k++)
            write_vertex(&g.verts[g.nv + k], part.shapes ? &g.delta[part.delta + k * shapes] : NULL, k, hang(g.nv + k, k, place, &bones, &weights, bone, joints), pose, &pos, &nor,
                         &uv, &col, &bones, &weights, uvm);
    for (k = 0; k < tris; k++) {
        UINT c[3];
        corners(mode, k, c);
        for (j = 0; j < 3; j++) {
            if (idx.p)
                c[j] = whole(&idx, c[j], 0);
            if (c[j] >= pos.count)
                c[j] = 0;
        }
        if (flip) {
            UINT x = c[1];
            c[1] = c[2];
            c[2] = x;
        }
        if (flat) {
            ModelVertex *v = &g.verts[g.nv + k * 3];
            float e1[3], e2[3], fn[3];
            for (j = 0; j < 3; j++)
                write_vertex(&v[j], part.shapes ? &g.delta[part.delta + (k * 3 + j) * shapes] : NULL, c[j], hang(g.nv + k * 3 + j, c[j], place, &bones, &weights, bone, joints), pose, &pos,
                             &nor, &uv, &col, &bones, &weights, uvm);
            for (j = 0; j < 3; j++) {
                e1[j] = v[1].pos[j] - v[0].pos[j];
                e2[j] = v[2].pos[j] - v[0].pos[j];
            }
            cross(e1, e2, fn);
            unit(fn);
            if (flip && bone) /* its corners were turned around for a mirror that the bone only makes later */
                for (j = 0; j < 3; j++)
                    fn[j] = -fn[j];
            for (j = 0; j < 3; j++) {
                v[j].normal[0] = snorm(fn[0]);
                v[j].normal[1] = snorm(fn[1]);
                v[j].normal[2] = snorm(fn[2]);
                c[j] = k * 3 + j;
            }
        }
        for (j = 0; j < 3; j++)
            g.index[g.ni + k * 3 + j] = g.nv + c[j];
    }
    { /* its middle */
        float lo[3], hi[3];
        for (j = 0; j < 3; j++)
            lo[j] = hi[j] = g.verts[g.nv].pos[j];
        for (k = 1; k < n; k++)
            for (j = 0; j < 3; j++) {
                lo[j] = min(lo[j], g.verts[g.nv + k].pos[j]);
                hi[j] = max(hi[j], g.verts[g.nv + k].pos[j]);
            }
        for (j = 0; j < 3; j++)
            part.mid[j] = (lo[j] + hi[j]) * 0.5f;
    }
    look_for_glass(&part, place);
    g.parts[g.np++] = part;
    g.nv += n;
    g.ni += tris * 3;
    return TRUE;
}

static BOOL draw_mesh(LONG mesh, LONG skin, UINT node)
{
    const Mat *place = &g.world[node];
    UINT prims = get(g.meshes.tok[mesh], "primitives"), i, k, bone = 0, count = 0, shape = g.slots, shapes = 0, much;
    Pose pose = {NULL, 0};
    BOOL ok = TRUE;
    if (g.t[prims].type != J_ARRAY)
        return no(MODEL_WHY_DAMAGED);
    if (skin >= 0) {
        UINT joints = get(g.skins.tok[skin], "joints");
        View inv;
        view_of(ref(g.skins.tok[skin], "inverseBindMatrices", &g.accessors), 16, &inv);
        if (g.why)
            return FALSE;
        if (g.channels && g.t[joints].type == J_ARRAY) {
            BOOL moves = FALSE;
            for (i = 0, k = joints + 1; i < g.t[joints].count && !moves; i++, k = g.t[k].next) {
                double n = num(k, -1);
                moves = n >= 0 && n < g.nodes.count && g.moves[(UINT)n];
            }
            if (moves) {
                count = g.t[joints].count;
                bone = bones_for(-1, skin, count);
                if (!bone)
                    g.too_many = TRUE;
            }
        }
        if (g.writing && !bone && g.t[joints].type == J_ARRAY && g.t[joints].count) {
            pose.count = g.t[joints].count;
            pose.bones = (Mat *)mem_alloc((SIZE_T)pose.count * sizeof(Mat));
            if (!pose.bones)
                return no(MODEL_WHY_MEMORY);
            for (i = 0, k = joints + 1; i < pose.count; i++, k = g.t[k].next) {
                double node = num(k, -1);
                Mat b = kSame;
                UINT e;
                if (inv.p)
                    for (e = 0; e < 16; e++)
                        b.m[e] = component(&inv, i, e);
                pose.bones[i] = node >= 0 && node < g.nodes.count ? times(&g.world[(UINT)node], &b) : kSame;
            }
        }
    }
    if (skin < 0 && g.channels && g.moves[node]) {
        bone = bones_for((LONG)node, -1, 1);
        if (!bone)
            g.too_many = TRUE;
    }
    if (g.channels && g.shaping[node])
        shapes = shapes_for(node);
    much = get(g.nodes.tok[node], "weights");
    if (!much)
        much = get(g.meshes.tok[mesh], "weights");
    for (i = 0, k = prims + 1; ok && i < g.t[prims].count; i++, k = g.t[k].next)
        ok = primitive(k, place, &pose, bone, bone ? count : 0, shape, shapes, much);
    mem_free(pose.bones);
    return ok;
}

/* Every node below the scene: first where each one is (step 0), then its mesh
   (step 1; a skin needs to know where all the others are). */
static BOOL walk(UINT list_tok, LONG parent, int depth, int step)
{
    UINT i, k;
    if (g.t[list_tok].type != J_ARRAY)
        return TRUE;
    if (depth > MAX_DEPTH)
        return no(MODEL_WHY_DAMAGED);
    for (i = 0, k = list_tok + 1; i < g.t[list_tok].count; i++, k = g.t[k].next) {
        double d = num(k, -1);
        UINT n = (UINT)d, node;
        BOOL ok = TRUE;
        if (d < 0 || d >= g.nodes.count || g.visited[n] || ++g.visits > MAX_DRAWS)
            return no(MODEL_WHY_DAMAGED);
        node = g.nodes.tok[n];
        g.visited[n] = 1;
        if (step == 0) {
            g.world[n] = parent < 0 ? g.local[n] : times(&g.world[parent], &g.local[n]);
            if (g.parent[n] == -2)
                g.order[g.reached++] = n;
            g.parent[n] = parent;
            if (parent >= 0 && g.moves[parent])
                g.moves[n] = 1;
        } else {
            LONG mesh = ref(node, "mesh", &g.meshes);
            if (mesh >= 0)
                ok = draw_mesh(mesh, ref(node, "skin", &g.skins), n);
        }
        ok = ok && walk(get(node, "children"), (LONG)n, depth + 1, step);
        g.visited[n] = 0;
        if (!ok)
            return FALSE;
    }
    return TRUE;
}

static BOOL walk_scene(int step)
{
    UINT scenes = get(1, "scenes"), i, k, want = (UINT)unum(1, "scene", 0);
    g.visits = 0;
    if (g.t[scenes].type == J_ARRAY)
        for (i = 0, k = scenes + 1; i < g.t[scenes].count; i++, k = g.t[k].next)
            if (i == want)
                return walk(get(k, "nodes"), -1, 0, step);
    return TRUE;
}

/* ---- textures --------------------------------------------------------------- */

/* The bytes of one of the file's pictures. */
static BOOL image_bytes(LONG image, const BYTE **p, UINT64 *len)
{
    if (image < 0 || !g.buffers.count ||
        !view_bytes(ref(g.images.tok[image], "bufferView", &g.views), p, len, NULL) || !*len) {
        g.why = 0; /* a picture that isn't in the file: the plain colour instead */
        return FALSE;
    }
    return TRUE;
}

static BOOL pixels(LONG image, UINT w, UINT h, BYTE *dst)
{
    const BYTE *p;
    UINT64 len;
    return image_bytes(image, &p, &len) && picture_pixels(p, len, w, h, dst);
}

/* The nearest power of two, 4..side. */
static UINT fit_side(UINT n, UINT side)
{
    UINT p = 4;
    while (p < side && p + p / 2 < n)
        p *= 2;
    return p;
}

/* Decides every texture's size. All of them together stay under the budget:
   the largest allowed side is halved until they do. */
static UINT64 plan_textures(UINT64 at)
{
    static UINT size[MODEL_MAX_TEXTURES][2];
    UINT i, side = fit_side(min(max(g.sh->side, 64u), MODEL_MAX_SIDE), MODEL_MAX_SIDE);
    UINT64 total;
    for (i = 0; i < g.ntex; i++) {
        UINT w = 4, h = 4;
        const BYTE *p;
        UINT64 len;
        if (!image_bytes(g.tex[i].image >= 0 ? g.tex[i].image : g.tex[i].shade, &p, &len) ||
            !picture_size(p, len, &w, &h) || !w || !h || w > 32768 || h > 32768)
            w = h = 4;
        size[i][0] = w;
        size[i][1] = h;
    }
    for (;; side /= 2) {
        total = at;
        for (i = 0; i < g.ntex; i++) {
            ModelTexture *d = &g.desc[i];
            UINT big;
            d->w = fit_side(size[i][0], side);
            d->h = fit_side(size[i][1], side);
            d->format = g.tex[i].role == MODEL_NORMAL ? MODEL_BC5 : g.tex[i].alpha ? MODEL_BC3 : MODEL_BC1;
            d->srgb = g.tex[i].role == MODEL_BASE || g.tex[i].role == MODEL_GLOW;
            for (d->levels = 1, big = max(d->w, d->h); big > 1; big /= 2)
                d->levels++;
            d->at = total;
            total = MODEL_ALIGN(total + model_texture_size(d->w, d->h, d->levels, d->format));
        }
        if (total - at <= MODEL_TEXTURE_BUDGET || side <= 64)
            return total;
    }
}

/* One channel of 16 pixels into 8 bytes (BC4, and BC3's alpha). */
static void pack_channel(const BYTE *px, UINT channel, BYTE *o)
{
    UINT i, lo = 255, hi = 0;
    UINT64 bits = 0;
    for (i = 0; i < 16; i++) {
        UINT v = px[i * 4 + channel];
        lo = min(lo, v);
        hi = max(hi, v);
    }
    if (hi > lo) {
        for (i = 0; i < 16; i++) {
            UINT v = ((px[i * 4 + channel] - lo) * 14 + (hi - lo)) / (2 * (hi - lo)); /* 0 (lo) .. 7 (hi) */
            bits |= (UINT64)(v == 7 ? 0 : v == 0 ? 1 : 8 - v) << (i * 3);
        }
    }
    o[0] = (BYTE)hi;
    o[1] = (BYTE)lo;
    for (i = 0; i < 6; i++)
        o[2 + i] = (BYTE)(bits >> (i * 8));
}

static UINT to565(const float c[3]) /* BGR in */
{
    int b = (int)(c[0] * 31.0f / 255.0f + 0.5f), gr = (int)(c[1] * 63.0f / 255.0f + 0.5f),
        r = (int)(c[2] * 31.0f / 255.0f + 0.5f);
    b = b < 0 ? 0 : b > 31 ? 31 : b;
    gr = gr < 0 ? 0 : gr > 63 ? 63 : gr;
    r = r < 0 ? 0 : r > 31 ? 31 : r;
    return (UINT)(r << 11 | gr << 5 | b);
}

static void from565(UINT v, float c[3])
{
    c[0] = (float)((v & 31) * 255) / 31.0f;
    c[1] = (float)((v >> 5 & 63) * 255) / 63.0f;
    c[2] = (float)((v >> 11) * 255) / 31.0f;
}

/* The four steps from a to b that fit 16 pixels best; returns the error. */
static float choose(const float p[16][3], UINT a, UINT b, BYTE pick[16])
{
    float ca[3], cb[3], d[3], len, err = 0;
    UINT i, k;
    from565(a, ca);
    from565(b, cb);
    for (k = 0; k < 3; k++)
        d[k] = cb[k] - ca[k];
    len = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    for (i = 0; i < 16; i++) {
        float t = 0, e;
        int s;
        if (len > 0)
            t = ((p[i][0] - ca[0]) * d[0] + (p[i][1] - ca[1]) * d[1] + (p[i][2] - ca[2]) * d[2]) * 3.0f / len;
        s = t <= 0 ? 0 : t >= 3 ? 3 : (int)(t + 0.5f);
        pick[i] = (BYTE)s;
        for (k = 0; k < 3; k++) {
            e = p[i][k] - ca[k] - d[k] * (float)s / 3.0f;
            err += e * e;
        }
    }
    return err;
}

/* 16 pixels' colours into 8 bytes (BC1): the line through them that fits
   best, then once more from the steps it gave. */
static void pack_color(const BYTE *px, BYTE *o)
{
    static const BYTE kCode[4] = {0, 2, 3, 1};
    float p[16][3], mean[3] = {0, 0, 0}, cov[6] = {0}, ax[3], lo = 1e9f, hi = -1e9f, e0[3], e1[3], err;
    BYTE pick[16], pick2[16];
    UINT i, k, a, b, bits = 0;
    for (i = 0; i < 16; i++)
        for (k = 0; k < 3; k++) {
            p[i][k] = px[i * 4 + k];
            mean[k] += p[i][k] * 0.0625f;
        }
    for (i = 0; i < 16; i++) {
        float x = p[i][0] - mean[0], y = p[i][1] - mean[1], z = p[i][2] - mean[2];
        cov[0] += x * x, cov[1] += x * y, cov[2] += x * z, cov[3] += y * y, cov[4] += y * z, cov[5] += z * z;
    }
    /* The longest direction, starting from the strongest channel. */
    ax[0] = cov[0], ax[1] = cov[1], ax[2] = cov[2];
    if (cov[3] > cov[0] && cov[3] >= cov[5])
        ax[0] = cov[1], ax[1] = cov[3], ax[2] = cov[4];
    else if (cov[5] > cov[0])
        ax[0] = cov[2], ax[1] = cov[4], ax[2] = cov[5];
    for (i = 0; i < 4; i++) {
        float x = cov[0] * ax[0] + cov[1] * ax[1] + cov[2] * ax[2], y = cov[1] * ax[0] + cov[3] * ax[1] + cov[4] * ax[2],
              z = cov[2] * ax[0] + cov[4] * ax[1] + cov[5] * ax[2], m = max(max(x < 0 ? -x : x, y < 0 ? -y : y), z < 0 ? -z : z);
        if (m < 1e-6f)
            break;
        ax[0] = x / m, ax[1] = y / m, ax[2] = z / m;
    }
    unit(ax);
    for (i = 0; i < 16; i++) {
        float t = (p[i][0] - mean[0]) * ax[0] + (p[i][1] - mean[1]) * ax[1] + (p[i][2] - mean[2]) * ax[2];
        lo = min(lo, t);
        hi = max(hi, t);
    }
    for (k = 0; k < 3; k++) {
        e0[k] = mean[k] + ax[k] * hi;
        e1[k] = mean[k] + ax[k] * lo;
    }
    a = to565(e0);
    b = to565(e1);
    err = choose(p, a, b, pick);
    if (err > 0) { /* least squares for the two ends */
        float aa = 0, ab = 0, bb = 0, xa[3] = {0, 0, 0}, xb[3] = {0, 0, 0}, det;
        for (i = 0; i < 16; i++) {
            float t = (float)pick[i] / 3.0f, s = 1 - t;
            aa += s * s, ab += s * t, bb += t * t;
            for (k = 0; k < 3; k++) {
                xa[k] += s * p[i][k];
                xb[k] += t * p[i][k];
            }
        }
        det = aa * bb - ab * ab;
        if (det > 1e-4f) {
            UINT a2, b2;
            for (k = 0; k < 3; k++) {
                e0[k] = (xa[k] * bb - xb[k] * ab) / det;
                e1[k] = (xb[k] * aa - xa[k] * ab) / det;
            }
            a2 = to565(e0);
            b2 = to565(e1);
            if (choose(p, a2, b2, pick2) < err) {
                a = a2;
                b = b2;
                memcpy(pick, pick2, 16);
            }
        }
    }
    for (i = 0; i < 16; i++) /* the larger end has to come first */
        bits |= (UINT)kCode[a < b ? 3 - pick[i] : pick[i]] << (i * 2);
    if (a < b) {
        i = a;
        a = b;
        b = i;
    }
    if (a == b)
        bits = 0;
    o[0] = (BYTE)a, o[1] = (BYTE)(a >> 8), o[2] = (BYTE)b, o[3] = (BYTE)(b >> 8);
    memcpy(o + 4, &bits, 4);
}

typedef struct {
    const BYTE *px;
    BYTE *out;
    UINT w, h, format;
    volatile LONG row;
} PackJob;

static void pack_rows(void *arg)
{
    PackJob *j = (PackJob *)arg;
    UINT bw = (j->w + 3) / 4, bh = (j->h + 3) / 4, size = j->format == MODEL_BC1 ? 8 : 16, x, i;
    BYTE block[64];
    for (;;) {
        UINT y = (UINT)InterlockedIncrement(&j->row) - 1;
        BYTE *o = j->out + (SIZE_T)y * bw * size;
        if (y >= bh)
            return;
        for (x = 0; x < bw; x++, o += size) {
            for (i = 0; i < 16; i++) {
                UINT sx = min(x * 4 + (i & 3), j->w - 1), sy = min(y * 4 + (i >> 2), j->h - 1);
                memcpy(block + i * 4, j->px + ((SIZE_T)sy * j->w + sx) * 4, 4);
            }
            if (j->format == MODEL_BC5) { /* red and green: the bump's direction */
                pack_channel(block, 2, o);
                pack_channel(block, 1, o + 8);
            } else if (j->format == MODEL_BC3) {
                pack_channel(block, 3, o);
                pack_color(block, o + 8);
            } else {
                pack_color(block, o);
            }
        }
    }
}

#define PACK_THREADS 4

static void pack_level(const BYTE *px, UINT w, UINT h, UINT format, BYTE *out)
{
    PackJob j = {px, out, w, h, format, 0};
    work_together(pack_rows, &j, (SIZE_T)w * h >= 128 * 128 ? PACK_THREADS : 1);
}

/* Halves the picture in place. */
static void halve(BYTE *px, UINT *w, UINT *h)
{
    UINT nw = max(1u, *w / 2), nh = max(1u, *h / 2), x, y, c;
    for (y = 0; y < nh; y++)
        for (x = 0; x < nw; x++) {
            const BYTE *a = px + ((SIZE_T)min(y * 2, *h - 1) * *w) * 4, *b = px + ((SIZE_T)min(y * 2 + 1, *h - 1) * *w) * 4;
            UINT x0 = min(x * 2, *w - 1) * 4, x1 = min(x * 2 + 1, *w - 1) * 4;
            for (c = 0; c < 4; c++)
                px[((SIZE_T)y * nw + x) * 4 + c] = (BYTE)((a[x0 + c] + a[x1 + c] + b[x0 + c] + b[x1 + c] + 2) / 4);
        }
    *w = nw;
    *h = nh;
}

static BOOL write_textures(BYTE *out)
{
    BYTE *px, *shade;
    UINT i, l;
    UINT64 most = 0;
    for (i = 0; i < g.ntex; i++)
        most = max(most, (UINT64)g.desc[i].w * g.desc[i].h * 4);
    if (!most)
        return TRUE;
    px = (BYTE *)mem_alloc((SIZE_T)most);
    shade = (BYTE *)mem_alloc((SIZE_T)most);
    for (i = 0; px && shade && i < g.ntex && !g.sh->quit; i++) {
        const ModelTexture *d = &g.desc[i];
        UINT w = d->w, h = d->h;
        SIZE_T k, n = (SIZE_T)w * h;
        BYTE *o = out + d->at;
        if (g.tex[i].image < 0 || !pixels(g.tex[i].image, w, h, px)) /* white, or for bumps: flat */
            for (k = 0; k < n; k++) {
                px[k * 4] = px[k * 4 + 3] = 255;
                px[k * 4 + 1] = px[k * 4 + 2] = g.tex[i].role == MODEL_NORMAL ? 128 : 255;
            }
        if (g.tex[i].role == MODEL_ORM) {
            BOOL has = g.tex[i].shade >= 0 && pixels(g.tex[i].shade, w, h, shade);
            for (k = 0; k < n; k++)
                px[k * 4 + 2] = has ? shade[k * 4 + 2] : 255;
        }
        for (l = 0; l < d->levels; l++) {
            pack_level(px, w, h, d->format, o);
            o += (SIZE_T)((w + 3) / 4) * ((h + 3) / 4) * (d->format == MODEL_BC1 ? 8 : 16);
            halve(px, &w, &h);
        }
    }
    mem_free(px);
    i = shade != NULL && px != NULL;
    mem_free(shade);
    return i ? TRUE : no(MODEL_WHY_MEMORY);
}

/* ---- the file ---------------------------------------------------------------- */

static UINT u32(UINT64 at)
{
    UINT v;
    memcpy(&v, g.file + at, 4);
    return v;
}

/* Extensions a file can't be shown without, that this reader knows or can do without. */
static BOOL extension_ok(UINT t)
{
    static const char *const kFine[] = {"KHR_mesh_quantization", "KHR_texture_transform", "EXT_texture_webp"};
    UINT i;
    for (i = 0; i < sizeof kFine / sizeof kFine[0]; i++)
        if (is(t, kFine[i]))
            return TRUE;
    return begins(t, "KHR_materials_") || begins(t, "KHR_lights_");
}

static BOOL read_file(void)
{
    UINT64 at = 12, end;
    UINT i, k, need, pos = 0;
    if (g.size > MODEL_MAX_FILE)
        return no(MODEL_WHY_BIG_FILE);
    if (g.size < 20)
        return no(MODEL_WHY_NOT_GLB);
    if (!g.file)
        return no(MODEL_WHY_MEMORY);
    if (u32(0) != 0x46546C67 || u32(4) != 2) /* "glTF", version 2 */
        return no(MODEL_WHY_NOT_GLB);
    end = min((UINT64)u32(8), g.size);
    while (at + 8 <= end) {
        UINT len = u32(at), type = u32(at + 4);
        at += 8;
        if (len > end - at)
            return no(MODEL_WHY_DAMAGED);
        if (type == 0x4E4F534A && !g.js) {
            g.js = (const char *)g.file + at;
            g.js_len = len;
        } else if (type == 0x004E4942 && !g.bin) {
            g.bin = g.file + at;
            g.bin_len = len;
        }
        at += ((UINT64)len + 3) & ~(UINT64)3;
    }
    if (!g.js)
        return no(MODEL_WHY_DAMAGED);
    tok_new(J_NONE, 0); /* number 0: "there is none" */
    if (!g.t || !js_value(&pos, 0))
        return no(MODEL_WHY_DAMAGED);
    need = get(1, "extensionsRequired");
    if (g.t[need].type == J_ARRAY)
        for (i = 0, k = need + 1; i < g.t[need].count; i++, k = g.t[k].next)
            if (!extension_ok(k))
                return no(MODEL_WHY_PACKED);
    if (!list(&g.buffers, "buffers") || !list(&g.views, "bufferViews") || !list(&g.accessors, "accessors") ||
        !list(&g.nodes, "nodes") || !list(&g.meshes, "meshes") || !list(&g.skins, "skins") ||
        !list(&g.materials, "materials") || !list(&g.textures, "textures") || !list(&g.images, "images") ||
        !list(&g.animations, "animations"))
        return FALSE;
    if (!g.nodes.count || !g.meshes.count)
        return no(MODEL_WHY_EMPTY);
    g.world = (Mat *)mem_alloc((SIZE_T)g.nodes.count * sizeof(Mat));
    g.local = (Mat *)mem_alloc((SIZE_T)g.nodes.count * sizeof(Mat));
    g.parent = (LONG *)mem_alloc((SIZE_T)g.nodes.count * sizeof(LONG));
    g.order = (UINT *)mem_alloc((SIZE_T)g.nodes.count * sizeof(UINT));
    g.node_bone = (LONG *)mem_alloc((SIZE_T)g.nodes.count * sizeof(LONG));
    g.skin_bone = (LONG *)mem_alloc((SIZE_T)max(g.skins.count, 1u) * sizeof(LONG));
    g.bone = (Bone *)mem_alloc(MODEL_MAX_BONES * sizeof(Bone));
    g.shaping = (UINT *)mem_alloc((SIZE_T)g.nodes.count * sizeof(UINT));
    g.visited = (BYTE *)mem_alloc(g.nodes.count);
    g.moves = (BYTE *)mem_alloc(g.nodes.count);
    if (!g.world || !g.local || !g.parent || !g.order || !g.node_bone || !g.skin_bone || !g.bone || !g.shaping || !g.visited || !g.moves)
        return no(MODEL_WHY_MEMORY);
    for (i = 0; i < g.nodes.count; i++) {
        g.local[i] = node_place(g.nodes.tok[i]);
        g.parent[i] = -2; /* not in the scene */
    }
    return TRUE;
}

/* ---- main ------------------------------------------------------------------- */

static BOOL measure(void)
{
    if (!read_file())
        return FALSE;
    find_animation();
    if (g.channels)
        pose_at(0); /* what doesn't move stands as it does at the start */
    if (!walk_scene(0) || !walk_scene(1))
        return FALSE;
    if (g.bones)
        g.frames = g.too_many ? 0 : plan_frames();
    if (!g.frames && g.bones) { /* too much to keep: it stands still, and is counted again that way */
        no_animation();
        g.bones = g.np = g.nv = g.ni = g.slots = g.deltas = 0;
        if (!walk_scene(1))
            return FALSE;
    }
    if (!g.ni)
        return no(MODEL_WHY_EMPTY);
    g.sh->parts = g.np;
    g.sh->vertices = g.nv;
    g.sh->indices = g.ni;
    g.sh->textures = g.ntex;
    g.sh->bones = g.bones;
    g.sh->frames = g.frames;
    g.sh->length = g.length;
    g.sh->shapes = g.slots;
    g.sh->deltas = g.deltas;
    g.sh->size = plan_textures(model_places(g.sh).data);
    return TRUE;
}

BOOL model_fill(BYTE *out)
{
    ModelPlaces at = model_places(g.sh);
    UINT ntex = g.ntex, bones = g.bones, slots = g.slots, deltas = g.deltas;
    g.parts = (ModelPart *)out;
    g.verts = (ModelVertex *)(out + at.vertices);
    g.skin = (ModelSkin *)(out + at.skins);
    g.index = (UINT *)(out + at.indices);
    g.delta = (ModelDelta *)(out + at.deltas);
    memcpy(out + at.textures, g.desc, (SIZE_T)g.ntex * sizeof(ModelTexture));
    g.np = g.nv = g.ni = g.slots = g.deltas = 0;
    g.writing = TRUE;
    if (!walk_scene(1) || g.ntex != ntex || g.bones != bones || g.slots != slots || g.deltas != deltas ||
        (g.bones && !write_moves((ModelBone *)(out + at.moves), (float *)(out + at.weights))) ||
        !write_textures(out))
        return no(MODEL_WHY_DAMAGED);
    return TRUE;
}

BOOL model_measure(ModelShare *s, const BYTE *file, UINT64 size)
{
    g.sh = s;
    g.file = file;
    g.size = size;
    if (measure())
        return TRUE;
    s->why = g.why;
    return FALSE;
}

/* ---- Windows ---------------------------------------------------------------- */
#ifdef _WIN32
static IWICImagingFactory *wic;

static IWICBitmapFrameDecode *open_picture(const BYTE *p, UINT64 len, UINT *w, UINT *h)
{
    IWICStream *st = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *f = NULL;
    HRESULT hr = IWICImagingFactory_CreateStream(wic, &st);
    if (SUCCEEDED(hr))
        hr = IWICStream_InitializeFromMemory(st, (BYTE *)p, (DWORD)len);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateDecoderFromStream(wic, (IStream *)st, NULL, WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr))
        hr = IWICBitmapDecoder_GetFrame(dec, 0, &f);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameDecode_GetSize(f, w, h);
    if (SUCCEEDED(hr) && (!*w || !*h || *w > 32768 || *h > 32768))
        hr = E_FAIL;
    if (FAILED(hr))
        RELEASE(f);
    RELEASE(dec);
    RELEASE(st);
    return f;
}

BOOL picture_size(const BYTE *p, UINT64 len, UINT *w, UINT *h)
{
    IWICBitmapFrameDecode *f = open_picture(p, len, w, h);
    BOOL ok = f != NULL;
    RELEASE(f);
    return ok;
}

BOOL picture_pixels(const BYTE *p, UINT64 len, UINT w, UINT h, BYTE *dst)
{
    IWICBitmapScaler *sc = NULL;
    IWICFormatConverter *c = NULL;
    IWICBitmapSource *src;
    UINT iw, ih;
    IWICBitmapFrameDecode *f = open_picture(p, len, &iw, &ih);
    HRESULT hr = f ? S_OK : E_FAIL;
    src = (IWICBitmapSource *)f;
    if (f && (iw != w || ih != h)) {
        hr = IWICImagingFactory_CreateBitmapScaler(wic, &sc);
        if (SUCCEEDED(hr))
            hr = IWICBitmapScaler_Initialize(sc, src, w, h, WICBitmapInterpolationModeFant);
        src = (IWICBitmapSource *)sc;
    }
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateFormatConverter(wic, &c);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_Initialize(c, src, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0,
                                            WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_CopyPixels(c, NULL, w * 4, w * h * 4, dst);
    RELEASE(c);
    RELEASE(sc);
    RELEASE(f);
    return SUCCEEDED(hr);
}

typedef struct {
    void (*work)(void *);
    void *arg;
} Together;

static DWORD WINAPI one_of_them(void *arg)
{
    ((Together *)arg)->work(((Together *)arg)->arg);
    return 0;
}

void work_together(void (*work)(void *arg), void *arg, UINT most)
{
    Together j = {work, arg};
    HANDLE t[8];
    SYSTEM_INFO si;
    UINT n = 0;
    GetSystemInfo(&si);
    while (n < sizeof t / sizeof t[0] && n + 1 < most && n + 1 < si.dwNumberOfProcessors &&
           (t[n] = CreateThread(NULL, 0, one_of_them, &j, 0, NULL)) != NULL)
        n++;
    work(arg);
    if (n)
        WaitForMultipleObjects(n, t, TRUE, INFINITE);
    while (n)
        CloseHandle(t[--n]);
}

static BOOL open_and_measure(void)
{
    LARGE_INTEGER n;
    HANDLE map;
    const BYTE *file;
    if (!GetFileSizeEx((HANDLE)(ULONG_PTR)g.sh->file, &n))
        return no(MODEL_WHY_DAMAGED);
    if ((UINT64)n.QuadPart > MODEL_MAX_FILE)
        return no(MODEL_WHY_BIG_FILE);
    if (n.QuadPart < 20)
        return no(MODEL_WHY_NOT_GLB);
    map = CreateFileMappingW((HANDLE)(ULONG_PTR)g.sh->file, NULL, PAGE_READONLY, 0, 0, NULL);
    file = map ? (const BYTE *)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0) : NULL;
    if (map)
        CloseHandle(map);
    if (!file)
        return no(MODEL_WHY_MEMORY);
    return model_measure(g.sh, file, (UINT64)n.QuadPart);
}

static BOOL open_and_fill(void)
{
    BYTE *out = (BYTE *)MapViewOfFile((HANDLE)(ULONG_PTR)g.sh->data, FILE_MAP_WRITE, 0, 0, (SIZE_T)g.sh->size);
    BOOL ok = out ? model_fill(out) : no(MODEL_WHY_MEMORY);
    if (out)
        UnmapViewOfFile(out);
    return ok;
}

static void answer(BOOL ok, LONG state, HANDLE done)
{
    g.sh->why = ok ? 0 : g.why;
    InterlockedExchange(&g.sh->state, ok ? state : MODEL_FAILED);
    SetEvent(done);
}

int glbdec_run(const WCHAR *args)
{
    HANDLE share = (HANDLE)(ULONG_PTR)parse_u64(&args), kick = (HANDLE)(ULONG_PTR)parse_u64(&args);
    HANDLE done = (HANDLE)(ULONG_PTR)parse_u64(&args), waits[2];
    BOOL ok;
    waits[0] = kick;
    waits[1] = (HANDLE)(ULONG_PTR)parse_u64(&args); /* livewall itself */
    g.sh = (ModelShare *)MapViewOfFile(share, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ModelShare));
    if (!g.sh)
        return 1;
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    ok = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED)) &&
         SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                    (void **)&wic));
    ok = ok && open_and_measure();
    answer(ok, MODEL_SIZED, done);
    if (ok && WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 && !g.sh->quit && g.sh->data)
        answer(open_and_fill(), MODEL_READY, done);
    return 0;
}

#ifdef LW_READ_TEST /* tools/stage/read.c */
BOOL read_pictures(void)
{
    return SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED)) &&
           SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                      (void **)&wic));
}
#endif
#endif /* _WIN32 */
