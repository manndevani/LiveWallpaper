/* prep.c - a shader's text without its macros: see native.h. */
#include "native.h"
#include <string.h>

#define MAX_TEXT (16u << 20)
#define MAX_TOKENS 1000000u /* a macro that doubles itself stops here */
#define MAX_DEEP 64

/* ---- text that grows ---- */

void str_add(Str *s, const char *p, size_t n)
{
    if (s->bad)
        return;
    if (n + 1 > s->cap - s->n) {
        size_t cap = s->cap ? s->cap : 1024;
        char *q;
        while (cap - s->n < n + 1 && cap < MAX_TEXT)
            cap *= 2;
        q = cap - s->n < n + 1 ? NULL : nat_alloc(cap);
        if (!q) {
            s->bad = 1;
            return;
        }
        if (s->n)
            memcpy(q, s->p, s->n);
        nat_free(s->p);
        s->p = q;
        s->cap = cap;
    }
    memcpy(s->p + s->n, p, n);
    s->n += n;
    s->p[s->n] = 0;
}

static size_t z_len(const char *z)
{
    size_t n = 0;
    while (z[n])
        n++;
    return n;
}

void str_z(Str *s, const char *z) { str_add(s, z, z_len(z)); }

void str_int(Str *s, int32_t v)
{
    char b[12];
    int i = 12;
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    do
        b[--i] = (char)('0' + u % 10);
    while (u /= 10);
    if (v < 0)
        b[--i] = '-';
    str_add(s, b + i, (size_t)(12 - i));
}

void str_free(Str *s)
{
    nat_free(s->p);
    memset(s, 0, sizeof *s);
}

/* ---- includes ---- */

typedef struct Seen { const char *name; size_t len; struct Seen *before; } Seen;

static const char *spaces(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    return p;
}

static int include(Str *out, Bytes text, FindFile find, void *with, Str *missing, Seen **seen, int deep)
{
    const char *p = (const char *)text.p, *e = p + text.n;
    if (text.n >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3))
        p += 3;
    while (p < e) {
        const char *l = p, *s, *q;
        while (p < e && *p != '\n' && *p != '\r')
            p++;
        s = spaces(l, p);
        if (p - s > 9 && !memcmp(s, "#include", 8) && (s[8] == ' ' || s[8] == '\t') && *(s = spaces(s + 8, p)) == '"') {
            for (q = ++s; q < p && *q != '"'; q++)
                ;
            if (q < p && q > s) {
                Seen *k;
                for (k = *seen; k && !(k->len == (size_t)(q - s) && !memcmp(k->name, s, k->len)); k = k->before)
                    ;
                if (!k) { /* each file once */
                    Str name = { 0 };
                    Bytes inc = { 0 };
                    if (!(k = nat_alloc(sizeof *k)))
                        return 0;
                    k->name = s;
                    k->len = (size_t)(q - s);
                    k->before = *seen;
                    *seen = k;
                    str_z(&name, "shaders/");
                    str_add(&name, s, k->len);
                    if (!name.bad)
                        inc = find(with, name.p, name.n);
                    if (!inc.p && missing && !name.bad) {
                        str_add(missing, name.p, name.n);
                        str_z(missing, "\n");
                    }
                    str_free(&name);
                    if (inc.p && (deep > MAX_DEEP || !include(out, inc, find, with, missing, seen, deep + 1)))
                        return 0;
                }
                l = p; /* the line itself goes */
            }
        }
        str_add(out, l, (size_t)(p - l));
        if (p < e) {
            p += *p == '\r' && p + 1 < e && p[1] == '\n' ? 2 : 1;
            str_add(out, "\n", 1);
        }
    }
    return !out->bad;
}

int pp_include(Str *out, Bytes text, FindFile find, void *with, Str *missing)
{
    Seen *seen = NULL, *k;
    int ok = include(out, text, find, with, missing, &seen, 0);
    while ((k = seen)) {
        seen = k->before;
        nat_free(k);
    }
    return ok;
}

/* ---- the preprocessor ---- */

typedef struct { PpTok *t; uint32_t n, cap; } List;

typedef struct Macro {
    struct Macro *next;  /* in its hash slot */
    PpTok name;
    PpTok *params, *body;
    uint32_t param_count, body_count;
    uint8_t takes, ours, busy; /* takes: written with (); ours: from `defines`, not the shader */
} Macro;

/* Where tokens come from: a macro's text or an argument, and under them the file. */
typedef struct Feed { struct Feed *under; const PpTok *t; uint32_t n, at; Macro *of; int wall; } Feed;

typedef struct Block { struct Block *next; size_t used, size; } Block;

typedef struct {
    const char *p, *e;   /* the file */
    int fresh;           /* at the start of a line */
    int ours;
    Feed *feed;
    int feeds;
    Macro *slot[256];
    struct { uint8_t on, done, up; } ifs[MAX_DEEP];
    int if_count, if_over;
    Block *mem;
    uint32_t made;
    int bad;
} Pp;

static void *keep(Pp *x, size_t n) /* lives as long as the result */
{
    Block *b = x->mem;
    n = (n + 7) & ~(size_t)7;
    if (!b || b->size - b->used < n) {
        size_t size = n > 60000 ? n : 60000;
        b = nat_alloc(sizeof *b + size);
        if (!b) {
            x->bad = 1;
            return NULL;
        }
        b->size = size;
        b->next = x->mem;
        x->mem = b;
    }
    b->used += n;
    return (char *)(b + 1) + b->used - n;
}

static void push(Pp *x, List *l, PpTok t)
{
    if (l->n == l->cap) {
        uint32_t cap = l->cap ? l->cap * 2 : 32;
        PpTok *q = nat_alloc((size_t)cap * sizeof *q);
        if (!q) {
            x->bad = 1;
            return;
        }
        if (l->n)
            memcpy(q, l->t, (size_t)l->n * sizeof *q);
        nat_free(l->t);
        l->t = q;
        l->cap = cap;
    }
    if (++x->made > MAX_TOKENS * 4u)
        x->bad = 1;
    l->t[l->n++] = t;
}

int pp_is(const PpTok *t, const char *z)
{
    uint32_t i;
    for (i = 0; i < t->len; i++)
        if (z[i] != t->s[i]) /* z's 0 stops it: no token holds one */
            return 0;
    return !z[i];
}

static int same(const PpTok *a, const PpTok *b) { return a->len == b->len && !memcmp(a->s, b->s, a->len); }
static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int digit(char c) { return c >= '0' && c <= '9'; }

static uint32_t slot_of(const PpTok *t)
{
    uint32_t h = 2166136261u, i;
    for (i = 0; i < t->len; i++)
        h = (h ^ (uint8_t)t->s[i]) * 16777619u;
    return h & 255;
}

static Macro *find_macro(Pp *x, const PpTok *t)
{
    Macro *m;
    for (m = x->slot[slot_of(t)]; m && !same(&m->name, t); m = m->next)
        ;
    return m;
}

/* The next token of the file, on this line only (kind 0 at its end) or on any. Comments are spaces. */
static PpTok lex(Pp *x, int one_line)
{
    PpTok t = { 0 };
    const char *p = x->p, *e = x->e;
    for (;; t.space = 1) {
        if (p >= e)
            break;
        if (*p == '\\' && p + 1 < e && p[1] == '\n') {
            p += 2;
        } else if (*p == '\n') {
            if (one_line)
                break;
            p++;
            t.line = 1;
            x->fresh = 1;
        } else if (*p == '/' && p + 1 < e && p[1] == '/') {
            while (p < e && *p != '\n')
                p += *p == '\\' && p + 1 < e ? 2 : 1;
        } else if (*p == '/' && p + 1 < e && p[1] == '*') {
            for (p += 2; p < e && !(*p == '*' && p + 1 < e && p[1] == '/'); p++)
                ;
            p = p < e ? p + 2 : e;
        } else if ((uint8_t)*p <= ' ') {
            p++;
        } else {
            break;
        }
    }
    if (p < e && !(one_line && *p == '\n')) {
        t.s = p;
        if (letter(*p)) {
            t.kind = PP_NAME;
            while (p < e && (letter(*p) || digit(*p)))
                p++;
        } else if (digit(*p) || (*p == '.' && p + 1 < e && digit(p[1]))) {
            t.kind = PP_NUMBER;
            while (p < e && (letter(*p) || digit(*p) || *p == '.' ||
                             ((*p == '+' || *p == '-') && (p[-1] | 32) == 'e' && !(t.s[0] == '0' && (t.s[1] | 32) == 'x'))))
                p++;
        } else {
            static const char two[] = "## == != <= >= && || ++ -- += -= *= /= %= << >> &= |= ^= ";
            const char *q;
            t.kind = PP_SIGN;
            p++;
            for (q = two; p < e && *q; q += 3)
                if (q[0] == p[-1] && q[1] == *p) {
                    p++;
                    break;
                }
        }
        t.len = (uint32_t)(p - t.s);
    }
    x->p = p;
    return t;
}

static int active(const Pp *x) { return !x->if_over && (!x->if_count || x->ifs[x->if_count - 1].on); }

static PpTok *kept(Pp *x, const List *l)
{
    PpTok *t = keep(x, (size_t)(l->n ? l->n : 1) * sizeof *t);
    if (t && l->n)
        memcpy(t, l->t, (size_t)l->n * sizeof *t);
    return t;
}

static void define(Pp *x)
{
    PpTok name = lex(x, 1), t;
    List params = { 0 }, body = { 0 };
    Macro *m;
    if (name.kind != PP_NAME)
        return;
    m = find_macro(x, &name);
    if (!m) {
        uint32_t h = slot_of(&name);
        if (!(m = keep(x, sizeof *m)))
            return;
        m->next = x->slot[h];
        x->slot[h] = m;
    }
    m->name = name;
    m->ours = (uint8_t)x->ours;
    m->takes = x->p < x->e && *x->p == '(';
    if (m->takes) {
        lex(x, 1);
        while ((t = lex(x, 1)).kind && !pp_is(&t, ")"))
            if (t.kind == PP_NAME)
                push(x, &params, t);
    }
    while ((t = lex(x, 1)).kind)
        push(x, &body, t);
    m->params = kept(x, &params);
    m->param_count = params.n;
    m->body = kept(x, &body);
    m->body_count = body.n;
    nat_free(params.t);
    nat_free(body.t);
}

static void undefine(Pp *x)
{
    PpTok name = lex(x, 1);
    Macro **m;
    if (name.kind == PP_NAME)
        for (m = &x->slot[slot_of(&name)]; *m; m = &(*m)->next)
            if (same(&(*m)->name, &name)) {
                if (!(*m)->busy)
                    *m = (*m)->next;
                return;
            }
}

/* ---- #if's sums ---- */

typedef struct { const PpTok *t, *e; int deep; } Sum;

static int64_t sum(Sum *s, int level);

static int64_t whole(const PpTok *t)
{
    int64_t v = 0;
    uint32_t i = 0;
    int base = 10;
    if (t->len > 2 && t->s[0] == '0' && (t->s[1] | 32) == 'x') {
        base = 16;
        i = 2;
    }
    for (; i < t->len; i++) {
        char c = t->s[i], l = (char)(c | 32);
        int d = digit(c) ? c - '0' : base == 16 && l >= 'a' && l <= 'f' ? l - 'a' + 10 : -1;
        if (d < 0) /* 1u, 1.0 */
            break;
        v = (v * base + d) & 0xffffffff;
    }
    return v;
}

static int64_t one(Sum *s)
{
    const PpTok *t = s->t;
    int64_t v;
    if (t >= s->e || s->deep > 200)
        return 0;
    s->t++;
    s->deep++;
    if (pp_is(t, "(")) {
        v = sum(s, 0);
        if (s->t < s->e && pp_is(s->t, ")"))
            s->t++;
    } else if (pp_is(t, "!"))
        v = !one(s);
    else if (pp_is(t, "-"))
        v = -one(s);
    else if (pp_is(t, "+"))
        v = one(s);
    else if (pp_is(t, "~"))
        v = ~one(s);
    else
        v = t->kind == PP_NUMBER ? whole(t) : 0;
    s->deep--;
    return v;
}

static int64_t sum(Sum *s, int level)
{
    static const struct { char sign[3]; uint8_t level; } kSigns[] = { { "||", 1 }, { "&&", 2 }, { "|", 3 }, { "^", 4 },
        { "&", 5 }, { "==", 6 }, { "!=", 6 }, { "<", 7 }, { ">", 7 }, { "<=", 7 }, { ">=", 7 }, { "<<", 8 }, { ">>", 8 },
        { "+", 9 }, { "-", 9 }, { "*", 10 }, { "/", 10 }, { "%", 10 } };
    enum { SIGNS = sizeof kSigns / sizeof *kSigns };
    int64_t a = one(s), b;
    while (s->t < s->e) {
        int i;
        for (i = 0; i < SIGNS && !pp_is(s->t, kSigns[i].sign); i++)
            ;
        if (i == SIGNS || kSigns[i].level <= level)
            break;
        s->t++;
        b = sum(s, kSigns[i].level);
        switch (i) {
        case 0: a = a || b; break;
        case 1: a = a && b; break;
        case 2: a |= b; break;
        case 3: a ^= b; break;
        case 4: a &= b; break;
        case 5: a = a == b; break;
        case 6: a = a != b; break;
        case 7: a = a < b; break;
        case 8: a = a > b; break;
        case 9: a = a <= b; break;
        case 10: a = a >= b; break;
        case 11: a = (int64_t)((uint64_t)a << (b & 31)); break;
        case 12: a >>= b & 31; break;
        case 13: a += b; break;
        case 14: a -= b; break;
        case 15: a = (int64_t)((uint64_t)a * (uint64_t)b); break;
        case 16: a = b ? a / b : 0; break;
        default: a = b ? a % b : 0; break;
        }
        a = (int32_t)a; /* as 32-bit numbers, so nothing can overflow */
    }
    return a;
}

int32_t pp_number(const PpTok *t, uint32_t n)
{
    Sum s;
    s.t = t;
    s.e = t + n;
    s.deep = 0;
    return (int32_t)sum(&s, 0);
}

static void write_out(Pp *x, List *out);

static void write_list(Pp *x, const PpTok *t, uint32_t n, List *out)
{
    Feed f = { 0 };
    f.under = x->feed;
    f.t = t;
    f.n = n;
    f.wall = 1;
    x->feed = &f;
    if (++x->feeds > 500)
        x->bad = 1;
    else
        write_out(x, out);
    while (x->feed != &f) { /* only after something went wrong */
        Feed *g = x->feed;
        g->of->busy = 0;
        x->feed = g->under;
        x->feeds--;
        nat_free(g);
    }
    x->feeds--;
    x->feed = f.under;
}

static int decide(Pp *x)
{
    List line = { 0 }, ready = { 0 };
    static const PpTok yes = { "1", 1, PP_NUMBER, 0, 0, 1 }, no = { "0", 1, PP_NUMBER, 0, 0, 1 };
    PpTok t;
    int v;
    while ((t = lex(x, 1)).kind) {
        if (t.kind == PP_NAME && pp_is(&t, "defined")) {
            int in;
            t = lex(x, 1);
            if ((in = t.kind && pp_is(&t, "(")))
                t = lex(x, 1);
            push(x, &line, t.kind == PP_NAME && find_macro(x, &t) ? yes : no);
            if (in)
                lex(x, 1);
        } else {
            push(x, &line, t);
        }
    }
    write_list(x, line.t, line.n, &ready);
    v = pp_number(ready.t, ready.n) != 0;
    nat_free(line.t);
    nat_free(ready.t);
    return v;
}

/* A line that starts with #. */
static void directive(Pp *x)
{
    PpTok d = lex(x, 1);
    int now = active(x), last = x->if_count - 1;
    if (pp_is(&d, "if") || pp_is(&d, "ifdef") || pp_is(&d, "ifndef")) {
        if (x->if_over || x->if_count == MAX_DEEP) {
            x->if_over++;
        } else {
            int on = 0;
            if (now && d.len == 2) {
                on = decide(x);
            } else if (now) {
                PpTok n = lex(x, 1);
                on = (n.kind == PP_NAME && find_macro(x, &n) != NULL) == (d.len == 5);
            }
            x->ifs[x->if_count].on = x->ifs[x->if_count].done = (uint8_t)on;
            x->ifs[x->if_count++].up = (uint8_t)now;
        }
    } else if (pp_is(&d, "endif")) {
        if (x->if_over)
            x->if_over--;
        else if (x->if_count)
            x->if_count--;
    } else if (!x->if_over && last >= 0 && (pp_is(&d, "elif") || pp_is(&d, "else"))) {
        int on = x->ifs[last].up && !x->ifs[last].done;
        x->ifs[last].on = 0;
        if (on && d.len == 4 && d.s[2] == 'i')
            on = decide(x);
        x->ifs[last].on = (uint8_t)on;
        x->ifs[last].done = (uint8_t)(x->ifs[last].done || on);
    } else if (now && pp_is(&d, "define")) {
        define(x);
    } else if (now && pp_is(&d, "undef")) {
        undefine(x);
    }
    while (lex(x, 1).kind) /* the rest of the line, and lines that mean nothing here (#version, #require) */
        ;
}

/* The next token from the macros being written out, then from the file. */
static PpTok next(Pp *x)
{
    PpTok t = { 0 };
    while (x->feed) {
        Feed *f = x->feed;
        if (f->at < f->n)
            return f->t[f->at++];
        if (f->wall)
            return t;
        f->of->busy = 0;
        x->feed = f->under;
        x->feeds--;
        nat_free(f);
    }
    for (;;) {
        int line;
        t = lex(x, 0);
        line = x->fresh;
        x->fresh = 0;
        if (!t.kind)
            return t;
        if (line && t.s[0] == '#' && t.len == 1) {
            directive(x);
            continue;
        }
        if (active(x))
            return t;
        while (x->p < x->e && *x->p != '\n') { /* a line that is off; a comment may still open on it */
            if (!lex(x, 1).kind)
                break;
        }
    }
}

/* Is the next token a "("? Leaves it there. */
static int opens(Pp *x)
{
    Feed *f;
    for (f = x->feed; f; f = f->under) {
        if (f->at < f->n)
            return pp_is(&f->t[f->at], "(");
        if (f->wall)
            return 0;
    }
    {
        const char *p = x->p;
        int fresh = x->fresh;
        PpTok t = lex(x, 0);
        x->p = p;
        x->fresh = fresh;
        return t.kind && pp_is(&t, "(");
    }
}

static const char *const kTypes[] = { "void", "float", "float2", "float3", "float4", "int", "int2", "int3", "int4", "uint",
    "uint2", "uint3", "uint4", "bool", "bool2", "bool3", "bool4", "float2x2", "float3x3", "float4x4", "float4x3" };

static int is_type(const PpTok *t)
{
    uint32_t i;
    for (i = 0; i < sizeof kTypes / sizeof *kTypes; i++)
        if (pp_is(t, kTypes[i]))
            return 1;
    return 0;
}

static PpTok joined(Pp *x, const PpTok *a, const PpTok *b)
{
    PpTok t = *a;
    char *s = keep(x, (size_t)a->len + b->len);
    if (s) {
        memcpy(s, a->s, a->len);
        memcpy(s + a->len, b->s, b->len);
        t.s = s;
        t.len = a->len + b->len;
        if (!t.kind || !a->len)
            t.kind = b->kind;
    }
    return t;
}

/* Writes a macro's use: its text goes on top of the feed, to be read (and written out) next. */
static void use(Pp *x, Macro *m, const PpTok *at)
{
    enum { MOST = 32 };
    List args = { 0 }, out = { 0 };
    uint32_t start[MOST + 1], count = 0, i, j;
    Feed *f;
    int deep = 0;
    if (m->takes) {
        PpTok t = next(x); /* the ( */
        start[0] = 0;
        for (;;) {
            t = next(x);
            if (!t.kind)
                break;
            if (!deep && pp_is(&t, ")"))
                break;
            if (!deep && pp_is(&t, ",") && count + 1 < MOST) {
                start[++count] = args.n;
                continue;
            }
            if (pp_is(&t, "(") || pp_is(&t, "["))
                deep++;
            else if (pp_is(&t, ")") || pp_is(&t, "]"))
                deep--;
            push(x, &args, t);
            if (x->bad)
                break;
        }
        start[++count] = args.n;
    }
    for (i = 0; i < m->body_count && !x->bad; i++) {
        const PpTok *b = &m->body[i];
        int paste = i + 1 < m->body_count && pp_is(&m->body[i + 1], "##");
        int pasted = i && pp_is(&m->body[i - 1], "##");
        uint32_t from = out.n;
        if (pp_is(b, "##"))
            continue;
        for (j = 0; j < m->param_count && !(b->kind == PP_NAME && same(b, &m->params[j])); j++)
            ;
        if (j == m->param_count) {
            push(x, &out, *b);
        } else if (j < count) {
            uint32_t a = start[j], end = start[j + 1];
            /* An argument is written out on its own first. Not next to ##, but our own names only join
               a texture's name there, which may stand behind a #define. */
            if ((!paste && !pasted) || m->ours)
                write_list(x, args.t + a, end - a, &out);
            else
                for (; a < end; a++)
                    push(x, &out, args.t[a]);
            if (out.n > from) {
                out.t[from].space = b->space;
                out.t[from].line = 0;
            }
        }
        if (pasted && from && out.n > from && !x->bad) {
            out.t[from - 1] = joined(x, &out.t[from - 1], &out.t[from]);
            for (j = from; j + 1 < out.n; j++)
                out.t[j] = out.t[j + 1];
            out.n--;
        }
    }
    if (out.n) {
        out.t[0].space = at->space;
        out.t[0].line = at->line;
    }
    f = nat_alloc(sizeof *f);
    if (!f) {
        x->bad = 1;
    } else {
        f->t = kept(x, &out);
        f->n = f->t ? out.n : 0;
        f->of = m;
        f->under = x->feed;
        x->feed = f;
        m->busy = 1;
        if (++x->feeds > 500)
            x->bad = 1;
    }
    nat_free(args.t);
    nat_free(out.t);
}

static void write_out(Pp *x, List *out)
{
    PpTok t;
    while (!x->bad && (t = next(x)).kind) {
        Macro *m = t.kind == PP_NAME && !t.fixed ? find_macro(x, &t) : NULL;
        if (m && m->busy) {
            t.fixed = 1;
        } else if (m && (!m->takes || opens(x))) {
            if (!(m->takes && m->ours && out->n && is_type(&out->t[out->n - 1]))) {
                use(x, m, &t);
                continue;
            }
            /* "float mod(float x, float y) {": a function of the shader's own with one of our names. As in
               Wallpaper Engine it gets another name, and every use keeps meaning ours. */
            {
                PpTok own = t;
                own.s = "wl_own_";
                own.len = 7;
                own = joined(x, &own, &t);
                own.fixed = 1;
                t = own;
            }
        }
        push(x, out, t);
        if (out->n > MAX_TOKENS)
            x->bad = 1;
    }
}

int pp_run(PpText *r, const char *defines, Bytes text)
{
    Pp *x = nat_alloc(sizeof *x);
    List out = { 0 };
    size_t n = z_len(defines);
    char *copy;
    memset(r, 0, sizeof *r);
    if (!x)
        return 0;
    copy = keep(x, n + 1);
    if (copy) {
        memcpy(copy, defines, n);
        x->p = copy;
        x->e = copy + n;
        x->fresh = x->ours = 1;
        write_out(x, &out);
        x->p = (const char *)text.p;
        x->e = x->p + text.n;
        x->fresh = 1;
        x->ours = x->if_count = x->if_over = 0;
        out.n = 0;
        write_out(x, &out);
    }
    while (x->feed) {
        Feed *f = x->feed;
        x->feed = f->under;
        nat_free(f);
    }
    r->t = out.t;
    r->n = out.n;
    r->cap = out.cap;
    r->memory = x->mem;
    n = (size_t)!x->bad;
    nat_free(x);
    if (!n)
        pp_free(r);
    return (int)n;
}

void pp_free(PpText *r)
{
    Block *b = r->memory;
    while (b) {
        Block *k = b->next;
        nat_free(b);
        b = k;
    }
    nat_free(r->t);
    memset(r, 0, sizeof *r);
}
