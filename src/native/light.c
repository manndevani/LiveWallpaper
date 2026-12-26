/* light.c - a scene's lights: what shaders are told of them, the text that lights a surface, and where each light
 * that casts shadows looks from. As sceneLights() and what is around it in src/scene/models.js, whose comments say
 * where each rule was read (docs/FINDINGS.md "Wallpaper Engine lights", "Shadows", "Lighting in Wallpaper Engine 2.9").
 *
 * Two sets of values: older shaders read up to four "point" lights (g_LightsPosition ...). The "4" shaders call
 * PerformLighting_V1, which is written into the shader here; how many lights of each kind it takes comes from the
 * scene's "lightconfig", not from counting them. */
#include "scene.h"
#include <stddef.h>
#include <string.h>

enum { L_POINT, L_SPOT, L_TUBE, L_SUN, L_KINDS, L_OLD = L_KINDS };
enum { SLOTS = 15, SHADOWS = 3, CLUSTER = 32, SQUARE = 1024 }; /* SQUARE: a light's part of the shadow picture, "ultra" */
static const char *const kKind[] = { "lpoint", "lspot", "ltube", "ldirectional", "point" };
#define PI 3.14159265358979323846
/* How much a light's shadow is moved toward it, so that a surface doesn't shadow itself. */
#define BIAS 0.0005f
#define POINT_BIAS 0.00333f
#define POINT_VIEW 91.2 /* degrees each of a point light's six pictures shows */

struct Light {
    uint8_t kind;
    float radius, exponent, inner, outer, size, penumbra, casts, far_[3];
};

struct Lights {
    uint32_t slots[L_KINDS], shadows[L_KINDS]; /* a tube never casts one */
    /* what the shaders read; kNames says under which name */
    float position[12], radius[16], premultiplied[12];
    float origin[CLUSTER * 4], color[CLUSTER * 4], direction[CLUSTER * 4], extra[CLUSTER * 4], counts[4];
    float look[2 * SHADOWS][16], place[2 * SHADOWS][4], face[2 * SHADOWS][4];
    float sun_color[SLOTS][4], sun_direction[SLOTS][4], sun_look[3 * SHADOWS][16], sun_place[3 * SHADOWS][4];
    Caster caster[6 * SHADOWS + SHADOWS + 3 * SHADOWS];
    uint32_t casters, used; /* used: of the cluster lists */
};
#define L(f, n) { offsetof(Lights, f), n }
static const struct { const char *name; struct { uint32_t at, n; } of; } kNames[] = {
    { "g_LightsPosition", L(position, 12) }, { "g_LightsColorRadius", L(radius, 16) }, { "g_LightsColorPremultiplied", L(premultiplied, 12) },
    { "g_LCluster_Origin", L(origin, CLUSTER * 4) }, { "g_LCluster_Color", L(color, CLUSTER * 4) }, { "g_LCluster_Direction", L(direction, CLUSTER * 4) },
    { "g_LCluster_Extra", L(extra, CLUSTER * 4) }, { "g_LCluster_Counts", L(counts, 4) }, { "g_LCluster_Projection", L(look, 2 * SHADOWS * 16) },
    { "g_LCluster_ProjectionTransform", L(place, 2 * SHADOWS * 4) }, { "g_LCluster_PointProjection", L(face, 2 * SHADOWS * 4) },
    { "g_LDirectional_Color", L(sun_color, SLOTS * 4) }, { "g_LDirectional_Direction", L(sun_direction, SLOTS * 4) },
    { "g_LFeature_ShadowProjection", L(sun_look, 3 * SHADOWS * 16) }, { "g_LFeature_ShadowProjectionTransform", L(sun_place, 3 * SHADOWS * 4) } };
#undef L

int light_named(Bytes name)
{
    int i;
    for (i = 0; i < (int)(sizeof kNames / sizeof *kNames); i++)
        if (name.n == strlen(kNames[i].name) && !memcmp(name.p, kNames[i].name, name.n))
            return i;
    return -1;
}

const float *light_values(const Scene *s, int i, uint32_t *n)
{
    *n = s->lights ? kNames[i].of.n : 0;
    return s->lights ? (const float *)(const void *)((const uint8_t *)s->lights + kNames[i].of.at) : NULL;
}

/* ---- loading ---- */

int lights_open(Scene *s)
{
    static const char *const kCount[L_KINDS] = { "point", "spot", "tube", "directional" }, *const kShadow[L_KINDS] = { "pointshadow", "spotshadow", NULL, "directionalshadow" };
    Ref c = value(s, in(in(s->scene, "general"), "lightconfig"));
    Lights *l = s->lights = keep(s, sizeof *l);
    int i;
    if (!l)
        return 0;
    for (i = 0; i < L_KINDS; i++) {
        double n = number(value(s, in(c, kCount[i])), 0), k = kShadow[i] ? number(value(s, in(c, kShadow[i])), 0) : 0;
        l->slots[i] = n >= 1 ? n < SLOTS ? (uint32_t)n : SLOTS : 0;
        l->shadows[i] = k >= 1 && k < 1e9 ? (uint32_t)k & SHADOWS : 0;
        if (l->shadows[i] > l->slots[i])
            l->shadows[i] = l->slots[i];
    }
    return 1;
}

int light_open(Scene *s, Node *n, const char *kind)
{
    static const struct { const char *name; uint16_t at; uint8_t kind; float def; } kField[] = {
        { "radius", offsetof(Light, radius), V_NUM, 1 }, { "exponent", offsetof(Light, exponent), V_NUM, 2 }, { "innercone", offsetof(Light, inner), V_NUM, 20 },
        { "outercone", offsetof(Light, outer), V_NUM, 30 }, { "lightsourcesize", offsetof(Light, size), V_NUM, 0 }, { "penumbra", offsetof(Light, penumbra), V_NUM, 0 },
        { "castshadow", offsetof(Light, casts), V_BOOL, 0 }, { "cascadedistance0", offsetof(Light, far_), V_NUM, 0 },
        { "cascadedistance1", offsetof(Light, far_) + 4, V_NUM, 0 }, { "cascadedistance2", offsetof(Light, far_) + 8, V_NUM, 0 } };
    Light *l;
    uint32_t i, k;
    for (k = 0; k < sizeof kKind / sizeof *kKind && !text_is(kKind[k], kind); k++)
        ;
    if (k == sizeof kKind / sizeof *kKind)
        return 0;
    l = keep(s, sizeof *l);
    if (!l)
        return 0;
    l->kind = (uint8_t)k;
    for (i = 0; i < sizeof kField / sizeof *kField; i++)
        tie(s, in(n->o, kField[i].name), kField[i].kind, 1, (uint8_t *)l + kField[i].at, &kField[i].def, NULL);
    n->light = l;
    return 1;
}

int lights_shadow(const Scene *s) { return s->lights && s->lights->shadows[L_POINT] + s->lights->shadows[L_SPOT] + s->lights->shadows[L_SUN] != 0; }

/* ---- the text that lights a surface ----
 * Point and spot lights share one list, tubes follow it, suns have their own. Each light is four vec4s: its place and
 * radius; its colour and exponent; its axis (a tube: its far end) and the cone's scale; the cone's offset, 1 with a
 * shadow (5 a spot light's), the shadow's number and the penumbra. */

static void lines(Str *o, const char *const *l, uint32_t a, uint32_t b, uint32_t c) /* %a, %b and %c are the numbers */
{
    for (; *l; l++) {
        const char *p = *l, *q;
        for (q = p; *q; q++)
            if (*q == '%') {
                str_add(o, p, (size_t)(q - p));
                str_int(o, (int32_t)(q[1] == 'a' ? a : q[1] == 'b' ? b : c));
                p = ++q + 1;
            }
        str_add(o, p, (size_t)(q - p));
        str_z(o, "\n");
    }
}

static void light_text(const Lights *l, int puppet, Str *o)
{
    static const char *const kLists[] = { "#ifndef LEGACY_CLUSTER_LIGHTS", "uniform vec4 g_LCluster_Origin[%a];", "uniform vec4 g_LCluster_Color[%a];",
        "uniform vec4 g_LCluster_Direction[%a];", "uniform vec4 g_LCluster_Extra[%a];", "uniform vec4 g_LCluster_Counts;", "#endif",
        "uniform mat4 g_LCluster_Projection[%b];", "uniform vec4 g_LCluster_ProjectionTransform[%b];", "uniform vec4 g_LCluster_PointProjection[%b];", NULL };
    static const char *const kSuns[] = { "uniform vec4 g_LDirectional_Color[%a];", "uniform vec4 g_LDirectional_Direction[%a];", NULL };
    static const char *const kSunShadows[] = { "uniform mat4 g_LFeature_ShadowProjection[%a];", "uniform vec4 g_LFeature_ShadowProjectionTransform[%a];",
        "uniform vec4 g_LFeature_ShadowParams[%a];", NULL };
    static const char *const kPuppet[] = { "vec3 PerformLighting_V1(vec3 worldPos, vec3 inputShadowWorldPos, float shadowReceiverBias, vec3 color, vec3 normal, vec3 viewVector, vec3 specularTint, vec3 ambient, float roughness, float metallic) {",
        "  vec3 shadowPos = inputShadowWorldPos;", "  float back = shadowReceiverBias;", NULL }; /* the shadow is looked up nearer to the light */
    static const char *const kPlain[] = { "vec3 PerformLighting_V1(vec3 worldPos, vec3 color, vec3 normal, vec3 viewVector, vec3 specularTint, vec3 ambient, float roughness, float metallic) {",
        "  vec3 shadowPos = worldPos;", "  float back = 0.0;", NULL };
    static const char *const kLoop[] = { "  vec3 light = CAST3(0.0), none = CAST3(0.0);", "  vec2 noisePos = CAST2(0.0);", "  int k, lights = int(g_LCluster_Counts.x), tubes = int(g_LCluster_Counts.y);",
        "  for (k = 0; k < lights; k++) {", "    vec4 o = g_LCluster_Origin[k], c = g_LCluster_Color[k], d = g_LCluster_Direction[k], e = g_LCluster_Extra[k];",
        "    vec3 delta = o.xyz - worldPos;", "    float cone = smoothstep(0.0, 1.0, -dot(normalize(delta), d.xyz) * d.w + e.x);", "    float shadow = 1.0;", NULL };
    static const char *const kLoopShadow[] = { "    if (e.y > 0.5) {", "      int p = int(e.z);", "      vec3 at = shadowPos + normalize(o.xyz - shadowPos) * back;", "      if (e.y > 3.5) {",
        "        vec3 q = CalculateProjectedCoords(at, g_LCluster_Projection[p]);",
        "        shadow = PerformShadowMapping(q, g_LCluster_ProjectionTransform[p], g_LCluster_PointProjection[p], e.w, noisePos, none, none);", "      } else {",
        "        vec4 r = CalculateProjectedCoordsPoint(at, o.xyz, d.xy, g_LCluster_PointProjection[p], g_LCluster_ProjectionTransform[p]);",
        "        shadow = PerformPointShadowMapping(r, g_LCluster_ProjectionTransform[p], g_LCluster_PointProjection[p], e.w, noisePos, none, none);", "      }", "    }", NULL };
    static const char *const kLoopEnd[] = { "    light += ComputePBRLightShadow(normal, delta, viewVector, color, c.rgb * cone, o.w, c.w, specularTint, ambient, roughness, metallic, shadow);", "  }",
        "  for (k = lights; k < lights + tubes; k++) {", "    vec4 o = g_LCluster_Origin[k], c = g_LCluster_Color[k];",
        "    light += ComputePBRLightShadow(normal, PointSegmentDelta(worldPos, o.xyz, g_LCluster_Direction[k].xyz), viewVector, color, c.rgb, o.w, c.w, specularTint, ambient, roughness, metallic, 1.0);",
        "  }", NULL };
    /* A sun with a shadow has three pictures of it, each larger than the one before: the first that holds the point. */
    static const char *const kSunShadow[] = { "  {", "    vec3 at = shadowPos + g_LDirectional_Direction[%a].xyz * back;",
        "    vec4 c1 = CalculateProjectedCoordsCascades(at, g_LFeature_ShadowProjection[%b]);", "    vec4 c2 = CalculateProjectedCoordsCascades(at, g_LFeature_ShadowProjection[%b + 1]);",
        "    vec4 c3 = CalculateProjectedCoordsCascades(at, g_LFeature_ShadowProjection[%b + 2]);", "    vec3 q = mix(mix(c1.xyz, c2.xyz, c1.w), c3.xyz, c2.w);",
        "    int p = c2.w >= 0.5 ? %b + 2 : c1.w >= 0.5 ? %b + 1 : %b;",
        "    float shadow = max(c3.w, PerformDirectionalShadowMapping(q, g_LFeature_ShadowProjectionTransform[p], g_LFeature_ShadowParams[p], noisePos, none, none));",
        "    shadow = mix(shadow, 1.0, c2.w * CalculateLastShadowCascadeFade(c3.xy));",
        "    light += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[%a].xyz, viewVector, color, g_LDirectional_Color[%a].rgb, specularTint, ambient, roughness, metallic, shadow);",
        "  }", NULL };
    static const char *const kSun[] = { "  light += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[%a].xyz, viewVector, color, g_LDirectional_Color[%a].rgb, specularTint, ambient, roughness, metallic, 1.0);", NULL };
    uint32_t both = l->shadows[L_POINT] + l->shadows[L_SPOT], suns = l->slots[L_SUN], dark = l->shadows[L_SUN], i;
    str_z(o, "\n");
    lines(o, kLists, CLUSTER, both ? both : 1, 0);
    if (suns)
        lines(o, kSuns, suns, 0, 0);
    if (dark)
        lines(o, kSunShadows, 3 * dark, 0, 0);
    lines(o, puppet ? kPuppet : kPlain, 0, 0, 0);
    lines(o, kLoop, 0, 0, 0);
    if (both)
        lines(o, kLoopShadow, 0, 0, 0);
    lines(o, kLoopEnd, 0, 0, 0);
    for (i = 0; i < suns; i++)
        lines(o, i < dark ? kSunShadow : kSun, i, 3 * i, 0);
    str_z(o, "  return light;\n}\n");
}

static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

static const char *found(const char *p, const char *e, const char *name) /* the next place this name is written */
{
    size_t n = strlen(name);
    const char *start = p;
    for (; (size_t)(e - p) >= n; p++)
        if (*p == *name && !memcmp(p, name, n) && (p == start || !letter(p[-1])) && (p + n == e || !letter(p[n])))
            return p;
    return NULL;
}

static const char *matching(const char *p, const char *e, char open, char close) /* behind the bracket that ends the one that starts here */
{
    int depth = 0;
    for (; p < e; p++)
        if (*p == open)
            depth++;
        else if (*p == close && --depth == 0)
            return p + 1;
    return NULL;
}

static const char *space(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

static const char *body_end(const Str *t, const char *name) /* where the last function of this name ends, or NULL */
{
    const char *p = t->p, *e = t->p + t->n, *last = NULL;
    while ((p = found(p, e, name)) != NULL) {
        const char *q = space(p + strlen(name), e);
        p += strlen(name);
        if (q >= e || *q != '(' || (q = matching(q, e, '(', ')')) == NULL)
            continue;
        q = space(q, e);
        if (q < e && *q == '{' && (q = matching(q, e, '{', '}')) != NULL)
            last = p = q;
    }
    return last;
}

/* A copy of the shader with the light text behind the functions it uses, which are there only with LIGHTING on.
   0: it asks for no lights, or -1 for them in a way that isn't known. */
int light_into(const Scene *s, const ShaderFile *f, int puppet, ShaderFile *lit)
{
    Str text = { 0 };
    int half, asks = 0;
    memset(lit, 0, sizeof *lit);
    if (!s->lights)
        return 0;
    for (half = 0; half < 2; half++) {
        const Str *t = half ? &f->fs : &f->vs;
        asks |= found(t->p, t->p + t->n, "PerformLighting_V1") != NULL;
    }
    if (!asks)
        return 0;
    if (!found(f->fs.p, f->fs.p + f->fs.n, "SHADOW_PCSS_ACTIVE")) /* that name is in the file its light functions come from, since 2.9 */
        return -1;
    light_text(s->lights, puppet, &text);
    for (half = 0; half < 2; half++) {
        const Str *t = half ? &f->fs : &f->vs;
        Str *o = half ? &lit->fs : &lit->vs;
        const char *at = NULL;
        if (found(t->p, t->p + t->n, "PerformLighting_V1") && (at = body_end(t, "ComputePBRLightShadowInfinite")) == NULL)
            at = body_end(t, "ComputePBRLightShadow");
        at = at ? at : t->p + t->n;
        str_add(o, t->p, (size_t)(at - t->p));
        if (at < t->p + t->n) {
            str_add(o, text.p, text.n);
            str_add(o, at, t->n - (size_t)(at - t->p));
        }
    }
    half = text.bad || lit->vs.bad || lit->fs.bad;
    str_free(&text);
    if (half) {
        str_free(&lit->vs);
        str_free(&lit->fs);
        return -1;
    }
    lit->lit = 1;
    return 1;
}

/* ---- one frame ---- */

static double dot(const float *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void axis(const float *m, float *o) /* a row of a transform, of length 1 */
{
    double n = nat_sqrt((double)m[0] * m[0] + (double)m[1] * m[1] + (double)m[2] * m[2]);
    int i;
    for (i = 0; i < 3; i++)
        o[i] = (float)(m[i] / (n > 0 ? n : 1));
}

/* A square view, f = 1 / tan(half of what it shows), depth 0 to 1. */
static void square_view(double f, double near_, double far_, float *m)
{
    double k = 1 / (near_ - far_);
    memset(m, 0, 16 * sizeof *m);
    m[0] = m[5] = (float)f;
    m[10] = (float)(far_ * k);
    m[11] = -1;
    m[14] = (float)(near_ * far_ * k);
}

/* From a place along an axis: the light's z and y are what goes right and up. */
static void view_along(const float x[3], const float y[3], const float z[3], const double at[3], float *m)
{
    int i;
    for (i = 0; i < 3; i++) {
        m[i * 4] = z[i];
        m[i * 4 + 1] = y[i];
        m[i * 4 + 2] = -x[i];
        m[i * 4 + 3] = 0;
    }
    m[12] = (float)-dot(z, at);
    m[13] = (float)-dot(y, at);
    m[14] = (float)dot(x, at);
    m[15] = 1;
}

static uint32_t squares(const Lights *l) { return l->shadows[L_POINT] + l->shadows[L_SPOT] + 3 * l->shadows[L_SUN]; }

int shadow_size(const Scene *s, uint32_t *w, uint32_t *h)
{
    uint32_t n = s->lights ? squares(s->lights) : 0;
    *w = SQUARE * (n < 8 ? n : 8); /* rows of at most 8192 */
    *h = SQUARE * ((n + 7) / 8);
    return n != 0;
}
const Caster *shadow_casters(const Scene *s, uint32_t *n)
{
    *n = s->lights ? s->lights->casters : 0;
    return s->lights ? s->lights->caster : NULL;
}

/* Square j of the shadow picture: its place there (from 0 to 1) and its corner in pixels. */
static void square(const Scene *s, uint32_t j, float place[4], uint32_t at[2])
{
    uint32_t w, h;
    shadow_size(s, &w, &h);
    at[0] = j % 8 * SQUARE;
    at[1] = j / 8 * SQUARE;
    place[0] = (float)((double)at[0] / w);
    place[1] = (float)((double)at[1] / h);
    place[2] = (float)((double)SQUARE / w);
    place[3] = (float)((double)SQUARE / h);
}

static void caster(Lights *l, const float *vp, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    Caster *c = &l->caster[l->casters++];
    memcpy(c->vp, vp, sizeof c->vp);
    c->x = x;
    c->y = y;
    c->w = w;
    c->h = h;
}

static void reach(const Scene *s, const Light *l, double *near_, double *far_)
{
    *near_ = !s->deep ? 1 : l->kind == L_POINT && l->size > 0.05f ? l->size : 0.05;
    *far_ = l->radius > *near_ + 0.01 ? l->radius : *near_ + 0.01;
}

/* A point light looks six ways; each picture is half its square wide and a third high. */
static void point_shadow(Scene *s, const Node *n, uint32_t j)
{
    static const struct { int8_t right[3], up[3], back[3]; } kFace[6] = { { { 0, 0, 1 }, { 0, 1, 0 }, { -1, 0, 0 } }, { { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 } },
        { { 1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 } }, { { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } }, { { -1, 0, 0 }, { 0, 1, 0 }, { 0, 0, -1 } }, { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
    Lights *l = s->lights;
    float proj[16], view[16], vp[16];
    double near_, far_;
    uint32_t at[2], i, k, w = SQUARE / 2, h = SQUARE / 3;
    reach(s, n->light, &near_, &far_);
    square_view(1 / nat_tan(POINT_VIEW * PI / 360), near_, far_, proj);
    square(s, j, l->place[j], at);
    l->face[j][0] = proj[10];
    l->face[j][1] = proj[14] - POINT_BIAS;
    l->face[j][2] = proj[11];
    l->face[j][3] = proj[15];
    for (i = 0; i < 6; i++) {
        memcpy(view, kIdentity, sizeof view);
        for (k = 0; k < 3; k++) {
            view[k * 4] = kFace[i].right[k];
            view[k * 4 + 1] = kFace[i].up[k];
            view[k * 4 + 2] = kFace[i].back[k];
            view[12] -= kFace[i].right[k] * n->m[12 + k];
            view[13] -= kFace[i].up[k] * n->m[12 + k];
            view[14] -= kFace[i].back[k] * n->m[12 + k];
        }
        mul4(vp, proj, view);
        caster(l, vp, at[0] + i % 2 * w, at[1] + i / 2 * h, w, h);
    }
}

static void spot_shadow(Scene *s, const Node *n, uint32_t j)
{
    Lights *l = s->lights;
    float x[3], y[3], z[3], proj[16], view[16], vp[16];
    double at[3], near_, far_;
    uint32_t to[2];
    int i;
    axis(n->m, x);
    axis(n->m + 4, y);
    axis(n->m + 8, z);
    for (i = 0; i < 3; i++)
        at[i] = n->m[12 + i];
    reach(s, n->light, &near_, &far_);
    square_view(1 / nat_tan(n->light->outer * PI / 180), near_, far_, proj);
    view_along(x, y, z, at, view);
    mul4(vp, proj, view);
    square(s, j, l->place[j], to);
    memcpy(l->look[j], vp, sizeof vp);
    l->look[j][14] -= BIAS;
    caster(l, vp, to[0], to[1], SQUARE, SQUARE);
}

/* A sun's three pictures: square boxes of growing size ahead of the camera, moved in whole pixels so that the
   shadows' edges don't crawl. */
static void sun_shadow(Scene *s, const Node *n, uint32_t j)
{
    Lights *l = s->lights;
    const float *c = n->light->far_;
    const double wide[3] = { c[0], c[1], c[2] }, deep[3] = { 4.0 * c[1], 4.0 * c[1], 1.5 * c[2] > 4.0 * c[1] ? 1.5 * c[2] : 4.0 * c[1] };
    float x[3], y[3], z[3];
    double f = 0;
    uint32_t i, k;
    axis(n->m, x);
    axis(n->m + 4, y);
    axis(n->m + 8, z);
    for (i = 0; i < 3; i++)
        f += s->shot.ahead[i] * (double)x[i] * 0.5;
    for (k = 0; k < 3; k++) {
        float proj[16], view[16], vp[16];
        double p[3], h = wide[k] / 2, texel = wide[k] / SQUARE, a, b, i1, i2;
        uint32_t to[2], at = 3 * j + k;
        for (i = 0; i < 3; i++)
            p[i] = i == 2 && !s->deep ? 0 : s->shot.eye[i] + (s->shot.ahead[i] - f * x[i]) * h;
        a = dot(y, p);
        b = dot(z, p);
        i1 = texel > 0 ? a / texel : 0;
        i2 = texel > 0 ? b / texel : 0;
        a = texel > 0 ? a - texel * (i1 < 0 ? -nat_floor(-i1) : nat_floor(i1)) : 0;
        b = texel > 0 ? b - texel * (i2 < 0 ? -nat_floor(-i2) : nat_floor(i2)) : 0;
        for (i = 0; i < 3; i++)
            p[i] -= y[i] * a + z[i] * b;
        view_along(x, y, z, p, view);
        memset(proj, 0, sizeof proj);
        proj[0] = proj[5] = h > 0 ? (float)(1 / h) : 1;
        proj[10] = deep[k] > 0 ? (float)(-1 / deep[k]) : -1;
        proj[14] = 0.5f;
        proj[15] = 1;
        mul4(vp, proj, view);
        square(s, l->shadows[L_POINT] + l->shadows[L_SPOT] + at, l->sun_place[at], to);
        memcpy(l->sun_look[at], vp, sizeof vp);
        l->sun_look[at][14] -= BIAS;
        caster(l, vp, to[0], to[1], SQUARE, SQUARE);
    }
}

static void put4(float *o, double a, double b, double c, double d)
{
    o[0] = (float)a;
    o[1] = (float)b;
    o[2] = (float)c;
    o[3] = (float)d;
}

static void one_light(Scene *s, const Node *n, uint32_t i, int shadow) /* i: which of its kind */
{
    Lights *l = s->lights;
    const Light *a = n->light;
    const float *m = n->m;
    double r = (double)n->color[0] * n->intensity, g = (double)n->color[1] * n->intensity, b = (double)n->color[2] * n->intensity;
    uint32_t j = a->kind == L_SPOT ? l->shadows[L_POINT] + i : i, at;
    if (a->kind == L_SUN) {
        put4(l->sun_color[i], r, g, b, 1);
        put4(l->sun_direction[i], -m[0], -m[1], -m[2], 0);
        if (shadow)
            sun_shadow(s, n, i);
        return;
    }
    if (l->used == CLUSTER)
        return;
    at = l->used++ * 4;
    put4(l->origin + at, m[12], m[13], m[14], a->radius);
    put4(l->color + at, r, g, b, a->exponent);
    put4(l->extra + at, 1, 0, 0, a->penumbra);
    if (a->kind == L_TUBE) { /* the far end is 2 along the light's x axis */
        put4(l->direction + at, 2 * m[0] + m[12], 2 * m[1] + m[13], 2 * m[2] + m[14], 0);
        l->counts[1]++;
        return;
    }
    l->counts[0]++;
    if (a->kind == L_POINT) {
        double f = 1 / nat_tan(POINT_VIEW * PI / 360);
        put4(l->direction + at, f, f, 0, 0);
        if (shadow)
            point_shadow(s, n, j);
    } else {
        double in_, out, none, scale;
        nat_sincos(a->inner * PI / 180, &none, &in_);
        nat_sincos(a->outer * PI / 180, &none, &out);
        scale = 1 / (in_ - out > 1e-4 ? in_ - out : 1e-4);
        put4(l->direction + at, m[0], m[1], m[2], scale);
        l->extra[at] = (float)(-out * scale);
        if (shadow)
            spot_shadow(s, n, j);
    }
    if (shadow) {
        l->extra[at + 1] = a->kind == L_SPOT ? 5.0f : 1.0f;
        l->extra[at + 2] = (float)j;
    }
}

/* Up to four "point" lights; one that is hidden keeps its place, black. */
static void old_lights(Scene *s)
{
    Lights *l = s->lights;
    uint32_t i, k = 0, j;
    memset(l->position, 0, sizeof l->position + sizeof l->radius + sizeof l->premultiplied);
    for (i = 0; i < s->nodes && k < 4; i++) {
        const Node *n = &s->node[i];
        float *c = &l->radius[k * 4];
        if (n->dead || !n->light || n->light->kind != L_OLD)
            continue;
        memcpy(&l->position[k * 3], n->m + 12, 3 * sizeof(float));
        c[3] = 1;
        if (n->shown)
            put4(c, (double)n->color[0] * n->intensity, (double)n->color[1] * n->intensity, (double)n->color[2] * n->intensity, n->light->radius);
        for (j = 0; j < 3; j++) /* times the radius squared; the fourth light's is spread over what is left */
            l->premultiplied[k < 3 ? k * 4 + j : j * 4 + 3] = (float)((double)c[j] * c[3] * c[3]);
        k++;
    }
}

void lights_frame(Scene *s)
{
    Lights *l = s->lights;
    uint32_t kind, i, n, casts;
    if (!l)
        return;
    old_lights(s);
    l->used = l->casters = 0;
    l->counts[0] = l->counts[1] = 0;
    memset(l->sun_color, 0, sizeof l->sun_color);
    for (kind = 0; kind < L_KINDS; kind++)
        for (n = 0, casts = 2; casts--; ) { /* those that cast shadows come first, so they get the shadows there are */
            for (i = 0; i < s->nodes && n < l->slots[kind]; i++) {
                const Node *e = &s->node[i];
                if (e->dead || !e->shown || !e->light || e->light->kind != kind)
                    continue;
                if (l->shadows[kind] && (e->light->casts != 0) != (casts != 0))
                    continue;
                one_light(s, e, n, casts && n < l->shadows[kind]);
                n++;
            }
            if (!l->shadows[kind])
                break;
        }
}
