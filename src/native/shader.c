/* shader.c - a Wallpaper Engine shader made ready for Direct3D's compiler.
 *
 * The shaders are written in a mix of GLSL's and HLSL's names, for a program that turns them into HLSL
 * itself. This does the same: its names become HLSL's (kNames), what the shader declares at its top
 * (uniform, attribute, varying) becomes constants, textures and an input and output, and the rest stays
 * as it is. Direct3D's own rules for mixing number types then apply, as the shaders' makers saw them.
 *
 * With NAT_GLES (Linux) it is made ready for OpenGL ES instead: read the same way, so the same parts of it
 * are used, and written out by glsl.c. */
#include "native.h"
#ifdef NAT_GLES
#include "glsl.h"
#endif
#include <string.h>

/* The names Wallpaper Engine gives its shaders (their list is in its program), in HLSL's words. */
static const char kNames[] =
    "#define HLSL 1\n"
    "#define HLSL_SM40 1\n"
    "#define SHADERVERSION 82\n" /* 2.9's, as in the browser player */
    "#define vec2 float2\n#define vec3 float3\n#define vec4 float4\n"
    "#define ivec2 int2\n#define ivec3 int3\n#define ivec4 int4\n"
    "#define uvec2 uint2\n#define uvec3 uint3\n#define uvec4 uint4\n"
    "#define bvec2 bool2\n#define bvec3 bool3\n#define bvec4 bool4\n"
    "#define mat2 float2x2\n#define mat3 float3x3\n#define mat4 float4x4\n#define mat4x3 float4x3\n"
    "#define lowp\n#define mediump\n#define highp\n"
    "#define mix lerp\n#define fract frac\n#define inversesqrt rsqrt\n#define dFdx ddx\n#define dFdy ddy\n"
    "#define mod(a, b) ((a)-(b)*floor((a)/(b)))\n"
    "#define matrixCompMult(a, b) ((a)*(b))\n"
    "#define lessThan(a, b) ((a)<(b))\n#define lessThanEqual(a, b) ((a)<=(b))\n"
    "#define greaterThan(a, b) ((a)>(b))\n#define greaterThanEqual(a, b) ((a)>=(b))\n"
    "#define equal(a, b) ((a)==(b))\n#define notEqual(a, b) ((a)!=(b))\n"
    "#define HINT_LOOP [loop]\n"
    "#define CASTI(a) ((int)(a))\n#define CASTU(a) ((uint)(a))\n#define CASTF(a) ((float)(a))\n"
    "#define CAST2(a) ((float2)(a))\n#define CAST3(a) ((float3)(a))\n#define CAST4(a) ((float4)(a))\n"
    "#define CAST4U(a) ((uint4)(a))\n#define CAST3X3(a) ((float3x3)(a))\n"
#ifdef NAT_GLES
    "#define sampler2DBackBuffer sampler2D\n#define sampler2DShadow sampler2DComparison\n"
    "#define DECLARE_SAMPLER2D_PARAMETER(t) sampler2D t\n#define MAKE_SAMPLER2D_ARGUMENT(t) t\n"
    "#define DECLARE_SAMPLER2D_COMPARE_PARAMETER(t) sampler2DComparison t\n#define MAKE_SAMPLER2D_COMPARE_ARGUMENT(t) t\n"
    "#define texture2D texSample2D\n#define texSample2DBackBuffer texLoad2D\n"
#else
    "#define sampler2DBackBuffer sampler2D\n#define sampler2DShadow sampler2DComparison\n"
    "#define DECLARE_SAMPLER2D_PARAMETER(t) Texture2D t, SamplerState t ## _wls\n"
    "#define MAKE_SAMPLER2D_ARGUMENT(t) t, t ## _wls\n"
    "#define DECLARE_SAMPLER2D_COMPARE_PARAMETER(t) Texture2D t, SamplerComparisonState t ## _wls\n"
    "#define MAKE_SAMPLER2D_COMPARE_ARGUMENT(t) t, t ## _wls\n"
    "#define texSample2D(t, u) t.Sample(t ## _wls, u)\n"
    "#define texture2D(t, u) t.Sample(t ## _wls, u)\n"
    "#define texSample3D(t, u) t.Sample(t ## _wls, u)\n"
    "#define texSample2DLod(t, u, l) t.SampleLevel(t ## _wls, u, l)\n"
    "#define texSample2DGrad(t, u, x, y) t.SampleGrad(t ## _wls, u, x, y)\n"
    "#define texSample2DCompare(t, u, d) t.SampleCmpLevelZero(t ## _wls, u, d)\n"
    "#define texLoad2D(t, u, r) t.Load(int3((u)*(r), 0))\n"
    "#define texSample2DBackBuffer(t, u, r) t.Load(int3((u)*(r), 0))\n"
#endif
    "#define MapTexCoordToFrameBuffer(u) (u)\n"
    "#define MapNDCToFrameBuffer(n) ((n)*float2(0.5, -0.5)+0.5)\n"
    "#define MapEffectSpaceToFrameBuffer(n) ((n)*float2(0.5, -0.5)+0.5)\n";

/* ---- reading the file ---- */

static int upto(const char *p, const char *e, const char *word) /* how long word is if the text starts with it, or 0 */
{
    int n = 0;
    while (word[n]) {
        if (p + n >= e || p[n] != word[n])
            return 0;
        n++;
    }
    return n;
}

static const char *blanks(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    return p;
}

static const char *word(const char *p, const char *e)
{
    while (p < e && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_'))
        p++;
    return p;
}

static Bytes piece(const char *p, const char *e)
{
    Bytes b;
    b.p = (const uint8_t *)p;
    b.n = (size_t)(e - p);
    return b;
}

static Bytes braces(const char *p, const char *e) /* the {...} that starts here and ends with the line's last } */
{
    Bytes none = { 0 };
    if (p >= e || *p != '{')
        return none;
    while (e > p && e[-1] != '}')
        e--;
    return e > p ? piece(p, e) : none;
}

/* The options and settings one half names; only counts them while the lists are missing.
   most: the options that were counted (with memory short, the two times can differ). */
static void details(ShaderFile *f, const Str *text, uint32_t most)
{
    const char *p = text->p, *end = p + text->n, *e, *q, *n;
    for (; p < end; p = e + 1) {
        int k;
        for (e = p; e < end && *e != '\n'; e++)
            ;
        for (q = p; q + 1 < e; q++) /* a comment anywhere on the line */
            if (q[0] == '/' && q[1] == '/' && (k = upto(n = blanks(q + 2, e), e, "[COMBO]"))) {
                Bytes b = braces(blanks(n + k, e), e);
                Js j;
                uint32_t v;
                if (!b.p || !js_open(&j, b))
                    break;
                if ((v = js_get(&j, 1, "combo")) && j.t[v].type == JS_STRING && j.t[v].len && f->option_count < most) {
                    if (f->options) {
                        ShaderOption *o = &f->options[f->option_count];
                        uint32_t d = js_get(&j, 1, "default");
                        double x = d && j.t[d].type == JS_TRUE ? 1 : js_num(&j, d, 0);
                        o->name = piece(j.text + j.t[v].at, j.text + j.t[v].at + j.t[v].len);
                        o->value = x > -2e9 && x < 2e9 ? (int32_t)x : 0;
                    }
                    f->option_count++;
                }
                js_close(&j);
                break;
            }
        q = blanks(p, e);
        if ((k = upto(q, e, "uniform")) && q + k < e && (q[k] == ' ' || q[k] == '\t')) {
            Bytes name;
            const char *t = blanks(q + k, e), *u = word(t, e);
            if (u > t && (upto(t, u, "lowp") || upto(t, u, "mediump") || upto(t, u, "highp"))) {
                t = blanks(u, e);
                u = word(t, e);
            }
            n = blanks(u, e);
            q = word(n, e);
            name = piece(n, q);
            while (q < e && *q != ';')
                q++;
            if (u > t && name.n && q < e) {
                if (f->settings) {
                    ShaderSetting *s = &f->settings[f->setting_count];
                    s->name = name;
                    q = blanks(q + 1, e);
                    if (upto(q, e, "//"))
                        s->about = braces(blanks(q + 2, e), e);
                }
                f->setting_count++;
            }
        }
    }
}

int shader_open(ShaderFile *f, const char *name, FindFile find, void *with, Str *missing)
{
    int half, ok = 1;
    uint32_t most;
    memset(f, 0, sizeof *f);
    for (half = 0; half < 2; half++) {
        Str path = { 0 };
        Bytes text = { 0 };
        str_z(&path, "shaders/");
        str_z(&path, name);
        str_z(&path, half ? ".frag" : ".vert");
        if (!path.bad)
            text = find(with, path.p, path.n);
        if (!text.p && missing && !path.bad) {
            str_add(missing, path.p, path.n);
            str_z(missing, "\n");
        }
        ok = ok && text.p && pp_include(half ? &f->fs : &f->vs, text, find, with, missing);
        str_free(&path);
        str_add(half ? &f->fs : &f->vs, "\n", 1); /* never empty */
    }
    if (ok && !f->vs.bad && !f->fs.bad) {
        details(f, &f->vs, UINT32_MAX);
        details(f, &f->fs, UINT32_MAX);
        most = f->option_count;
        f->options = nat_alloc(((size_t)f->option_count + 1) * sizeof *f->options);
        f->settings = nat_alloc(((size_t)f->setting_count + 1) * sizeof *f->settings);
        f->option_count = f->setting_count = 0;
        if (f->options && f->settings) {
            details(f, &f->vs, most);
            details(f, &f->fs, most);
            return 1;
        }
    }
    shader_close(f);
    return 0;
}

void shader_close(ShaderFile *f)
{
    str_free(&f->vs);
    str_free(&f->fs);
    nat_free(f->options);
    nat_free(f->settings);
    memset(f, 0, sizeof *f);
}

/* ---- what a half declares ---- */

typedef struct { const char *name; uint8_t type, cols, rows; } Type;
static const Type kTypes[] = {
    { "float", SV_FLOAT, 1, 1 }, { "float2", SV_FLOAT, 2, 1 }, { "float3", SV_FLOAT, 3, 1 }, { "float4", SV_FLOAT, 4, 1 },
    { "int", SV_INT, 1, 1 }, { "int2", SV_INT, 2, 1 }, { "int3", SV_INT, 3, 1 }, { "int4", SV_INT, 4, 1 },
    { "uint", SV_UINT, 1, 1 }, { "uint2", SV_UINT, 2, 1 }, { "uint3", SV_UINT, 3, 1 }, { "uint4", SV_UINT, 4, 1 },
    { "bool", SV_BOOL, 1, 1 }, { "bool2", SV_BOOL, 2, 1 }, { "bool3", SV_BOOL, 3, 1 }, { "bool4", SV_BOOL, 4, 1 },
    { "float2x2", SV_FLOAT, 2, 2 }, { "float3x3", SV_FLOAT, 3, 3 }, { "float4x4", SV_FLOAT, 4, 4 }, { "float4x3", SV_FLOAT, 3, 4 } };

static const Type *type_of(const PpTok *t)
{
    uint32_t i;
    if (t->kind == PP_NAME)
        for (i = 0; i < sizeof kTypes / sizeof *kTypes; i++)
            if (pp_is(t, kTypes[i].name))
                return &kTypes[i];
    return NULL;
}

enum { D_UNIFORM, D_INPUT, D_PASSED, D_TEXTURE };
typedef struct {
    const PpTok *name;
    const Type *type;    /* NULL: a texture, of the kind `what` */
    const PpTok *what;
    uint32_t count;      /* 0: not an array */
    uint8_t kind, used;
} Decl;

typedef struct {
    const PpText *text;
    Decl *d;
    uint32_t n, cap;
    uint8_t *drop;       /* per token: 1 leave out, 2 put "static" before it */
    int vertex, coord, front;
} Half;

static int same(const PpTok *a, const PpTok *b) { return a->len == b->len && !memcmp(a->s, b->s, a->len); }

static Decl *declared(Half *h, const PpTok *name, int kind)
{
    uint32_t i;
    for (i = 0; i < h->n; i++)
        if ((kind < 0 || h->d[i].kind == kind) && same(h->d[i].name, name))
            return &h->d[i];
    return NULL;
}

static int declare(Half *h, Decl d)
{
    if (declared(h, d.name, -1)) /* the same line twice, as after two includes */
        return 1;
    if (h->n == h->cap) {
        uint32_t cap = h->cap ? h->cap * 2 : 64;
        Decl *q = nat_alloc((size_t)cap * sizeof *q);
        if (!q)
            return 0;
        if (h->n)
            memcpy(q, h->d, (size_t)h->n * sizeof *q);
        nat_free(h->d);
        h->d = q;
        h->cap = cap;
    }
    h->d[h->n++] = d;
    return 1;
}

/* Goes over what stands outside of functions. */
static int top(Half *h)
{
    const PpTok *t = h->text->t;
    uint32_t n = h->text->n, i = 0, j, k;
    while (i < n) {
        uint32_t from = i, body = 0;
        int deep = 0, kind;
        for (j = i; j < n; j++) { /* to the ; or the end of the {} */
            if (pp_is(&t[j], "(") || pp_is(&t[j], "[")) {
                deep++;
            } else if (pp_is(&t[j], ")") || pp_is(&t[j], "]")) {
                deep--;
            } else if (pp_is(&t[j], "{")) {
                if (!body)
                    body = j;
                deep++;
            } else if (pp_is(&t[j], "}")) {
                if (!--deep && !(j + 1 < n && (pp_is(&t[j + 1], ";") || pp_is(&t[j + 1], ","))))
                    break;
            } else if (!deep && pp_is(&t[j], ";")) {
                break;
            }
        }
        i = j < n ? j + 1 : n;
        while (from < i && (pp_is(&t[from], "flat") || pp_is(&t[from], "smooth"))) /* before varying */
            h->drop[from++] = 1;
        if (from >= i)
            continue;
        kind = pp_is(&t[from], "uniform") ? D_UNIFORM : pp_is(&t[from], "attribute") ? D_INPUT : pp_is(&t[from], "varying") ? D_PASSED
             : pp_is(&t[from], "in") ? (h->vertex ? D_INPUT : D_PASSED) : pp_is(&t[from], "out") && h->vertex ? D_PASSED : -1;
        if (pp_is(&t[from], "precision")) {
            for (k = from; k < i; k++)
                h->drop[k] = 1;
        } else if (kind >= 0 && !body && from + 2 < i) {
            Decl d = { 0 };
            d.kind = (uint8_t)kind;
            d.type = type_of(&t[from + 1]);
            d.what = &t[from + 1];
            if (!d.type) {
                if (d.what->len < 7 || memcmp(d.what->s, "sampler", 7))
                    return 0; /* a type nobody knows */
                d.kind = D_TEXTURE;
            }
            for (k = from + 2; k < i && t[k].kind == PP_NAME;) {
                d.name = &t[k++];
                d.count = 0;
                if (k < i && pp_is(&t[k], "[")) {
                    uint32_t s = ++k;
                    int32_t c;
                    while (k < i && !pp_is(&t[k], "]"))
                        k++;
                    c = pp_number(&t[s], k - s);
                    if (c < 1 || c > 4096)
                        return 0;
                    d.count = (uint32_t)c;
                    k++;
                }
                while (k < i && !pp_is(&t[k], ",") && !pp_is(&t[k], ";")) /* = a default */
                    k++;
                k++;
                if (!declare(h, d))
                    return 0;
            }
            for (k = from; k < i; k++)
                h->drop[k] = 1;
        } else {
            /* A variable of the shader's own: "static", or Direct3D takes it for a constant from outside. */
            k = from + (pp_is(&t[from], "const") ? 1 : 0);
            if (k + 2 < i && type_of(&t[k]) && t[k + 1].kind == PP_NAME && !pp_is(&t[k + 2], "("))
                h->drop[from] = 2;
        }
    }
    return 1;
}

/* Which of the declared names the rest of the half uses. */
static int uses(Half *h)
{
    enum { SLOTS = 1024 };
    uint32_t i, k, *slot = nat_alloc(SLOTS * sizeof *slot), *nexts = nat_alloc(((size_t)h->n + 1) * sizeof *nexts);
    const PpTok *t = h->text->t;
    int ok = slot && nexts;
#define SLOT(a) ((a)->len * 31u + (uint8_t)(a)->s[(a)->len - 1] * 7u + (uint8_t)(a)->s[(a)->len / 2]) % SLOTS
    for (i = 0; ok && i < h->n; i++) {
        k = SLOT(h->d[i].name);
        nexts[i] = slot[k];
        slot[k] = i + 1;
    }
    for (i = 0; ok && i < h->text->n; i++) {
        if (h->drop[i] == 1 || t[i].kind != PP_NAME)
            continue;
        for (k = slot[SLOT(&t[i])]; k; k = nexts[k - 1])
            if (same(h->d[k - 1].name, &t[i]))
                h->d[k - 1].used = 1;
        if (pp_is(&t[i], "gl_FragCoord"))
            h->coord = 1;
        if (pp_is(&t[i], "gl_FrontFacing"))
            h->front = 1;
    }
#undef SLOT
    nat_free(slot);
    nat_free(nexts);
    return ok;
}

/* ---- writing HLSL ---- */

#ifndef NAT_GLES
/* Names Direct3D keeps for itself, which the shaders use for variables. */
static int taken(const PpTok *t)
{
    static const char *const kTaken[] = { "main", "sample", "point", "line", "triangle", "linear", "centroid", "pass", "technique",
        "texture", "sampler", "string", "compile", "asm", "shared", "class", "interface", "namespace", "register", "export", "stateblock" };
    uint32_t i;
    for (i = 0; i < sizeof kTaken / sizeof *kTaken; i++)
        if (pp_is(t, kTaken[i]))
            return 1;
    return 0;
}

static void tok(Str *s, const PpTok *t)
{
    if (t->kind == PP_NAME && taken(t))
        str_z(s, "wl_");
    str_add(s, t->s, t->len);
}
#endif

static void number_after(Str *s, const char *z, uint32_t v)
{
    str_z(s, z);
    str_int(s, (int32_t)v);
}

#ifndef NAT_GLES
/* inverse(mat3) is part of GLSL, and Wallpaper Engine's common_perspective.h has it for HLSL; ours can't,
   as the browser player reads the same file. */
static void inverse(Str *s, const Half *h)
{
    const PpTok *t = h->text->t;
    uint32_t i, used = 0;
    for (i = 1; i < h->text->n; i++)
        if (pp_is(&t[i], "inverse")) {
            if (type_of(&t[i - 1]))
                return; /* it has its own */
            used = 1;
        }
    if (used)
        str_z(s, "float3x3 inverse(float3x3 m) {\n"
                 "  float3 a = cross(m[1], m[2]), b = cross(m[2], m[0]), c = cross(m[0], m[1]);\n"
                 "  return transpose(float3x3(a, b, c)) / dot(m[0], a);\n}\n");
}

/* The tokens again, with the few things HLSL writes another way. */
static void write_text(Str *s, const Half *h)
{
    const PpTok *t = h->text->t;
    uint32_t n = h->text->n, i, j;
    uint8_t *close = nat_alloc((size_t)n + 1); /* 1: another ")" after this one; 2: "}" in its place */
    if (!close) {
        s->bad = 1;
        return;
    }
    for (i = 0; i < n; i++) {
        const Type *y;
        int deep = 0, commas = 0;
        if (h->drop[i] == 1)
            continue;
        if (t[i].line)
            str_z(s, "\n");
        else if (t[i].space)
            str_z(s, " ");
        else if (i && t[i].kind != PP_SIGN && t[i - 1].kind != PP_SIGN)
            str_z(s, " ");
        else if (i && t[i].kind == PP_SIGN && t[i - 1].kind == PP_SIGN && (t[i].s[0] == '-' || t[i].s[0] == '+'))
            str_z(s, " "); /* a macro's "-" before another: never "--" */
        if (h->drop[i] == 2)
            str_z(s, "static ");
        y = i + 1 < n && pp_is(&t[i + 1], "(") ? type_of(&t[i]) : NULL;
        if (!y && i + 1 < n && pp_is(&t[i + 1], "[") && type_of(&t[i])) { /* float2[3](a, b, c): { a, b, c } */
            for (j = i + 1; j < n && !pp_is(&t[j], "]"); j++)
                ;
            if (j + 1 < n && pp_is(&t[j + 1], "(")) {
                for (i = ++j; j < n; j++)
                    if (pp_is(&t[j], "("))
                        deep++;
                    else if (pp_is(&t[j], ")") && !--deep)
                        break;
                close[j < n ? j : i] = 2;
                str_z(s, "{");
                continue;
            }
        }
        if (y || (i + 1 < n && pp_is(&t[i], "atan") && pp_is(&t[i + 1], "("))) {
            for (j = i + 1; j < n; j++) {
                if (pp_is(&t[j], "(") || pp_is(&t[j], "[") || pp_is(&t[j], "{"))
                    deep++;
                else if (pp_is(&t[j], ")") || pp_is(&t[j], "]") || pp_is(&t[j], "}")) {
                    if (!--deep)
                        break;
                } else if (deep == 1 && pp_is(&t[j], ","))
                    commas++;
            }
            if (!y) { /* atan(y, x) */
                str_z(s, commas ? "atan2" : "atan");
                continue;
            }
            if (!commas && y->cols > 1 && j < n) { /* float3(x) with one value: a cast */
                str_z(s, "((");
                tok(s, &t[i]);
                str_z(s, ")");
                close[j] = 1;
                continue;
            }
        }
        if (close[i] == 2) {
            str_z(s, "}");
            continue;
        }
        tok(s, &t[i]);
        if (close[i])
            str_z(s, ")");
    }
    nat_free(close);
}

#endif

static uint32_t unit_of(const PpTok *name, uint32_t *others)
{
    uint32_t i = 9, v = 0;
    if (pp_is(name, "g_TextureShadowAtlas"))
        return 6;
    if (pp_is(name, "g_TextureLightCookie"))
        return 7;
    if (name->len > 9 && name->len < 12 && !memcmp(name->s, "g_Texture", 9)) {
        for (; i < name->len && name->s[i] >= '0' && name->s[i] <= '9'; i++)
            v = v * 10 + (uint32_t)(name->s[i] - '0');
        if (i == name->len && v < 16)
            return v;
    }
    return 8 + (*others)++;
}

static Bytes named(const PpTok *t) { return piece(t->s, t->s + t->len); }

#ifdef NAT_GLES
#define BLOCK(vertex) ((vertex) ? "layout(std140) uniform WlV {\n" : "layout(std140) uniform WlF {\n")
static void plain(Str *s, const Decl *d, const char *half) /* vec3 w_name[4] */
{
    glsl_type(s, d->type->type, d->type->cols, d->type->rows);
    str_z(s, " ");
    str_z(s, half);
    glsl_name(s, d->name);
    if (d->count) {
        number_after(s, "[", d->count);
        str_z(s, "]");
    }
}
#else
#define BLOCK(vertex) "cbuffer wl_constants : register(b0) {\n"
#endif

/* The constants, each at a place we choose, so nobody has to ask the compiler where they went. */
static int constants(ShaderHalf *o, const Half *h)
{
    uint32_t i, reg = 0, part = 0, others = 0;
    Str *s = &o->hlsl;
    o->consts = nat_alloc(((size_t)h->n + 1) * sizeof *o->consts);
    o->textures = nat_alloc(((size_t)h->n + 1) * sizeof *o->textures);
    o->inputs = nat_alloc(((size_t)h->n + 1) * sizeof *o->inputs);
    if (!o->consts || !o->textures || !o->inputs)
        return 0;
    for (i = 0; i < h->n; i++) {
        const Decl *d = &h->d[i];
        uint32_t regs;
        ShaderConst *c;
        if (d->kind != D_UNIFORM || !d->used)
            continue;
        if (!o->const_count)
            str_z(s, BLOCK(h->vertex));
        regs = d->type->rows * (d->count ? d->count : 1);
#ifdef NAT_GLES /* its rules (std140): two numbers start at an even place, three at a new row */
        if (part && regs == 1 && !d->count && d->type->cols > 1)
            part = d->type->cols == 3 ? 4 : (part + 1) & ~1u;
#endif
        if (part && (regs > 1 || d->count || part + d->type->cols > 4)) {
            reg++;
            part = 0;
        }
        c = &o->consts[o->const_count++];
        c->name = named(d->name);
        c->type = d->type->type;
        c->cols = d->type->cols;
        c->rows = d->type->rows;
        c->count = d->count;
        c->at = reg * 16 + part * 4;
#ifdef NAT_GLES
        plain(s, d, h->vertex ? "v" : "f"); /* the same name in both halves would be one constant */
        str_z(s, ";\n");
#else
        str_z(s, d->type->rows > 1 ? "  row_major " : "  ");
        str_z(s, d->type->name);
        str_z(s, " ");
        tok(s, d->name);
        if (d->count) {
            number_after(s, "[", d->count);
            str_z(s, "]");
        }
        number_after(s, " : packoffset(c", reg);
        str_z(s, part == 1 ? ".y" : part == 2 ? ".z" : part == 3 ? ".w" : "");
        str_z(s, ");\n");
#endif
        if (regs > 1 || d->count) {
            reg += regs;
        } else if ((part += d->type->cols) == 4) {
            reg++;
            part = 0;
        }
        if (reg > 4096)
            return 0;
    }
    if (o->const_count)
        str_z(s, "};\n");
#ifdef NAT_GLES
    for (i = 0; i < h->n; i++)
        if (h->d[i].kind == D_UNIFORM && h->d[i].used) {
            str_z(s, "#define ");
            glsl_name(s, h->d[i].name);
            str_z(s, h->vertex ? " v" : " f");
            glsl_name(s, h->d[i].name);
            str_z(s, "\n");
        }
#endif
    o->const_size = (reg + (part ? 1 : 0)) * 16;
    for (i = 0; i < h->n; i++) {
        const Decl *d = &h->d[i];
        ShaderTexture *x;
        if (d->kind != D_TEXTURE || !d->used)
            continue;
        x = &o->textures[o->texture_count++];
        x->name = named(d->name);
        x->unit = (uint8_t)unit_of(d->name, &others);
        x->cube3d = (uint8_t)pp_is(d->what, "sampler3D");
        x->compare = (uint8_t)pp_is(d->what, "sampler2DComparison");
        if (x->unit > 15)
            return 0;
#ifdef NAT_GLES
        if (x->cube3d)
            return 0;
        str_z(s, x->compare ? "uniform sampler2DShadow" : "uniform sampler2D");
        number_after(s, h->vertex ? " wl_v" : " wl_f", x->unit);
        str_z(s, ";\n#define ");
        glsl_name(s, d->name);
        number_after(s, h->vertex ? " wl_v" : " wl_f", x->unit);
        str_z(s, "\n");
#else
        str_z(s, x->cube3d ? "Texture3D " : "Texture2D ");
        tok(s, d->name);
        number_after(s, " : register(t", x->unit);
        str_z(s, x->compare ? "); SamplerComparisonState " : "); SamplerState ");
        tok(s, d->name);
        number_after(s, "_wls : register(s", x->unit);
        str_z(s, ");\n");
#endif
    }
    return !s->bad;
}

#ifndef NAT_GLES
/* One value passed from the vertex to the pixel half: its type is the vertex half's. Numbers in an array
   travel four together, as there is only room for so many values. Vectors in an array take a whole row
   each: with another value put beside them, Direct3D's compiler can't step through them in a loop. */
static void passed(Str *s, const Decl *d, uint32_t at)
{
    uint32_t rows = d->count && d->type->rows == 1 && d->type->type == SV_FLOAT, packed = rows && d->type->cols == 1;
    str_z(s, d->type->type == SV_FLOAT ? "  " : "  nointerpolation ");
    str_z(s, rows ? "float4" : d->type->name);
    str_z(s, " ");
    tok(s, d->name);
    if (d->count) {
        number_after(s, "[", packed ? (d->count + 3) / 4 : d->count);
        str_z(s, "]");
    }
    number_after(s, " : V", at);
    str_z(s, ";\n");
}

static void variable(Str *s, const Decl *d)
{
    str_z(s, "static ");
    str_z(s, d->type->name);
    str_z(s, " ");
    tok(s, d->name);
    if (d->count) {
        number_after(s, "[", d->count);
        str_z(s, "]");
    }
    str_z(s, ";\n");
}

/* Copies a passed value between the variable and the way it travels. */
static void copy(Str *s, const Decl *from, const Decl *to, int out)
{
    static const char kParts[] = "xyzw";
    const Decl *d = from;
    uint32_t cols = from->type->cols < to->type->cols ? from->type->cols : to->type->cols, i, k;
    if (d->count) {
        int rows = d->type->rows == 1 && d->type->type == SV_FLOAT, packed = rows && d->type->cols == 1;
        k = from->count < to->count ? from->count : to->count;
        if (to->type != d->type) /* arrays of different kinds: nothing sensible to hand over */
            return;
        for (i = 0; i < k; i++) {
            Str a = { 0 }, b = { 0 };
            tok(&a, d->name);
            number_after(&a, "[", i);
            str_z(&a, "]");
            str_z(&b, "wl_v.");
            tok(&b, d->name);
            number_after(&b, "[", packed ? i / 4 : i);
            str_z(&b, "]");
            if (rows) {
                str_z(&b, ".");
                str_add(&b, packed ? kParts + i % 4 : kParts, d->type->cols);
            }
            s->bad |= a.bad | b.bad;
            if (!s->bad) {
                str_z(s, "  ");
                str_z(s, out ? b.p : a.p);
                str_z(s, " = ");
                str_z(s, out ? a.p : b.p);
                str_z(s, ";\n");
            }
            str_free(&a);
            str_free(&b);
        }
        return;
    }
    str_z(s, out ? "  wl_v." : "  ");
    tok(s, d->name);
    if (!out && d->type->rows == 1 && from->type != to->type) {
        str_z(s, ".");
        str_add(s, kParts, cols);
    }
    str_z(s, out ? " = " : " = wl_v.");
    tok(s, d->name);
    if (!out && d->type->rows == 1 && from->type != to->type) {
        str_z(s, ".");
        str_add(s, kParts, cols);
    }
    str_z(s, ";\n");
}

#endif

static int is_gl(const PpTok *t) { return t->len > 3 && !memcmp(t->s, "gl_", 3); }

static int finds(const Half *h, const PpTok *name)
{
    uint32_t i;
    for (i = 0; i < h->text->n; i++)
        if (h->drop[i] != 1 && same(&h->text->t[i], name))
            return 1;
    return 0;
}

#ifdef NAT_GLES

/* ---- writing GLSL ES ---- */

static int travels(const Half *h, const Decl *d) /* whether the pixel half reads this value of the vertex half */
{
    const Decl *p = declared((Half *)&h[1], d->name, D_PASSED);
    return d->kind == D_PASSED && !is_gl(d->name) && p && p->used;
}

/* The way a value travels: numbers in an array four together, as there is only room for so many rows. */
static void travel(Str *s, const Decl *d, const char *way)
{
    int packed = d->count && d->type->rows == 1 && d->type->cols == 1 && d->type->type == SV_FLOAT;
    if (d->type->type != SV_FLOAT)
        str_z(s, "flat ");
    str_z(s, way);
    glsl_type(s, d->type->type == SV_BOOL ? SV_INT : d->type->type, packed ? 4 : d->type->cols, d->type->rows);
    str_z(s, " v_");
    glsl_name(s, d->name);
    if (d->count) {
        number_after(s, "[", packed ? (d->count + 3) / 4 : d->count);
        str_z(s, "]");
    }
    str_z(s, ";\n");
}

/* Copies it between the variable and the way it travels. from: the vertex half's, whose kind it travels as. */
static void carry(Str *s, const Decl *from, const Decl *to, int out)
{
    static const char kParts[] = ".xyzw";
    uint32_t i, n = from->count < to->count ? from->count : to->count, cols = from->type->cols < to->type->cols ? from->type->cols : to->type->cols;
    int packed = from->count && from->type->rows == 1 && from->type->cols == 1 && from->type->type == SV_FLOAT, part = from->type != to->type && from->type->cols > 1;
    const Type *t = out ? from->type : to->type;
    if (from->type != to->type && (from->count || to->count || from->type->rows != 1 || to->type->rows != 1))
        return; /* different kinds: nothing sensible to hand over */
    for (i = 0; i < (n ? n : 1); i++) {
        int side;
        for (side = 0; side < 2; side++) {
            int road = side != out; /* the way it travels, or the variable */
            if (side)
                str_z(s, " = ");
            else
                str_z(s, "  ");
            if (side && from->type != to->type) { /* its own kind, and only as many numbers as both have */
                glsl_type(s, t->type, (int)cols, 1);
                str_z(s, "(");
            } else if (side && from->type->type == SV_BOOL) {
                glsl_type(s, out ? SV_INT : SV_BOOL, t->cols, 1);
                str_z(s, "(");
            }
            str_z(s, road ? "v_" : "");
            glsl_name(s, from->name);
            if (n) {
                number_after(s, "[", road && packed ? i / 4 : i);
                str_z(s, "]");
            }
            if (road && packed) {
                str_z(s, ".");
                str_add(s, kParts + 1 + i % 4, 1);
            } else if (part && !out && side) {
                str_add(s, kParts, cols + 1);
            } else if (from->type != to->type && !out && !side && to->type->cols > 1) {
                str_add(s, kParts, cols + 1);
            }
            if (side && (from->type != to->type || from->type->type == SV_BOOL))
                str_z(s, ")");
        }
        str_z(s, ";\n");
    }
}

/* Row 0 is the top of every picture, as in Direct3D: what is drawn is turned over, so nothing has to be when it is
   read. How deep something lies goes from 0 to 1 in Direct3D and from -1 to 1 here. */
static int write_half(Shader *r, const Half *h, int half)
{
    ShaderHalf *o = half ? &r->fs : &r->vs;
    const Half *me = &h[half];
    Str *s = &o->hlsl;
    GlslName *names = nat_alloc(((size_t)me->n + 4) * sizeof *names);
    static const PpTok kOut[] = { { "gl_Position", 11, PP_NAME, 0, 0, 0 }, { "gl_FragColor", 12, PP_NAME, 0, 0, 0 },
        { "gl_FragCoord", 12, PP_NAME, 0, 0, 0 }, { "gl_FrontFacing", 14, PP_NAME, 0, 0, 0 } };
    uint32_t i, n = 0, k = 0;
    int ok = 0;
    if (!names)
        return 0;
    str_z(s, "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp sampler2DShadow;\n");
    if (!constants(o, me))
        goto done;
    for (i = 0; i < me->n; i++) {
        const Decl *d = &me->d[i];
        GlslName *v = &names[n];
        if (d->kind == D_TEXTURE ? !d->used : d->kind == D_UNIFORM && !d->used)
            continue;
        n++;
        v->name = d->name;
        v->texture = d->kind == D_TEXTURE;
        v->compare = v->texture && pp_is(d->what, "sampler2DComparison");
        if (v->texture)
            continue;
        v->type = d->type->type;
        v->cols = d->type->cols;
        v->rows = d->type->rows;
        v->count = d->count;
        if (d->kind == D_UNIFORM)
            continue;
        plain(s, d, ""); /* what comes in and goes out can be written to: a variable of its own */
        str_z(s, ";\n");
        if (d->kind == D_INPUT && d->used && !d->count && d->type->rows == 1 && !is_gl(d->name)) {
            number_after(s, "layout(location = ", k);
            str_z(s, ") in ");
            glsl_type(s, d->type->type == SV_BOOL ? SV_INT : d->type->type, d->type->cols, 1);
            str_z(s, " a_");
            glsl_name(s, d->name);
            str_z(s, ";\n");
            o->inputs[k].name = named(d->name);
            o->inputs[k].type = d->type->type;
            o->inputs[k++].cols = d->type->cols;
        }
    }
    o->input_count = k;
    for (i = 0; i < h[0].n; i++)
        if (travels(h, &h[0].d[i]))
            travel(s, &h[0].d[i], half ? "in " : "out ");
    for (i = half ? 1 : 0; i < (half ? 4u : 1u); i++) {
        if ((i == 2 && !h[1].coord) || (i == 3 && !h[1].front) || declared((Half *)me, &kOut[i], -1))
            continue;
        names[n].name = &kOut[i];
        names[n].type = i == 3 ? SV_BOOL : SV_FLOAT;
        names[n].cols = i == 3 ? 1 : 4;
        names[n++].rows = 1;
        str_z(s, i == 3 ? "bool " : "vec4 ");
        glsl_name(s, &kOut[i]);
        str_z(s, ";\n");
    }
    if (half)
        str_z(s, "layout(location = 0) out vec4 wl_color;\n");
    if (!glsl_write(s, me->text, me->drop, names, n, &r->why))
        goto done;
    str_z(s, "void main() {\n");
    str_z(s, half ? "  w_gl_FragColor = vec4(0.0);\n" : "  w_gl_Position = vec4(0.0);\n");
    for (i = 0; i < me->n; i++) { /* what nobody gives a value is nothing */
        const Decl *d = &me->d[i];
        if (d->kind == D_PASSED && !d->count && d->type->rows == 1) {
            str_z(s, "  ");
            glsl_name(s, d->name);
            str_z(s, " = ");
            glsl_type(s, d->type->type, d->type->cols, 1);
            str_z(s, "(0);\n");
        }
    }
    if (half && h[1].coord)
        str_z(s, "  w_gl_FragCoord = gl_FragCoord;\n");
    if (half && h[1].front)
        str_z(s, "  w_gl_FrontFacing = gl_FrontFacing;\n");
    for (i = 0; i < me->n; i++) {
        const Decl *d = &me->d[i];
        if (d->kind != D_INPUT || !d->used || d->count || d->type->rows > 1)
            continue;
        str_z(s, "  ");
        glsl_name(s, d->name);
        str_z(s, " = ");
        glsl_type(s, d->type->type, d->type->cols, 1);
        str_z(s, is_gl(d->name) ? "(" : "(a_");
        if (is_gl(d->name))
            str_add(s, d->name->s, d->name->len);
        else
            glsl_name(s, d->name);
        str_z(s, ");\n");
    }
    for (i = 0; half && i < h[0].n; i++)
        if (travels(h, &h[0].d[i]))
            carry(s, &h[0].d[i], declared((Half *)&h[1], h[0].d[i].name, D_PASSED), 0);
    str_z(s, "  wl_start();\n  f_main();\n");
    if (half)
        str_z(s, "  wl_color = w_gl_FragColor;\n");
    else
        str_z(s, "  gl_Position = vec4(w_gl_Position.x, -w_gl_Position.y, w_gl_Position.z * 2.0 - w_gl_Position.w, w_gl_Position.w);\n");
    for (i = 0; !half && i < h[0].n; i++)
        if (travels(h, &h[0].d[i]))
            carry(s, &h[0].d[i], &h[0].d[i], 1);
    str_z(s, "}\n");
    ok = !s->bad;
done:
    nat_free(names);
    return ok;
}
#endif

int shader_make(Shader *r, const ShaderFile *f, const char *options)
{
    Half h[2] = { 0 };
    Str defines = { 0 };
    uint32_t i;
    int half, ok = 0;
#ifndef NAT_GLES
    Str both = { 0 };
    uint32_t k, at = 0;
#endif
    memset(r, 0, sizeof *r);
    str_z(&defines, kNames);
    str_z(&defines, options);
    if (defines.bad)
        goto done;
    for (half = 0; half < 2; half++) {
        const Str *t = half ? &f->fs : &f->vs;
        if (!pp_run(&r->text[half], defines.p, piece(t->p, t->p + t->n)))
            goto done;
        h[half].text = &r->text[half];
        h[half].vertex = !half;
        h[half].drop = nat_alloc((size_t)r->text[half].n + 1);
        if (!h[half].drop || !top(&h[half]))
            goto done;
    }
    /* The vertex half's values count for the pixel half too, even where it doesn't name them itself. */
    for (i = 0; i < h[0].n; i++)
        if (h[0].d[i].kind == D_PASSED && !is_gl(h[0].d[i].name) && !declared(&h[1], h[0].d[i].name, -1) &&
            finds(&h[1], h[0].d[i].name) && !declare(&h[1], h[0].d[i]))
            goto done;
    if (!uses(&h[0]) || !uses(&h[1]))
        goto done;
    for (half = 0; half < 2; half++)
        for (i = 0; i < h[half].text->n; i++)
            if (h[half].drop[i] != 1 && !f->lit && pp_is(&h[half].text->t[i], "PerformLighting_V1"))
                r->needs_light = 1;
#ifdef NAT_GLES
    if (!r->needs_light && (!write_half(r, h, 0) || !write_half(r, h, 1)))
        goto done;
#else
    /* What travels between them: all the pixel half reads that the vertex half has. */
    str_z(&both, "struct WlPassed {\n  float4 wl_at : SV_Position;\n");
    for (i = 0; i < h[0].n; i++) {
        const Decl *d = &h[0].d[i], *p = declared(&h[1], d->name, D_PASSED);
        if (d->kind != D_PASSED || is_gl(d->name) || !p || !p->used)
            continue;
        passed(&both, d, at);
        at += d->type->rows * (d->count ? d->count : 1);
    }
    str_z(&both, "};\n");
    if (both.bad)
        goto done;
    for (half = 0; half < 2; half++) {
        ShaderHalf *o = half ? &r->fs : &r->vs;
        Str *s = &o->hlsl;
        if (!constants(o, &h[half]))
            goto done;
        str_add(s, both.p, both.n);
        str_z(s, half ? "static float4 gl_FragColor;\n" : "static float4 gl_Position;\n");
        if (h[half].coord)
            str_z(s, "static float4 gl_FragCoord;\n");
        if (h[half].front)
            str_z(s, "static bool gl_FrontFacing;\n");
        for (i = 0; i < h[half].n; i++)
            if (h[half].d[i].kind == D_INPUT || h[half].d[i].kind == D_PASSED)
                variable(s, &h[half].d[i]);
        inverse(s, &h[half]);
        str_z(s, "#line 1\n");
        write_text(s, &h[half]);
        if (!half) {
            str_z(s, "\nstruct WlInput {\n");
            for (i = 0, k = 0; i < h[0].n; i++) {
                const Decl *d = &h[0].d[i];
                if (d->kind != D_INPUT || !d->used || d->count || d->type->rows > 1)
                    continue;
                str_z(s, "  ");
                str_z(s, d->type->name);
                str_z(s, " ");
                tok(s, d->name);
                if (is_gl(d->name)) {
                    str_z(s, pp_is(d->name, "gl_InstanceID") ? " : SV_InstanceID;\n" : " : SV_VertexID;\n");
                    continue;
                }
                number_after(s, " : A", k);
                str_z(s, ";\n");
                o->inputs[k].name = named(d->name);
                o->inputs[k].type = d->type->type;
                o->inputs[k++].cols = d->type->cols;
            }
            o->input_count = k;
            /* An empty struct can't be an input. */
            str_z(s, k ? "};\nWlPassed wl_entry(WlInput wl_i) {\n" : "  uint wl_none : SV_VertexID;\n};\nWlPassed wl_entry(WlInput wl_i) {\n");
            str_z(s, "  WlPassed wl_v = (WlPassed)0;\n");
            for (i = 0; i < h[0].n; i++) {
                const Decl *d = &h[0].d[i];
                if (d->kind != D_INPUT || !d->used || d->count || d->type->rows > 1)
                    continue;
                str_z(s, "  ");
                tok(s, d->name);
                str_z(s, " = wl_i.");
                tok(s, d->name);
                str_z(s, ";\n");
            }
        } else {
            str_z(s, h[1].front ? "\nfloat4 wl_entry(WlPassed wl_v, bool wl_front : SV_IsFrontFace) : SV_Target {\n  gl_FrontFacing = wl_front;\n"
                                : "\nfloat4 wl_entry(WlPassed wl_v) : SV_Target {\n");
            if (h[1].coord)
                str_z(s, "  gl_FragCoord = wl_v.wl_at;\n");
        }
        if (!half)
            str_z(s, "  wl_main();\n  wl_v.wl_at = gl_Position;\n");
        for (i = 0; i < h[0].n; i++) {
            const Decl *d = &h[0].d[i], *p = declared(&h[1], d->name, D_PASSED);
            if (d->kind == D_PASSED && !is_gl(d->name) && p && p->used)
                copy(s, d, half ? p : d, !half);
        }
        str_z(s, half ? "  wl_main();\n  return gl_FragColor;\n}\n" : "  return wl_v;\n}\n");
        if (s->bad)
            goto done;
    }
#endif
    ok = 1;
done:
    for (half = 0; half < 2; half++) {
        nat_free(h[half].d);
        nat_free(h[half].drop);
    }
    str_free(&defines);
#ifndef NAT_GLES
    str_free(&both);
#endif
    if (!ok) {
#ifdef NAT_GLES
        Str why = r->why;
        memset(&r->why, 0, sizeof why);
        shader_free(r);
        r->why = why; /* what it didn't know, for who asked; shader_free lets it go */
#else
        shader_free(r);
#endif
    }
    return ok;
}

void shader_free(Shader *r)
{
    int half;
#ifdef NAT_GLES
    str_free(&r->why);
#endif
    for (half = 0; half < 2; half++) {
        ShaderHalf *o = half ? &r->fs : &r->vs;
        str_free(&o->hlsl);
        nat_free(o->consts);
        nat_free(o->textures);
        nat_free(o->inputs);
        pp_free(&r->text[half]);
    }
    memset(r, 0, sizeof *r);
}
