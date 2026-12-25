/* props.c - the settings a web page wallpaper comes with, and the values
 * picked for them (livewall -page): the Linux twin of Windows' src/props.c.
 *
 * The page's own settings: Wallpaper Engine's project.json ("general" >
 * "properties") or Lively's LivelyProperties.json, beside the page or one
 * folder up. The picked values live in config.ini, one section per page, in
 * the Windows version's form (page_put in config.c):
 *     [page.1a2b3c4d]
 *     path=/home/…/index.html
 *     p.speed=v7                 "v" + the value as JSON
 * The helper (web.c) hands them to the page. */
#include "props.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define PROP_MAX 400 /* as on Windows (336 seen in one page) */

bool props_file(const char *page, char *file, size_t cap, bool *lively)
{
    static const char *const names[] = {"project.json", "LivelyProperties.json"};
    char dir[PATH_LEN];
    snprintf(dir, sizeof dir, "%s", page);
    for (int up = 0; up < 2; up++) {
        char *slash = strrchr(dir, '/');
        if (!slash) return false;
        *slash = 0;
        for (int k = 0; k < 2; k++)
            if (path_any_case(dir, names[k], file, cap)) { *lively = k == 1; return true; }
    }
    return false;
}

/* "<b>Bar</b> width" -> "Bar width" */
static void plain(char *s)
{
    char *o = s;
    for (bool tag = false; *s; s++) {
        if (*s == '<') tag = true;
        else if (*s == '>' && tag) tag = false;
        else if (!tag) *o++ = *s == '\n' || *s == '\r' || *s == '\t' ? ' ' : *s;
    }
    *o = 0;
}

static bool type_of(const char *t, bool lively, PropType *type)
{
    static const struct { const char *name; bool lively; PropType type; } map[] = {
        {"slider", false, PROP_SLIDER}, {"bool", false, PROP_BOOL}, {"color", false, PROP_COLOR},
        {"combo", false, PROP_CHOICE}, {"textinput", false, PROP_TEXT}, {"file", false, PROP_FILE},
        {"text", false, PROP_LABEL}, {"label", true, PROP_LABEL},
        {"slider", true, PROP_SLIDER}, {"checkbox", true, PROP_BOOL}, {"color", true, PROP_COLOR},
        {"dropdown", true, PROP_CHOICE}, {"textbox", true, PROP_TEXT}, {"folderDropdown", true, PROP_FOLDER},
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++)
        if (map[i].lively == lively && !strcasecmp(map[i].name, t)) { *type = map[i].type; return true; }
    return false; /* buttons: nothing to set */
}

static bool read_entry(Json *j, Prop *p, bool lively)
{
    char k[32], t[64], type[32] = "";
    bool fraction = false, has_step = false;
    int precision = 2;
    if (!j_open(j, '{')) { j_skip(j); return false; }
    while (j_member(j, k, sizeof k)) {
        bool str = j->p < j->end && *j->p == '"';
        if (!strcmp(k, "type") && str) j_string(j, type, sizeof type);
        else if (!strcmp(k, "text") && str) j_string(j, p->label, sizeof p->label);
        else if (!strcmp(k, "folder") && str) j_string(j, p->folder, sizeof p->folder);
        else if ((!strcmp(k, "filter") || !strcmp(k, "fileType")) && str) j_string(j, p->filter, sizeof p->filter);
        else if (!strcmp(k, "condition") && str && !lively) j_string(j, p->cond, sizeof p->cond);
        else if (!strcmp(k, "value")) j_raw(j, p->def, sizeof p->def);
        else if (!strcmp(k, lively ? "items" : "options")) { p->options = *j; j_skip(j); }
        else if (!strcmp(k, "min") || !strcmp(k, "max") || !strcmp(k, "step") || !strcmp(k, "tick") ||
                 !strcmp(k, "order") || !strcmp(k, "precision") || !strcmp(k, "fraction")) {
            j_raw(j, t, sizeof t);
            double v = atof(t);
            if (!strcmp(k, "min")) p->min = v;
            else if (!strcmp(k, "max")) p->max = v;
            else if (!strcmp(k, "order")) p->order = v;
            else if (!strcmp(k, "precision")) precision = (int)v;
            else if (!strcmp(k, "fraction")) fraction = !strcmp(t, "true");
            else if (v > 0) { p->step = v; has_step = true; }
        } else if (!j_skip(j)) return false;
    }
    if (!lively && !has_step) /* Wallpaper Engine: whole numbers unless "fraction" */
        for (p->step = 1; fraction && precision-- > 0; ) p->step /= 10;
    if (!type_of(type, lively, &p->type)) return false;
    if (p->type == PROP_LABEL && lively) { /* Lively shows a label's value */
        Json v = {p->def, p->def + strlen(p->def)};
        if (p->def[0] == '"') j_string(&v, p->label, sizeof p->label);
    }
    plain(p->label);
    if (p->type == PROP_SLIDER && p->max <= p->min) p->max = p->min + 1;
    return true;
}

/* Wallpaper Engine labels are often keys into "localization" > "en-us". */
static void localize(const char *text, size_t len, Prop *p)
{
    Json j = {text, text + len};
    if (!strncmp(p->label, "ui_browse_properties_scheme_color", 33)) { strcpy(p->label, "Color"); return; }
    if (j_find(&j, "general") && j_find(&j, "localization") && j_find(&j, "en-us") && j_find(&j, p->label) && *j.p == '"') {
        j_string(&j, p->label, sizeof p->label);
        plain(p->label);
    }
}

static int by_order(const void *a, const void *b)
{
    double d = ((const Prop *)a)->order - ((const Prop *)b)->order;
    return d < 0 ? -1 : d > 0;
}

void props_free(Props *ps) { free(ps->text); free(ps->p); }

bool props_load(const char *page, Props *ps)
{
    char file[PATH_LEN], key[64];
    size_t len;
    memset(ps, 0, sizeof *ps);
    if (!props_file(page, file, sizeof file, &ps->lively)) return false;
    ps->text = json_file(file, &len);
    ps->p = calloc(PROP_MAX, sizeof *ps->p);
    Json j = {ps->text, ps->text ? ps->text + len : NULL};
    if (len >= 3 && ps->text && !memcmp(j.p, "\xEF\xBB\xBF", 3)) j.p += 3;
    if (ps->text && ps->p && (ps->lively || (j_find(&j, "general") && j_find(&j, "properties"))) && j_open(&j, '{'))
        while (ps->count < PROP_MAX && j_member(&j, key, sizeof key)) {
            Prop *p = &ps->p[ps->count];
            memset(p, 0, sizeof *p);
            memcpy(p->key, key, sizeof key);
            if (!read_entry(&j, p, ps->lively)) continue;
            if (!ps->lively) localize(ps->text, len, p);
            if (!p->label[0]) memcpy(p->label, p->key, sizeof p->key);
            ps->count++;
        }
    int set = 0; /* something to set, not only labels */
    for (int i = 0; i < ps->count; i++) set += ps->p[i].type != PROP_LABEL;
    if (!set) { props_free(ps); return false; }
    /* qsort isn't stable, and many pages give no order: keep the file's then */
    for (int i = 0; i < ps->count; i++) ps->p[i].order += i * 1e-6;
    if (!ps->lively) qsort(ps->p, (size_t)ps->count, sizeof *ps->p, by_order);
    return true;
}

static Prop *find_prop(Props *ps, const char *key)
{
    for (int i = 0; i < ps->count; i++) if (ps->p[i].type != PROP_LABEL && !strcasecmp(ps->p[i].key, key)) return &ps->p[i];
    return NULL;
}

/* The picked value for key, or the page's default. */
void props_value(const Config *c, const char *page, const Prop *p, char *lit, size_t cap)
{
    char key[64];
    size_t at = 0;
    while (page_next(c, page, &at, key, sizeof key, lit, cap)) if (!strcmp(key, p->key)) return;
    snprintf(lit, cap, "%s", p->def);
}

/* Choice n of p: its name, and the JSON it stands for. */
bool props_choice(const Props *ps, const Prop *p, int n, char *label, size_t cap, char *lit, size_t lcap)
{
    Json j = p->options;
    char k[32];
    label[0] = lit[0] = 0;
    if (!j.p || !j_open(&j, '[')) return false;
    for (int i = 0; j_item(&j); i++) {
        if (i < n) { if (!j_skip(&j)) return false; continue; }
        if (ps->lively) { snprintf(lit, lcap, "%d", n); return j_string(&j, label, cap); } /* ["City", …]: the number counts */
        if (!j_open(&j, '{')) return false;
        while (j_member(&j, k, sizeof k)) {
            if (!strcmp(k, "label") && *j.p == '"') j_string(&j, label, cap);
            else if (!strcmp(k, "value")) j_raw(&j, lit, lcap);
            else if (!j_skip(&j)) return false;
        }
        return lit[0];
    }
    return false;
}

/* A value as a person would write it: "0.5 1 0" as #80ff00, text without quotes. */
void props_text(const Props *ps, const Prop *p, const char *lit, char *out, size_t cap)
{
    char label[128], v[PROP_LIT];
    float r, g, b;
    Json j = {lit, lit + strlen(lit)};
    if (p->type == PROP_BOOL) { snprintf(out, cap, "%s", !strcmp(lit, "true") || !strcmp(lit, "1") ? "on" : "off"); return; }
    for (int i = 0; p->type == PROP_CHOICE && props_choice(ps, p, i, label, sizeof label, v, sizeof v); i++)
        if (!strcmp(v, lit)) { snprintf(out, cap, "%s", label); return; }
    if (*lit != '"' || !j_string(&j, v, sizeof v)) snprintf(v, sizeof v, "%s", lit);
    if (p->type == PROP_COLOR && !ps->lively && sscanf(v, "%f %f %f", &r, &g, &b) == 3)
        snprintf(out, cap, "#%02x%02x%02x", (int)(r * 255 + 0.5f) & 255, (int)(g * 255 + 0.5f) & 255, (int)(b * 255 + 0.5f) & 255);
    else snprintf(out, cap, "%s", v);
}

bool props_show(const Config *c, const char *page)
{
    Props ps;
    if (!props_load(page, &ps)) return false;
    for (int i = 0; i < ps.count; i++) {
        const Prop *p = &ps.p[i];
        char lit[PROP_LIT], val[PROP_LIT], label[128], v[PROP_LIT];
        if (p->type == PROP_LABEL) { printf("%s:\n", p->label); continue; }
        props_value(c, page, p, lit, sizeof lit);
        props_text(&ps, p, lit, val, sizeof val);
        printf("  %-24s %-16s %s", p->key, *val ? val : "-", p->label);
        if (p->type == PROP_SLIDER) printf(" (%g to %g)", p->min, p->max);
        else if (p->type == PROP_BOOL) printf(" (on or off)");
        else if (p->type == PROP_COLOR) printf(" (a color, like #ff8000)");
        else if (p->type == PROP_FILE) printf(" (a file)");
        else if (p->type == PROP_FOLDER) printf(" (a file name from the page's folder %s)", p->folder);
        else if (p->type == PROP_CHOICE)
            for (int k = 0; props_choice(&ps, p, k, label, sizeof label, v, sizeof v); k++) printf("%s%s", k ? ", " : " (", label);
        puts(p->type == PROP_CHOICE ? ")" : "");
    }
    props_free(&ps);
    return true;
}

bool props_parse(const Props *ps, const Prop *p, const char *value, char *lit, size_t cap, char *why, size_t wcap)
{
    char *end, label[128];
    unsigned rgb;
    size_t n;
    switch (p->type) {
    case PROP_SLIDER: {
        double v = strtod(value, &end);
        if (end == value || *end) { snprintf(why, wcap, "%s takes a number from %g to %g", p->key, p->min, p->max); return false; }
        if (p->max > p->min) v = v < p->min ? p->min : v > p->max ? p->max : v;
        if (p->step > 0) {
            v = p->min + p->step * (double)(long long)((v - p->min) / p->step + 0.5);
            if (v > p->max && p->max > p->min) v = p->max; /* the range isn't a whole number of steps */
        }
        snprintf(lit, cap, "%.6g", v);
        return true;
    }
    case PROP_BOOL:
        if (strcasecmp(value, "on") && strcasecmp(value, "off")) { snprintf(why, wcap, "%s takes on or off", p->key); return false; }
        snprintf(lit, cap, "%s", strcasecmp(value, "on") ? "false" : "true");
        return true;
    case PROP_COLOR:
        if (*value == '#') value++;
        rgb = (unsigned)strtoul(value, &end, 16);
        if (strlen(value) != 6 || *end) { snprintf(why, wcap, "%s takes a color, like \"#ff8000\"", p->key); return false; }
        if (ps->lively) snprintf(lit, cap, "\"#%06x\"", rgb);
        else snprintf(lit, cap, "\"%.5g %.5g %.5g\"", (rgb >> 16) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0);
        return true;
    case PROP_CHOICE:
        for (int k = 0; props_choice(ps, p, k, label, sizeof label, lit, cap); k++) if (!strcasecmp(label, value)) return true;
        n = (size_t)snprintf(why, wcap, "%s takes one of:", p->key);
        for (int k = 0; n < wcap && props_choice(ps, p, k, label, sizeof label, lit, cap); k++)
            n += (size_t)snprintf(why + n, wcap - n, "%s \"%s\"", k ? "," : "", label);
        return false;
    case PROP_FILE: {
        char *full = realpath(value, NULL);
        bool ok = full && j_quote(full, lit, cap);
        if (!full) snprintf(why, wcap, "can't find the file %s", value);
        else if (!ok) snprintf(why, wcap, "that file's location is too long. Move it to a shorter folder");
        free(full);
        return ok;
    }
    default:
        if (j_quote(value, lit, cap)) return true;
        snprintf(why, wcap, "that text is too long");
        return false;
    }
}

/* ---- conditions -----------------------------------------------------------
   Wallpaper Engine writes a setting's "condition" as a small JavaScript
   expression over the other settings ("more_colors.value && !plain.value"),
   read as on Windows (src/props.c): name.value, true, false, numbers, text, !,
   ==, !=, ===, !==, <, >, <=, >=, &&, || and brackets, with JavaScript's loose
   comparison. Anything else is an error, and the setting is shown. */
typedef struct { enum { V_NUMBER, V_TEXT, V_BOOL } kind; double n; char s[PROP_LIT]; } Value;
typedef struct { const char *p, *page; const Props *ps; const Config *c; bool bad; int depth; } Cond;

static bool c_eat(Cond *c, const char *t)
{
    while (*c->p == ' ' || *c->p == '\t') c->p++;
    if (strncmp(c->p, t, strlen(t))) return false;
    c->p += strlen(t);
    return true;
}

static double c_num(const Value *v) { return v->kind == V_TEXT ? atof(v->s) : v->n; }
static bool c_true(const Value *v) { return v->kind == V_TEXT ? v->s[0] != 0 : v->n != 0; }
static void c_or(Cond *c, Value *v);

static void c_primary(Cond *c, Value *v)
{
    static const char word[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
    memset(v, 0, sizeof *v);
    if (c_eat(c, "(")) {
        if (++c->depth > 32) { c->bad = true; return; }
        c_or(c, v);
        c->depth--;
        if (!c_eat(c, ")")) c->bad = true;
        return;
    }
    if (*c->p == '\'' || *c->p == '"') {
        const char *e = strchr(c->p + 1, *c->p);
        if (!e) { c->bad = true; return; }
        snprintf(v->s, sizeof v->s, "%.*s", (int)(e - c->p - 1), c->p + 1);
        v->kind = V_TEXT;
        c->p = e + 1;
        return;
    }
    if ((*c->p >= '0' && *c->p <= '9') || *c->p == '-' || *c->p == '.') {
        char *e;
        v->n = strtod(c->p, &e);
        if (e == c->p) c->bad = true;
        c->p = e;
        return;
    }
    int n = (int)strspn(c->p, word);
    const char *name = c->p;
    c->p += n;
    if ((n == 4 && !strncmp(name, "true", 4)) || (n == 5 && !strncmp(name, "false", 5))) {
        v->kind = V_BOOL;
        v->n = n == 4;
        return;
    }
    if (!n || !c_eat(c, ".value") || strspn(c->p, word)) { c->bad = true; return; }
    for (int i = 0; i < c->ps->count; i++) {
        const Prop *p = &c->ps->p[i];
        char lit[PROP_LIT];
        if (strlen(p->key) != (size_t)n || strncmp(p->key, name, (size_t)n)) continue;
        props_value(c->c, c->page, p, lit, sizeof lit);
        Json j = {lit, lit + strlen(lit)};
        if (*lit == '"' && j_string(&j, v->s, sizeof v->s)) v->kind = V_TEXT;
        else if (!strcmp(lit, "true") || !strcmp(lit, "false")) { v->kind = V_BOOL; v->n = *lit == 't'; }
        else v->n = atof(lit);
        return;
    }
    c->bad = true; /* a setting livewall didn't read (a button) */
}

static void c_unary(Cond *c, Value *v)
{
    bool flip = false, any = false;
    while (c_eat(c, "!")) { flip = !flip; any = true; }
    c_primary(c, v);
    if (any) { v->n = c_true(v) != flip; v->kind = V_BOOL; }
}

static void c_compare(Cond *c, Value *v)
{
    static const char *const ops[] = {"===", "!==", "==", "!=", "<=", ">=", "<", ">"};
    Value r;
    int op = 0;
    c_unary(c, v);
    while (op < 8 && !c_eat(c, ops[op])) op++;
    if (op == 8) return;
    c_unary(c, &r);
    double a = c_num(v), b = c_num(&r);
    bool same = v->kind == V_TEXT && r.kind == V_TEXT ? !strcmp(v->s, r.s) : a == b;
    v->n = op == 0 || op == 2 ? same : op == 1 || op == 3 ? !same : op == 4 ? a <= b : op == 5 ? a >= b : op == 6 ? a < b : a > b;
    v->kind = V_BOOL;
}

static void c_and(Cond *c, Value *v)
{
    Value r;
    c_compare(c, v);
    while (!c->bad && c_eat(c, "&&")) { c_compare(c, &r); v->n = c_true(v) && c_true(&r); v->kind = V_BOOL; }
}

static void c_or(Cond *c, Value *v)
{
    Value r;
    c_and(c, v);
    while (!c->bad && c_eat(c, "||")) { c_and(c, &r); v->n = c_true(v) || c_true(&r); v->kind = V_BOOL; }
}

bool props_shown(const Config *c, const char *page, const Props *ps, int i)
{
    Cond k = {.p = ps->p[i].cond, .page = page, .ps = ps, .c = c};
    Value v;
    if (!*k.p) return true;
    c_or(&k, &v);
    c_eat(&k, "");
    return k.bad || *k.p || c_true(&v);
}

bool props_set(Config *c, const char *page, const char *key, const char *value)
{
    Props ps;
    char lit[PROP_LIT], why[1024] = "";
    if (!props_load(page, &ps)) { fprintf(stderr, "livewall: this wallpaper has no settings of its own\n"); return false; }
    Prop *p = find_prop(&ps, key);
    if (!p) fprintf(stderr, "livewall: this wallpaper has no setting called %s (livewall -page shows them)\n", key);
    bool ok = p && (!value || props_parse(&ps, p, value, lit, sizeof lit, why, sizeof why));
    if (why[0]) fprintf(stderr, "livewall: %s\n", why);
    if (ok && !page_put(c, page, p->key, value ? lit : NULL)) {
        fprintf(stderr, "livewall: no room to keep more page settings\n");
        ok = false;
    }
    props_free(&ps);
    return ok;
}

bool props_picked_file(const Config *c, const char *page, const char *key, char *path, size_t cap)
{
    Props ps;
    char lit[PROP_LIT];
    path[0] = 0;
    if (!props_load(page, &ps)) return false;
    Prop *p = ps.lively ? NULL : find_prop(&ps, key);
    if (p && p->type == PROP_FILE) {
        props_value(c, page, p, lit, sizeof lit);
        Json j = {lit, lit + strlen(lit)};
        j_string(&j, path, cap);
    }
    props_free(&ps);
    return path[0] == '/';
}

/* {"key":"the value's JSON as a string", …}, or without a base the values themselves */
char *props_page_json(const Config *c, const char *page, const char *base)
{
    Props ps;
    size_t at = 0, n = 0, cap = sizeof c->pages * 7 + 16;
    char key[64], lit[PROP_LIT], path[PROP_LIT], url[PROP_LIT], q[PROP_LIT * 6 + 8];
    char *out = malloc(cap);
    if (!out) return NULL;
    bool any = props_load(page, &ps);
    out[n++] = '{';
    while (page_next(c, page, &at, key, sizeof key, lit, sizeof lit)) {
        Prop *p = any && !ps.lively ? find_prop(&ps, key) : NULL;
        Json j = {lit, lit + strlen(lit)};
        if (base && p && p->type == PROP_FILE && j_string(&j, path, sizeof path) && path[0]) {
            unsigned h = 2166136261u; /* a new pick is a new address */
            for (const unsigned char *s = (const unsigned char *)path; *s; s++) h = (h ^ *s) * 16777619u;
            const char *ext = strrchr(path, '.');
            snprintf(url, sizeof url, "%s%s/%08x%s", base, p->key, h, ext && !strchr(ext, '/') ? ext : "");
            j_quote(url, lit, sizeof lit);
        }
        if (n > 1) out[n++] = ',';
        if (j_quote(key, q, sizeof q)) n += (size_t)sprintf(out + n, "%s:", q);
        if (!base) n += (size_t)sprintf(out + n, "%s", lit);
        else if (j_quote(lit, q, sizeof q)) n += (size_t)sprintf(out + n, "%s", q);
    }
    strcpy(out + n, "}");
    if (any) props_free(&ps);
    return out;
}
