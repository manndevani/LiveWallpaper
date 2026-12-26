/* glsl.c - a shader half written for OpenGL ES.
 *
 * The shaders are written for Direct3D's compiler, which mixes kinds of numbers freely: a whole number
 * where a decimal one is due, one number for a whole vector, a vector cut to the size that is needed.
 * OpenGL ES takes none of that. So this reads the text as a compiler would, works out what kind of number
 * every piece is, and writes the changes out: "float3 a = b * 2" becomes "vec3 a = (b * 2.0).xyz" in effect.
 *
 * Matrices: Direct3D fills them row by row and OpenGL column by column. A matrix here is Direct3D's lying
 * on its side: made the same way from the same numbers, m[i] is the same vector, and mul(a, b) is b * a.
 *
 * What it reads is written straight to `out`; an Ex says where a piece of it stands, and a change is put
 * in around it. Anything it doesn't know makes it stop, and what the shader draws is left out.
 * Used on Linux only, so it may call the C library, unlike the rest here. */
#include "glsl.h"
#ifdef NAT_GLES
#include <string.h>

enum { VALUE, NOTHING, TEXTURE, SHADOW, STRUCT }; /* SHADOW: a depth picture that is compared with */
enum { DEEP = 200, ARGS = 32 };

typedef struct { uint8_t kind, type, cols, rows; uint32_t count; } Ty; /* as ShaderConst; count 0: not an array. A struct's type: which */
typedef struct {
    Ty t;
    size_t from, to;
    uint8_t fixed;   /* known when compiling, as OpenGL ES sees it */
    uint8_t place;   /* can be written to */
    uint8_t whole;   /* the digits of a whole number, and nothing else */
    int32_t value;   /* of a whole one */
} Ex;

typedef struct { const PpTok *name; Ty t; uint32_t id; uint8_t fixed; int32_t value; } Var;
enum { PASS_IN, PASS_OUT, PASS_BOTH };
typedef struct { Ty t; uint8_t how; } Param;
typedef struct { const PpTok *name; Ty t; uint32_t first, count; } Fn;
typedef struct { const PpTok *name; Ty t; uint8_t of; } Field; /* of: which struct's */

enum { H_FMOD = 1, H_CLIP = 2, H_POW = 4 }; /* helpers of our own it turned out to need */

typedef struct {
    Str *s;
    const PpTok *t, *end;  /* the tokens left, without the dropped ones */
    Var *vars;
    uint32_t var_count, var_cap;
    Fn *fns;
    uint32_t fn_count, fn_cap;
    Param *params;
    uint32_t param_count, param_cap;
    const PpTok *structs[16];
    Field *fields;
    uint32_t struct_count, field_count, field_cap;
    Str start, *why;
    Ty returns;
    uint32_t ids, helpers;
    int deep, bad, scope;  /* scope: where the innermost block's variables start */
} P;

static const Ty kFloat = { VALUE, SV_FLOAT, 1, 1, 0 }, kInt = { VALUE, SV_INT, 1, 1, 0 }, kBool = { VALUE, SV_BOOL, 1, 1, 0 };

static int fail(P *p, const char *what)
{
    if (!p->bad && p->why) {
        str_z(p->why, what);
        if (p->t < p->end) {
            uint32_t i;
            str_z(p->why, " at \"");
            for (i = 0; i < 12 && p->t + i < p->end; i++) {
                if (i)
                    str_z(p->why, " ");
                str_add(p->why, p->t[i].s, p->t[i].len);
            }
            str_z(p->why, "\"");
        }
    }
    p->bad = 1;
    return 0;
}

static int grow(void **list, uint32_t *cap, uint32_t n, size_t size)
{
    void *q;
    uint32_t c = *cap ? *cap * 2 : 64;
    if (n < *cap)
        return 1;
    q = c > 100000 ? NULL : nat_alloc(c * size);
    if (!q)
        return 0;
    if (n)
        memcpy(q, *list, n * size);
    nat_free(*list);
    *list = q;
    *cap = c;
    return 1;
}

/* ---- the text written so far ---- */

static size_t put(P *p, size_t at, const char *z) /* puts z in at a place; how long it is */
{
    size_t n = strlen(z), end = p->s->n;
    str_add(p->s, z, n);
    if (p->s->bad || at > end)
        return 0;
    memmove(p->s->p + at + n, p->s->p + at, end - at);
    memcpy(p->s->p + at, z, n);
    return n;
}

static void around(P *p, Ex *e, const char *before, const char *after)
{
    e->to += put(p, e->to, after);
    e->to += put(p, e->from, before);
    e->whole = 0;
}

void glsl_type(Str *s, int type, int cols, int rows)
{
    static const char *const kOne[] = { "float", "int", "uint", "bool" }, *const kMany[] = { "vec", "ivec", "uvec", "bvec" };
    if (rows > 1) {
        str_z(s, "mat");
        str_int(s, rows);
        if (rows != cols) {
            str_z(s, "x");
            str_int(s, cols);
        }
    } else if (cols > 1) {
        str_z(s, kMany[type & 3]);
        str_int(s, cols);
    } else {
        str_z(s, kOne[type & 3]);
    }
}

/* The type and a "(", for putting in; small enough to stand in a local. */
static const char *opening(char *b, Ty t)
{
    static const char *const kOne[] = { "float", "int", "uint", "bool" }, *const kMany[] = { "vec", "ivec", "uvec", "bvec" };
    size_t n;
    if (t.rows > 1) {
        memcpy(b, "mat0x0(", 8);
        b[3] = (char)('0' + t.rows);
        b[5] = (char)('0' + t.cols);
        return b;
    }
    strcpy(b, t.cols > 1 ? kMany[t.type & 3] : kOne[t.type & 3]);
    n = strlen(b);
    if (t.cols > 1)
        b[n++] = (char)('0' + t.cols);
    b[n++] = '(';
    b[n] = 0;
    return b;
}

static void name_out(Str *s, const char *before, const PpTok *t)
{
    uint32_t i;
    str_z(s, before);
    for (i = 0; i < t->len; i++) { /* two _ in a row are the language's own */
        if (t->s[i] == '_' && i && t->s[i - 1] == '_')
            str_z(s, "u");
        str_add(s, t->s + i, 1);
    }
}

void glsl_name(Str *s, const PpTok *name) { name_out(s, "w_", name); }

/* ---- kinds of numbers ---- */

static int is_mat(Ty t) { return t.rows > 1; }
static int is_one(Ty t) { return t.rows == 1 && t.cols == 1; }
static int is_num(const Ex *e) { return e->t.kind == VALUE && !e->t.count; }
static int same_ty(Ty a, Ty b) { return a.kind == b.kind && (a.kind != STRUCT || a.type == b.type) && (a.kind != VALUE || (a.type == b.type && a.cols == b.cols && a.rows == b.rows)) && a.count == b.count; }
static Ty vec(int type, int cols)
{
    Ty t = { VALUE, 0, 0, 1, 0 };
    t.type = (uint8_t)type;
    t.cols = (uint8_t)cols;
    return t;
}

static int can(Ty a, Ty b) /* from a to b, by itself: 0 never, else 1 and more the more it changes */
{
    int cost = 1;
    if (a.kind != b.kind || a.count != b.count)
        return 0;
    if (same_ty(a, b))
        return 1;
    if (a.kind != VALUE)
        return 0;
    if (a.count)
        return 0;
    if (a.type != b.type)
        cost += b.type == SV_FLOAT ? 1 : 2;
    if (a.cols == b.cols && a.rows == b.rows)
        return cost;
    if (is_one(a))
        return cost + 4;
    if (is_mat(a) != is_mat(b) && !is_one(b))
        return 0;
    return b.cols <= a.cols && b.rows <= a.rows ? cost + 8 : 0;
}

static int conv(P *p, Ex *e, Ty to)
{
    char b[16];
    if (p->bad)
        return 0;
    if (!can(e->t, to))
        return fail(p, "these kinds of values don't go together");
    if (same_ty(e->t, to) || e->t.kind != VALUE)
        return 1;
    if (is_mat(to) && is_one(e->t)) { /* every number of it; the language's own way fills only the diagonal */
        char one[16];
        int i;
        Str x = { 0 };
        str_add(&x, p->s->p + e->from, e->to - e->from);
        str_z(&x, ")");
        opening(one, vec(SV_FLOAT, to.cols));
        around(p, e, one, ")");
        for (i = 1; i < to.rows && !x.bad; i++) {
            e->to += put(p, e->to, x.p);
            e->to += put(p, e->to - x.n, one);
            e->to += put(p, e->to - x.n - strlen(one), ", ");
        }
        p->s->bad |= x.bad;
        str_free(&x);
        around(p, e, opening(b, to), ")");
    } else if (e->whole && to.type == SV_FLOAT) {
        e->to += put(p, e->to, ".0");
        e->whole = 0;
        if (!is_one(to))
            around(p, e, opening(b, to), ")");
    } else if (is_mat(e->t) && !is_mat(to)) {
        around(p, e, "(", ")[0][0]");
        e->t = kFloat;
        e->place = 0;
        return conv(p, e, to);
    } else {
        int32_t v = e->value;
        around(p, e, opening(b, to), ")");
        e->value = v;
    }
    e->t = to;
    e->place = 0;
    return !p->s->bad;
}

static int kind_of(int a, int b) /* what two kinds of numbers become together */
{
    if (a == SV_FLOAT || b == SV_FLOAT)
        return SV_FLOAT;
    return a == SV_UINT || b == SV_UINT ? SV_UINT : SV_INT;
}

/* The size two of them have together: one number goes with any, else the smaller one counts. */
static int size_of(P *p, Ty a, Ty b, Ty *r)
{
    if (is_one(a) || is_one(b)) {
        r->cols = is_one(a) ? b.cols : a.cols;
        r->rows = is_one(a) ? b.rows : a.rows;
        return 1;
    }
    if (is_mat(a) != is_mat(b))
        return fail(p, "a vector and a matrix");
    r->cols = a.cols < b.cols ? a.cols : b.cols;
    r->rows = a.rows < b.rows ? a.rows : b.rows;
    return 1;
}

/* ---- the tokens ---- */

static int same(const PpTok *a, const PpTok *b) { return a->len == b->len && !memcmp(a->s, b->s, a->len); }

static int at(const P *p, const char *z) { return p->t < p->end && pp_is(p->t, z); }
static int at2(const P *p, int i, const char *z) { return p->end - p->t > i && pp_is(p->t + i, z); }
static int take(P *p, const char *z)
{
    if (!at(p, z))
        return 0;
    p->t++;
    return 1;
}
static int need(P *p, const char *z)
{
    if (p->bad)
        return 0;
    return take(p, z) || (fail(p, "not expected here"), 0);
}
static int type_at(const P *p, const PpTok *t, Ty *r) /* float3, int, bool2, float4x4, void, sampler2D, a struct */
{
    static const char *const kBase[] = { "float", "int", "uint", "bool" };
    uint32_t i, n;
    memset(r, 0, sizeof *r);
    if (t->kind != PP_NAME)
        return 0;
    if (pp_is(t, "void") || pp_is(t, "sampler2D")) {
        r->kind = t->s[0] == 'v' ? NOTHING : TEXTURE;
        return 1;
    }
    if (pp_is(t, "sampler2DComparison")) {
        r->kind = SHADOW;
        return 1;
    }
    for (i = 0; i < p->struct_count; i++)
        if (same(p->structs[i], t)) {
            r->kind = STRUCT;
            r->type = (uint8_t)i;
            return 1;
        }
    for (i = 0; i < 4; i++) {
        n = (uint32_t)strlen(kBase[i]);
        if (t->len < n || memcmp(t->s, kBase[i], n))
            continue;
        *r = vec((int)i, 1);
        if (t->len == n)
            return 1;
        if (t->s[n] < '2' || t->s[n] > '4')
            return 0;
        r->cols = (uint8_t)(t->s[n] - '0');
        if (t->len == n + 1)
            return 1;
        if (i || t->len != n + 3 || t->s[n + 1] != 'x' || t->s[n + 2] < '2' || t->s[n + 2] > '4')
            return 0;
        r->rows = r->cols;
        r->cols = (uint8_t)(t->s[n + 2] - '0');
        return 1;
    }
    return 0;
}

static Var *find_var(P *p, const PpTok *name)
{
    uint32_t i;
    for (i = p->var_count; i--;)
        if (same(p->vars[i].name, name))
            return &p->vars[i];
    return NULL;
}

static Var *add_var(P *p, const PpTok *name, Ty t)
{
    Var *v;
    int hides = find_var(p, name) != NULL;
    if (!grow((void **)&p->vars, &p->var_cap, p->var_count, sizeof *v)) {
        fail(p, "too many variables");
        return NULL;
    }
    v = &p->vars[p->var_count++];
    memset(v, 0, sizeof *v);
    v->name = name;
    v->t = t;
    v->id = hides ? ++p->ids : 0;
    return v;
}

static void var_out(Str *s, const Var *v)
{
    glsl_name(s, v->name);
    if (v->id) {
        str_z(s, "_");
        str_int(s, (int32_t)v->id);
    }
}

/* ---- expressions ---- */

static int assign(P *p, Ex *e);
static int unary(P *p, Ex *e);

static void begin(P *p, Ex *e)
{
    memset(e, 0, sizeof *e);
    e->from = e->to = p->s->n;
}

/* Two values, one straight after the other in the text, with op between them. */
static void join(P *p, Ex *a, Ex *b, const char *op)
{
    size_t n = put(p, a->to, op);
    a->to = b->to + n;
    a->fixed &= b->fixed;
    a->place = a->whole = 0;
}

static int both(P *p, Ex *a, Ex *b, Ty ta, Ty tb) /* changes both; the second one first, as it stands behind */
{
    size_t was = a->to, n;
    if (!conv(p, b, tb) || !conv(p, a, ta))
        return 0;
    n = a->to - was;
    b->from += n;
    b->to += n;
    return 1;
}

static int combine(P *p, Ex *a, Ex *b, const PpTok *op)
{
    char c = op->s[0], text[8] = " ";
    Ty r = { 0 }, x, y;
    if (!is_num(a) || !is_num(b))
        return fail(p, "not a number");
    memcpy(text + 1, op->s, op->len);
    text[op->len + 1] = ' ';
    text[op->len + 2] = 0;
    if (op->len == 2 && (c == '&' || c == '|')) {
        if (!is_one(a->t) || !is_one(b->t))
            return fail(p, "yes and no of vectors");
        if (!both(p, a, b, kBool, kBool))
            return 0;
        join(p, a, b, text);
        a->t = kBool;
        return 1;
    }
    r.kind = VALUE;
    r.type = (uint8_t)kind_of(a->t.type, b->t.type);
    if (!size_of(p, a->t, b->t, &r))
        return 0;
    x = y = r;
    if (c == '=' || c == '!' || ((c == '<' || c == '>') && !(op->len == 2 && op->s[1] == c))) {
        static const struct { const char *op, *fn; } kCompare[] = { { "==", "equal(" }, { "!=", "notEqual(" }, { "<", "lessThan(" }, { ">", "greaterThan(" },
            { "<=", "lessThanEqual(" }, { ">=", "greaterThanEqual(" } };
        int i;
        if (is_mat(r))
            return fail(p, "matrices compared");
        if (a->t.type == SV_BOOL && b->t.type == SV_BOOL && (c == '=' || c == '!'))
            x.type = y.type = SV_BOOL;
        if (!both(p, a, b, x, y))
            return 0;
        if (is_one(r)) {
            join(p, a, b, text);
        } else {
            join(p, a, b, ", ");
            for (i = 0; !pp_is(op, kCompare[i].op); i++)
                ;
            around(p, a, kCompare[i].fn, ")");
        }
        r.type = SV_BOOL;
        a->t = r;
        return 1;
    }
    if (c != '%' || r.type != SV_FLOAT) { /* one number can stay one */
        if (is_one(a->t))
            x.cols = x.rows = 1;
        if (is_one(b->t))
            y.cols = y.rows = 1;
    }
    if (strchr("&|^<>", c) && r.type == SV_FLOAT)
        return fail(p, "bits of a decimal number");
    if (is_one(x) && !is_one(y) && (c == '<' || c == '>'))
        x = r;
    if (!both(p, a, b, x, y))
        return 0;
    if (c == '%' && r.type == SV_FLOAT) {
        if (is_mat(r))
            return fail(p, "the rest of a matrix");
        join(p, a, b, ", ");
        around(p, a, "wl_fmod(", ")");
        a->fixed = 0;
        p->helpers |= H_FMOD;
    } else if (c == '*' && is_mat(x) && is_mat(y)) {
        join(p, a, b, ", ");
        around(p, a, "matrixCompMult(", ")");
    } else {
        join(p, a, b, text);
    }
    a->t = r;
    return 1;
}

static int level(const P *p)
{
    static const struct { char sign[3]; uint8_t level; } kSigns[] = { { "||", 1 }, { "&&", 2 }, { "|", 3 }, { "^", 4 }, { "&", 5 }, { "==", 6 }, { "!=", 6 },
        { "<", 7 }, { ">", 7 }, { "<=", 7 }, { ">=", 7 }, { "<<", 8 }, { ">>", 8 }, { "+", 9 }, { "-", 9 }, { "*", 10 }, { "/", 10 }, { "%", 10 } };
    uint32_t i;
    if (p->t < p->end && p->t->kind == PP_SIGN)
        for (i = 0; i < sizeof kSigns / sizeof *kSigns; i++)
            if (pp_is(p->t, kSigns[i].sign))
                return kSigns[i].level;
    return 0;
}

static int number(P *p, Ex *e)
{
    const PpTok *t = p->t++;
    uint32_t i, n = t->len;
    int whole = 1, point = 0, hex = n > 2 && t->s[0] == '0' && (t->s[1] == 'x' || t->s[1] == 'X');
    e->t = kInt;
    e->fixed = 1;
    if (!hex) {
        while (n > 1 && strchr("fFhHlL", t->s[n - 1])) {
            whole &= t->s[n - 1] == 'l' || t->s[n - 1] == 'L';
            n--;
        }
        for (i = 0; i < n; i++)
            if (t->s[i] == '.' || t->s[i] == 'e' || t->s[i] == 'E')
                point = 1;
    }
    if (n && (t->s[n - 1] == 'u' || t->s[n - 1] == 'U'))
        e->t.type = SV_UINT;
    str_add(p->s, t->s, n);
    if (!whole || point) {
        e->t.type = SV_FLOAT;
        if (!point)
            str_z(p->s, ".0");
    } else {
        e->whole = !hex && e->t.type == SV_INT;
        e->value = pp_number(t, 1);
    }
    e->to = p->s->n;
    return 1;
}

/* What a call's arguments are, and which kinds of values come out. */
enum { SAME,     /* decimal, all of one size; so is what comes out */
       ANY,      /* the same, but whole numbers stay whole */
       ONE,      /* decimal, all of one size; one number comes out */
       SIGN, CROSS, MUL, SAT, FMOD, POW, CLIP, BITS_F, BITS_I, BITS_U, ALL, TURN, TURNED, MIX, REFRACT, BACK,
       TEX, TEX_LOD, TEX_GRAD, TEX_LOAD, TEX_COMPARE };
static const struct { const char *name, *as; uint8_t how, args; } kCalls[] = {
    { "mul", "wl_mul(", MUL, 2 }, { "texSample2D", "texture(", TEX, 2 }, { "texSample2DLod", "textureLod(", TEX_LOD, 3 },
    { "texSample2DGrad", "textureGrad(", TEX_GRAD, 4 }, { "texLoad2D", "wl_load(", TEX_LOAD, 3 }, { "texSample2DCompare", "wl_nearer(", TEX_COMPARE, 3 }, { "saturate", "wl_sat(", SAT, 1 },
    { "lerp", "mix(", SAME, 3 }, { "frac", "fract(", SAME, 1 }, { "rsqrt", "inversesqrt(", SAME, 1 }, { "ddx", "dFdx(", SAME, 1 }, { "ddy", "dFdy(", SAME, 1 },
    { "ddx_fine", "dFdx(", SAME, 1 }, { "ddy_fine", "dFdy(", SAME, 1 }, { "ddx_coarse", "dFdx(", SAME, 1 }, { "ddy_coarse", "dFdy(", SAME, 1 },
    { "fwidth", "fwidth(", SAME, 1 }, { "atan2", "atan(", SAME, 2 }, { "atan", "atan(", SAME, 1 }, { "atan", "atan(", SAME, 2 }, { "round", "roundEven(", SAME, 1 },
    { "rcp", "wl_rcp(", SAME, 1 }, { "log10", "wl_log10(", SAME, 1 }, { "fmod", "wl_fmod(", FMOD, 2 }, { "clip", "wl_clip(", CLIP, 1 }, { "mad", "wl_mad(", SAME, 3 },
    { "sin", "sin(", SAME, 1 }, { "cos", "cos(", SAME, 1 }, { "tan", "tan(", SAME, 1 }, { "asin", "asin(", SAME, 1 }, { "acos", "acos(", SAME, 1 },
    { "sinh", "sinh(", SAME, 1 }, { "cosh", "cosh(", SAME, 1 }, { "tanh", "tanh(", SAME, 1 }, { "exp", "exp(", SAME, 1 }, { "exp2", "exp2(", SAME, 1 },
    { "log", "log(", SAME, 1 }, { "log2", "log2(", SAME, 1 }, { "sqrt", "sqrt(", SAME, 1 }, { "pow", "pow(", POW, 2 }, { "floor", "floor(", SAME, 1 },
    { "ceil", "ceil(", SAME, 1 }, { "trunc", "trunc(", SAME, 1 }, { "radians", "radians(", SAME, 1 }, { "degrees", "degrees(", SAME, 1 }, { "step", "step(", SAME, 2 },
    { "smoothstep", "smoothstep(", SAME, 3 }, { "normalize", "normalize(", SAME, 1 }, { "reflect", "reflect(", SAME, 2 }, { "faceforward", "faceforward(", SAME, 3 },
    { "refract", "refract(", REFRACT, 3 }, { "abs", "abs(", ANY, 1 }, { "min", "min(", ANY, 2 }, { "max", "max(", ANY, 2 }, { "clamp", "clamp(", ANY, 3 },
    { "sign", "sign(", SIGN, 1 }, { "length", "length(", ONE, 1 }, { "distance", "distance(", ONE, 2 }, { "dot", "dot(", ONE, 2 }, { "cross", "cross(", CROSS, 2 },
    { "transpose", "transpose(", TURNED, 1 }, { "inverse", "inverse(", TURN, 1 }, { "determinant", "determinant(", BACK, 1 },
    { "any", "any(", ALL, 1 }, { "all", "all(", ALL, 1 }, { "asfloat", "intBitsToFloat(", BITS_F, 1 }, { "asint", "floatBitsToInt(", BITS_I, 1 },
    { "asuint", "floatBitsToUint(", BITS_U, 1 } };

static int call_known(P *p, Ex *e, Ex *a, uint32_t n, uint32_t which)
{
    int how = kCalls[which].how;
    uint32_t i, first = 0;
    Ty want[4], r;
    if (how >= TEX) {
        first = 1;
        if (a[0].t.kind != (how == TEX_COMPARE ? SHADOW : TEXTURE))
            return fail(p, "not a texture");
        want[0] = a[0].t;
        want[1] = vec(SV_FLOAT, 2);
        want[2] = want[3] = how == TEX_LOD || how == TEX_COMPARE ? kFloat : vec(SV_FLOAT, 2);
    }
    for (i = first; i < n; i++)
        if (!is_num(&a[i]))
            return fail(p, "not a number");
    r = a[first].t;
    if (how >= TEX) {
        r = how == TEX_COMPARE ? kFloat : vec(SV_FLOAT, 4);
    } else if (how == MUL) {
        Ty x = a[0].t, y = a[1].t;
        int k;
        x.type = y.type = SV_FLOAT;
        if (is_one(x) || is_one(y)) {
            r = is_one(x) ? y : x;
        } else if (!is_mat(x) && !is_mat(y)) {
            x.cols = y.cols = x.cols < y.cols ? x.cols : y.cols;
            r = kFloat;
        } else if (!is_mat(x)) { /* a row of numbers with a matrix */
            k = x.cols < y.rows ? x.cols : y.rows;
            x.cols = y.rows = (uint8_t)k;
            r = vec(SV_FLOAT, y.cols);
        } else if (!is_mat(y)) {
            k = x.cols < y.cols ? x.cols : y.cols;
            x.cols = y.cols = (uint8_t)k;
            r = vec(SV_FLOAT, x.rows);
        } else {
            k = x.cols < y.rows ? x.cols : y.rows;
            x.cols = y.rows = (uint8_t)k;
            r = x;
            r.cols = y.cols;
        }
        if (is_one(r) && !is_one(x))
            how = BACK; /* a dot product, below */
        want[0] = x;
        want[1] = y;
    } else if (how == CROSS) {
        want[0] = want[1] = r = vec(SV_FLOAT, 3);
    } else if (how == TURN || how == TURNED || how == BACK) {
        if (!is_mat(r))
            return fail(p, "not a matrix");
        want[0] = r;
        if (how == TURNED) {
            r.cols = want[0].rows;
            r.rows = want[0].cols;
        } else if (r.cols != r.rows) {
            return fail(p, "not a square matrix");
        } else if (how == BACK) {
            r = kFloat;
        }
    } else if (how == ALL) {
        want[0] = r;
        want[0].type = SV_BOOL;
        r = kBool;
    } else {
        int type = a[0].t.type == SV_BOOL ? SV_INT : a[0].t.type;
        for (i = 1; i < n; i++) {
            type = kind_of(type, a[i].t.type);
            if (how == REFRACT && i == 2)
                break;
            if (!size_of(p, r, a[i].t, &r))
                return 0;
        }
        if (is_mat(r))
            return fail(p, "a matrix in a call");
        r.type = (uint8_t)(how == ANY || how == SIGN || how == BITS_F ? type : SV_FLOAT);
        if (how == ANY && kCalls[which].name[0] == 'a' && r.type == SV_UINT)
            r.type = SV_INT;
        if (how == BITS_F && r.type != SV_INT)
            return fail(p, "bits of this kind");
        for (i = 0; i < n; i++)
            want[i] = r;
        if (how == REFRACT)
            want[2] = kFloat;
    }
    for (i = n; i--;) {
        if (!conv(p, &a[i], want[i]))
            return 0;
        if (i)
            put(p, a[i].from, ", ");
        e->fixed &= a[i].fixed;
    }
    e->to = p->s->n;
    if (kCalls[which].how == MUL && how == BACK)
        around(p, e, "dot(", ")");
    else if (how == POW && !e->fixed)
        around(p, e, "wl_pow(", ")");
    else
        around(p, e, kCalls[which].as, ")");
    if (how >= TEX || kCalls[which].as[0] == 'w' || kCalls[which].as[0] == 'd')
        e->fixed = 0;
    if (how == FMOD)
        p->helpers |= H_FMOD;
    if (how == POW && !e->fixed)
        p->helpers |= H_POW;
    if (how == CLIP)
        p->helpers |= H_CLIP;
    if (how == ONE)
        r = kFloat;
    if (how == BITS_F)
        r.type = SV_FLOAT;
    if (how == BITS_I || how == BITS_U)
        r.type = how == BITS_I ? SV_INT : SV_UINT;
    if (how == CLIP)
        r.kind = NOTHING;
    e->t = r;
    if (how == SIGN && r.type == SV_FLOAT) { /* a whole number in Direct3D */
        r.type = SV_INT;
        return conv(p, e, r);
    }
    return 1;
}

static void fn_out(Str *s, const Fn *f) { name_out(s, "f_", f->name); }

static int call_own(P *p, Ex *e, Ex *a, uint32_t n, const PpTok *name)
{
    const Fn *best = NULL;
    Str s = { 0 };
    uint32_t i, k;
    int least = 1 << 30;
    for (i = 0; i < p->fn_count; i++) {
        const Fn *f = &p->fns[i];
        int cost = 0;
        if (f->count != n || !same(f->name, name))
            continue;
        for (k = 0; k < n; k++) {
            const Param *q = &p->params[f->first + k];
            int c = can(a[k].t, q->t);
            if (!c)
                break;
            cost += c;
        }
        if (k == n && cost < least) {
            least = cost;
            best = f;
        }
    }
    if (!best)
        return fail(p, "no function takes these values");
    for (k = n; k--;) {
        const Param *q = &p->params[best->first + k];
        if (q->how != PASS_IN && (!a[k].place || !same_ty(a[k].t, q->t)))
            return fail(p, "a value handed back as another kind");
        if (!conv(p, &a[k], q->t))
            return 0;
        if (k)
            put(p, a[k].from, ", ");
    }
    e->to = p->s->n;
    fn_out(&s, best);
    str_z(&s, "(");
    p->s->bad |= s.bad;
    if (!s.bad)
        around(p, e, s.p, ")");
    str_free(&s);
    e->fixed = 0;
    e->t = best->t;
    return 1;
}

static int call(P *p, Ex *e)
{
    const PpTok *name = p->t;
    Ex a[ARGS];
    uint32_t n = 0, i, known = 0;
    p->t += 2;
    e->fixed = 1;
    while (!at(p, ")")) {
        if (n == ARGS || (n && !need(p, ",")) || !assign(p, &a[n]))
            return fail(p, "not a call");
        n++;
    }
    p->t++;
    for (i = 0; i < p->fn_count; i++) /* its own come first */
        if (same(p->fns[i].name, name))
            return call_own(p, e, a, n, name);
    for (i = 0; i < sizeof kCalls / sizeof *kCalls; i++)
        if (pp_is(name, kCalls[i].name)) {
            known = 1;
            if (kCalls[i].args == n)
                return call_known(p, e, a, n, i);
        }
    p->t = name;
    return fail(p, known ? "another number of values" : "a function nobody knows");
}

/* float3(...), or float2[3](...) with the size still to come */
static int construct(P *p, Ex *e, Ty t)
{
    char b[16];
    int parts = 0, n = 0;
    size_t start = p->s->n;
    p->t++;
    if (take(p, "[")) {
        while (p->t < p->end && !at(p, "]"))
            p->t++;
        if (!need(p, "]"))
            return 0;
        t.count = 1;
    }
    if (!need(p, "("))
        return 0;
    e->fixed = 1;
    while (!at(p, ")")) {
        Ex a;
        Ty one = t;
        one.count = 0;
        if (n)
            str_z(p->s, ", ");
        if ((n && !need(p, ",")) || !assign(p, &a) || (!is_num(&a) && fail(p, "not a number")) || (t.count && !conv(p, &a, one)))
            return fail(p, "not a value");
        e->fixed &= a.fixed;
        if (!n && at(p, ")") && !t.count) { /* one value: a cast */
            p->t++;
            *e = a;
            return conv(p, e, t);
        }
        parts += a.t.cols * a.t.rows;
        n++;
    }
    p->t++;
    if (!t.count && parts != t.cols * t.rows)
        return fail(p, "another number of values");
    e->from = start;
    e->to = p->s->n;
    opening(b, t);
    if (t.count) {
        t.count = (uint32_t)n;
        b[strlen(b) - 1] = 0;
        strcat(b, "[](");
    }
    around(p, e, b, ")");
    e->t = t;
    return 1;
}

static int part(P *p, Ex *e) /* .xyz */
{
    const PpTok *t = p->t;
    char b[8] = ".";
    static const char kParts[] = "xyzwrgba";
    uint32_t i, k;
    int twice = 0;
    if (p->t >= p->end || t->kind != PP_NAME || t->len > 4 || !is_num(e) || is_mat(e->t))
        return fail(p, "a part nobody knows");
    for (i = 0; i < t->len; i++) {
        const char *c = memchr(kParts, t->s[i], 8);
        k = c ? (uint32_t)(c - kParts) % 4 : 4;
        if (k >= e->t.cols)
            return fail(p, "a part it doesn't have");
        b[i + 1] = kParts[k];
        twice |= memchr(b + 1, b[i + 1], i) != NULL;
    }
    p->t++;
    if (is_one(e->t)) { /* one number has no parts here */
        if (t->len > 1)
            return conv(p, e, vec(e->t.type, (int)t->len));
        return 1;
    }
    if (e->whole)
        return fail(p, "a part of a number");
    e->to += put(p, e->to, b);
    e->t.cols = (uint8_t)t->len;
    e->place &= !twice;
    return 1;
}

static int primary(P *p, Ex *e)
{
    const PpTok *t = p->t;
    Ty ty;
    begin(p, e);
    if (p->t >= p->end)
        return fail(p, "the end");
    if (t->kind == PP_NUMBER)
        return number(p, e);
    if (at(p, "(")) {
        if (p->end - p->t > 3 && type_at(p, p->t + 1, &ty) && ty.kind == VALUE && at2(p, 2, ")")) { /* (float3)x */
            p->t += 3;
            return unary(p, e) && conv(p, e, ty);
        }
        str_z(p->s, "(");
        p->t++;
        {
            size_t from = e->from;
            if (!assign(p, e))
                return 0;
            while (take(p, ",")) {
                str_z(p->s, ", ");
                if (!assign(p, e))
                    return 0;
                e->fixed = 0;
            }
            e->from = from;
        }
        str_z(p->s, ")");
        e->to = p->s->n;
        e->whole = 0;
        return need(p, ")");
    }
    if (t->kind != PP_NAME)
        return fail(p, "not a value");
    if (type_at(p, t, &ty) && ty.kind == VALUE)
        return construct(p, e, ty);
    if (at(p, "true") || at(p, "false")) {
        str_add(p->s, t->s, t->len);
        e->t = kBool;
        e->fixed = 1;
        e->to = p->s->n;
        p->t++;
        return 1;
    }
    if (at2(p, 1, "("))
        return call(p, e);
    {
        const Var *v = find_var(p, t);
        if (!v)
            return fail(p, "a name nobody knows");
        var_out(p->s, v);
        e->t = v->t;
        e->fixed = v->fixed;
        e->value = v->value;
        e->place = 1;
        e->to = p->s->n;
        p->t++;
    }
    return 1;
}

static int postfix(P *p, Ex *e)
{
    if (!primary(p, e))
        return 0;
    for (;;) {
        if (e->t.kind == STRUCT && !e->t.count && take(p, ".")) {
            uint32_t i;
            for (i = 0; p->t < p->end && i < p->field_count; i++)
                if (p->fields[i].of == e->t.type && same(p->fields[i].name, p->t))
                    break;
            if (i == p->field_count || p->t == p->end)
                return fail(p, "a part nobody knows");
            name_out(p->s, ".m_", p->t++);
            e->to = p->s->n;
            e->t = p->fields[i].t;
            e->fixed = 0;
        } else if (take(p, ".")) {
            if (!part(p, e))
                return 0;
        } else if (take(p, "[")) {
            Ex i;
            if ((e->t.kind != VALUE && !e->t.count) || (!e->t.count && is_one(e->t)))
                return fail(p, "not a list");
            str_z(p->s, "[");
            if (!assign(p, &i) || (!is_num(&i) && fail(p, "not a number")) || !conv(p, &i, i.t.type == SV_UINT ? vec(SV_UINT, 1) : kInt) || !need(p, "]"))
                return 0;
            str_z(p->s, "]");
            e->to = p->s->n;
            e->fixed &= i.fixed;
            if (e->t.count)
                e->t.count = 0;
            else if (is_mat(e->t))
                e->t.rows = 1;
            else
                e->t.cols = 1;
        } else if (at(p, "++") || at(p, "--")) {
            if (!e->place || !is_num(e) || e->t.type == SV_BOOL)
                return fail(p, "not a place");
            e->to += put(p, e->to, at(p, "++") ? "++" : "--");
            e->place = e->fixed = 0;
            p->t++;
        } else {
            return !p->s->bad;
        }
    }
}

static int unary(P *p, Ex *e)
{
    const char *sign = NULL;
    static const char *const kSigns[] = { "-", "+", "!", "~", "++", "--" };
    int i, ok;
    if (++p->deep > DEEP)
        return fail(p, "too deep");
    for (i = 0; i < 6 && !sign; i++)
        if (at(p, kSigns[i]))
            sign = kSigns[i];
    if (!sign) {
        ok = postfix(p, e);
        p->deep--;
        return ok;
    }
    p->t++;
    ok = unary(p, e);
    p->deep--;
    if (!ok)
        return 0;
    if (!is_num(e))
        return fail(p, "not a number");
    if (*sign == '!') {
        Ty b = e->t;
        b.type = SV_BOOL;
        if (is_mat(b))
            return fail(p, "not a matrix");
        if (!conv(p, e, b))
            return 0;
        if (is_one(b))
            e->to += put(p, e->from, "!");
        else
            around(p, e, "not(", ")");
    } else if (sign[1]) {
        if (!e->place || e->t.type == SV_BOOL)
            return fail(p, "not a place");
        e->to += put(p, e->from, sign);
        e->fixed = 0;
    } else {
        int digits = e->whole;
        int32_t v = e->value;
        if (e->t.type == SV_BOOL) {
            Ty n = e->t;
            n.type = SV_INT;
            if (!conv(p, e, n))
                return 0;
        }
        if (*sign == '~' && e->t.type == SV_FLOAT)
            return fail(p, "bits of a decimal number");
        if (*sign != '+') { /* never "--" */
            e->to += put(p, e->from, p->s->n > e->from && p->s->p[e->from] == '-' ? "- " : *sign == '-' ? "-" : "~");
            e->whole = (uint8_t)(digits && *sign == '-');
            e->value = *sign == '-' && v != INT32_MIN ? -v : ~v;
        }
    }
    e->place = 0;
    return !p->s->bad;
}

static int binary(P *p, Ex *e, int least)
{
    int l;
    if (!unary(p, e))
        return 0;
    while ((l = level(p)) >= least && l) {
        const PpTok *op = p->t++;
        Ex b;
        if (!binary(p, &b, l + 1) || !combine(p, e, &b, op))
            return 0;
        e->whole = 0;
    }
    return 1;
}

static int choice(P *p, Ex *e)
{
    Ex a, b;
    Ty r = { 0 };
    if (!binary(p, e, 1))
        return 0;
    if (!take(p, "?"))
        return 1;
    if (++p->deep > DEEP)
        return fail(p, "too deep");
    if (!assign(p, &a) || !need(p, ":") || !assign(p, &b))
        return 0;
    p->deep--;
    if (!is_num(e) || !is_num(&a) || !is_num(&b))
        return fail(p, "not a number");
    if (!size_of(p, a.t, b.t, &r))
        return 0;
    r.kind = VALUE;
    r.type = (uint8_t)(a.t.type == SV_BOOL && b.t.type == SV_BOOL ? SV_BOOL : kind_of(a.t.type, b.t.type));
    if (!is_one(e->t)) { /* chosen number by number */
        Ty c = e->t;
        if (is_mat(c) || is_mat(r) || r.type != SV_FLOAT)
            return fail(p, "a choice of this kind");
        if (is_one(r) || c.cols < r.cols)
            r.cols = c.cols;
        c.cols = r.cols;
        c.type = SV_BOOL;
        if (!both(p, &a, &b, r, r))
            return 0;
        join(p, &a, &b, ", ");
        if (!conv(p, e, c))
            return 0;
        put(p, e->to, ", ");
        e->to = p->s->n;
        around(p, e, "wl_pick(", ")");
    } else {
        if (!both(p, &a, &b, r, r))
            return 0;
        join(p, &a, &b, " : ");
        if (!conv(p, e, kBool))
            return 0;
        put(p, e->to, " ? ");
        e->to = p->s->n;
    }
    e->t = r;
    e->fixed = e->place = e->whole = 0;
    return !p->s->bad;
}

static int assign(P *p, Ex *e)
{
    static const char *const kOps[] = { "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=" };
    const char *op = NULL;
    Ex r;
    Ty want;
    int i;
    if (++p->deep > DEEP)
        return fail(p, "too deep");
    if (!choice(p, e))
        return 0;
    for (i = 0; i < 9 && !op; i++)
        if (at(p, kOps[i]))
            op = kOps[i];
    if (op) {
        if (!e->place)
            return fail(p, "not a place");
        p->t++;
        if (!assign(p, &r))
            return 0;
        want = e->t;
        if (i > 1) {
            if (!is_num(e) || !is_num(&r))
                return fail(p, "not a number");
            if (e->t.type != kind_of(e->t.type, r.t.type) || *op == '%' || (is_mat(want) && is_mat(r.t))) { /* a = kind(a op b) */
                PpTok sign = { op, 1, PP_SIGN, 0, 0, 0 };
                Str copy = { 0 };
                Ex l = *e;
                size_t n = e->to - e->from;
                str_add(&copy, p->s->p + e->from, n);
                if (copy.bad)
                    return fail(p, "no room");
                n = put(p, e->to, copy.p);
                str_free(&copy);
                l.from = e->to;
                l.to = e->to + n;
                r.from += n;
                r.to += n;
                around(p, &r, "(", ")");
                if (!combine(p, &l, &r, &sign) || !conv(p, &l, want))
                    return 0;
                put(p, e->to, " = ");
                goto done;
            }
            if (is_one(r.t) && !is_one(want))
                want.cols = want.rows = 1;
            else if (is_mat(want) != is_mat(r.t))
                return fail(p, "a vector and a matrix");
        }
        if (!conv(p, &r, want))
            return 0;
        {
            char text[8] = " ";
            strcat(text, op);
            strcat(text, " ");
            put(p, e->to, text);
        }
    done:
        e->to = p->s->n;
        e->place = e->fixed = e->whole = 0;
    }
    p->deep--;
    return !p->s->bad;
}

/* ---- statements ---- */

static int list(P *p, Ex *e, Ty t) /* { a, b, c } */
{
    char b[16];
    uint32_t n = 0;
    begin(p, e);
    if (++p->deep > DEEP)
        return fail(p, "too deep");
    e->fixed = 1;
    p->t++;
    while (!at(p, "}")) {
        Ex a;
        Ty one = t;
        one.count = 0;
        if (n && !need(p, ","))
            return 0;
        if (at(p, "}"))
            break;
        if (n)
            str_z(p->s, ", ");
        if (at(p, "{") ? !t.count || !list(p, &a, one) : !assign(p, &a))
            return fail(p, "not a list");
        if (!t.count) { /* a vector's numbers */
            one.cols = one.rows = 1;
            if (is_num(&a) && !is_one(a.t))
                one = vec(t.type, a.t.cols);
        }
        if (!conv(p, &a, one))
            return 0;
        e->fixed &= a.fixed;
        n++;
    }
    p->t++;
    p->deep--;
    e->to = p->s->n;
    if (t.count && n != t.count)
        return fail(p, "a list of another length");
    opening(b, t);
    if (t.count) {
        b[strlen(b) - 1] = 0;
        strcat(b, "[](");
    }
    around(p, e, b, ")");
    e->t = t;
    return 1;
}

static void type_out(P *p, Ty t)
{
    if (t.kind == VALUE)
        glsl_type(p->s, t.type, t.cols, t.rows);
    else if (t.kind == STRUCT)
        name_out(p->s, "s_", p->structs[t.type]);
    else
        str_z(p->s, t.kind == TEXTURE ? "sampler2D" : t.kind == SHADOW ? "sampler2DShadow" : "void");
}

static int length(P *p, Ty *t) /* [3] after a name */
{
    const PpTok *from;
    int32_t n;
    if (!take(p, "["))
        return 1;
    for (from = p->t; p->t < p->end && !at(p, "]"); p->t++)
        ;
    n = pp_number(from, (uint32_t)(p->t - from));
    if (n < 1 && p->t == from + 1) {
        const Var *v = find_var(p, from);
        n = v && v->fixed ? v->value : 0;
    }
    if (n < 1 || n > 4096 || t->count)
        return fail(p, "a list this long");
    t->count = (uint32_t)n;
    return need(p, "]");
}

static void zero(P *p, Ty t) /* " = vec3(0.0)": Direct3D starts them at nothing */
{
    static const char *const kZero[] = { "0.0)", "0)", "0u)", "false)" };
    char b[16];
    if (t.count || t.kind != VALUE)
        return;
    str_z(p->s, " = ");
    str_z(p->s, opening(b, t));
    str_z(p->s, kZero[t.type & 3]);
}

/* float a = 1, b[2]; from after the type. global: outside of functions, where only fixed values can be given;
   the others are given in wl_start. row: the start of a for, which has to stay one declaration. */
static int declare(P *p, Ty base, int fixed, int global, int row)
{
    int first = 1;
    do {
        const PpTok *name = p->t;
        Ty t = base;
        size_t from = p->s->n;
        Var *v, was;
        Ex e;
        int given = 0;
        if (p->t >= p->end || name->kind != PP_NAME || (base.kind != VALUE && base.kind != STRUCT))
            return fail(p, "not a name");
        p->t++;
        if (!length(p, &t))
            return 0;
        memset(&was, 0, sizeof was);
        was.name = name;
        was.id = find_var(p, name) ? p->ids + 1 : 0;
        if (!first && row)
            str_z(p->s, ", ");
        else
            type_out(p, t);
        str_z(p->s, " ");
        var_out(p->s, &was);
        if (t.count) {
            str_z(p->s, "[");
            str_int(p->s, (int32_t)t.count);
            str_z(p->s, "]");
        }
        memset(&e, 0, sizeof e);
        if (take(p, "=")) {
            size_t is = p->s->n;
            str_z(p->s, " = ");
            given = 1;
            if (!(at(p, "{") ? list(p, &e, t) : assign(p, &e)))
                return 0;
            if (!same_ty(e.t, t) && !conv(p, &e, t))
                return 0;
            if (global && !e.fixed) {
                var_out(&p->start, &was);
                str_add(&p->start, p->s->p + is, p->s->n - is);
                str_z(&p->start, ";\n");
                p->s->n = is;
                given = 0;
            }
        }
        if (!given)
            zero(p, t);
        else if (fixed && e.fixed && !row)
            put(p, from, "const ");
        if (!row)
            str_z(p->s, ";\n");
        v = add_var(p, name, t);
        if (!v)
            return 0;
        v->fixed = (uint8_t)(fixed && given && e.fixed && !row);
        v->value = e.value;
        first = 0;
    } while (take(p, ","));
    return !p->s->bad && !p->start.bad;
}

static int declares(P *p, Ty *t, int *fixed) /* whether a declaration starts here; reads up to the name */
{
    const PpTok *was = p->t;
    *fixed = 0;
    while (at(p, "const") || at(p, "static")) {
        *fixed |= at(p, "const");
        p->t++;
    }
    if (p->t < p->end && type_at(p, p->t, t) && p->end - p->t > 1 && p->t[1].kind == PP_NAME) {
        p->t++;
        return 1;
    }
    p->t = was;
    return 0;
}

static int row(P *p, const char *end) /* a, b, c: worked out one after the other */
{
    Ex e;
    int n = 0;
    while (!at(p, end)) {
        if (n++ && !need(p, ","))
            return 0;
        if (n > 1)
            str_z(p->s, ", ");
        if (!assign(p, &e))
            return 0;
    }
    return 1;
}

static int statement(P *p);

static int block(P *p) /* from after the { */
{
    uint32_t was = p->var_count;
    str_z(p->s, "{\n");
    while (!at(p, "}"))
        if (p->t >= p->end || !statement(p))
            return fail(p, "not finished");
    p->t++;
    str_z(p->s, "}\n");
    p->var_count = was;
    return 1;
}

static int condition(P *p)
{
    Ex e;
    return assign(p, &e) && (is_num(&e) || fail(p, "not a number")) && conv(p, &e, kBool);
}

static int inner(P *p) /* the statement of an if or a for, always in {} */
{
    uint32_t was = p->var_count;
    int ok;
    if (take(p, "{"))
        return block(p);
    str_z(p->s, "{\n");
    ok = statement(p);
    str_z(p->s, "}\n");
    p->var_count = was;
    return ok;
}

static int statement_of(P *p)
{
    Ty t;
    int fixed;
    while (at(p, "[") && p->end - p->t > 1 && p->t[1].kind == PP_NAME) { /* [loop], [unroll(8)] */
        while (p->t < p->end && !at(p, "]"))
            p->t++;
        if (!need(p, "]"))
            return 0;
    }
    if (take(p, ";"))
        return 1;
    if (take(p, "{"))
        return block(p);
    if (take(p, "if")) {
        str_z(p->s, "if (");
        if (!need(p, "(") || !condition(p) || !need(p, ")"))
            return 0;
        str_z(p->s, ") ");
        if (!inner(p))
            return 0;
        if (take(p, "else")) {
            str_z(p->s, "else ");
            return inner(p);
        }
        return 1;
    }
    if (take(p, "for")) {
        uint32_t was = p->var_count;
        str_z(p->s, "for (");
        if (!need(p, "("))
            return 0;
        if (declares(p, &t, &fixed) ? !declare(p, t, 0, 0, 1) : !row(p, ";"))
            return 0;
        str_z(p->s, "; ");
        if (!need(p, ";") || (!at(p, ";") && !condition(p)) || !need(p, ";"))
            return 0;
        str_z(p->s, "; ");
        if (!row(p, ")") || !need(p, ")"))
            return 0;
        str_z(p->s, ") ");
        if (!inner(p))
            return 0;
        p->var_count = was;
        return 1;
    }
    if (take(p, "while")) {
        str_z(p->s, "while (");
        if (!need(p, "(") || !condition(p) || !need(p, ")"))
            return 0;
        str_z(p->s, ") ");
        return inner(p);
    }
    if (take(p, "do")) {
        str_z(p->s, "do ");
        if (!inner(p) || !need(p, "while") || !need(p, "("))
            return 0;
        str_z(p->s, "while (");
        if (!condition(p) || !need(p, ")") || !need(p, ";"))
            return 0;
        str_z(p->s, ");\n");
        return 1;
    }
    if (take(p, "return")) {
        Ex e;
        str_z(p->s, "return");
        if (!at(p, ";")) {
            if (p->returns.kind == NOTHING)
                return fail(p, "nothing is asked for");
            str_z(p->s, " ");
            if (!assign(p, &e) || !conv(p, &e, p->returns))
                return 0;
        }
        str_z(p->s, ";\n");
        return need(p, ";");
    }
    if (at(p, "break") || at(p, "continue") || at(p, "discard")) {
        str_add(p->s, p->t->s, p->t->len);
        str_z(p->s, ";\n");
        p->t++;
        return need(p, ";");
    }
    if (declares(p, &t, &fixed))
        return declare(p, t, fixed, 0, 0) && need(p, ";");
    if (!row(p, ";"))
        return 0;
    str_z(p->s, ";\n");
    return need(p, ";");
}

static int statement(P *p)
{
    int ok;
    if (p->bad || ++p->deep > DEEP)
        return fail(p, "too deep");
    ok = statement_of(p);
    p->deep--;
    return ok && !p->s->bad;
}

/* ---- what stands outside of functions ---- */

static int is_function(const P *p) { return p->end - p->t > 2 && p->t[1].kind == PP_NAME && pp_is(p->t + 2, "("); }

static int function(P *p, int only_list) /* only_list: the first time round, to know them all */
{
    uint32_t was = p->var_count, first = p->param_count, i, k;
    Fn f;
    memset(&f, 0, sizeof f);
    type_at(p, p->t, &f.t);
    f.name = p->t + 1;
    f.first = first;
    p->t += 3;
    if (!only_list) {
        type_out(p, f.t);
        str_z(p->s, " ");
        fn_out(p->s, &f);
        str_z(p->s, "(");
    }
    if (at(p, "void") && at2(p, 1, ")"))
        p->t++;
    while (!at(p, ")")) {
        Param q;
        const PpTok *name;
        memset(&q, 0, sizeof q);
        if (f.count++ && !need(p, ","))
            return 0;
        for (; p->t < p->end; p->t++) {
            if (at(p, "out"))
                q.how = PASS_OUT;
            else if (at(p, "inout"))
                q.how = PASS_BOTH;
            else if (!at(p, "in") && !at(p, "const") && !at(p, "uniform"))
                break;
        }
        if (p->end - p->t < 3 || !type_at(p, p->t, &q.t) || q.t.kind == NOTHING || p->t[1].kind != PP_NAME)
            return fail(p, "a function's values");
        name = p->t + 1;
        p->t += 2;
        if (!length(p, &q.t))
            return 0;
        if (only_list) {
            if (!grow((void **)&p->params, &p->param_cap, p->param_count, sizeof q))
                return fail(p, "too many functions");
            p->params[p->param_count++] = q;
        } else {
            const Var *v = add_var(p, name, q.t);
            if (!v)
                return 0;
            str_z(p->s, f.count > 1 ? ", " : "");
            str_z(p->s, q.how == PASS_OUT ? "out " : q.how == PASS_BOTH ? "inout " : "");
            type_out(p, q.t);
            str_z(p->s, " ");
            var_out(p->s, v);
            if (q.t.count) {
                str_z(p->s, "[");
                str_int(p->s, (int32_t)q.t.count);
                str_z(p->s, "]");
            }
        }
    }
    p->t++;
    if (only_list) {
        for (i = 0; i < p->fn_count; i++) {
            const Fn *g = &p->fns[i];
            for (k = 0; g->count == f.count && same(g->name, f.name) && k < f.count && same_ty(p->params[g->first + k].t, p->params[first + k].t); k++)
                ;
            if (g->count == f.count && same(g->name, f.name) && k == f.count)
                break;
        }
        if (i == p->fn_count) {
            if (!grow((void **)&p->fns, &p->fn_cap, p->fn_count, sizeof f))
                return fail(p, "too many functions");
            p->fns[p->fn_count++] = f;
        }
        return 1;
    }
    if (take(p, ";")) {
        str_z(p->s, ");\n");
        p->var_count = was;
        return 1;
    }
    str_z(p->s, ")\n");
    p->returns = f.t;
    if (!need(p, "{") || !block(p))
        return 0;
    p->var_count = was;
    return 1;
}

static int structure(P *p, int only_list) /* struct A { float2 a; float b, c[2]; }; */
{
    const PpTok *name = ++p->t;
    if (p->end - p->t < 2 || name->kind != PP_NAME || !at2(p, 1, "{") || (only_list && p->struct_count > 15))
        return fail(p, "a struct of this kind");
    p->t += 2;
    if (!only_list) {
        name_out(p->s, "struct s_", name);
        str_z(p->s, " {\n");
    }
    while (!take(p, "}")) {
        Field f = { 0 };
        Ty t;
        if (p->t >= p->end || !type_at(p, p->t++, &t) || (t.kind != VALUE && t.kind != STRUCT))
            return fail(p, "a struct of this kind");
        do {
            f.name = p->t;
            f.t = t;
            f.of = (uint8_t)p->struct_count;
            if (p->t >= p->end || p->t++->kind != PP_NAME || !length(p, &f.t))
                return fail(p, "a struct of this kind");
            if (only_list) {
                if (!grow((void **)&p->fields, &p->field_cap, p->field_count, sizeof f))
                    return fail(p, "too many structs");
                p->fields[p->field_count++] = f;
                continue;
            }
            type_out(p, f.t);
            name_out(p->s, " m_", f.name);
            if (f.t.count) {
                str_z(p->s, "[");
                str_int(p->s, (int32_t)f.t.count);
                str_z(p->s, "]");
            }
            str_z(p->s, ";\n");
        } while (take(p, ","));
        if (!need(p, ";"))
            return 0;
    }
    if (only_list)
        p->structs[p->struct_count++] = name;
    else
        str_z(p->s, "};\n");
    return need(p, ";");
}

static int outside(P *p, int only_list)
{
    while (p->t < p->end && !p->bad) {
        Ty t;
        int fixed;
        const PpTok *was;
        if (take(p, ";"))
            continue;
        if (at(p, "struct")) {
            if (!structure(p, only_list))
                return 0;
            continue;
        }
        was = p->t;
        while (at(p, "inline") || at(p, "static") || at(p, "const"))
            p->t++;
        if (p->t < p->end && type_at(p, p->t, &t) && is_function(p)) {
            if (!function(p, only_list))
                return 0;
        } else if (!only_list) {
            p->t = was;
            if (!declares(p, &t, &fixed) || !declare(p, t, fixed, 1, 0) || !need(p, ";"))
                return fail(p, "something nobody knows");
            continue;
        } else if (p->t == p->end) {
            break;
        }
        if (only_list) { /* on to the end of it */
            int deep = 0;
            for (; p->t < p->end; p->t++) {
                if (at(p, "{"))
                    deep++;
                else if (at(p, "}") && !--deep && !at2(p, 1, ";") && !at2(p, 1, ","))
                    break;
                else if (at(p, ";") && deep <= 0)
                    break;
            }
            if (p->t < p->end)
                p->t++;
        }
    }
    return !p->bad;
}

static const char kHelpers[] =
    "#define wl_mul(a, b) ((b) * (a))\n"
    "#define wl_sat(a) clamp(a, 0.0, 1.0)\n"
    "#define wl_pick(c, a, b) mix(b, a, c)\n"
    "#define wl_rcp(a) (1.0 / (a))\n"
    "#define wl_log10(a) (log2(a) * 0.30102999566)\n"
    "#define wl_mad(a, b, c) ((a) * (b) + (c))\n"
    "#define wl_load(t, u, r) texelFetch(t, ivec2((u) * (r)), 0)\n"
    "#define wl_nearer(t, u, d) textureLod(t, vec3(u, d), 0.0)\n";
static const char kFmod[] =
    "float wl_fmod(float a, float b) { return a - b * trunc(a / b); }\n"
    "vec2 wl_fmod(vec2 a, vec2 b) { return a - b * trunc(a / b); }\n"
    "vec3 wl_fmod(vec3 a, vec3 b) { return a - b * trunc(a / b); }\n"
    "vec4 wl_fmod(vec4 a, vec4 b) { return a - b * trunc(a / b); }\n";
/* 0 to the power 0: 1 on Direct3D's drivers, nothing in particular in OpenGL (Mesa's NaN made a whole layer vanish). */
static const char kPow[] =
    "float wl_pow(float a, float b) { return a == 0.0 && b == 0.0 ? 1.0 : pow(a, b); }\n"
    "vec2 wl_pow(vec2 a, vec2 b) { return mix(pow(a, b), vec2(1.0), equal(abs(a) + abs(b), vec2(0.0))); }\n"
    "vec3 wl_pow(vec3 a, vec3 b) { return mix(pow(a, b), vec3(1.0), equal(abs(a) + abs(b), vec3(0.0))); }\n"
    "vec4 wl_pow(vec4 a, vec4 b) { return mix(pow(a, b), vec4(1.0), equal(abs(a) + abs(b), vec4(0.0))); }\n";
static const char kClip[] =
    "void wl_clip(float a) { if (a < 0.0) discard; }\n"
    "void wl_clip(vec2 a) { if (any(lessThan(a, vec2(0.0)))) discard; }\n"
    "void wl_clip(vec3 a) { if (any(lessThan(a, vec3(0.0)))) discard; }\n"
    "void wl_clip(vec4 a) { if (any(lessThan(a, vec4(0.0)))) discard; }\n";

int glsl_write(Str *out, const PpText *text, const uint8_t *drop, const GlslName *names, uint32_t count, Str *why)
{
    P p;
    Str s = { 0 };
    PpTok *t = nat_alloc(((size_t)text->n + 1) * sizeof *t);
    uint32_t i, n = 0;
    int ok = 0;
    memset(&p, 0, sizeof p);
    p.why = why;
    p.s = &s;
    if (!t)
        return 0;
    for (i = 0; i < text->n; i++)
        if (drop[i] != 1)
            t[n++] = text->t[i];
    p.t = t;
    p.end = t + n;
    for (i = 0; i < count; i++) {
        Ty y = vec(names[i].type, names[i].cols);
        y.rows = names[i].rows;
        y.count = names[i].count;
        if (names[i].texture) {
            memset(&y, 0, sizeof y);
            y.kind = names[i].compare ? SHADOW : TEXTURE;
        }
        if (!add_var(&p, names[i].name, y))
            goto done;
    }
    if (!outside(&p, 1))
        goto done;
    p.t = t;
    if (!outside(&p, 0) || s.bad || p.start.bad)
        goto done;
    str_z(out, kHelpers);
    if (p.helpers & H_FMOD)
        str_z(out, kFmod);
    if (p.helpers & H_POW)
        str_z(out, kPow);
    if (p.helpers & H_CLIP)
        str_z(out, kClip);
    str_add(out, s.p ? s.p : "", s.n);
    str_z(out, "void wl_start() {\n");
    str_add(out, p.start.p ? p.start.p : "", p.start.n);
    str_z(out, "}\n");
    ok = !out->bad;
done:
    nat_free(t);
    nat_free(p.vars);
    nat_free(p.fns);
    nat_free(p.params);
    nat_free(p.fields);
    str_free(&p.start);
    str_free(&s);
    return ok;
}
#endif
