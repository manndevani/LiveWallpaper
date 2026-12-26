/* pkg.c - scene.pkg: "PKGV####", a table of (name, offset, size), then the files' data. PKGV0000 is one livewall made
 * from a folder (scenefold.c). */
#include "native.h"
#include <string.h>

typedef struct { const uint8_t *p, *end; } In;

static int u32(In *r, uint32_t *v)
{
    if (r->end - r->p < 4)
        return 0;
    memcpy(v, r->p, 4);
    r->p += 4;
    return 1;
}

int pkg_open(Pkg *k, Bytes f)
{
    In r;
    uint32_t n, i, len;
    size_t room;
    memset(k, 0, sizeof *k);
    if (!f.p)
        return 0;
    r.p = f.p;
    r.end = f.p + f.n;
    if (!u32(&r, &len) || len < 4 || len > (size_t)(r.end - r.p) || memcmp(r.p, "PKGV", 4))
        return 0;
    r.p += len;
    if (!u32(&r, &n) || n > (size_t)(r.end - r.p) / 12) /* an entry takes 12 bytes at least */
        return 0;
    k->files = nat_alloc((size_t)(n ? n : 1) * sizeof *k->files);
    if (!k->files)
        return 0;
    k->count = n;
    k->folder = !memcmp(f.p + 4, "PKGV0000", len < 8 ? len : 8);
    for (i = 0; i < n; i++) {
        PkgFile *e = &k->files[i];
        uint32_t at, size;
        if (!u32(&r, &len) || len > (size_t)(r.end - r.p))
            goto damaged;
        e->name = (const char *)r.p;
        e->name_len = len;
        r.p += len;
        if (!u32(&r, &at) || !u32(&r, &size))
            goto damaged;
    }
    room = (size_t)(r.end - r.p); /* offsets count from the end of the table */
    for (i = 0; i < n; i++) {
        PkgFile *e = &k->files[i];
        uint32_t at, size;
        memcpy(&at, e->name + e->name_len, 4);
        memcpy(&size, e->name + e->name_len + 4, 4);
        if (at > room || size > room - at)
            goto damaged;
        e->data.p = r.p + at;
        e->data.n = size;
    }
    return 1;
damaged:
    pkg_close(k);
    return 0;
}

void pkg_close(Pkg *k)
{
    nat_free(k->files);
    memset(k, 0, sizeof *k);
}

static char letter(char c, int any_case) { return c == '\\' ? '/' : any_case && c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

Bytes pkg_get(const Pkg *k, const char *name, size_t len)
{
    Bytes none = { 0 };
    uint32_t i = k->count;
    size_t c;
    while (i-- > 0) { /* of two files with one name the last counts */
        const PkgFile *e = &k->files[i];
        if (e->name_len != len)
            continue;
        for (c = 0; c < len && letter(e->name[c], k->folder) == letter(name[c], k->folder); c++)
            ;
        if (c == len)
            return e->data;
    }
    return none;
}
