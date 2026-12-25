/* json.c - see native.h. */
#include "native.h"
#include <string.h>

#define DEEP 200 /* values inside values */

static uint32_t blank(const Js *j, uint32_t i)
{
    const char *s = j->text;
    for (; i < j->len; i++) {
        if (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')
            continue;
        if (s[i] != '/' || i + 1 >= j->len)
            break;
        if (s[i + 1] == '/') {
            while (i < j->len && s[i] != '\n')
                i++;
        } else if (s[i + 1] == '*') {
            for (i += 2; i + 1 < j->len && !(s[i] == '*' && s[i + 1] == '/'); i++)
                ;
            i++;
        } else {
            break;
        }
    }
    return i < j->len ? i : j->len;
}

static uint32_t add(Js *j, uint32_t type, uint32_t at, uint32_t len)
{
    JsTok *t;
    if (j->n == j->cap) {
        uint32_t cap = j->cap ? j->cap * 2 : j->len / 12 + 16;
        t = nat_alloc((size_t)cap * sizeof *t);
        if (!t)
            return 0;
        if (j->t)
            memcpy(t, j->t, (size_t)j->n * sizeof *t);
        nat_free(j->t);
        j->t = t;
        j->cap = cap;
    }
    t = &j->t[j->n];
    t->type = type;
    t->at = at;
    t->len = len;
    t->next = j->n + 1;
    t->count = 0;
    return j->n++;
}

static int word(const Js *j, uint32_t i, const char *w, uint32_t n)
{
    return j->len - i >= n && !memcmp(j->text + i, w, n);
}

/* Reads the value at *pos. */
static int value(Js *j, uint32_t *pos, int depth)
{
    uint32_t i = blank(j, *pos), me;
    char c;
    if (i >= j->len || depth > DEEP)
        return 0;
    c = j->text[i];
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        uint32_t n = 0;
        me = add(j, c == '{' ? JS_OBJECT : JS_ARRAY, i, 0);
        if (!me)
            return 0;
        for (i = blank(j, i + 1);; n++) {
            if (i >= j->len)
                return 0;
            if (j->text[i] == close)
                break;
            if (c == '{') {
                if (j->text[i] != '"' || !value(j, &i, depth + 1))
                    return 0;
                i = blank(j, i);
                if (i >= j->len || j->text[i++] != ':')
                    return 0;
            }
            if (!value(j, &i, depth + 1))
                return 0;
            i = blank(j, i);
            if (i < j->len && j->text[i] == ',')
                i = blank(j, i + 1);
            else if (i >= j->len || j->text[i] != close)
                return 0;
        }
        if (n >= 1u << 29)
            return 0;
        j->t[me].count = n;
        j->t[me].len = ++i - j->t[me].at;
        j->t[me].next = j->n;
    } else if (c == '"') {
        uint32_t from = ++i;
        while (i < j->len && j->text[i] != '"')
            i += j->text[i] == '\\' ? 2 : 1;
        if (i >= j->len || !add(j, JS_STRING, from, i - from))
            return 0;
        i++;
    } else if (word(j, i, "true", 4)) {
        if (!add(j, JS_TRUE, i, 4))
            return 0;
        i += 4;
    } else if (word(j, i, "false", 5)) {
        if (!add(j, JS_FALSE, i, 5))
            return 0;
        i += 5;
    } else if (word(j, i, "null", 4)) {
        if (!add(j, JS_NULL, i, 4))
            return 0;
        i += 4;
    } else {
        const char *s = j->text + i, *e;
        nat_number(s, j->text + j->len, &e);
        if (e == s || !add(j, JS_NUMBER, i, (uint32_t)(e - s)))
            return 0;
        i += (uint32_t)(e - s);
    }
    *pos = i;
    return 1;
}

int js_open(Js *j, Bytes b)
{
    uint32_t i = 0;
    memset(j, 0, sizeof *j);
    if (!b.p || b.n > 0x40000000)
        return 0;
    if (b.n >= 3 && !memcmp(b.p, "\xEF\xBB\xBF", 3)) { /* a UTF-8 mark some editors put first */
        b.p += 3;
        b.n -= 3;
    }
    j->text = (const char *)b.p;
    j->len = (uint32_t)b.n;
    add(j, JS_NONE, 0, 0); /* number 0: nothing */
    if (j->t && value(j, &i, 0) && blank(j, i) == j->len)
        return 1;
    js_close(j);
    return 0;
}

void js_close(Js *j)
{
    nat_free(j->t);
    memset(j, 0, sizeof *j);
}

static uint32_t hex4(const char *s, const char *end)
{
    uint32_t v = 0;
    int i;
    if (end - s < 4)
        return ~0u;
    for (i = 0; i < 4; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (d < 0)
            return ~0u;
        v = v << 4 | (uint32_t)d;
    }
    return v;
}

/* The next character of a string as UTF-8 bytes; returns how many (at most 4). */
static int next_char(const char **p, const char *end, char out[4])
{
    const char *s = *p;
    uint32_t c, low;
    if (*s != '\\' || end - s < 2) {
        out[0] = *s;
        *p = s + 1;
        return 1;
    }
    c = (uint8_t)s[1];
    *p = s + 2;
    switch (c) {
    case 'n': out[0] = '\n'; return 1;
    case 't': out[0] = '\t'; return 1;
    case 'r': out[0] = '\r'; return 1;
    case 'b': out[0] = '\b'; return 1;
    case 'f': out[0] = '\f'; return 1;
    case 'u': break;
    default: out[0] = (char)c; return 1;
    }
    c = hex4(s + 2, end);
    if (c == ~0u) {
        out[0] = 'u';
        return 1;
    }
    *p = s += 6;
    if (c >= 0xD800 && c < 0xE000) { /* two halves of one character; a half alone can't be shown */
        low = c < 0xDC00 && end - s >= 6 && s[0] == '\\' && s[1] == 'u' ? hex4(s + 2, end) : 0;
        if (low >= 0xDC00 && low < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
            *p = s + 6;
        } else {
            c = 0xFFFD;
        }
    }
    if (c < 0x80) {
        out[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        out[0] = (char)(0xC0 | c >> 6);
        out[1] = (char)(0x80 | (c & 63));
        return 2;
    }
    if (c < 0x10000) {
        out[0] = (char)(0xE0 | c >> 12);
        out[1] = (char)(0x80 | (c >> 6 & 63));
        out[2] = (char)(0x80 | (c & 63));
        return 3;
    }
    out[0] = (char)(0xF0 | c >> 18);
    out[1] = (char)(0x80 | (c >> 12 & 63));
    out[2] = (char)(0x80 | (c >> 6 & 63));
    out[3] = (char)(0x80 | (c & 63));
    return 4;
}

size_t js_str(const Js *j, uint32_t v, char *out, size_t cap)
{
    size_t n = 0, kept = 0;
    if (v && v < j->n && j->t[v].type == JS_STRING) {
        const char *s = j->text + j->t[v].at, *end = s + j->t[v].len;
        while (s < end) {
            char c[4];
            int k = next_char(&s, end, c);
            if (n == kept && n + (size_t)k < cap) { /* whole characters only; nothing after the first that didn't fit */
                memcpy(out + n, c, (size_t)k);
                kept += (size_t)k;
            }
            n += (size_t)k;
        }
    }
    if (cap)
        out[kept] = 0;
    return n;
}

static int same(const Js *j, uint32_t v, const char *key)
{
    const char *s = j->text + j->t[v].at, *end = s + j->t[v].len;
    while (s < end) {
        char c[4];
        int k = next_char(&s, end, c), i;
        for (i = 0; i < k; i++)
            if (!*key || *key++ != c[i])
                return 0;
    }
    return !*key;
}

uint32_t js_get(const Js *j, uint32_t obj, const char *key)
{
    uint32_t i, k, hit = 0;
    if (!obj || obj >= j->n || j->t[obj].type != JS_OBJECT)
        return 0;
    for (i = 0, k = obj + 1; i < j->t[obj].count; i++, k = j->t[k + 1].next)
        if (same(j, k, key))
            hit = k + 1;
    return hit;
}

uint32_t js_first(const Js *j, uint32_t v)
{
    return v && v < j->n && j->t[v].count ? v + 1 : 0;
}

uint32_t js_next(const Js *j, uint32_t v) { return v && v < j->n ? j->t[v].next : 0; }

static const double kTen[] = { 1, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16,
    1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };

/* v / 10^k, rounded once, for v over 0 and k up to 27 (5^27 fits 64 bits): 0.64999997615814209 and
   the like, which Wallpaper Engine writes for its 32-bit numbers. */
static double long_decimal(uint64_t v, int k)
{
    uint64_t den = 1, q = 0, bits, half, high = 0;
    int i, e = -k, drop;
    double two;
    for (i = 0; i < k; i++)
        den *= 5;
    for (; !(v >> 63); v <<= 1)
        e--;
    for (; !(den >> 63); den <<= 1)
        e++;
    for (i = 0; i < 56; i++) { /* one bit at a time; the first stands for 1 */
        q <<= 1;
        if (high || v >= den) {
            v -= den;
            q |= 1;
        }
        high = v >> 63;
        v <<= 1;
    }
    drop = q >> 55 ? 3 : 2; /* 53 bits stay */
    half = drop == 3 ? 4 : 2;
    bits = q & (2 * half - 1);
    q >>= drop;
    if (bits > half || (bits == half && (v || high || q & 1)))
        q++;
    bits = (uint64_t)(1023 + e + drop - 55) << 52;
    memcpy(&two, &bits, 8);
    return (double)q * two;
}

/* The nearest double, as in the browser, for up to 18 digits and 27 places, or 15 digits and a power of
   ten up to 22 (both fit a double whole, and the one sum rounds once). Others may be off in the last bit. */
double nat_number(const char *s, const char *end, const char **after)
{
    const char *p = s, *q;
    uint64_t v = 0;
    int digits = 0, ex = 0, e = 0, neg = 0, eneg = 0;
    double d;
    if (p < end && (*p == '-' || *p == '+'))
        neg = *p++ == '-';
    for (; p < end && *p >= '0' && *p <= '9'; p++, digits++) {
        if (v < 100000000000000000ull)
            v = v * 10 + (uint64_t)(*p - '0');
        else
            ex++;
    }
    if (p < end && *p == '.')
        for (p++; p < end && *p >= '0' && *p <= '9'; p++, digits++)
            if (v < 100000000000000000ull) {
                v = v * 10 + (uint64_t)(*p - '0');
                ex--;
            }
    if (!digits) {
        *after = s;
        return 0;
    }
    if (p < end && (*p | 32) == 'e') {
        q = p + 1;
        if (q < end && (*q == '-' || *q == '+'))
            eneg = *q++ == '-';
        if (q < end && *q >= '0' && *q <= '9') {
            for (; q < end && *q >= '0' && *q <= '9'; q++)
                if (e < 10000)
                    e = e * 10 + (*q - '0');
            p = q;
            ex += eneg ? -e : e;
        }
    }
    *after = p;
    while (ex < 0 && v && v % 10 == 0) { /* 1.500000000000000000 is 15 and one place */
        v /= 10;
        ex++;
    }
    if (v && ex < 0 && ex >= -27 && (v >> 53 || ex < -22)) {
        d = long_decimal(v, -ex);
        return neg ? -d : d;
    }
    d = (double)v;
    if (v)
        for (; ex; ) {
            int k = ex < -22 ? 22 : ex < 0 ? -ex : ex > 22 ? 22 : ex;
            if (ex < 0) {
                d /= kTen[k];
                ex += k;
            } else {
                d *= kTen[k];
                ex -= k;
            }
            if (d == 0 || d > 1.7e308)
                break;
        }
    return neg ? -d : d;
}

double js_num(const Js *j, uint32_t v, double def)
{
    const char *s, *e, *after;
    double d;
    if (!v || v >= j->n || (j->t[v].type != JS_NUMBER && j->t[v].type != JS_STRING))
        return def;
    s = j->text + j->t[v].at;
    e = s + j->t[v].len;
    while (s < e && (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r'))
        s++;
    d = nat_number(s, e, &after);
    if (after == s)
        return def;
    while (after < e && (*after == ' ' || *after == '\t' || *after == '\n' || *after == '\r'))
        after++;
    return after == e ? d : def;
}
