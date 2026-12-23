/* json.c - see json.h. */
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define JSON_MAX (4 * 1024 * 1024) /* project.json can list hundreds of settings (317 KB seen) */

void j_ws(Json *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n')) j->p++;
}

int utf8_len(const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    int n = u[0] < 0x80 ? 1 : u[0] >= 0xc2 && u[0] < 0xe0 ? 2 : (u[0] & 0xf0) == 0xe0 ? 3 : u[0] >= 0xf0 && u[0] < 0xf5 ? 4 : 0;
    for (int i = 1; i < n; i++) if ((u[i] & 0xc0) != 0x80) return 0;
    if ((n == 3 && ((u[0] == 0xe0 && u[1] < 0xa0) || (u[0] == 0xed && u[1] >= 0xa0))) ||
        (n == 4 && ((u[0] == 0xf0 && u[1] < 0x90) || (u[0] == 0xf4 && u[1] >= 0x90)))) return 0;
    return n;
}

/* Leaves out what isn't a whole UTF-8 character: GTK and D-Bus end the program over one
   (a long label cut in the middle of a Chinese character, half an emoji, another encoding). */
static void utf8_clean(char *s)
{
    char *o = s;
    while (*s) {
        int n = utf8_len(s);
        if (!n) { s++; continue; }
        while (n--) *o++ = *s++;
    }
    *o = 0;
}

static void put_utf8(char *out, size_t cap, size_t *n, unsigned c)
{
    char b[4];
    size_t k = 0;
    if (c < 0x80) b[k++] = (char)c;
    else if (c < 0x800) { b[k++] = (char)(0xC0 | c >> 6); b[k++] = (char)(0x80 | (c & 63)); }
    else if (c >= 0x10000) { b[k++] = (char)(0xF0 | c >> 18); b[k++] = (char)(0x80 | ((c >> 12) & 63)); b[k++] = (char)(0x80 | ((c >> 6) & 63)); b[k++] = (char)(0x80 | (c & 63)); }
    else { b[k++] = (char)(0xE0 | c >> 12); b[k++] = (char)(0x80 | ((c >> 6) & 63)); b[k++] = (char)(0x80 | (c & 63)); }
    for (size_t i = 0; i < k; i++) if (*n + 1 < cap) out[(*n)++] = b[i];
}

static unsigned hex4(const char *p)
{
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char h = p[i];
        v = v * 16 + (unsigned)(h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
    }
    return v;
}

/* A string at j->p (on its quote). out may be NULL to skip it. */
bool j_string(Json *j, char *out, size_t cap)
{
    size_t n = 0;
    if (j->p >= j->end || *j->p != '"') return false;
    for (j->p++; j->p < j->end && *j->p != '"'; j->p++) {
        char c = *j->p;
        if (c == '\\' && j->p + 1 < j->end) {
            c = *++j->p;
            if (c == 'u' && j->p + 4 < j->end) {
                unsigned v = hex4(j->p + 1), low;
                j->p += 4;
                if (v >= 0xD800 && v < 0xDC00 && j->p + 6 < j->end && j->p[1] == '\\' && j->p[2] == 'u' && (low = hex4(j->p + 3)) >= 0xDC00 && low < 0xE000) {
                    v = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00); /* an emoji: two halves */
                    j->p += 6;
                }
                if (out) put_utf8(out, cap, &n, v);
                continue;
            }
            c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
        }
        if (out && n + 1 < cap) out[n++] = c;
    }
    if (out) { out[n] = 0; utf8_clean(out); }
    if (j->p >= j->end) return false;
    j->p++;
    return true;
}

bool j_skip(Json *j)
{
    j_ws(j);
    if (j->p >= j->end) return false;
    if (*j->p == '"') return j_string(j, NULL, 0);
    if (*j->p == '{' || *j->p == '[') {
        int depth = 0;
        while (j->p < j->end) {
            if (*j->p == '"') { if (!j_string(j, NULL, 0)) return false; continue; }
            if (*j->p == '{' || *j->p == '[') depth++;
            else if (*j->p == '}' || *j->p == ']') { if (--depth == 0) { j->p++; return true; } }
            j->p++;
        }
        return false;
    }
    while (j->p < j->end && *j->p != ',' && *j->p != '}' && *j->p != ']') j->p++;
    return true;
}

/* The top-level value for key (any case): a string goes to out; a number or
   true/false is written out as text. False if the key isn't there. */
bool j_get(const char *text, size_t len, const char *key, char *out, size_t cap)
{
    char name[64];
    Json j = {text, text + len};
    if (len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) j.p += 3;
    j_ws(&j);
    if (j.p >= j.end || *j.p != '{') return false;
    j.p++;
    for (;;) {
        j_ws(&j);
        if (j.p >= j.end || *j.p == '}' || !j_string(&j, name, sizeof name)) return false;
        j_ws(&j);
        if (j.p >= j.end || *j.p != ':') return false;
        j.p++;
        j_ws(&j);
        if (!strcasecmp(name, key)) {
            if (j.p < j.end && *j.p == '"') return j_string(&j, out, cap);
            size_t n = 0;
            while (j.p < j.end && n + 1 < cap && !strchr(",} \t\r\n", *j.p)) out[n++] = *j.p++;
            out[n] = 0;
            return n > 0;
        }
        if (!j_skip(&j)) return false;
        j_ws(&j);
        if (j.p < j.end && *j.p == ',') j.p++;
    }
}


bool j_open(Json *j, char c)
{
    j_ws(j);
    if (j->p >= j->end || *j->p != c) return false;
    j->p++;
    return true;
}

bool j_member(Json *j, char *key, size_t cap)
{
    j_ws(j);
    if (j->p < j->end && *j->p == ',') { j->p++; j_ws(j); }
    if (j->p >= j->end || *j->p != '"') { if (j->p < j->end) j->p++; return false; } /* past the } */
    if (!j_string(j, key, cap)) return false;
    j_ws(j);
    if (j->p >= j->end || *j->p != ':') return false;
    j->p++;
    j_ws(j);
    return true;
}

bool j_item(Json *j)
{
    j_ws(j);
    if (j->p < j->end && *j->p == ',') { j->p++; j_ws(j); }
    if (j->p >= j->end) return false;
    if (*j->p == ']') { j->p++; return false; }
    return true;
}

bool j_find(Json *j, const char *key)
{
    char name[64];
    if (!j_open(j, '{')) return false;
    while (j_member(j, name, sizeof name)) {
        if (!strcmp(name, key)) return true;
        if (!j_skip(j)) return false;
    }
    return false;
}

bool j_raw(Json *j, char *out, size_t cap)
{
    j_ws(j);
    const char *from = j->p;
    out[0] = 0;
    if (!j_skip(j)) return false;
    size_t n = (size_t)(j->p - from);
    while (n && strchr(" \t\r\n", from[n - 1])) n--;
    if (n >= cap) return false;
    memcpy(out, from, n);
    out[n] = 0;
    return true;
}

bool j_quote(const char *text, char *out, size_t cap)
{
    size_t n = 0;
    if (cap < 3) return false;
    out[n++] = '"';
    for (const unsigned char *s = (const unsigned char *)text; *s; s++) {
        if (n + 8 > cap) { out[0] = 0; return false; }
        if (*s == '"' || *s == '\\') { out[n++] = '\\'; out[n++] = (char)*s; }
        else if (*s < 0x20) n += (size_t)sprintf(out + n, "\\u%04x", *s);
        else out[n++] = (char)*s;
    }
    out[n++] = '"';
    out[n] = 0;
    return true;
}

char *json_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *t = malloc(JSON_MAX + 1);
    *len = t ? fread(t, 1, JSON_MAX, f) : 0;
    if (t) t[*len] = 0;
    fclose(f);
    return t;
}
