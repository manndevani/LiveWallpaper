/* natcheck.c - checks the C scene player's file readers (src/native). Build and run: tools/native/check.ps1.
 *   natcheck read <list.txt>          every scene.pkg listed: what is in it, one line per file (to compare two builds)
 *   natcheck break <list.txt> <n>     n damaged copies of files from each; built with the address
 *                                     checker, any reading or writing outside a buffer ends it */
#define _CRT_SECURE_NO_WARNINGS
#include "../../src/native/native.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *nat_alloc(size_t n) { return calloc(1, n ? n : 1); }
void nat_free(void *p) { free(p); }

static uint32_t fnv(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}
#define FNV 2166136261u

/* A number for the whole of a JSON value that doesn't depend on its members' order: the sum over all
   simple values of a hash of where they are and what they are. */
static uint32_t whole(const Js *j, uint32_t v, char *path, size_t at)
{
    const JsTok *t = &j->t[v];
    static char text[1 << 22];
    uint32_t sum = 0, i, k, h;
    if ((t->type == JS_OBJECT || t->type == JS_ARRAY) && t->count) {
        for (i = 0, k = js_first(j, v); i < t->count; i++) {
            uint32_t item = t->type == JS_OBJECT ? k + 1 : k;
            size_t n;
            if (t->type == JS_OBJECT) {
                n = js_str(j, k, path + at, 4096);
                if (js_get(j, v, path + at) != item) { /* the same name again later: that one counts */
                    k = js_next(j, item);
                    continue;
                }
            } else {
                n = (size_t)sprintf(path + at, "%u", i);
            }
            path[at + n] = '/';
            path[at + n + 1] = 0;
            sum += whole(j, item, path, at + n + 1);
            k = js_next(j, item);
        }
        return sum;
    }
    h = fnv(FNV, path, at);
    if (t->type == JS_STRING) {
        size_t n = js_str(j, v, text, sizeof text);
        h = fnv(fnv(h, "s", 1), text, n);
    } else if (t->type == JS_NUMBER) {
        double d = js_num(j, v, 0) + 0.0;
        h = fnv(fnv(h, "n", 1), &d, 8);
    } else {
        h = fnv(h, &"?{[??tfz"[t->type], 1);
    }
    return h;
}

static char path[1 << 16];

static void json(Bytes b)
{
    Js j;
    if (!js_open(&j, b)) {
        printf(" json no");
        return;
    }
    printf(" json %u", whole(&j, 1, path, 0));
    js_close(&j);
}

static void tex(Bytes b, int quiet)
{
    Tex t;
    uint32_t i, h;
    if (!tex_open(&t, b)) {
        if (!quiet)
            printf(" tex no");
        return;
    }
    if (!quiet)
        printf(" tex %d %d %u %u %u %u %d %d %u %u %g %g", t.format, t.flags, t.tex_w, t.tex_h, t.img_w, t.img_h, t.file, t.video,
               t.images, t.frame_count, t.frame_w, t.frame_h);
    for (h = FNV, i = 0; i < t.frame_count; i++)
        h = fnv(h, &t.frames[i], sizeof *t.frames);
    if (!quiet)
        printf(" %u", h);
    for (i = 0; i < t.first[t.images]; i++) {
        const TexMip *m = &t.mips[i];
        if (m->unpacked) {
            uint8_t *out = m->unpacked < (quiet ? 1u << 24 : 1u << 30) ? malloc(m->unpacked) : NULL;
            int ok = out && tex_unpack(m, out);
            if (!quiet)
                printf(" %ux%u:%u:%s%u", m->w, m->h, m->unpacked, ok ? "" : "damaged ", ok ? fnv(FNV, out, m->unpacked) : 0);
            free(out);
        } else if (!quiet) {
            printf(" %ux%u:%u:%u", m->w, m->h, (unsigned)m->raw.n, fnv(FNV, m->raw.p, m->raw.n));
        }
    }
    tex_close(&t);
}

static int ends(const PkgFile *f, const char *e)
{
    size_t n = strlen(e);
    return f->name_len > n && !memcmp(f->name + f->name_len - n, e, n);
}

static uint32_t seed = 12345;
static uint32_t rnd(uint32_t n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % (n ? n : 1);
}

/* A copy with a few bytes changed or its end cut off, in a buffer of exactly its size. */
static Bytes damage(Bytes b, size_t most)
{
    Bytes c;
    uint8_t *p;
    size_t n = b.n < most ? b.n : most, i, times = 1 + rnd(8);
    if (rnd(3) == 0)
        n = rnd((uint32_t)n + 1);
    p = malloc(n ? n : 1);
    memcpy(p, b.p, n);
    for (i = 0; i < times && n; i++) {
        size_t at = rnd(2) ? rnd((uint32_t)(n < 200 ? n : 200)) : rnd((uint32_t)n); /* often in the head */
        static const uint32_t odd[] = { 0, 1, 0x7fffffff, 0x80000000, 0xffffffff, 0x10000, 0xfffffff0 };
        if (rnd(3) == 0 && at + 4 <= n)
            memcpy(p + at, &odd[rnd(7)], 4);
        else
            p[at] = (uint8_t)rnd(256);
    }
    c.p = p;
    c.n = n;
    return c;
}

int main(int argc, char **argv)
{
    static char line[1024];
    FILE *list = argc > 2 ? fopen(argv[2], "r") : NULL;
    int breaking = argc > 3 && !strcmp(argv[1], "break"), times = breaking ? atoi(argv[3]) : 0, done = 0;
    if (!list)
        return 2;
    while (fgets(line, sizeof line, list)) {
        FILE *f;
        Bytes b;
        uint8_t *p;
        Pkg k;
        uint32_t i;
        long n;
        line[strcspn(line, "\r\n")] = 0;
        f = fopen(line, "rb");
        if (!f)
            continue;
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        rewind(f);
        p = malloc((size_t)n + 1);
        b.p = p;
        b.n = fread(p, 1, (size_t)n, f);
        fclose(f);
        if (!breaking)
            printf("# %s\n", line);
        if (!pkg_open(&k, b)) {
            printf("not a package\n");
            free(p);
            continue;
        }
        for (i = 0; !breaking && i < k.count; i++) {
            const PkgFile *e = &k.files[i];
            printf("%.*s %u %u", (int)e->name_len, e->name, (unsigned)e->data.n, fnv(FNV, e->data.p, e->data.n));
            if (ends(e, ".json"))
                json(e->data);
            if (ends(e, ".tex"))
                tex(e->data, 0);
            printf("\n");
        }
        for (i = 0; breaking && i < (uint32_t)times; i++, done++) {
            const PkgFile *e = &k.files[rnd(k.count)];
            Bytes d = damage(rnd(5) ? e->data : b, 300000);
            Js j;
            Tex t;
            Pkg q;
            tex(d, 1);
            if (tex_open(&t, d))
                tex_close(&t);
            if (js_open(&j, d)) {
                whole(&j, 1, path, 0);
                js_close(&j);
            }
            if (pkg_open(&q, d)) {
                uint32_t m;
                volatile uint32_t h = 0;
                for (m = 0; m < q.count; m++)
                    h += fnv(FNV, q.files[m].data.p, q.files[m].data.n);
                pkg_close(&q);
            }
            free((void *)d.p);
        }
        pkg_close(&k);
        free(p);
    }
    if (breaking)
        printf("%d damaged files read, nothing went outside its buffer\n", done);
    return 0;
}
