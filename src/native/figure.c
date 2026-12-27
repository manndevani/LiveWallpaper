/* figure.c - jointed figures ("puppets"): an image layer whose model names a .mdl file is drawn as that file's
 * mesh, its corners moved by the bones of its skeleton. As src/scene/models.js, whose comments say where each
 * rule was read or measured: the file's layout, how animation layers are mixed, limbs that reach for a point
 * (IK) and blend shapes (morphs). */
#include "scene.h"
#include <string.h>

enum { BONES = 128, POSE = 10, SHAPES = 16, ROUNDS = 10 };

/* Position, turn (a quaternion w x y z) and scale over an animation's frames. Most of these numbers never change
   (a flat figure turns about one axis only), so what stays the same is kept once and only the rest for each frame. */
typedef struct {
    float still[POSE], *moving;
    uint32_t last;            /* the last frame's number */
    uint16_t moves;           /* which of the ten are in `moving`, one bit each */
    uint8_t there, count;
} Track;
typedef struct { float *weight; uint32_t frames; } Weights;
typedef struct Motion {
    struct Motion *next;
    double id, fps;
    uint32_t length;
    uint8_t mode;
    Track *bone, *point;
    Weights shape[SHAPES];
} Motion;

typedef struct { double min, max; } Limit;
typedef struct {
    float rest[16], back[16], start[POSE], ref[POSE]; /* back: undoes the rest place; ref: what additive layers measure from */
    int32_t parent, goal, pole;
    uint8_t reaches, turns, free_end, limited;
    uint32_t depth;
    double turn_over;
    Limit limit;
} Bone;
typedef struct { uint32_t number; float rest[16], start[POSE]; } Point; /* what a limb reaches for or bends toward */
typedef struct { Bytes name; uint32_t bone; float rest[16]; } Spot; /* a named point on a bone, where layers can hang */
typedef struct { uint8_t bone[BONES + 1]; uint32_t n; double len[BONES + 1], total; } Limb;
typedef struct {              /* one of the scene's animation layers */
    Motion *motion;
    double id, since, from;   /* its clock: `from` seconds of its animation at the time `since` */
    float blend, rate, shown, additive, was_rate;
    double paused;            /* where a script stopped it, in seconds; -1: it goes on */
    double frame, weight;     /* now */
    int on;
} Playing;

struct Figure {
    Bone *bone;
    Point *point;
    Spot *spot;
    Limb *limb;
    Motion *motions;
    Playing *play;
    float *world, *local, *out, *before; /* before: a limb's bones before it reached */
    double (*joint)[3];
    uint32_t bones, points, spots, limbs, plays;
    int posed;
    MdlMesh file;             /* the mesh, until it is on the graphics card */
    /* blend shapes */
    uint32_t shapes, shaped, first;      /* shaped: how many corners they move; first: where the shader's lists start */
    float shape_scale, offset[SHAPES + 1], weight[SHAPES + 1];
    Pic shape_pic;
    int16_t *shape_data;
    uint32_t shape_side;
    GfxMesh *mesh;
};

/* ---- the file ---- */

/* The parts a corner of the file's mesh can have, in their order, and their size in bytes; `part` is where it goes. */
enum { P_POSITION, P_POSITION4, P_NORMAL, P_TANGENT, P_BONES, P_WEIGHTS, P_TEX, P_TEX4, P_NONE = 255 };
static const struct { uint32_t bit; uint8_t bytes, part; } kParts[] = { { 1, 12, P_POSITION }, { 0x10000, 16, P_POSITION4 }, { 0x2000000, 12, P_NONE },
    { 2, 12, P_NORMAL }, { 4, 16, P_TANGENT }, { 0x800000, 16, P_BONES }, { 0x1000000, 16, P_WEIGHTS }, { 8, 8, P_TEX }, { 0x10, 12, P_NONE },
    { 0x20, 16, P_TEX4 }, { 0x40, 8, P_NONE }, { 0x80, 12, P_NONE }, { 0x100, 16, P_NONE }, { 0x200, 8, P_NONE }, { 0x400, 12, P_NONE },
    { 0x800, 16, P_NONE }, { 0x1000, 8, P_NONE }, { 0x2000, 12, P_NONE }, { 0x4000, 16, P_NONE }, { 0x20000, 8, P_NONE }, { 0x40000, 12, P_NONE },
    { 0x80000, 16, P_NONE }, { 0x100000, 8, P_NONE }, { 0x200000, 12, P_NONE }, { 0x400000, 16, P_NONE }, { 0x8000, 16, P_NONE } };
/* The same in the order of P_..., as the graphics card gets them. */
static const struct { const char *name; uint8_t numbers; } kLaid[MESH_PARTS] = { { "a_Position", 3 }, { "a_PositionVec4", 4 }, { "a_Normal", 3 },
    { "a_Tangent4", 4 }, { "a_BlendIndices", 4 }, { "a_BlendWeights", 4 }, { "a_TexCoord", 2 }, { "a_TexCoordVec4", 4 } };

/* Only what the shader reads goes to the card, one part after the other. */
uint32_t mesh_lay(const Shader *sh, MeshPart part[MESH_PARTS])
{
    uint32_t i, k, at = 0;
    for (i = 0; i < MESH_PARTS; i++) {
        part[i].input = -1;
        part[i].at = 0;
        part[i].numbers = kLaid[i].numbers;
        part[i].whole = i == P_BONES;
        for (k = 0; k < sh->vs.input_count; k++)
            if (sh->vs.inputs[k].name.n == strlen(kLaid[i].name) && !memcmp(sh->vs.inputs[k].name.p, kLaid[i].name, sh->vs.inputs[k].name.n)) {
                part[i].input = (int16_t)k;
                part[i].at = (uint16_t)at;
                at += part[i].whole ? 4 : kLaid[i].numbers * 4u;
            }
    }
    return at;
}

/* Past the end it gives zeros and empty texts, as Wallpaper Engine's reader does. */
typedef struct { const uint8_t *p; size_t n, at; } Reader;

static uint32_t whole(Reader *r, uint32_t bytes)
{
    uint32_t v = 0;
    if (r->n - r->at < bytes) {
        r->at = r->n; /* so that a list with a made-up length ends */
        return 0;
    }
    memcpy(&v, r->p + r->at, bytes);
    r->at += bytes;
    return v;
}
static uint32_t u32(Reader *r) { return whole(r, 4); }
static float f32(Reader *r)
{
    uint32_t v = u32(r);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
static void skip(Reader *r, size_t n) { r->at = n < r->n - r->at ? r->at + n : r->n; }
static Bytes text(Reader *r)
{
    Bytes b;
    b.p = r->p + r->at;
    for (b.n = 0; r->at + b.n < r->n && b.p[b.n]; b.n++)
        ;
    skip(r, b.n + 1);
    return b;
}
static Bytes blob(Reader *r) /* a size in bytes, then the bytes */
{
    Bytes b;
    b.n = u32(r);
    b.p = r->p + r->at;
    if (b.n > r->n - r->at) {
        r->at = r->n;
        b.n = 0;
    }
    r->at += b.n;
    return b;
}
static int left(const Reader *r) { return r->at < r->n; }

static double length3(double a, double b, double c) { return nat_sqrt(a * a + b * b + c * c); }

/* A transform (no shear) as position, turn and scale. */
static void pose_of(const float *m, float *o)
{
    double sx = length3(m[0], m[1], m[2]), sy = length3(m[4], m[5], m[6]), sz = length3(m[8], m[9], m[10]), a, b, c, s;
    sx = sx ? sx : 1;
    sy = sy ? sy : 1;
    sz = sz ? sz : 1;
    a = m[0] / sx;
    b = m[5] / sy;
    c = m[10] / sz;
    o[0] = m[12];
    o[1] = m[13];
    o[2] = m[14];
    o[7] = (float)sx;
    o[8] = (float)sy;
    o[9] = (float)sz;
#define X (m[6] / sy - m[9] / sz)
#define Y (m[8] / sz - m[2] / sx)
#define Z (m[1] / sx - m[4] / sy)
#define XY (m[4] / sy + m[1] / sx)
#define XZ (m[8] / sz + m[2] / sx)
#define YZ (m[9] / sz + m[6] / sy)
#define TURN(w, x, y, z) (o[3] = (float)(w), o[4] = (float)(x), o[5] = (float)(y), o[6] = (float)(z))
    if (a + b + c > 0) {
        s = nat_sqrt(a + b + c + 1) * 2;
        TURN(s / 4, X / s, Y / s, Z / s);
    } else if (a > b && a > c) {
        s = nat_sqrt(1 + a - b - c) * 2;
        TURN(X / s, s / 4, XY / s, XZ / s);
    } else if (b > c) {
        s = nat_sqrt(1 + b - a - c) * 2;
        TURN(Y / s, XY / s, s / 4, YZ / s);
    } else {
        s = nat_sqrt(1 + c - a - b) * 2;
        TURN(Z / s, XZ / s, YZ / s, s / 4);
    }
#undef X
#undef Y
#undef Z
#undef XY
#undef XZ
#undef YZ
}

/* One frame of the file, 9 numbers: position, angles (turned x, then y, then z) and scale. */
static void frame_pose(const uint8_t *p, float *o)
{
    float f[9];
    double cx, sx, cy, sy, cz, sz;
    memcpy(f, p, sizeof f);
    nat_sincos((double)f[3] / 2, &sx, &cx);
    nat_sincos((double)f[4] / 2, &sy, &cy);
    nat_sincos((double)f[5] / 2, &sz, &cz);
    memcpy(o, f, 12);
    TURN(cx * cy * cz + sx * sy * sz, sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz);
    memcpy(o + 7, f + 6, 12);
}
#undef TURN

static void track(Scene *s, Track *t, Bytes b)
{
    uint32_t frames = (uint32_t)(b.n / 36), i, k, n = 0;
    float o[POSE], *to;
    if (!frames)
        return;
    t->last = frames - 1;
    frame_pose(b.p, t->still);
    for (i = 1; i < frames; i++) {
        frame_pose(b.p + (size_t)i * 36, o);
        for (k = 0; k < POSE; k++)
            if (o[k] != t->still[k])
                t->moves |= (uint16_t)(1 << k);
    }
    for (k = 0; k < POSE; k++)
        n += t->moves >> k & 1;
    if (n) {
        t->moving = to = keep(s, (size_t)frames * n * sizeof *to);
        if (!to)
            return;
        for (i = 0; i < frames; i++) {
            frame_pose(b.p + (size_t)i * 36, o);
            for (k = 0; k < POSE; k++)
                if (t->moves >> k & 1)
                    *to++ = o[k];
        }
    }
    t->count = (uint8_t)n;
    t->there = 1;
}

static void matrix(Reader *r, float *m)
{
    int i;
    for (i = 0; i < 16; i++)
        m[i] = f32(r);
}

/* What a bone's JSON says about reaching: Wallpaper Engine's names. */
static void bone_settings(Scene *s, Bone *b, Bytes about)
{
    Js j;
    Ref r;
    if (js_open(&j, about)) {
        r.j = &j;
        r.v = 1;
        if (truth(in(r, "ik"), 0)) {
            double depth = number(in(r, "ikd"), 1), over = number(in(r, "ikrd"), 1);
            b->reaches = 1;
            b->depth = depth >= 1 ? depth > BONES ? BONES : (uint32_t)depth : 1;
            b->turns = (uint8_t)truth(in(r, "ikr"), 0);
            b->turn_over = over == 0 ? 1 : over < 1e-3 ? 1e-3 : over;
            b->free_end = (uint8_t)truth(in(r, "ikfe"), 0);
            if (truth(in(r, "ikse"), 0))
                cannot(s, "a limb that stretches", NULL);
        }
        if (truth(in(r, "ikce"), 0)) {
            b->limited = 1;
            b->limit.min = number(in(r, "ikrminl"), -3.14159265358979323846);
            b->limit.max = number(in(r, "ikrmaxl"), 3.14159265358979323846);
        }
    }
    js_close(&j);
}

typedef struct { uint32_t points, shapes, meshes; } Counts; /* how many the animations have blocks for */

static int skeleton(Scene *s, Figure *f, Reader *r, int version, Counts *has)
{
    uint32_t i, n = u32(r), reach = 0;
    n = n > BONES ? BONES : n;
    if (f->bone || !n)
        return 1;
    f->bone = keep(s, n * sizeof *f->bone);
    if (!f->bone)
        return 0;
    f->bones = n;
    for (i = 0; i < n; i++) {
        Bone *b = &f->bone[i];
        uint32_t parent;
        Bytes m;
        text(r);
        u32(r);
        parent = u32(r);
        b->parent = parent < i ? (int32_t)parent : -1;
        b->goal = b->pole = -1;
        m = blob(r);
        memcpy(b->rest, m.n / 4 == 16 ? (const void *)m.p : kIdentity, sizeof b->rest);
        bone_settings(s, b, text(r));
        reach += b->reaches;
        pose_of(b->rest, b->start);
        memcpy(b->ref, b->start, sizeof b->ref);
    }
    if (version < 2)
        return 1;
    has->points = whole(r, 2);
    if (reach && (f->point = keep(s, (size_t)reach * 2 * sizeof *f->point)) == NULL)
        return 0;
    for (i = 0; i < has->points; i++) {
        uint32_t bone, kind;
        float m[16];
        int32_t *to;
        text(r);
        bone = u32(r);
        kind = u32(r);
        matrix(r, m);
        if (bone >= n || !f->bone[bone].reaches || kind > 1)
            continue;
        to = kind ? &f->bone[bone].pole : &f->bone[bone].goal;
        if (*to >= 0)
            continue;
        *to = (int32_t)f->points;
        f->point[f->points].number = i;
        memcpy(f->point[f->points].rest, m, sizeof m);
        pose_of(m, f->point[f->points++].start);
    }
    if (whole(r, 1))
        for (i = 0; i < n + has->points; i++) {
            float m[16];
            matrix(r, m);
            if (i < n)
                pose_of(m, f->bone[i].ref);
        }
    has->shapes = u32(r);
    for (i = 0; i < has->shapes && left(r); i++) {
        skip(r, 12);
        if (version >= 4 && u32(r) & 2)
            skip(r, 8);
    }
    return 1;
}

/* The named points layers can hang on ("MDAT"). */
static int hooks(Scene *s, Figure *f, Reader *r)
{
    uint32_t n = whole(r, 2);
    if (f->spot || !n)
        return 1;
    if (!(f->spot = keep(s, (size_t)n * sizeof *f->spot)))
        return 0;
    for (; f->spots < n && left(r); f->spots++) {
        Spot *p = &f->spot[f->spots];
        Bytes name;
        p->bone = whole(r, 2);
        name = text(r);
        matrix(r, p->rest);
        p->name.n = name.n;
        if (!(p->name.p = (const uint8_t *)keep_text(s, (const char *)name.p, name.n)))
            return 0;
    }
    return 1;
}

static void skip_tracks(Reader *r, uint32_t n)
{
    for (; n && left(r); n--) {
        u32(r);
        blob(r);
    }
}

/* The animations. Only those a layer of the scene plays are kept. */
static int motions(Scene *s, Figure *f, Reader *r, int version, const Counts *has)
{
    uint32_t count = u32(r), i, k, q;
    for (; count && left(r); count--) {
        Motion *m, *o;
        double id = u32(r), fps;
        uint32_t length, flags, tracks;
        Bytes mode;
        int want = 0;
        id += (double)u32(r) * 4294967296.0;
        text(r);
        mode = text(r);
        fps = f32(r);
        length = u32(r);
        flags = u32(r);
        tracks = u32(r);
        if (flags & 1) {
            cannot(s, "a figure's animation with a block of its own", NULL);
            return 1;
        }
        for (i = 0; i < f->plays; i++)
            want |= f->play[i].id == id;
        for (o = f->motions; o; o = o->next)
            want &= o->id != id;
        m = want ? keep(s, sizeof *m) : NULL;
        if (want && (!m || !(m->bone = keep(s, f->bones * sizeof *m->bone)) || !(m->point = keep(s, (f->points + 1) * sizeof *m->point))))
            return 0;
        if (m) {
            m->id = id;
            m->fps = fps;
            m->length = length;
            m->mode = mode.n == 6 && !memcmp(mode.p, "single", 6) ? ANIM_SINGLE : mode.n == 6 && !memcmp(mode.p, "mirror", 6) ? ANIM_MIRROR : ANIM_LOOP;
        }
        for (i = 0; i < tracks && left(r); i++) {
            Bytes b;
            u32(r);
            b = blob(r);
            if (m && i < f->bones)
                track(s, &m->bone[i], b);
        }
        if (version >= 2) {
            for (i = 0; i < has->points && left(r); i++) {
                Bytes b;
                u32(r);
                b = blob(r);
                for (k = 0; m && k < f->points; k++)
                    if (f->point[k].number == i)
                        track(s, &m->point[k], b);
            }
            skip_tracks(r, has->shapes);
        }
        if (version >= 3) {
            skip_tracks(r, u32(r));
            if (whole(r, 1))
                skip_tracks(r, tracks);
        }
        if (version >= 4 && whole(r, 1))
            for (i = 0; i < has->meshes && left(r); i++) { /* the blend shapes' weights, for each mesh */
                if (!(u32(r) & 1))
                    continue;
                f32(r);
                for (k = whole(r, 2); k && left(r); k--) {
                    uint32_t shape = whole(r, 2);
                    Bytes b = blob(r);
                    if (!m || i || shape >= SHAPES || b.n < 4)
                        continue;
                    m->shape[shape].frames = (uint32_t)(b.n / 4);
                    m->shape[shape].weight = keep(s, b.n);
                    if (!m->shape[shape].weight)
                        return 0;
                    memcpy(m->shape[shape].weight, b.p, b.n / 4 * 4);
                }
            }
        if (version >= 5)
            skip(r, 24);
        if (version >= 6 && whole(r, 1))
            skip_tracks(r, tracks);
        for (i = u32(r); i && left(r); i--) { /* its events, which only scripts hear */
            u32(r);
            text(r);
        }
        if (m) {
            m->next = f->motions;
            f->motions = m;
            for (q = 0; q < f->plays; q++)
                if (f->play[q].id == id)
                    f->play[q].motion = m;
        }
    }
    return 1;
}

/* Blend shapes: for each, how far every corner it moves goes, and what it does to that corner's opacity. They are
   put into one picture that the shader reads, one shape after the other (genericimage4's MORPHING). */
static int shapes(Scene *s, Figure *f, Reader *r, uint32_t word)
{
    uint32_t n = whole(r, 2), i, k, side = 1;
    float scale;
    uint32_t count;
    if (!n || f->shape_data || !(f->file.parts & 0x10000))
        return 1;
    scale = f32(r);
    count = u32(r);
    if (n > SHAPES || word & 0x2000) {
        cannot(s, n > SHAPES ? "a figure with more than 16 blend shapes" : "a blend shape led by a bone", NULL);
        return 1;
    }
    {
        Bytes pos[SHAPES], alpha[SHAPES];
        for (i = 0; i < n; i++) {
            skip(r, 8);
            text(r);
            pos[i] = blob(r);
            alpha[i].n = 0;
            if (word & 0x400)
                blob(r);
            if (word & 0x1000)
                alpha[i] = blob(r);
            count = count < pos[i].n / 6 ? count : (uint32_t)(pos[i].n / 6);
        }
        if (!count)
            return 1;
        while ((uint64_t)side * side < (uint64_t)n * count)
            side++;
        f->shape_data = nat_alloc((size_t)side * side * 8);
        if (!f->shape_data)
            return 0;
        for (i = 0; i < n; i++)
            for (k = 0; k < count; k++) {
                int16_t *o = f->shape_data + ((size_t)i * count + k) * 4;
                memcpy(o, pos[i].p + (size_t)k * 6, 6);
                o[3] = 32767;
                if (alpha[i].n / 2 > k)
                    memcpy(o + 3, alpha[i].p + (size_t)k * 2, 2);
            }
    }
    f->shapes = n;
    f->shaped = count;
    f->shape_scale = scale;
    f->shape_side = side;
    return 1;
}

static int is_model(Bytes b) /* "MDLV0023" */
{
    uint32_t i;
    for (i = 4; b.n == 8 && i < 8; i++)
        if (b.p[i] < '0' || b.p[i] > '9')
            return 0;
    return b.n == 8 && !memcmp(b.p, "MDLV", 4);
}
static int digits(const uint8_t *p) { return (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + p[3] - '0'; }

typedef struct { int version; uint32_t flags, skins, meshes; } Head;

static int head(Reader *r, Bytes file, Head *h)
{
    Bytes b;
    r->p = file.p;
    r->n = file.n;
    r->at = 0;
    b = text(r);
    if (!is_model(b))
        return 0;
    h->version = digits(b.p + 4);
    h->flags = u32(r);
    h->skins = u32(r);
    h->meshes = u32(r);
    return h->meshes != 0;
}

/* The next mesh: the name of its material under this skin, and where its corners are. 0: the file is one that isn't known. */
static int next_mesh(Reader *r, const Head *h, uint32_t skin, Bytes *material, MdlMesh *m, uint32_t *word)
{
    uint32_t k, w = 0;
    memset(material, 0, sizeof *material);
    for (k = 0; k < h->skins && left(r); k++) {
        Bytes b = text(r);
        if (k <= skin)
            *material = b;
    }
    if (h->version >= 4)
        w = u32(r);
    if (w & 2)
        u32(r);
    if (h->version >= 17)
        skip(r, 24);
    m->parts = h->version >= 15 ? u32(r) : h->flags;
    m->corners = blob(r);
    m->order = blob(r);
    m->stride = 0;
    for (k = 0; k < sizeof kParts / sizeof *kParts; k++)
        m->stride += m->parts & kParts[k].bit ? kParts[k].bytes : 0;
    if (h->version >= 21) {
        if (whole(r, 1)) {
            u32(r);
            blob(r);
        }
        if (whole(r, 1))
            blob(r);
    }
    *word = w;
    return h->version < 23 || !u32(r);
}

uint32_t mdl_count(Bytes file)
{
    Reader r;
    Head h;
    return !head(&r, file, &h) ? 0 : h.meshes < file.n ? h.meshes : (uint32_t)file.n; /* a mesh takes more than a byte */
}

int mdl_meshes(Bytes file, uint32_t skin, int (*each)(void *with, const MdlMesh *m, Bytes material), void *with)
{
    Reader r;
    Head h;
    uint32_t i, word;
    if (!head(&r, file, &h))
        return 0;
    for (i = 0; i < h.meshes && left(&r); i++) {
        MdlMesh m;
        Bytes material;
        if (!next_mesh(&r, &h, skin, &material, &m, &word))
            return 0;
        if (m.stride && m.corners.n >= m.stride && m.order.n >= 6 && !each(with, &m, material))
            return 0;
    }
    return 1;
}

static int read(Scene *s, Figure *f, Bytes file)
{
    Reader r;
    Counts has = { 0 };
    Head h;
    uint32_t i, k, word = 0;
    int version;
    Bytes b;
    if (!head(&r, file, &h))
        return 0;
    version = h.version;
    has.meshes = h.meshes;
    if (has.meshes > 1)
        cannot(s, "a figure of several meshes", NULL);
    for (i = 0; i < has.meshes && left(&r); i++) {
        MdlMesh m;
        uint32_t w;
        if (!next_mesh(&r, &h, 0, &b, &m, &w))
            return 0;
        if (!i) {
            f->file = m;
            word = w;
        }
    }
    if (!f->file.stride || f->file.corners.n < f->file.stride || f->file.order.n < 6)
        return 0;
    while (version >= 13 && left(&r)) { /* the sections: a name, where it ends, and what it holds */
        size_t end;
        b = text(&r);
        if (!b.n)
            break;
        end = u32(&r);
        end = end < r.n ? end : r.n;
        if (end <= r.at)
            break; /* a damaged file: never go back */
        version = 0;
        for (k = 4; k < b.n && k < 8; k++)
            version = version * 10 + (b.p[k] >= '0' && b.p[k] <= '9' ? b.p[k] - '0' : 0);
        if (b.n >= 4 && ((!memcmp(b.p, "MDLS", 4) && !skeleton(s, f, &r, version, &has)) || (!memcmp(b.p, "MDAT", 4) && !hooks(s, f, &r)) || (!memcmp(b.p, "MDLA", 4) && f->bones && !motions(s, f, &r, version, &has)) ||
                         (!memcmp(b.p, "MDMP", 4) && !shapes(s, f, &r, word))))
            return 0;
        r.at = end;
        version = 13;
    }
    return 1;
}

/* The limbs: a bone that reaches, and as many of its parents as it says. */
static int limbs(Scene *s, Figure *f, const float *place)
{
    uint32_t i, k, n = 0;
    for (i = 0; i < f->bones; i++)
        n += f->bone[i].reaches && f->bone[i].parent >= 0;
    if (!n)
        return 1;
    f->limb = keep(s, n * sizeof *f->limb);
    f->before = keep(s, (size_t)(BONES + 1) * 16 * sizeof *f->before);
    f->joint = keep(s, (size_t)(BONES + 1) * sizeof *f->joint);
    if (!f->limb || !f->before || !f->joint)
        return 0;
    for (i = 0; i < f->bones; i++) {
        Limb *l = &f->limb[f->limbs];
        int32_t b = (int32_t)i;
        if (!f->bone[i].reaches || f->bone[i].parent < 0)
            continue;
        for (n = 0; n <= f->bone[i].depth && b >= 0; n++, b = f->bone[b].parent)
            l->bone[n] = (uint8_t)b;
        l->n = n;
        for (k = 0; k < n / 2; k++) { /* from the root to the end */
            uint8_t t = l->bone[k];
            l->bone[k] = l->bone[n - 1 - k];
            l->bone[n - 1 - k] = t;
        }
        for (k = 1; k < n; k++) {
            const float *p = place + l->bone[k] * 16, *q = place + l->bone[k - 1] * 16;
            l->len[k] = length3((double)p[12] - q[12], (double)p[13] - q[13], (double)p[14] - q[14]);
            l->total += l->len[k];
        }
        f->limbs++;
    }
    return 1;
}

Figure *figure_open(Scene *s, const char *path, Ref layers)
{
    static const float kOn = 1, kOff = 0;
    Figure *f = keep(s, sizeof *f);
    uint32_t i, n = length_of(layers);
    float *place;
    if (!f || !(f->play = keep(s, ((size_t)n + 1) * sizeof *f->play)))
        return NULL;
    f->plays = n;
    for (i = 0; i < n; i++)
        f->play[i].id = number(value(s, in(item(layers, i), "animation")), 0);
    if (!read(s, f, scene_file(s, path)))
        return NULL;
    for (i = 0; i < n; i++) {
        Ref l = item(layers, i);
        Playing *p = &f->play[i];
        tie(s, in(l, "blend"), V_NUM, 1, &p->blend, &kOn, NULL);
        tie(s, in(l, "rate"), V_NUM, 1, &p->rate, &kOn, NULL);
        tie(s, in(l, "visible"), V_BOOL, 1, &p->shown, &kOn, NULL);
        tie(s, in(l, "additive"), V_BOOL, 1, &p->additive, &kOff, NULL);
        p->was_rate = p->rate;
        p->paused = -1;
    }
    if (!f->bones)
        return f;
    f->world = place = keep(s, (size_t)f->bones * 16 * sizeof *place);
    f->local = keep(s, (size_t)f->bones * 16 * sizeof *f->local);
    f->out = keep(s, (size_t)f->bones * 12 * sizeof *f->out);
    if (!f->world || !f->local || !f->out)
        return NULL;
    for (i = 0; i < f->bones; i++) {
        Bone *b = &f->bone[i];
        if (b->parent >= 0)
            mul4(place + i * 16, place + b->parent * 16, b->rest);
        else
            memcpy(place + i * 16, b->rest, sizeof b->rest);
        invert4(b->back, place + i * 16);
    }
    return limbs(s, f, place) ? f : NULL;
}

uint32_t figure_bones(const Figure *f) { return f->bones; }
int figure_shapes(const Figure *f) { return f->shapes != 0; }

/* Puts a mesh on the graphics card, with only these parts of its corners. */
GfxMesh *mesh_make(Scene *s, const MdlMesh *f, const MeshPart mesh[MESH_PARTS], uint32_t bones)
{
    static const uint32_t kMost = 1u << 22;
    uint32_t n = (uint32_t)(f->corners.n / f->stride > kMost ? kMost : f->corners.n / f->stride), stride = 0, i, k, order;
    int wide = f->corners.n / f->stride > 65536;
    uint8_t *out, *list;
    GfxMesh *made = NULL;
    for (i = 0; i < MESH_PARTS; i++)
        if (mesh[i].input >= 0)
            stride = mesh[i].at + (mesh[i].whole ? 4u : mesh[i].numbers * 4u);
    order = (uint32_t)(f->order.n / (wide ? 4 : 2) > 0x3FFFFFF ? 0x3FFFFFF : f->order.n / (wide ? 4 : 2)) / 3 * 3;
    out = stride ? nat_alloc((size_t)n * stride) : NULL;
    list = nat_alloc((size_t)order * (wide ? 4 : 2));
    if (out && list) {
        int tex = f->parts & 8;
        for (i = 0; i < n; i++) {
            const uint8_t *from = f->corners.p + (size_t)i * f->stride;
            uint8_t *to = out + (size_t)i * stride;
            static const float kNone[4] = { 0, 0, 0, 1 }; /* what the mesh doesn't have */
            for (k = 0; k < MESH_PARTS; k++)
                if (mesh[k].input >= 0 && !mesh[k].whole)
                    memcpy(to + mesh[k].at, kNone, mesh[k].numbers * 4u);
            for (k = 0; k < sizeof kParts / sizeof *kParts; k++) {
                const MeshPart *t = kParts[k].part == P_NONE ? NULL : &mesh[kParts[k].part];
                if (!(f->parts & kParts[k].bit))
                    continue;
                if (kParts[k].part == P_BONES && t->input >= 0) {
                    uint32_t b[4], q;
                    memcpy(b, from, 16);
                    for (q = 0; q < 4; q++)
                        to[t->at + q] = (uint8_t)(b[q] < bones ? b[q] : 0);
                } else if (t && t->input >= 0) {
                    memcpy(to + t->at, from, kParts[k].bytes);
                }
                /* A shader can ask for the texture position with 2 numbers or with 4. */
                if (kParts[k].part == P_TEX && mesh[P_TEX4].input >= 0)
                    memcpy(to + mesh[P_TEX4].at, from, 8);
                if (kParts[k].part == P_TEX4 && !tex && mesh[P_TEX].input >= 0)
                    memcpy(to + mesh[P_TEX].at, from, 8);
                from += kParts[k].bytes;
            }
        }
        memcpy(list, f->order.p, (size_t)order * (wide ? 4 : 2));
        for (i = 0; i < order; i++) { /* never a corner that isn't there */
            uint32_t v = 0;
            memcpy(&v, list + (size_t)i * (wide ? 4 : 2), wide ? 4 : 2);
            if (v >= n)
                memset(list + (size_t)i * (wide ? 4 : 2), 0, wide ? 4 : 2);
        }
        made = (uint64_t)n * stride < UINT32_MAX ? gfx_mesh(s->g, out, n * stride, list, order, wide) : NULL;
    }
    nat_free(out);
    nat_free(list);
    return made;
}

int figure_mesh(Scene *s, Figure *f, const Program *p)
{
    uint32_t i;
    f->mesh = mesh_make(s, &f->file, p->mesh, f->bones);
    f->file.corners.p = f->file.order.p = NULL;
    if (f->shape_data && f->mesh) {
        const uint8_t *px = (const uint8_t *)f->shape_data;
        Pic *t = &f->shape_pic;
        uint32_t size = SHAPES;
        f->first = 1;
        for (i = 0; i < p->n[0]; i++) {
            if (p->c[0][i].engine == E_SHAPE_COUNT)
                f->first = 0; /* the newer of the shader's two ways: the count and the scale by themselves */
            if (p->c[0][i].engine == E_SHAPE_OFFSETS && p->c[0][i].count)
                size = p->c[0][i].count;
        }
        for (i = 0; i < f->shapes && f->first + i < size && f->first + i <= SHAPES; i++)
            f->offset[f->first + i] = (float)((double)i * f->shaped - 1); /* corners count from 1 */
        if (f->first)
            f->offset[0] = (float)f->shapes;
        t->tex = gfx_texture(s->g, f->shape_side, f->shape_side, GFX_RGBA16S, &px, 1, 0);
        t->w = t->h = f->shape_side;
        t->res[0] = t->res[1] = t->res[2] = t->res[3] = (float)f->shape_side;
        t->mips = 1;
        t->how = GFX_POINT | GFX_CLAMP;
        if (!t->tex)
            return 0;
    }
    nat_free(f->shape_data);
    f->shape_data = NULL;
    return f->mesh != NULL;
}

void figure_close(Figure *f)
{
    if (!f)
        return;
    gfx_mesh_free(f->mesh);
    gfx_drop(f->shape_pic.tex);
    nat_free(f->shape_data);
    f->mesh = NULL;
    f->shape_pic.tex = NULL;
    f->shape_data = NULL;
}

/* ---- where the bones are ---- */

static double remains(double x, double n) { return x - n * nat_floor(x / n); }

/* After a setting changed: an animation goes on from where it is, faster or slower. */
void figure_settings(const Scene *s, Figure *f)
{
    uint32_t i;
    for (i = 0; i < f->plays; i++) {
        Playing *p = &f->play[i];
        if (p->rate == p->was_rate)
            continue;
        p->from += (s->time - p->since) * p->was_rate;
        p->since = s->time;
        p->was_rate = p->rate;
    }
}

int figure_layer(Figure *f, uint32_t i, FigureLayer *o)
{
    Playing *p = &f->play[i];
    if (i >= f->plays)
        return 0;
    o->blend = &p->blend;
    o->shown = &p->shown;
    o->additive = &p->additive;
    o->fps = p->motion ? p->motion->fps : 0;
    o->length = p->motion ? p->motion->length : 0;
    o->mode = p->motion ? p->motion->mode : ANIM_LOOP;
    return 1;
}

void figure_clock(Figure *f, uint32_t i, double at, double since, double rate, double paused)
{
    if (i >= f->plays)
        return;
    f->play[i].from = at;
    f->play[i].since = since;
    f->play[i].rate = f->play[i].was_rate = (float)rate;
    f->play[i].paused = paused;
}

/* Each layer's place in its animation, in frames. 0: nothing moved since the last time. */
static int clocks(Scene *s, Figure *f)
{
    uint32_t i;
    int moved = !f->posed;
    for (i = 0; i < f->plays; i++) {
        Playing *p = &f->play[i];
        const Motion *m = p->motion;
        double at, n, frame = 0, weight = p->blend < 0 ? 0 : p->blend > 1 ? 1 : p->blend;
        int on = p->shown != 0 && m && weight > 0;
        if (on && m->length) {
            at = (p->paused >= 0 ? p->paused : p->from + (s->time - p->since) * p->rate) * m->fps;
            n = m->length;
            at = at > 0 ? at : 0;
            if (m->mode == ANIM_SINGLE) {
                frame = at < n ? at : n;
            } else if (m->mode == ANIM_MIRROR) {
                frame = remains(at, 2 * n);
                frame = frame > n ? 2 * n - frame : frame;
            } else {
                frame = remains(at, n);
            }
            frame = frame > 0 ? frame < n ? frame : n : 0; /* a script may set the clock to anything */
        }
        moved |= on != p->on || (on && (frame != p->frame || weight != p->weight));
        p->on = on;
        p->frame = frame;
        p->weight = weight;
    }
    f->posed = 1;
    return moved;
}

static double dot4(const float *a, const float *b) { return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2] + (double)a[3] * b[3]; }

static void unit4(float *q)
{
    double l = nat_sqrt(dot4(q, q));
    int i;
    for (i = 0; l > 0 && i < 4; i++)
        q[i] = (float)(q[i] / l);
}

static void one_frame(const Track *t, uint32_t frame, float *o)
{
    const float *from = t->moving + (size_t)frame * t->count;
    int k;
    for (k = 0; k < POSE; k++)
        o[k] = t->moves >> k & 1 ? *from++ : t->still[k];
}

static const uint8_t kStraight[6] = { 0, 1, 2, 7, 8, 9 }; /* position and scale; the rest is the turn */

/* A track between two of its frames: the turn too is blended straight and made unit length, the shorter way round. */
static void track_pose(const Track *t, double f, float *o)
{
    float b[POSE];
    uint32_t a;
    double w;
    int k, sign;
    if (!t->moves) {
        memcpy(o, t->still, sizeof t->still);
        return;
    }
    a = f > 0 ? f < t->last ? (uint32_t)f : t->last : 0;
    one_frame(t, a, o);
    w = f - a;
    if (w == 0 || a == t->last)
        return;
    one_frame(t, a + 1, b);
    for (k = 0; k < 6; k++)
        o[kStraight[k]] = (float)(o[kStraight[k]] + ((double)b[kStraight[k]] - o[kStraight[k]]) * w);
    sign = dot4(o + 3, b + 3) < 0 ? -1 : 1;
    for (k = 3; k < 7; k++)
        o[k] = (float)(o[k] * (1 - w) + b[k] * w * sign);
    unit4(o + 3);
}

static void blend_pose(float *sum, const float *q, double w) /* sum goes toward q */
{
    double s = dot4(sum + 3, q + 3) < 0 ? -w : w;
    int k;
    for (k = 0; k < 6; k++)
        sum[kStraight[k]] = (float)(sum[kStraight[k]] + ((double)q[kStraight[k]] - sum[kStraight[k]]) * w);
    for (k = 3; k < 7; k++)
        sum[k] = (float)(sum[k] * (1 - w) + q[k] * s);
    unit4(sum + 3);
}

static void turn_by(const double *a, const double *b, double *o) /* quaternions, w x y z */
{
    o[0] = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3];
    o[1] = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2];
    o[2] = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1];
    o[3] = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
}

/* An additive layer: how far q is from the bone's own pose goes on top. */
static void add_pose(float *sum, const float *q, const float *ref, double w)
{
    double back[4], now[4], d[4], o[4], n;
    int k;
    for (k = 0; k < 6; k++)
        sum[kStraight[k]] = (float)(sum[kStraight[k]] + ((double)q[kStraight[k]] - ref[kStraight[k]]) * w);
    for (k = 0; k < 4; k++) {
        back[k] = k ? -ref[3 + k] : ref[3];
        now[k] = q[3 + k];
    }
    turn_by(back, now, d);
    for (n = d[0] < 0 ? -w : w, k = 0; k < 4; k++)
        d[k] *= n;
    d[0] += 1 - w;
    n = nat_sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + d[3] * d[3]);
    for (k = 0; k < 4; k++) {
        d[k] = n > 0 ? d[k] / n : d[k];
        now[k] = sum[3 + k];
    }
    turn_by(now, d, o);
    for (k = 0; k < 4; k++)
        sum[3 + k] = (float)o[k];
}

static void turn_matrix(double w, double x, double y, double z, const float *size, float *o)
{
    double a = size ? size[0] : 1, b = size ? size[1] : 1, c = size ? size[2] : 1;
    o[0] = (float)((1 - 2 * (y * y + z * z)) * a);
    o[1] = (float)(2 * (x * y + z * w) * a);
    o[2] = (float)(2 * (x * z - y * w) * a);
    o[4] = (float)(2 * (x * y - z * w) * b);
    o[5] = (float)((1 - 2 * (x * x + z * z)) * b);
    o[6] = (float)(2 * (y * z + x * w) * b);
    o[8] = (float)(2 * (x * z + y * w) * c);
    o[9] = (float)(2 * (y * z - x * w) * c);
    o[10] = (float)((1 - 2 * (x * x + y * y)) * c);
    o[3] = o[7] = o[11] = o[12] = o[13] = o[14] = 0;
    o[15] = 1;
}

static void pose_matrix(const float *q, float *o)
{
    turn_matrix(q[3], q[4], q[5], q[6], q + 7, o);
    memcpy(o + 12, q, 12);
}

/* Each layer in the file's order moves the pose toward its own by its blend. */
static int mixed(const Figure *f, uint32_t i, int point, const float *start, const float *ref, float *sum)
{
    uint32_t k;
    int any = 0;
    memcpy(sum, start, POSE * sizeof *sum);
    for (k = 0; k < f->plays; k++) {
        const Playing *p = &f->play[k];
        const Track *t = !p->on ? NULL : point ? &p->motion->point[i] : &p->motion->bone[i];
        float q[POSE];
        if (!t || !t->there)
            continue;
        track_pose(t, p->frame, q);
        if (any && ref && p->additive != 0)
            add_pose(sum, q, ref, p->weight);
        else
            blend_pose(sum, q, p->weight);
        any = 1;
    }
    return any;
}

/* ---- limbs that reach (Wallpaper Engine's solver, FINDINGS.md "Puppet IK") ---- */

static double dot3(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(const double *a, const double *b, double *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
static void less3(const double *a, const double *b, double *o)
{
    int i;
    for (i = 0; i < 3; i++)
        o[i] = a[i] - b[i];
}
static double unit3(double *a) /* the length it had */
{
    double l = nat_sqrt(dot3(a, a));
    int i;
    for (i = 0; l > 0 && i < 3; i++)
        a[i] /= l;
    return l;
}
static void along(const double *from, const double *dir, double len, double *o)
{
    int i;
    for (i = 0; i < 3; i++)
        o[i] = from[i] + dir[i] * len;
}

static void shortest_turn(const double *a, const double *b, double *q)
{
    static const double kX[3] = { 1, 0, 0 }, kY[3] = { 0, 1, 0 };
    double d = dot3(a, b), s;
    q[0] = 1;
    q[1] = q[2] = q[3] = 0;
    if (d >= 0.9999999)
        return;
    if (d < -0.9999999) {
        cross3(kX, a, q + 1);
        if (dot3(q + 1, q + 1) < 1.192093e-7)
            cross3(kY, a, q + 1);
        unit3(q + 1);
        q[0] = 0;
        return;
    }
    s = nat_sqrt(2 + 2 * d);
    cross3(a, b, q + 1);
    q[0] = s / 2;
    q[1] /= s;
    q[2] /= s;
    q[3] /= s;
}

static void between_turns(const double *a, const double *b, double t, double *q) /* along the sphere */
{
    double d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = d < 0 ? -1 : 1, x = 1 - t, y = t, n = 0;
    int k;
    d *= s;
    if (d < 0.9995) {
        double whole_s = nat_sqrt(1 - d * d), angle = nat_atan2(whole_s, d), c;
        nat_sincos((1 - t) * angle, &x, &c);
        nat_sincos(t * angle, &y, &c);
        x /= whole_s;
        y /= whole_s;
    }
    for (k = 0; k < 4; k++) {
        q[k] = a[k] * x + b[k] * y * s;
        n += q[k] * q[k];
    }
    n = nat_sqrt(n);
    for (k = 0; n > 0 && k < 4; k++)
        q[k] /= n;
}

static void place(const float *m, double *o)
{
    o[0] = m[12];
    o[1] = m[13];
    o[2] = m[14];
}

/* A joint's direction kept within how far its bone may turn from its parent's, seen from the front. */
static void limited(const Figure *f, const Limb *l, uint32_t j, double *d)
{
    const Bone *b = &f->bone[l->bone[j]];
    double from[3], p[3], a, c = 0, sn, cs, x;
    uint32_t k;
    if (!b->limited || b->parent < 0)
        return;
    place(f->world + b->parent * 16, from);
    for (k = 0; k < l->n; k++)
        if (l->bone[k] == b->parent)
            memcpy(from, f->joint[k], sizeof from);
    less3(f->joint[j], from, p);
    if (p[0] == 0 && p[1] == 0)
        return;
    a = nat_atan2(p[0] * d[1] - p[1] * d[0], p[0] * d[0] + p[1] * d[1]);
    if (a < b->limit.min)
        c = b->limit.min - a;
    if (a > b->limit.max) {
        double c2 = b->limit.max - a;
        if (c == 0 || (c2 < 0 ? -c2 : c2) < (c < 0 ? -c : c))
            c = c2;
    }
    if (c == 0)
        return;
    nat_sincos(c, &sn, &cs);
    x = d[0] * cs - d[1] * sn;
    d[1] = d[0] * sn + d[1] * cs;
    d[0] = x;
}

static void point_place(const Figure *f, int32_t i, float *m)
{
    float sum[POSE];
    if (mixed(f, (uint32_t)i, 1, f->point[i].start, NULL, sum))
        pose_matrix(sum, m);
    else
        memcpy(m, f->point[i].rest, sizeof f->point[i].rest);
}

/* One pass from the goal to the root, each joint kept its bone's length from the next. */
static void inward(Figure *f, const Limb *l, const double *goal, const double *bend)
{
    double (*p)[3] = f->joint, dir[3], pole[3] = { 0, 0, 0 }, side[3], d[3], dist, passed = 0, k, pp, nn;
    uint32_t j;
    int i;
    less3(goal, p[0], dir);
    dist = unit3(dir);
    if (bend) {
        less3(bend, goal, pole);
        k = dot3(pole, dir);
        for (i = 0; i < 3; i++)
            pole[i] -= dir[i] * k;
    }
    memcpy(p[l->n - 1], goal, sizeof *p);
    if (dist >= l->total) { /* out of reach: straight toward it */
        for (j = l->n - 1; j >= 1; j--)
            along(p[j], dir, -l->len[j], p[j - 1]);
        return;
    }
    cross3(dir, pole, side);
    nn = dot3(side, side);
    pp = dot3(pole, pole);
    unit3(side);
    for (j = l->n - 1; j >= 1; j--) {
        less3(p[j - 1], p[j], d);
        if (j >= 2) {
            for (i = 0; i < 3; i++)
                d[i] = -d[i];
            unit3(d);
            limited(f, l, j - 1, d);
            for (i = 0; i < 3; i++)
                d[i] = -d[i];
        }
        if (j == l->n - 1 || passed + l->len[j] < l->total * 0.5) { /* bent within the plane of the goal and the bend point */
            k = pp > 0.01 && nn > 0 ? dot3(d, side) : 0;
            for (i = 0; i < 3; i++)
                d[i] -= side[i] * k;
            k = dot3(pole, d);
            for (i = 0; k < 0 && i < 3; i++)
                d[i] -= pole[i] * 2 * k; /* its own step: the bend point's offset is not made unit length */
        }
        unit3(d);
        along(p[j], d, l->len[j], p[j - 1]);
        passed += l->len[j];
    }
}

static void reach(Figure *f, const Limb *l, uint8_t *changed)
{
    const Bone *e = &f->bone[l->bone[l->n - 1]];
    double (*p)[3] = f->joint, goal[3], bend[3], root[3], d[3], q[4];
    float goal_m[16], m[16], end[16];
    uint32_t j, n = l->n;
    int round, i, k;
    for (j = 0; j < n; j++) {
        memcpy(f->before + j * 16, f->world + l->bone[j] * 16, sizeof m);
        place(f->before + j * 16, p[j]);
    }
    memcpy(root, p[0], sizeof root);
    memcpy(goal, p[n - 1], sizeof goal);
    if (e->goal >= 0) {
        point_place(f, e->goal, goal_m);
        place(goal_m, goal);
    }
    if (e->pole >= 0) {
        point_place(f, e->pole, m);
        place(m, bend);
    }
    for (round = 0; round < ROUNDS; round++) {
        inward(f, l, goal, e->pole >= 0 ? bend : NULL);
        if (f->bone[l->bone[0]].parent >= 0) /* a limb of the body stays on it */
            memcpy(p[0], root, sizeof root);
        for (j = 0; j + 1 < n; j++) { /* and back out */
            less3(p[j + 1], p[j], d);
            unit3(d);
            if (j)
                limited(f, l, j, d);
            along(p[j], d, l->len[j + 1], p[j + 1]);
        }
        less3(p[n - 1], goal, d);
        if (e->goal < 0 || dot3(d, d) <= 0.1)
            break;
    }
    for (j = 0; j + 1 < n; j++) { /* each bone turns to point at its child's new place */
        float *w = f->world + l->bone[j] * 16;
        double a[3], b[3];
        place(f->before + (j + 1) * 16, a);
        place(f->before + j * 16, b);
        less3(a, b, a);
        less3(p[j + 1], p[j], b);
        unit3(a);
        unit3(b);
        shortest_turn(a, b, q);
        turn_matrix(q[0], q[1], q[2], q[3], NULL, m);
        mul4(w, m, f->before + j * 16);
        for (i = 0; i < 3; i++)
            w[12 + i] = (float)p[j][i];
        changed[l->bone[j]] = 1;
    }
    if (e->goal >= 0 && !e->free_end) { /* the last bone turns as the goal does */
        double far;
        memcpy(end, kIdentity, sizeof end);
        for (i = 0; i < 3; i++) {
            double len = length3(goal_m[i * 4], goal_m[i * 4 + 1], goal_m[i * 4 + 2]);
            for (k = 0; k < 3; k++)
                end[i * 4 + k] = (float)(goal_m[i * 4 + k] / (len > 0 ? len : 1));
        }
        less3(goal, p[n - 1], d);
        far = unit3(d);
        if (e->turns && far > 1) {
            static const double kX[3] = { 1, 0, 0 };
            double look[4], own[4], t = (far - 1) / e->turn_over;
            float g[POSE];
            pose_of(end, g);
            for (i = 0; i < 4; i++)
                own[i] = g[3 + i];
            shortest_turn(kX, d, look);
            between_turns(own, look, t < 1 ? t : 1, q);
            turn_matrix(q[0], q[1], q[2], q[3], NULL, end);
        }
    } else {
        memcpy(end, f->world + l->bone[n - 2] * 16, sizeof end);
    }
    for (i = 0; i < 3; i++)
        end[12 + i] = (float)p[n - 1][i];
    memcpy(f->world + l->bone[n - 1] * 16, end, sizeof end);
    changed[l->bone[n - 1]] = 1;
}

static void pose(Figure *f)
{
    uint32_t i;
    int c, r;
    for (i = 0; i < f->bones; i++) {
        const Bone *b = &f->bone[i];
        float sum[POSE], *local = f->local + i * 16;
        if (mixed(f, i, 0, b->start, b->ref, sum))
            pose_matrix(sum, local);
        else
            memcpy(local, b->rest, sizeof b->rest);
        if (b->parent >= 0)
            mul4(f->world + i * 16, f->world + b->parent * 16, local);
        else
            memcpy(f->world + i * 16, local, sizeof b->rest);
    }
    if (f->limbs) {
        uint8_t changed[BONES] = { 0 };
        for (i = 0; i < f->limbs; i++)
            reach(f, &f->limb[i], changed);
        for (i = 0; i < f->bones; i++) { /* what hangs on a limb goes along */
            int32_t up = f->bone[i].parent;
            if (changed[i] || up < 0 || !changed[up])
                continue;
            mul4(f->world + i * 16, f->world + up * 16, f->local + i * 16);
            changed[i] = 1;
        }
    }
    for (i = 0; i < f->bones; i++) { /* from the rest place to the new one: 4 rows of 3 */
        float m[16], *o = f->out + i * 12;
        mul4(m, f->world + i * 16, f->bone[i].back);
        for (c = 0; c < 4; c++)
            for (r = 0; r < 3; r++)
                o[c * 3 + r] = m[c * 4 + r];
    }
}

static void shape_weights(Figure *f)
{
    uint32_t i, k;
    float *w = f->weight + f->first;
    memset(f->weight, 0, sizeof f->weight);
    for (i = 0; i < f->plays; i++) {
        const Playing *p = &f->play[i];
        for (k = 0; p->on && k < f->shapes; k++) {
            const Weights *t = &p->motion->shape[k];
            uint32_t a;
            double v;
            if (!t->frames)
                continue;
            a = p->frame < t->frames - 1 ? (uint32_t)p->frame : t->frames - 1;
            v = t->weight[a];
            if (a + 1 < t->frames)
                v += ((double)t->weight[a + 1] - v) * (p->frame - a);
            w[k] = (float)(w[k] + (p->additive != 0 ? v : v - w[k]) * p->weight);
        }
    }
    if (f->first)
        f->weight[0] = f->shape_scale;
}

const float *figure_pose(Scene *s, Figure *f)
{
    if (clocks(s, f)) {
        if (f->bones)
            pose(f);
        if (f->shapes)
            shape_weights(f);
    }
    return f->out;
}

int32_t figure_spot(const Figure *f, const char *name, size_t n)
{
    uint32_t i;
    for (i = 0; i < f->spots; i++)
        if (f->spot[i].name.n == n && !memcmp(f->spot[i].name.p, name, n))
            return (int32_t)i;
    return -1;
}

int figure_spot_place(Scene *s, Figure *f, int32_t spot, float m[16])
{
    if (spot < 0 || (uint32_t)spot >= f->spots || f->spot[spot].bone >= f->bones)
        return 0;
    figure_pose(s, f);
    mul4(m, f->world + (size_t)f->spot[spot].bone * 16, f->spot[spot].rest);
    return 1;
}

/* What its material's shader gets besides what every layer's does; the next drawing is of its mesh. */
void figure_values(Scene *s, Figure *f, Ctx *c)
{
    const struct { int16_t what; uint32_t n; const float *p; float v; } give[] = { { E_BONES, f->bones * 12, figure_pose(s, f), 0 },
        { E_SHAPE_COUNT, f->shapes ? 1 : 0, NULL, (float)f->shapes }, { E_SHAPE_SCALE, f->shapes ? 1 : 0, NULL, f->shape_scale },
        { E_SHAPE_OFFSETS, f->shapes ? SHAPES : 0, f->offset, 0 }, { E_SHAPE_WEIGHTS, f->shapes ? SHAPES : 0, f->weight, 0 } };
    uint32_t i;
    for (i = 0; i < sizeof give / sizeof *give; i++)
        if (give[i].n) {
            Over *o = &c->over[c->overs++];
            o->what = give[i].what;
            o->n = (uint16_t)give[i].n;
            o->list = give[i].p;
            o->v[0] = give[i].v;
        }
    if (f->shapes)
        c->tex[5] = &f->shape_pic;
    s->mesh = f->mesh;
}
