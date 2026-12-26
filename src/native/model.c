/* model.c - 3D scenes: the camera and its path, and models with their meshes. As src/scene/models.js, whose
 * comments say where each rule was read or measured. */
#include "scene.h"
#include <string.h>

#define PI 3.14159265358979323846

static double dot3(const float *a, const float *b) { return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2]; }

static void of_length_1(float *v)
{
    double n = nat_sqrt(dot3(v, v));
    int i;
    for (i = 0; i < 3; i++)
        v[i] = (float)(v[i] / (n > 0 ? n : 1));
}

static void cross(const float *a, const float *b, float *o)
{
    o[0] = (float)((double)a[1] * b[2] - (double)a[2] * b[1]);
    o[1] = (float)((double)a[2] * b[0] - (double)a[0] * b[2]);
    o[2] = (float)((double)a[0] * b[1] - (double)a[1] * b[0]);
}

/* ---- which way particles face ---- */

/* As Wallpaper Engine works it out (0x140202EF0; FINDINGS.md "Which way a sprite faces"). */
void faces(const Scene *s, const Facing *f, const float *m, float (*o)[3])
{
    static const float kUp[3] = { 0, 1, 0 }, kRight[3] = { 1, 0, 0 }, kAhead[3] = { 0, 0, -1 };
    const float *look = s->deep ? s->shot.ahead : kAhead;
    float a[3], up[3], to[3], side[3];
    int i, j;
    memcpy(a, f->axis, sizeof a);
    if (dot3(a, a) == 0)
        memcpy(a, kUp, sizeof a);
    of_length_1(a);
    if (f->how == 2) {
        side[0] = a[2];
        side[1] = 0;
        side[2] = -a[0];
        if (dot3(side, side) == 0)
            memcpy(side, kRight, sizeof side);
        of_length_1(side);
        cross(a, side, up);
        of_length_1(up);
        memcpy(to, a, sizeof to);
    } else {
        memcpy(up, f->how == 1 && !f->world ? a : f->how == 0 && f->world && s->deep ? s->shot.up : kUp, sizeof up);
        for (i = 0; i < 3; i++)
            to[i] = -look[i];
    }
    if (!f->world) { /* the layer turns it */
        float *const v[2] = { up, to };
        for (j = 0; j < (f->how == 2 ? 2 : 1); j++) {
            float w[3];
            for (i = 0; i < 3; i++)
                w[i] = v[j][0] * m[i] + v[j][1] * m[4 + i] + v[j][2] * m[8 + i];
            memcpy(v[j], w, sizeof w);
        }
    }
    if (f->how == 1) {
        cross(look, up, side);
        cross(side, up, to);
    } else if (f->how == 0) {
        double k = dot3(up, to);
        for (i = 0; i < 3; i++)
            up[i] -= (float)(to[i] * k);
    }
    for (i = 0; i < 3; i++) { /* back into the layer's space, where the particles are */
        o[1][i] = (float)dot3(m + i * 4, up);
        o[2][i] = (float)dot3(m + i * 4, to);
    }
    cross(o[1], o[2], o[0]);
    for (i = 0; i < 3; i++)
        of_length_1(o[i]);
}

/* ---- the camera ---- */

typedef struct { double at; float eye[3], center[3], up[3]; } Key;
typedef struct { double length; Key *key; uint32_t keys; } PathShot;
struct Path { PathShot *shot; uint32_t shots, now, k; double t, end; }; /* the shot, the key in it, the time in it, and when this step ends */

/* The camera's path: shots, each with places it goes through. Those marked "disabled" are left out. */
void path_open(Scene *s, Ref camera)
{
    Ref list, file = item(in(camera, "paths"), 0);
    char *name = text_of(s, file);
    uint32_t i, k, n;
    Path *p;
    if (!name)
        return;
    list = in(scene_json(s, name), "paths");
    n = length_of(list);
    p = n ? keep(s, sizeof *p) : NULL;
    if (!p || !(p->shot = keep(s, n * sizeof *p->shot)))
        return;
    for (i = 0; i < n; i++) {
        Ref o = item(list, i), keys = in(o, "transforms");
        PathShot *q = &p->shot[p->shots];
        uint32_t m = length_of(keys), all = 0, at = 0;
        if (truth(value(s, in(o, "disabled")), 0))
            continue;
        q->length = number(value(s, in(o, "duration")), 0);
        q->key = keep(s, (m + 1) * sizeof *q->key);
        if (!q->key)
            return;
        for (k = 0; k < m; k++)
            all += !truth(value(s, in(item(keys, k), "disabled")), 0);
        for (k = 0; k < m; k++) {
            Ref x = item(keys, k), t = value(s, in(x, "timestamp"));
            Key *e = &q->key[at];
            if (truth(value(s, in(x, "disabled")), 0))
                continue;
            e->at = type_of(t) == JS_NUMBER ? number(t, 0) : at ? (double)at / (all - 1) * q->length : 0;
            numbers(value(s, in(x, "eye")), e->eye, 3);
            numbers(value(s, in(x, "center")), e->center, 3);
            numbers(value(s, in(x, "up")), e->up, 3);
            at++;
        }
        q->keys = at;
        p->shots++;
    }
    if (p->shots && p->shot[0].keys)
        s->path = p;
}

/* Between two places: a curve whose slope at both ends is half the way between them. */
static void between(const float *a, const float *b, double t, float *o)
{
    double t2 = t * t, t3 = t2 * t, h0 = 2 * t3 - 3 * t2 + 1, h1 = 3 * t2 - 2 * t3, m = (t3 - 2 * t2 + t) + (t3 - t2);
    int i;
    for (i = 0; i < 3; i++)
        o[i] = (float)(h0 * a[i] + m * 0.5 * ((double)b[i] - a[i]) + h1 * b[i]);
}

static void on_path(Path *p, float *eye, float *center, float *up)
{
    const PathShot *q = &p->shot[p->now];
    const Key *a = &q->key[p->k], *b = p->k + 1 < q->keys ? a + 1 : NULL;
    if (p->t >= a->at && b) {
        double t = b->at > a->at || b->at < a->at ? (p->t - a->at) / (b->at - a->at) : 0;
        p->end = b->at;
        between(a->eye, b->eye, t, eye);
        between(a->center, b->center, t, center);
        between(a->up, b->up, t, up);
        return;
    }
    p->end = p->t >= a->at ? q->length - a->at : a->at + (b ? b->at : 0);
    memcpy(eye, a->eye, sizeof a->eye);
    memcpy(center, a->center, sizeof a->center);
    memcpy(up, a->up, sizeof a->up);
}

/* After a frame: on by its seconds. A shot without places holds what the scene's own camera shows. */
void path_step(Scene *s, double dt)
{
    Path *p = s->path;
    const PathShot *q;
    if (!p)
        return;
    q = &p->shot[p->now];
    p->t += dt;
    if (p->t <= p->end)
        return;
    if (p->k + 1 < q->keys && q->length > q->key[p->k + 1].at) {
        p->k++;
        return;
    }
    p->now = (p->now + 1) % p->shots;
    p->k = 0;
    p->t = 0;
}

/* For one chosen moment: played in steps of 1/30 second. */
void path_at(Scene *s, double t)
{
    float none[3];
    uint32_t n = t > 0 && t < 1e5 ? (uint32_t)nat_floor(t * 30) : 0;
    if (!s->path)
        return;
    s->path->now = s->path->k = 0;
    s->path->t = 0;
    while (n--) {
        if (s->path->shot[s->path->now].keys)
            on_path(s->path, none, none, none);
        else
            s->path->end = 0;
        path_step(s, 1 / 30.0);
    }
}

/* Where the view is from this frame, and its matrices. Depth runs from 0 to 1. */
void camera_frame(Scene *s)
{
    static const float kUp[3] = { 0, 1, 0 };
    Shot *c = &s->shot;
    float center[3], up[3], proj[16], view[16], turned[16];
    double x[3], fov = s->general.fov3, near_ = s->general.near_, far_ = s->general.far_, f, k;
    int i, j;
    memcpy(c->eye, s->eye, sizeof c->eye);
    memcpy(center, s->center, sizeof center);
    memcpy(up, s->up, sizeof up);
    if (!s->deep) { /* a flat scene's models are seen through its flat view, from straight ahead */
        memcpy(c->ahead, s->ahead, sizeof c->ahead);
        memcpy(c->vp, s->proj, sizeof c->vp);
        c->at[0] = c->at[1] = 0;
        c->at[2] = 1;
        return;
    }
    if (s->cam >= 0) { /* a camera layer: from its place along its -z, its y up */
        const Node *n = &s->node[s->cam];
        for (i = 0; i < 3; i++) {
            c->eye[i] = n->m[12 + i];
            center[i] = n->m[12 + i] - n->m[8 + i];
            up[i] = n->m[4 + i];
        }
        fov = n->fov;
    } else if (s->path && s->path->shot[s->path->now].keys) {
        on_path(s->path, c->eye, center, up);
    } else if (s->path) {
        s->path->end = 0;
    }
    shake(s, 0, x);
    for (i = 0; i < 3; i++) {
        c->eye[i] += (float)x[i];
        center[i] += (float)x[i];
    }
    for (i = 0; i < 3; i++)
        c->ahead[i] = center[i] - c->eye[i];
    of_length_1(c->ahead);
    cross(c->ahead, up, c->right);
    of_length_1(c->right);
    cross(c->right, c->ahead, c->up);
    if (!(dot3(c->up, c->up) > 0))
        memcpy(c->up, kUp, sizeof kUp);
    memcpy(c->at, c->eye, sizeof c->at);
    for (i = 0; i < 3; i++) {
        view[i * 4] = c->right[i];
        view[i * 4 + 1] = c->up[i];
        view[i * 4 + 2] = -c->ahead[i];
        view[i * 4 + 3] = 0;
    }
    view[12] = (float)-dot3(c->right, c->eye);
    view[13] = (float)-dot3(c->up, c->eye);
    view[14] = (float)dot3(c->ahead, c->eye);
    view[15] = 1;
    fov = fov < 0.1 ? 0.1 : fov > 179.9 ? 179.9 : fov;
    f = 1 / nat_tan(fov * PI / 360);
    k = near_ != far_ ? 1 / (near_ - far_) : -1;
    memset(proj, 0, sizeof proj);
    proj[0] = (float)(f * s->h / s->w);
    proj[5] = (float)f;
    c->lens[0] = 1 / proj[0];
    c->lens[1] = 1 / proj[5];
    proj[10] = (float)(far_ * k);
    proj[11] = -1;
    proj[14] = (float)(near_ * far_ * k);
    mul4(c->vp, proj, view);
    /* What a floor mirrors: the world turned over in the plane y = 0, and the picture of it upside down, as the
       floor's shader reads it at its place on the screen. */
    memcpy(turned, c->vp, sizeof turned);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            if ((i == 1) != (j == 1))
                turned[i * 4 + j] = -turned[i * 4 + j];
    memcpy(c->mirror, turned, sizeof turned);
}

/* ---- models ---- */

typedef struct {
    Material *mat;
    Ref values; /* its file's own, for the scripts among them */
    GfxMesh *mesh, *bare; /* bare: only what its shadow needs */
} Piece;
struct Model {
    Piece *piece;
    uint32_t pieces;
    float box[6], casts, reflected;
    uint8_t boxed, mirrors; /* mirrors: it shows the mirrored picture itself */
};

typedef struct { Scene *s; Node *n; Model *m; Recipe *r; } Loading;

static void corners_box(Model *m, const MdlMesh *q)
{
    uint32_t i, k, n = q->stride && q->parts & 1 ? (uint32_t)(q->corners.n / q->stride) : 0;
    for (i = 0; i < n; i++) {
        float p[3];
        memcpy(p, q->corners.p + (size_t)i * q->stride, sizeof p);
        for (k = 0; k < 3; k++) {
            if (!m->boxed || p[k] < m->box[k])
                m->box[k] = p[k];
            if (!m->boxed || p[k] > m->box[3 + k])
                m->box[3 + k] = p[k];
        }
        m->boxed = 1;
    }
}

static int one_mesh(void *with, const MdlMesh *q, Bytes name)
{
    Loading *l = with;
    Scene *s = l->s;
    Recipe *r = l->r;
    Piece *p = &l->m->piece[l->m->pieces];
    char *path = keep_text(s, (const char *)name.p, name.n);
    Ref pass = item(in(scene_json(s, path ? path : ""), "passes"), 0), none = { 0 };
    uint32_t i;
    corners_box(l->m, q);
    memset(r, 0, sizeof *r);
    r->shader = text_of(s, in(pass, "shader"));
    if (!r->shader)
        return 1; /* a mesh without a material is left out */
    recipe_options(s, r, in(pass, "combos"));
    r->values[0] = in(pass, "constantshadervalues");
    r->given = 1;
    r->by_setting = in(pass, "usershadervalues");
    pictures(s, r, in(pass, "textures"), none, none);
    r->blend = blend_named(s, in(pass, "blending"), BLEND_NORMAL);
    r->corners = GFX_MESH;
    p->mat = material(s, r);
    if (!p->mat)
        return 1;
    p->values = r->values[0];
    depth_of(p->mat, pass);
    sources(s, p->mat, l->n, NULL, -1);
    for (i = 0; i < GFX_UNITS; i++)
        if (p->mat->p->samples >> i & 1 && p->mat->from[i].kind == FROM_MIRROR)
            {
            l->m->mirrors = 1;
            s->mirrors = 1;
        }
    p->mesh = mesh_make(s, q, p->mat->p->mesh, 0);
    if (!p->mesh) {
        cannot(s, "a model's mesh", l->n->name);
        return 0;
    }
    if (lights_shadow(s)) {
        p->bare = s->caster ? mesh_make(s, q, s->caster->p->mesh, 0) : NULL;
    }
    l->m->pieces++;
    return 1;
}

int model_open(Scene *s, Node *n, Recipe *r)
{
    static const float kOn = 1;
    char *path = text_of(s, value(s, in(n->o, "model")));
    double skin = number(value(s, in(n->o, "skin")), 0);
    Loading l;
    Bytes b = scene_file(s, path ? path : "");
    uint32_t count = mdl_count(b);
    if (!count) {
        cannot(s, "a model that couldn't be read", path);
        return 0;
    }
    l.s = s;
    l.n = n;
    l.r = r;
    l.m = keep(s, sizeof *l.m);
    if (!l.m || !(l.m->piece = keep(s, (size_t)count * sizeof *l.m->piece)))
        return 0;
    n->model = l.m; /* also half made, so that it is let go of */
    tie(s, in(n->o, "castshadow"), V_BOOL, 1, &l.m->casts, &kOn, NULL);
    tie(s, in(n->o, "reflected"), V_BOOL, 1, &l.m->reflected, &kOn, NULL);
    if (!mdl_meshes(b, skin >= 1 && skin < 1e6 ? (uint32_t)skin : 0, one_mesh, &l)) {
        cannot(s, "a model that couldn't be read", path);
        return 0;
    }
    return l.m->pieces != 0;
}

void model_close(Model *m)
{
    uint32_t i;
    for (i = 0; m && i < m->pieces; i++) {
        gfx_mesh_free(m->piece[i].mesh);
        gfx_mesh_free(m->piece[i].bare);
        m->piece[i].mesh = m->piece[i].bare = NULL;
    }
}

const float *model_box(const Model *m) { return m->boxed ? m->box : NULL; }
int model_mirrored(const Model *m) { return m->reflected != 0 && !m->mirrors; }
int model_casts(const Model *m) { return m->casts != 0; }

Ref model_values(const Model *m, uint32_t i) { return m->piece[i].values; }

const Material *model_piece(const Model *m, uint32_t i, const GfxMesh **mesh, const GfxMesh **bare)
{
    if (i >= m->pieces)
        return NULL;
    *mesh = m->piece[i].mesh;
    *bare = m->piece[i].bare;
    return m->piece[i].mat;
}
