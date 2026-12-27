/* props.c - see props.h. */
#include "common.h"
#include "props.h"

/* ---- files ---------------------------------------------------------------- */

WCHAR *props_read(const WCHAR *file, int *n)
{
    HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0;
    char *text;
    WCHAR *out = NULL;
    int skip;
    *n = 0;
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    size = GetFileSize(f, NULL);
    text = size && size < PROPS_FILE_MAX ? (char *)mem_alloc(size) : NULL;
    if (text && ReadFile(f, text, size, &got, NULL) && got == size) {
        skip = size >= 3 && (BYTE)text[0] == 0xEF && (BYTE)text[1] == 0xBB && (BYTE)text[2] == 0xBF ? 3 : 0;
        *n = MultiByteToWideChar(CP_UTF8, 0, text + skip, (int)size - skip, NULL, 0);
        out = *n > 0 ? (WCHAR *)mem_alloc(((SIZE_T)*n + 1) * sizeof(WCHAR)) : NULL;
        if (out)
            MultiByteToWideChar(CP_UTF8, 0, text + skip, (int)size - skip, out, *n);
        else
            *n = 0;
    }
    mem_free(text);
    CloseHandle(f);
    return out;
}

BOOL props_file(const WCHAR *page, WCHAR *file, BOOL *lively)
{
    static const WCHAR *const names[] = {L"project.json", L"LivelyProperties.json"};
    int up, k, cut = (int)(path_file(page) - page), i;
    for (up = 0; up < 2; up++) {
        if (up) { /* one folder up: drop the last folder of page's own */
            for (i = cut - 1; i > 0 && page[i - 1] != '\\' && page[i - 1] != '/'; i--)
                ;
            if (i <= 0)
                return FALSE;
            cut = i;
        }
        for (k = 0; k < 2; k++) {
            if (cut >= MAX_PATH)
                return FALSE;
            str_copy(file, page, cut + 1);
            str_cat(file, names[k], MAX_PATH);
            if (GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES) {
                *lively = k == 1;
                return TRUE;
            }
        }
    }
    return FALSE;
}

/* ---- a small JSON reader --------------------------------------------------- */

typedef struct {
    const WCHAR *p, *e;
} J;

static void ws(J *j)
{
    while (j->p < j->e && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n'))
        j->p++;
}

/* Reads a string at p into out (may be NULL); p ends after it. */
static BOOL str_read(J *j, WCHAR *out, int cap)
{
    int n = 0;
    ws(j);
    if (j->p >= j->e || *j->p != '"')
        return FALSE;
    j->p++;
    while (j->p < j->e && *j->p != '"') {
        WCHAR c = *j->p++;
        if (c == '\\' && j->p < j->e) {
            c = *j->p++;
            if (c == 'n')
                c = '\n';
            else if (c == 't')
                c = '\t';
            else if (c == 'r')
                c = '\r';
            else if (c == 'b')
                c = '\b';
            else if (c == 'f')
                c = '\f';
            else if (c == 'u') {
                int i, v = 0;
                for (i = 0; i < 4 && j->p < j->e; i++, j->p++) {
                    WCHAR h = *j->p;
                    v = v * 16 + (h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10
                                  : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
                }
                c = (WCHAR)v;
            }
        }
        if (out && n < cap - 1)
            out[n++] = c;
    }
    if (out && cap)
        out[n] = 0;
    if (j->p >= j->e)
        return FALSE;
    j->p++;
    return TRUE;
}

static BOOL skip_value(J *j)
{
    int depth = 0;
    ws(j);
    if (j->p >= j->e)
        return FALSE;
    if (*j->p == '"')
        return str_read(j, NULL, 0);
    if (*j->p != '{' && *j->p != '[') {
        while (j->p < j->e && *j->p != ',' && *j->p != '}' && *j->p != ']' && *j->p != ' ' && *j->p != '\r' &&
               *j->p != '\n' && *j->p != '\t')
            j->p++;
        return TRUE;
    }
    while (j->p < j->e) {
        WCHAR c = *j->p;
        if (c == '"') {
            if (!str_read(j, NULL, 0))
                return FALSE;
            continue;
        }
        j->p++;
        if (c == '{' || c == '[')
            depth++;
        else if ((c == '}' || c == ']') && --depth == 0)
            return TRUE;
    }
    return FALSE;
}

/* The value at p as JSON text; "" if it doesn't fit. */
static void lit_copy(J *j, WCHAR *out, int cap)
{
    const WCHAR *a;
    int n;
    ws(j);
    a = j->p;
    out[0] = 0;
    if (!skip_value(j))
        return;
    n = (int)(j->p - a);
    if (n < cap) {
        memcpy(out, a, n * sizeof(WCHAR));
        out[n] = 0;
    }
}

static BOOL open_obj(J *j, WCHAR c)
{
    ws(j);
    if (j->p >= j->e || *j->p != c)
        return FALSE;
    j->p++;
    return TRUE;
}

/* The next member of an object (key may be NULL); FALSE at its end. The
   value follows at p, and must be read or skipped before the next call. */
static BOOL next_member(J *j, WCHAR *key, int cap)
{
    ws(j);
    if (j->p < j->e && *j->p == ',')
        j->p++;
    ws(j);
    if (j->p >= j->e || *j->p == '}') {
        if (j->p < j->e)
            j->p++;
        return FALSE;
    }
    if (!str_read(j, key, cap))
        return FALSE;
    ws(j);
    if (j->p >= j->e || *j->p != ':')
        return FALSE;
    j->p++;
    return TRUE;
}

/* The next item of an array; FALSE at its end. */
static BOOL next_item(J *j)
{
    ws(j);
    if (j->p < j->e && *j->p == ',')
        j->p++;
    ws(j);
    if (j->p >= j->e || *j->p == ']') {
        if (j->p < j->e)
            j->p++;
        return FALSE;
    }
    return TRUE;
}

/* Moves j to the value of key in the object at p. */
static BOOL find(J *j, const WCHAR *key)
{
    WCHAR k[64];
    if (!open_obj(j, '{'))
        return FALSE;
    while (next_member(j, k, 64)) {
        if (!lstrcmpW(k, key))
            return TRUE;
        if (!skip_value(j))
            return FALSE;
    }
    return FALSE;
}

/* ---- numbers and text ------------------------------------------------------- */

double prop_num(const WCHAR *s)
{
    double v = 0, f = 1;
    int neg = 0, ex = 0, eneg = 0;
    while (*s == ' ' || *s == '"')
        s++;
    if (*s == '-' || *s == '+')
        neg = *s++ == '-';
    for (; *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (*s - '0');
    if (*s == '.')
        for (s++; *s >= '0' && *s <= '9'; s++)
            v += (*s - '0') * (f /= 10);
    if (*s == 'e' || *s == 'E') {
        s++;
        if (*s == '-' || *s == '+')
            eneg = *s++ == '-';
        for (; *s >= '0' && *s <= '9'; s++)
            ex = ex * 10 + (*s - '0');
        for (; ex > 0; ex--)
            v = eneg ? v / 10 : v * 10;
    }
    return neg ? -v : v;
}

void prop_num_lit(double v, double step, WCHAR *out)
{
    int dec = 0, i;
    double s = step > 0 ? step : 1, scale = 1, x, r;
    unsigned __int64 n, unit;
    for (; dec < 4; dec++, scale *= 10) { /* as many decimals as the step has */
        x = s * scale;
        r = (double)(__int64)(x + 0.5);
        if (x - r < 1e-6 && r - x < 1e-6)
            break;
    }
    if (v < 0) {
        *out++ = '-';
        v = -v;
    }
    unit = (unsigned __int64)(scale + 0.5);
    n = (unsigned __int64)(v * scale + 0.5);
    out += wsprintfW(out, L"%I64u", n / unit);
    n %= unit;
    if (n) {
        *out++ = '.';
        for (i = 0, unit /= 10; i < dec; i++, unit /= 10) {
            *out++ = (WCHAR)('0' + n / unit);
            n %= unit;
        }
        while (out[-1] == '0')
            out--;
    }
    *out = 0;
}

BOOL prop_text(const WCHAR *lit, WCHAR *out, int cap)
{
    J j;
    j.p = lit;
    j.e = lit + str_len(lit);
    ws(&j);
    if (j.p >= j.e || *j.p != '"') {
        str_copy(out, lit, cap);
        return FALSE;
    }
    return str_read(&j, out, cap);
}

BOOL prop_quote(const WCHAR *text, WCHAR *out, int cap)
{
    int n = 0;
    out[n++] = '"';
    for (; *text; text++) {
        WCHAR c = *text;
        if (n > cap - 8)
            return FALSE;
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = c;
        } else if (c < 0x20 || c == 0x2028 || c == 0x2029) {
            n += wsprintfW(out + n, L"\\u%04x", c);
        } else {
            out[n++] = c;
        }
    }
    out[n++] = '"';
    out[n] = 0;
    return TRUE;
}

/* A label without HTML tags or line breaks. */
static void plain(WCHAR *s)
{
    WCHAR *o = s;
    BOOL tag = FALSE;
    for (; *s; s++) {
        if (*s == '<')
            tag = TRUE;
        else if (*s == '>')
            tag = FALSE;
        else if (!tag)
            *o++ = *s == '\n' || *s == '\r' || *s == '\t' ? ' ' : *s;
    }
    *o = 0;
}

/* ---- the user's values in config.ini ----------------------------------------- */

void wall_section(const WCHAR *kind, const WCHAR *page, WCHAR *path, WCHAR *sec)
{
    WCHAR low[MAX_PATH];
    DWORD h = 2166136261u;
    int i;
    app_dir(path);
    str_cat(path, L"\\config.ini", MAX_PATH);
    str_copy(low, page, MAX_PATH);
    CharLowerBuffW(low, (DWORD)str_len(low));
    for (i = 0; low[i]; i++) {
        h ^= low[i];
        h *= 16777619u;
    }
    wsprintfW(sec, L"%s.%08x", kind, h);
}

/* Keys that the profile API can't keep as they are. */
static BOOL key_ok(const WCHAR *k)
{
    int i;
    if (!k[0] || k[0] == ';' || k[0] == '[' || str_len(k) > 56)
        return FALSE;
    for (i = 0; k[i]; i++)
        if (k[i] == '=' || k[i] < 0x20 || k[i] == ' ')
            return FALSE;
    return TRUE;
}

void props_set(const WCHAR *page, const WCHAR *key, const WCHAR *lit)
{
    WCHAR path[MAX_PATH], sec[24], k[64], v[PROP_LIT + 2];
    if (!key_ok(key))
        return;
    wall_section(L"page", page, path, sec);
    WritePrivateProfileStringW(sec, L"path", page, path);
    wsprintfW(k, L"p.%s", key);
    if (lit) {
        v[0] = 'v';
        str_copy(v + 1, lit, PROP_LIT + 1);
    }
    WritePrivateProfileStringW(sec, k, lit ? v : NULL, path);
}

void props_reset(const WCHAR *page)
{
    WCHAR path[MAX_PATH], sec[24];
    wall_section(L"page", page, path, sec);
    WritePrivateProfileStringW(sec, NULL, NULL, path);
}

/* Calls back for each value the user picked: key without "p.", JSON value. */
typedef void (*EachFn)(const WCHAR *key, const WCHAR *lit, void *ctx);
static void each_user(const WCHAR *page, EachFn fn, void *ctx)
{
    WCHAR path[MAX_PATH], sec[24], *buf, *line, *eq;
    DWORD got;
    wall_section(L"page", page, path, sec);
    buf = (WCHAR *)mem_alloc(32768 * sizeof(WCHAR));
    if (!buf)
        return;
    got = GetPrivateProfileSectionW(sec, buf, 32768, path);
    for (line = buf; got && *line; line += str_len(line) + 1) {
        if (line[0] != 'p' || line[1] != '.')
            continue;
        for (eq = line; *eq && *eq != '='; eq++)
            ;
        if (*eq != '=' || eq[1] != 'v')
            continue;
        *eq = 0;
        fn(line + 2, eq + 2, ctx);
        *eq = '=';
    }
    mem_free(buf);
}

typedef struct {
    WCHAR *o;
    int n, cap;
    BOOL full;
} Out;

static void put(Out *o, const WCHAR *s)
{
    int n = str_len(s);
    if (o->full || o->n + n >= o->cap) {
        o->full = TRUE;
        return;
    }
    memcpy(o->o + o->n, s, n * sizeof(WCHAR));
    o->n += n;
    o->o[o->n] = 0;
}

static void add_user(const WCHAR *key, const WCHAR *lit, void *ctx)
{
    Out *o = (Out *)ctx;
    WCHAR q[PROP_LIT * 6 + 8];
    put(o, o->n > 1 ? L"," : L"");
    if (prop_quote(key, q, PROP_LIT * 6))
        put(o, q);
    put(o, L":");
    if (prop_quote(lit, q, PROP_LIT * 6 + 8))
        put(o, q);
}

static void add_value(const WCHAR *key, const WCHAR *lit, void *ctx)
{
    Out *o = (Out *)ctx;
    WCHAR q[PROP_LIT * 6];
    if (!lit[0] || !prop_quote(key, q, PROP_LIT * 6))
        return;
    put(o, o->n > 1 ? L"," : L"");
    put(o, q);
    put(o, L":");
    put(o, lit);
}

static int user_json(const WCHAR *page, WCHAR *out, int cap, EachFn add)
{
    Out o;
    o.o = out;
    o.n = 0;
    o.cap = cap;
    o.full = FALSE;
    put(&o, L"{");
    each_user(page, add, &o);
    put(&o, L"}");
    if (o.full) {
        str_copy(out, L"{}", cap);
        return 2;
    }
    return o.n;
}

int props_user_json(const WCHAR *page, WCHAR *out, int cap) { return user_json(page, out, cap, add_user); }
int props_values_json(const WCHAR *page, WCHAR *out, int cap) { return user_json(page, out, cap, add_value); }

typedef struct {
    Out o;
    const Props *ps;
    const WCHAR *base;
} PageOut;

/* FNV-1a, as wall_section names a page's section. */
static DWORD hash_text(const WCHAR *t)
{
    DWORD h = 2166136261u;
    for (; *t; t++) {
        h ^= *t;
        h *= 16777619u;
    }
    return h;
}

static void add_page(const WCHAR *key, const WCHAR *lit, void *ctx)
{
    PageOut *po = (PageOut *)ctx;
    WCHAR url[PROP_LIT];
    int i;
    for (i = 0; po->ps && i < po->ps->count; i++)
        if (str_ieq(po->ps->p[i].key, key) && PROP_PICKS_FILE(po->ps, po->ps->p[i])) {
            WCHAR path[PROP_LIT];
            if (!prop_text(lit, path, PROP_LIT) || !path[0])
                break; /* nothing picked: the default */
            /* a name of its own for each file picked, so a new pick is a new address */
            wsprintfW(url, L"%s%s/%08x%s", po->base, po->ps->p[i].key, hash_text(path), path_ext(path));
            if (prop_quote(url, path, PROP_LIT)) {
                add_user(key, path, &po->o);
                return;
            }
        }
    add_user(key, lit, &po->o);
}

int props_page_json(const WCHAR *page, WCHAR *out, int cap, const WCHAR *base)
{
    PageOut po;
    Props *ps = (Props *)mem_alloc(sizeof(Props));
    po.ps = ps && props_load(page, ps) ? ps : NULL;
    po.base = base;
    po.o.o = out;
    po.o.n = 0;
    po.o.cap = cap;
    po.o.full = FALSE;
    put(&po.o, L"{");
    each_user(page, add_page, &po);
    put(&po.o, L"}");
    mem_free(ps);
    if (po.o.full) {
        str_copy(out, L"{}", cap);
        return 2;
    }
    return po.o.n;
}

BOOL props_picked_file(const WCHAR *page, const WCHAR *key, WCHAR *path)
{
    Props *ps = (Props *)mem_alloc(sizeof(Props));
    BOOL ok = FALSE;
    int i;
    path[0] = 0;
    if (ps && props_load(page, ps))
        for (i = 0; i < ps->count; i++)
            if (!lstrcmpW(ps->p[i].key, key) && PROP_PICKS_FILE(ps, ps->p[i])) {
                ok = prop_text(ps->p[i].lit, path, MAX_PATH) && path[0];
                break;
            }
    mem_free(ps);
    return ok;
}

static void use_user(const WCHAR *key, const WCHAR *lit, void *ctx)
{
    Props *ps = (Props *)ctx;
    int i;
    for (i = 0; i < ps->count; i++)
        if (str_ieq(ps->p[i].key, key))
            str_copy(ps->p[i].lit, lit, PROP_LIT);
}

/* ---- reading the page's own settings -------------------------------------------- */

static Prop *new_prop(Props *ps, const WCHAR *key)
{
    Prop *p;
    if (ps->count >= PROP_MAX || !key_ok(key))
        return NULL;
    p = &ps->p[ps->count];
    memset(p, 0, sizeof *p);
    str_copy(p->key, key, 64);
    p->max = 100;
    p->step = 1;
    return p;
}

/* Fills p from one entry's object at j. Returns its type name in type. */
static void read_entry(J *j, Prop *p, WCHAR *type, double *order, BOOL lively)
{
    WCHAR k[32], t[64];
    BOOL fraction = FALSE, has_step = FALSE;
    int precision = 2;
    type[0] = 0;
    *order = 0;
    if (!open_obj(j, '{'))
        return;
    while (next_member(j, k, 32)) {
        if (!lstrcmpW(k, L"type"))
            str_read(j, type, 32);
        else if (!lstrcmpW(k, L"text"))
            str_read(j, p->label, 64);
        else if (!lstrcmpW(k, L"value"))
            lit_copy(j, p->def, PROP_LIT);
        else if (!lstrcmpW(k, L"min") || !lstrcmpW(k, L"max") || !lstrcmpW(k, L"step") || !lstrcmpW(k, L"tick") ||
                 !lstrcmpW(k, L"order") || !lstrcmpW(k, L"precision")) {
            lit_copy(j, t, 64);
            if (!lstrcmpW(k, L"min"))
                p->min = prop_num(t);
            else if (!lstrcmpW(k, L"max"))
                p->max = prop_num(t);
            else if (!lstrcmpW(k, L"order"))
                *order = prop_num(t);
            else if (!lstrcmpW(k, L"precision"))
                precision = (int)prop_num(t);
            else if (prop_num(t) > 0) {
                p->step = prop_num(t);
                has_step = TRUE;
            }
        } else if (!lstrcmpW(k, L"fraction")) {
            lit_copy(j, t, 64);
            fraction = !lstrcmpW(t, L"true");
        } else if (!lstrcmpW(k, L"folder"))
            str_read(j, p->folder, 64);
        else if (!lstrcmpW(k, L"filter"))
            str_read(j, p->filter, 64);
        else if (!lstrcmpW(k, L"fileType") && !lively)
            str_read(j, p->filter, 64); /* "image" or "video" (PROP_PICKS_FILE) */
        else if (!lstrcmpW(k, L"condition") && !lively)
            str_read(j, p->cond, 160);
        else if (!lstrcmpW(k, L"options") && !lively && open_obj(j, '[')) {
            while (next_item(j)) { /* Wallpaper Engine: [{"label":..,"value":..}] */
                PropOption *o = p->nopt < PROP_OPT_MAX ? &p->opt[p->nopt] : NULL;
                if (o && open_obj(j, '{')) {
                    while (next_member(j, k, 32)) {
                        if (!lstrcmpW(k, L"label"))
                            str_read(j, o->label, 40);
                        else if (!lstrcmpW(k, L"value"))
                            lit_copy(j, o->lit, 32);
                        else
                            skip_value(j);
                    }
                    if (o->lit[0])
                        p->nopt++;
                } else if (!skip_value(j))
                    break;
            }
        } else if (!lstrcmpW(k, L"items") && lively && open_obj(j, '[')) {
            while (next_item(j)) { /* Lively: ["City", ...], the value is the index */
                PropOption *o = p->nopt < PROP_OPT_MAX ? &p->opt[p->nopt] : NULL;
                if (o && str_read(j, o->label, 40)) {
                    wsprintfW(o->lit, L"%d", p->nopt);
                    p->nopt++;
                } else if (!skip_value(j))
                    break;
            }
        } else if (!skip_value(j))
            return;
    }
    if (!lively && !has_step) { /* Wallpaper Engine: whole numbers unless "fraction" */
        p->step = 1;
        if (fraction)
            for (p->step = 1; precision-- > 0;)
                p->step /= 10;
    }
}

static BOOL type_of(const WCHAR *t, BOOL lively, Prop *p)
{
    static const struct {
        const WCHAR *name;
        BOOL lively;
        PropType type;
    } map[] = {
        {L"slider", FALSE, PROP_SLIDER}, {L"bool", FALSE, PROP_BOOL},       {L"color", FALSE, PROP_COLOR},
        {L"combo", FALSE, PROP_CHOICE},  {L"textinput", FALSE, PROP_TEXT},  {L"text", FALSE, PROP_LABEL},
        {L"slider", TRUE, PROP_SLIDER},  {L"checkbox", TRUE, PROP_BOOL},    {L"color", TRUE, PROP_COLOR},
        {L"dropdown", TRUE, PROP_CHOICE}, {L"textbox", TRUE, PROP_TEXT},    {L"label", TRUE, PROP_LABEL},
        {L"folderDropdown", TRUE, PROP_FILE},
        {L"file", FALSE, PROP_FILE}, /* Wallpaper Engine: a file the user picks (PROP_PICKS_FILE) */
    };
    int i;
    for (i = 0; i < (int)(sizeof map / sizeof map[0]); i++)
        if (map[i].lively == lively && str_ieq(map[i].name, t)) {
            p->type = map[i].type;
            return TRUE;
        }
    return FALSE; /* buttons, files, folders: nothing to set here */
}

/* Wallpaper Engine labels are often keys into "localization" > "en-us". */
static void we_label(const WCHAR *text, int n, Prop *p)
{
    J j;
    WCHAR k[64];
    if (str_starts(p->label, L"ui_browse_properties_scheme_color")) {
        str_copy(p->label, L"Color", 64);
        return;
    }
    j.p = text;
    j.e = text + n;
    if (!find(&j, L"general") || !find(&j, L"localization") || !find(&j, L"en-us") || !open_obj(&j, '{'))
        return;
    while (next_member(&j, k, 64)) {
        if (!lstrcmpW(k, p->label)) {
            str_read(&j, p->label, 64);
            return;
        }
        if (!skip_value(&j))
            return;
    }
}

BOOL props_load(const WCHAR *page, Props *ps)
{
    WCHAR file[MAX_PATH], key[64], type[32], *text;
    static double order[PROP_MAX]; /* too big for the stack (no __chkstk) */
    double o;
    int n, i, k;
    J j;
    Prop *p;

    memset(ps, 0, sizeof *ps);
    if (!props_file(page, file, &ps->lively))
        return FALSE;
    text = props_read(file, &n);
    if (!text)
        return FALSE;
    j.p = text;
    j.e = text + n;
    if (ps->lively || (find(&j, L"general") && find(&j, L"properties"))) {
        if (open_obj(&j, '{')) {
            while (next_member(&j, key, 64)) {
                p = new_prop(ps, key);
                if (!p) {
                    if (!skip_value(&j))
                        break;
                    continue;
                }
                read_entry(&j, p, type, &o, ps->lively);
                if (!type_of(type, ps->lively, p) || (p->type != PROP_LABEL && !p->def[0]))
                    continue;
                if (p->type == PROP_LABEL && ps->lively) /* Lively shows a label's value */
                    prop_text(p->def, p->label, 64);
                if (!ps->lively)
                    we_label(text, n, p);
                plain(p->label);
                if (!p->label[0])
                    str_copy(p->label, p->key, 64);
                if (p->type == PROP_CHOICE && !p->nopt)
                    continue;
                if (p->max <= p->min)
                    p->max = p->min + 1;
                str_copy(p->lit, p->def, PROP_LIT);
                order[ps->count] = ps->lively ? ps->count : o;
                ps->count++;
            }
        }
    }
    mem_free(text);
    /* Wallpaper Engine lists them by "order"; Lively as written. */
    for (i = 1; i < ps->count; i++)
        for (k = i; k > 0 && order[k - 1] > order[k]; k--) {
            static Prop t; /* too big for the stack (no __chkstk) */
            memcpy(&t, &ps->p[k], sizeof t);
            memcpy(&ps->p[k], &ps->p[k - 1], sizeof t);
            memcpy(&ps->p[k - 1], &t, sizeof t);
            o = order[k];
            order[k] = order[k - 1];
            order[k - 1] = o;
        }
    each_user(page, use_user, ps);
    for (i = 0; i < ps->count && ps->p[i].type == PROP_LABEL; i++)
        ;
    return i < ps->count; /* something to set, not only labels */
}

/* ---- conditions ------------------------------------------------------------
   Wallpaper Engine writes a setting's "condition" as a small JavaScript
   expression over the other settings, e.g. "more_colors.value && !colorful.value"
   or "audio.value == true". Read here: name.value, true, false, numbers,
   strings, !, ==, !=, ===, !==, <, >, <=, >=, &&, || and brackets, with
   JavaScript's loose comparison and truthiness. Anything else is an error,
   and the setting is shown. */
typedef struct {
    int kind; /* 0 number, 1 text, 2 true/false */
    double n;
    WCHAR s[PROP_LIT];
} CVal;

typedef struct {
    const WCHAR *p;
    const Props *ps;
    BOOL bad;
} Cond;

static void c_ws(Cond *c)
{
    while (*c->p == ' ' || *c->p == '\t')
        c->p++;
}

static BOOL c_eat(Cond *c, const WCHAR *t)
{
    int n = str_len(t);
    c_ws(c);
    if (CompareStringOrdinal(c->p, n, t, n, FALSE) != CSTR_EQUAL)
        return FALSE;
    c->p += n;
    return TRUE;
}

static BOOL c_word(WCHAR ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_'; }

static double c_num(const CVal *v) { return v->kind == 1 ? prop_num(v->s) : v->n; }

static BOOL c_truthy(const CVal *v) { return v->kind == 1 ? v->s[0] != 0 : v->n != 0; }

/* A setting's value (its JSON) as a value here. */
static void c_from_lit(const WCHAR *lit, CVal *v)
{
    if (prop_text(lit, v->s, PROP_LIT)) {
        v->kind = 1;
    } else if (!lstrcmpW(lit, L"true") || !lstrcmpW(lit, L"false")) {
        v->kind = 2;
        v->n = lit[0] == 't';
    } else {
        v->kind = 0;
        v->n = prop_num(lit);
    }
}

static void c_or(Cond *c, CVal *v);

static void c_primary(Cond *c, CVal *v)
{
    WCHAR name[64];
    int n = 0, i;
    v->kind = 0;
    v->n = 0;
    v->s[0] = 0;
    c_ws(c);
    if (c_eat(c, L"(")) {
        c_or(c, v);
        if (!c_eat(c, L")"))
            c->bad = TRUE;
        return;
    }
    if (*c->p == '\'' || *c->p == '"') {
        WCHAR q = *c->p++;
        while (*c->p && *c->p != q && n < PROP_LIT - 1)
            v->s[n++] = *c->p++;
        v->s[n] = 0;
        if (*c->p != q)
            c->bad = TRUE;
        else
            c->p++;
        v->kind = 1;
        return;
    }
    if ((*c->p >= '0' && *c->p <= '9') || *c->p == '-' || *c->p == '.') {
        WCHAR t[32];
        while (n < 31 && ((*c->p >= '0' && *c->p <= '9') || *c->p == '-' || *c->p == '.'))
            t[n++] = *c->p++;
        t[n] = 0;
        v->n = prop_num(t);
        return;
    }
    while (c_word(*c->p) && n < 63)
        name[n++] = *c->p++;
    name[n] = 0;
    if (!n) {
        c->bad = TRUE;
        return;
    }
    if (!lstrcmpW(name, L"true") || !lstrcmpW(name, L"false")) {
        v->kind = 2;
        v->n = name[0] == 't';
        return;
    }
    if (!c_eat(c, L".value") || c_word(*c->p)) {
        c->bad = TRUE;
        return;
    }
    for (i = 0; i < c->ps->count; i++)
        if (!lstrcmpW(c->ps->p[i].key, name)) {
            c_from_lit(c->ps->p[i].lit, v);
            return;
        }
    c->bad = TRUE; /* a setting livewall didn't read (a file, a button) */
}

static void c_unary(Cond *c, CVal *v)
{
    if (c_eat(c, L"!") ) {
        c_unary(c, v);
        v->n = !c_truthy(v);
        v->kind = 2;
        return;
    }
    c_primary(c, v);
}

/* JavaScript's loose ==: text with text as text, anything else as numbers. */
static BOOL c_equal(const CVal *a, const CVal *b)
{
    if (a->kind == 1 && b->kind == 1)
        return !lstrcmpW(a->s, b->s);
    return c_num(a) == c_num(b);
}

static void c_cmp(Cond *c, CVal *v)
{
    static const WCHAR *const ops[] = {L"===", L"!==", L"==", L"!=", L"<=", L">=", L"<", L">"};
    CVal *r;
    int op;
    c_unary(c, v);
    for (op = 0; op < 8; op++)
        if (c_eat(c, ops[op]))
            break;
    if (op == 8)
        return;
    r = (CVal *)mem_alloc(sizeof(CVal)); /* off the stack (no __chkstk) */
    if (!r) {
        c->bad = TRUE;
        return;
    }
    c_unary(c, r);
    switch (op) {
    case 0: case 2: v->n = c_equal(v, r); break;
    case 1: case 3: v->n = !c_equal(v, r); break;
    case 4: v->n = c_num(v) <= c_num(r); break;
    case 5: v->n = c_num(v) >= c_num(r); break;
    case 6: v->n = c_num(v) < c_num(r); break;
    default: v->n = c_num(v) > c_num(r); break;
    }
    v->kind = 2;
    mem_free(r);
}

static void c_and(Cond *c, CVal *v)
{
    CVal *r;
    c_cmp(c, v);
    while (!c->bad && c_eat(c, L"&&")) {
        r = (CVal *)mem_alloc(sizeof(CVal));
        if (!r) {
            c->bad = TRUE;
            return;
        }
        c_cmp(c, r);
        v->n = c_truthy(v) && c_truthy(r);
        v->kind = 2;
        mem_free(r);
    }
}

static void c_or(Cond *c, CVal *v)
{
    CVal *r;
    c_and(c, v);
    while (!c->bad && c_eat(c, L"||")) {
        r = (CVal *)mem_alloc(sizeof(CVal));
        if (!r) {
            c->bad = TRUE;
            return;
        }
        c_and(c, r);
        v->n = c_truthy(v) || c_truthy(r);
        v->kind = 2;
        mem_free(r);
    }
}

BOOL props_shown(const Props *ps, int i)
{
    Cond c;
    CVal *v;
    BOOL yes;
    if (i < 0 || i >= ps->count || !ps->p[i].cond[0])
        return TRUE;
    v = (CVal *)mem_alloc(sizeof(CVal));
    if (!v)
        return TRUE;
    c.p = ps->p[i].cond;
    c.ps = ps;
    c.bad = FALSE;
    c_or(&c, v);
    c_ws(&c);
    yes = c.bad || *c.p || c_truthy(v); /* unreadable: shown */
    mem_free(v);
    return yes;
}
