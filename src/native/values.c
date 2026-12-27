/* values.c - a scene's files and values: plain ones, ones tied to a setting of the scene, and ones that
 * keyframes move. A value that can change is written straight to where it is used (Link), so nothing is
 * looked up by name while the scene plays, and the JSON is gone once it is loaded. */
#include "scene.h"
#include <string.h>

/* ---- memory and text ---- */

void *keep(Scene *s, size_t n)
{
    Block *b = s->blocks;
    uint8_t *p;
    n = (n + 15) & ~(size_t)15;
    if (!b || n > b->size - b->used) {
        size_t size = n > 16000 ? n : 16000;
        b = nat_alloc(size + 64);
        if (!b) {
            s->failed = 1;
            return NULL;
        }
        b->size = size;
        if (n > 16000 && s->blocks) { /* a big one of its own: the block in use stays in use */
            b->next = s->blocks->next;
            s->blocks->next = b;
        } else {
            b->next = s->blocks;
            s->blocks = b;
        }
    }
    p = (uint8_t *)b + 64 - (uintptr_t)b % 16 + b->used;
    b->used += n;
    return p;
}

char *keep_text(Scene *s, const char *p, size_t n)
{
    char *t = keep(s, n + 1);
    if (t)
        memcpy(t, p, n);
    return t;
}

int room(void **p, uint32_t *cap, uint32_t want, size_t size)
{
    uint32_t n = *cap ? *cap : 16;
    void *q;
    if (want <= *cap)
        return 1;
    while (n < want) {
        if (n > 0x20000000)
            return 0;
        n *= 2;
    }
    q = nat_alloc((size_t)n * size);
    if (!q)
        return 0;
    if (*p)
        memcpy(q, *p, (size_t)*cap * size);
    nat_free(*p);
    *p = q;
    *cap = n;
    return 1;
}

int text_is(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

const char *text_after(const char *s, const char *start)
{
    while (*start)
        if (*s++ != *start++)
            return NULL;
    return s;
}

void text_join(char *out, size_t cap, const char *a, const char *b, const char *c)
{
    const char *part[3];
    size_t n = 0;
    int i;
    part[0] = a;
    part[1] = b;
    part[2] = c;
    for (i = 0; i < 3; i++)
        for (; *part[i] && n + 1 < cap; part[i]++)
            out[n++] = *part[i];
    out[n] = 0;
}

void cannot(Scene *s, const char *what, const char *which)
{
    Str line = { 0 };
    size_t i;
    str_z(&line, what);
    if (which) {
        str_z(&line, ": ");
        str_z(&line, which);
    }
    str_z(&line, "\n");
    if (line.bad) {
        s->failed = 1;
    } else {
        for (i = 0; i + line.n <= s->cannot.n; i++) /* said already */
            if ((!i || s->cannot.p[i - 1] == '\n') && !memcmp(s->cannot.p + i, line.p, line.n))
                break;
        if (i + line.n > s->cannot.n)
            str_add(&s->cannot, line.p, line.n);
        s->failed |= s->cannot.bad;
    }
    str_free(&line);
}

/* ---- files ---- */

Bytes scene_file(Scene *s, const char *name) { return s->host.find(s->host.with, name, strlen(name)); }

Ref scene_json(Scene *s, const char *name)
{
    Ref r = { 0 };
    Doc *d;
    for (d = s->docs; d && !text_is(d->name, name); d = d->next)
        ;
    if (!d) {
        d = keep(s, sizeof *d);
        if (!d || !(d->name = keep_text(s, name, strlen(name))))
            return r;
        d->ok = js_open(&d->j, scene_file(s, name));
        d->next = s->docs;
        s->docs = d;
    }
    r.j = &d->j;
    r.v = d->ok ? 1 : 0;
    return r;
}

/* ---- reading a value ---- */

int type_of(Ref r) { return r.v && r.v < r.j->n ? r.j->t[r.v].type : JS_NONE; }

Ref in(Ref o, const char *key)
{
    Ref r = o;
    r.v = type_of(o) == JS_OBJECT ? js_get(o.j, o.v, key) : 0;
    return r;
}

uint32_t length_of(Ref r)
{
    int t = type_of(r);
    return t == JS_ARRAY || t == JS_OBJECT ? r.j->t[r.v].count : 0;
}

Ref item(Ref list, uint32_t i)
{
    Ref r = list;
    if (type_of(list) != JS_ARRAY || i >= length_of(list)) {
        r.v = 0;
        return r;
    }
    for (r.v = js_first(list.j, list.v); i; i--)
        r.v = js_next(list.j, r.v);
    return r;
}

char *text_of(Scene *s, Ref r)
{
    size_t n;
    char *p;
    if (type_of(r) != JS_STRING)
        return NULL;
    n = js_str(r.j, r.v, NULL, 0);
    p = keep(s, n + 1);
    if (p)
        js_str(r.j, r.v, p, n + 1);
    return p;
}

double number(Ref r, double def)
{
    int t = type_of(r);
    return t == JS_TRUE ? 1 : t == JS_FALSE ? 0 : t == JS_NONE ? def : js_num(r.j, r.v, def);
}

int truth(Ref r, int def)
{
    switch (type_of(r)) {
    case JS_NONE: case JS_NULL: return def;
    case JS_FALSE: return 0;
    case JS_NUMBER: return js_num(r.j, r.v, 0) != 0;
    case JS_STRING: return r.j->t[r.v].len > 0;
    }
    return 1;
}

/* "1 0.5 0", or one number for all. Returns how many there are, 4 at most; 0: none, or not numbers.
   As Wallpaper Engine reads a text: split at spaces, each piece counts for the number it starts with, and what
   follows that ("0.05, 0.00" has a comma) is passed over. A piece that starts with none is 0. */
uint32_t numbers_exact(Ref r, double *out, uint32_t n)
{
    const char *p, *e, *after;
    uint32_t i;
    int t = type_of(r), any = 0;
    if (t == JS_NUMBER || t == JS_TRUE || t == JS_FALSE) {
        for (i = 0; i < n && i < 3; i++)
            out[i] = number(r, 0);
        return i;
    }
    if (t != JS_STRING)
        return 0;
    p = r.j->text + r.j->t[r.v].at;
    e = p + r.j->t[r.v].len;
    for (i = 0; i < n; i++) {
        double d;
        while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
            p++;
        if (p == e)
            break;
        d = nat_number(p, e, &after);
        any |= after != p;
        out[i] = d;
        while (p < e && *p != ' ')
            p++;
    }
    return any ? i : 0;
}

uint32_t numbers(Ref r, float *out, uint32_t n)
{
    double d[4];
    uint32_t i, k = numbers_exact(r, d, n < 4 ? n : 4);
    for (i = 0; i < k; i++)
        out[i] = (float)d[i];
    return k;
}

/* ---- the scene's settings ---- */

static const JsTok kTruths[3] = { { 0, 0, 0, 0, JS_NONE }, { 0, 0, 2, 0, JS_TRUE }, { 0, 0, 3, 0, JS_FALSE } };
static const Js kTruth = { "", 0, (JsTok *)kTruths, 3, 3 };

static int32_t prop_named(const Scene *s, Ref name)
{
    char t[256];
    uint32_t i;
    if (type_of(name) != JS_STRING || js_str(name.j, name.v, t, sizeof t) >= sizeof t)
        return -1;
    for (i = 0; i < s->props; i++)
        if (text_is(s->prop[i].name, t))
            return (int32_t)i;
    return -1;
}

static Ref prop_value(const Scene *s, int32_t i)
{
    Ref none = { 0 };
    return i < 0 ? none : s->prop[i].given.v ? s->prop[i].given : in(s->prop[i].self, "value");
}

/* Whether a value, written as text, is this text: a condition's "2" fits the number 2. */
int same_text(Ref v, const char *want)
{
    char t[256];
    const char *p, *e, *after;
    double d;
    switch (type_of(v)) {
    case JS_TRUE: return text_is(want, "true");
    case JS_FALSE: return text_is(want, "false");
    case JS_STRING: return js_str(v.j, v.v, t, sizeof t) < sizeof t && text_is(want, t);
    case JS_NUMBER:
        p = want;
        e = p + strlen(p);
        d = nat_number(p, e, &after);
        return after == e && e != p && d == number(v, 0);
    }
    return 0;
}

static char *plain_text(Scene *s, Ref r) /* a condition: text, number or yes/no */
{
    int t = type_of(r);
    if (t == JS_STRING)
        return text_of(s, r);
    if (t == JS_TRUE || t == JS_FALSE)
        return keep_text(s, t == JS_TRUE ? "true" : "false", t == JS_TRUE ? 4 : 5);
    return t == JS_NUMBER ? keep_text(s, r.j->text + r.j->t[r.v].at, r.j->t[r.v].len) : keep_text(s, "", 0);
}

/* Which setting decides a value, or -1. A 'text' setting is only a label: a value tied to it keeps its own. */
static int32_t decided_by(Scene *s, Ref r, char **equals)
{
    Ref u = in(r, "user");
    int32_t p;
    *equals = NULL;
    if (type_of(u) == JS_STRING) {
        p = prop_named(s, u);
        return p >= 0 && !s->prop[p].label && type_of(prop_value(s, p)) != JS_NONE ? p : -1;
    }
    if (type_of(u) != JS_OBJECT || (p = prop_named(s, in(u, "name"))) < 0)
        return -1;
    *equals = plain_text(s, in(u, "condition"));
    return *equals ? p : -1;
}

Ref value(Scene *s, Ref r)
{
    char *equals;
    int32_t p;
    uint32_t i;
    if (type_of(r) != JS_OBJECT)
        return r;
    if (r.j == &s->project) /* a setting itself (usershadervalues) */
        for (i = 0; i < s->props; i++)
            if (s->prop[i].self.v == r.v)
                return prop_value(s, (int32_t)i);
    if (!in(r, "value").v)
        return r;
    p = decided_by(s, r, &equals);
    if (p < 0)
        return in(r, "value");
    if (equals) {
        Ref t;
        t.j = &kTruth;
        t.v = same_text(prop_value(s, p), equals) ? 1 : 2;
        return t;
    }
    return prop_value(s, p);
}

static int there(Ref r) { return type_of(r) != JS_NONE && type_of(r) != JS_NULL; }
int changeable(Ref r) { return there(in(r, "user")) || there(in(r, "script")) || there(in(r, "animation")); }

/* ---- values that change ---- */

static void write(const Link *l, const double *f, uint32_t k) /* k numbers there are; the rest as for none */
{
    uint32_t i;
    for (i = 0; i < l->n; i++) {
        double d = i < k ? f[i] : l->def[i];
        if (l->kind == V_EXACT)
            ((double *)l->to)[i] = d;
        else
            ((float *)l->to)[i] = (float)d;
    }
}

static void put(const Link *l, Ref v)
{
    uint32_t k = 1;
    double f[4] = { 0 };
    if (l->kind == V_BOOL)
        f[0] = truth(v, l->def[0] != 0);
    else if (l->kind == V_NUM || (l->kind == V_EXACT && l->n == 1))
        f[0] = number(v, l->def[0]);
    else
        k = numbers_exact(v, f, l->n);
    write(l, f, k && type_of(v) == JS_STRING ? l->n : k); /* a text with too few ends in zeros */
    if (l->count)
        *l->count = (uint8_t)k;
}

static void put_anim(const Scene *s, const Link *l)
{
    const Anim *a = &s->anim[l->anim];
    float f[4];
    double d[4];
    uint32_t i, k = a->base_n == 1 ? 3 : a->base_n; /* one number counts for all three */
    anim_read(a, f);
    for (i = 0; i < 4; i++)
        d[i] = l->kind == V_BOOL ? f[0] != 0 : f[a->base_n == 1 ? 0 : i];
    write(l, d, k < 4 ? k : 4);
    if (l->count)
        *l->count = (uint8_t)k;
}

void tie(Scene *s, Ref r, int kind, uint32_t n, void *to, const float *def, uint8_t *count)
{
    Link l = { 0 };
    uint32_t i;
    int scripted = 0;
    Ref a = in(r, "animation");
    l.to = to;
    l.kind = (uint8_t)kind;
    l.n = (uint8_t)n;
    l.count = count;
    for (i = 0; def && i < n; i++)
        l.def[i] = def[i];
    l.prop = decided_by(s, r, &l.equals);
    if (r.j == &s->project)
        for (i = 0; i < s->props; i++)
            if (s->prop[i].self.v == r.v)
                l.prop = (int32_t)i;
    l.anim = l.prop < 0 && type_of(a) == JS_OBJECT ? anim_make(s, r, a) : -1;
    if (there(in(r, "script"))) /* the script is asked instead */
        scripted = 1;
    if (l.anim >= 0)
        put_anim(s, &l);
    else
        put(&l, value(s, r));
    if (l.anim < 0 && (l.prop < 0 || scripted))
        return;
    if (!room((void **)&s->link, &s->link_cap, s->links + 1, sizeof l)) {
        s->failed = 1;
        return;
    }
    s->link[s->links++] = l;
}

void values_step(Scene *s, double dt)
{
    uint32_t i;
    for (i = 0; i < s->anims; i++)
        if (s->anim[i].lead < 0)
            anim_step(&s->anim[i], dt);
    for (i = 0; i < s->anims; i++)
        if (s->anim[i].lead >= 0)
            anim_follow(&s->anim[i], &s->anim[s->anim[i].lead]);
    if (s->anims)
        for (i = 0; i < s->links; i++)
            if (s->link[i].anim >= 0)
                put_anim(s, &s->link[i]);
}

static void choose(Scene *s, Bytes settings) /* what the user chose, for the layers being made */
{
    uint32_t i;
    Ref r;
    js_close(&s->chosen);
    if (!js_open(&s->chosen, settings))
        js_close(&s->chosen);
    for (i = 0; i < s->props; i++) {
        r.j = &s->chosen;
        r.v = s->chosen.n ? js_get(&s->chosen, 1, s->prop[i].name) : 0;
        s->prop[i].given = in(r, "value").v ? in(r, "value") : r;
    }
}

int scene_set(Scene *s, Bytes settings)
{
    Js j;
    uint32_t i, k;
    int said = 1;
    if (!js_open(&j, settings)) {
        js_close(&j);
        return 0;
    }
    for (i = 0; i < s->props; i++) {
        Prop *p = &s->prop[i];
        Ref v;
        int was = p->changed;
        v.j = &j;
        v.v = js_get(&j, 1, p->name);
        p->changed = v.v != 0;
        if (!v.v && !was)
            continue;
        if (!v.v)
            v = p->self; /* back to the scene's own */
        if (in(v, "value").v)
            v = in(v, "value");
        if (p->picture) {
            char now[300];
            now[0] = 0;
            js_str(v.j, type_of(v) == JS_STRING ? v.v : 0, now, sizeof now);
            if (!text_is(now, p->picture))
                said = 2;
        }
        for (k = 0; k < s->links; k++) {
            const Link *l = &s->link[k];
            if (l->prop == (int32_t)i && l->equals)
                write(l, (double[1]){ same_text(v, l->equals) }, 1);
            else if (l->prop == (int32_t)i)
                put(l, v);
        }
        for (k = 0; k < s->nodes; k++)
            if (s->node[k].layer && s->node[k].layer->text)
                text_settings(s, s->node[k].layer->text, (int32_t)i, v);
    }
    for (i = 0; i < s->nodes; i++)
        if (s->node[i].layer && s->node[i].layer->figure)
            figure_settings(s, s->node[i].layer->figure);
    if (s->makes) { /* for the layers its scripts make from now on */
        char *text = nat_alloc(settings.n + 1);
        if (text) {
            Bytes b;
            memcpy(text, settings.p, settings.n);
            b.p = (const uint8_t *)text;
            b.n = settings.n;
            choose(s, b);
            nat_free(s->chosen_text);
            s->chosen_text = text;
        }
    }
    scripts_set(s, &j);
    js_close(&j);
    return said;
}

int values_open(Scene *s)
{
    Ref all, r;
    uint32_t i, n;
    if (js_open(&s->project, scene_file(s, "project.json"))) {
        r.j = &s->project;
        r.v = 1;
        all = in(in(r, "general"), "properties");
        n = length_of(all);
        s->prop = keep(s, (n + 1) * sizeof *s->prop);
        if (!s->prop)
            return 0;
        r.v = js_first(all.j, all.v);
        for (i = 0; i < n; i++) {
            Prop *p = &s->prop[i];
            char type[8];
            Ref name = r;
            p->name = text_of(s, name);
            p->self.j = r.j;
            p->self.v = js_next(r.j, r.v);
            r.v = js_next(r.j, p->self.v);
            if (!p->name)
                return 0;
            js_str(r.j, in(p->self, "type").v, type, sizeof type);
            p->label = text_is(type, "text");
        }
        s->props = n;
    }
    if (s->host.settings) {
        Bytes b;
        b.p = (const uint8_t *)s->host.settings;
        b.n = strlen(s->host.settings);
        choose(s, b);
        for (i = 0; i < s->props; i++)
            s->prop[i].changed = s->prop[i].given.v != 0;
    }
    return 1;
}

void values_close(Scene *s) /* the JSON; what plays doesn't need it */
{
    Doc *d;
    uint32_t i;
    for (d = s->docs; d; d = d->next)
        js_close(&d->j);
    s->docs = NULL;
    if (!s->makes) /* a layer made later asks what the user chose */
        js_close(&s->chosen);
    for (i = 0; i < s->nodes; i++)
        s->node[i].o.v = 0;
    s->scene.v = 0;
}
