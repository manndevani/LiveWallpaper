/* tex.c - Wallpaper Engine's .tex: "TEXV0005", "TEXI0001" with the format, flags and sizes, then
 * "TEXB000n" with the pictures and their mips, then maybe "TEXS000n", a sprite sheet's frames.
 * The layout is described in FINDINGS.md; the browser player's readTex reads the same. */
#include "native.h"
#include <string.h>

typedef struct { const uint8_t *p, *end; int bad; } In;

static uint32_t u32(In *r)
{
    uint32_t v = 0;
    if (r->end - r->p < 4) {
        r->bad = 1;
        r->p = r->end;
        return 0;
    }
    memcpy(&v, r->p, 4);
    r->p += 4;
    return v;
}

/* A text of eight characters and a 0: `name` and four digits. Returns the number, or -1. */
static int mark(In *r, const char *name)
{
    int v = 0, i;
    if (r->end - r->p < 9 || memcmp(r->p, name, 4) || r->p[8]) {
        r->bad = 1;
        return -1;
    }
    for (i = 4; i < 8; i++) {
        if (r->p[i] < '0' || r->p[i] > '9') {
            r->bad = 1;
            return -1;
        }
        v = v * 10 + r->p[i] - '0';
    }
    r->p += 9;
    return v;
}

static float real(const uint8_t *p, int whole)
{
    int32_t i;
    float f;
    memcpy(&i, p, 4);
    memcpy(&f, p, 4);
    return whole ? (float)i : f;
}

/* Goes over all pictures and mips; writes them once t->mips is there. Returns how many mips. */
static uint32_t pictures(Tex *t, In *r, int v, int deep)
{
    uint32_t i, k, n = 0;
    for (i = 0; i < t->images && !r->bad; i++) {
        uint32_t mc = u32(r);
        if (t->first)
            t->first[i] = n;
        for (k = 0; k < mc && !r->bad; k++, n++) {
            TexMip m;
            uint32_t packed = 0, full = 0, size;
            memset(&m, 0, sizeof m);
            if (t->video) { /* three numbers and a text first */
                u32(r);
                u32(r);
                while (r->p < r->end && *r->p)
                    r->p++;
                if (r->p < r->end)
                    r->p++;
                u32(r);
            }
            m.w = u32(r);
            m.h = u32(r);
            if (deep)
                u32(r);
            if (v >= 2) {
                packed = u32(r);
                full = u32(r);
            }
            size = u32(r);
            if (r->bad || size > (size_t)(r->end - r->p)) {
                r->bad = 1;
                break;
            }
            m.raw.p = r->p;
            m.raw.n = size;
            r->p += size;
            if (packed) {
                /* LZ4 makes at most 255 bytes of one */
                if (!full || full > 0x40000000 || full / 255 > size)
                    r->bad = 1;
                m.unpacked = full;
            }
            if (t->mips)
                t->mips[n] = m;
        }
    }
    if (t->first)
        t->first[t->images] = n;
    return n;
}

/* Bytes a mip of raw pixels must have; 0: a format we don't know. */
static uint64_t pixels(int32_t format, uint32_t w, uint32_t h)
{
    uint64_t blocks = ((uint64_t)w + 3) / 4 * (((uint64_t)h + 3) / 4), n = (uint64_t)w * h;
    return format == TEX_RGBA8 ? n * 4 : format == TEX_RG8 ? n * 2 : format == TEX_R8 ? n
         : format == TEX_DXT1 ? blocks * 8 : format == TEX_DXT5 || format == TEX_DXT3 ? blocks * 16 : 0;
}

int tex_open(Tex *t, Bytes f)
{
    In r, back;
    int v, deep;
    uint32_t i, n;
    memset(t, 0, sizeof *t);
    if (!f.p)
        return 0;
    r.p = f.p;
    r.end = f.p + f.n;
    r.bad = 0;
    if (mark(&r, "TEXV") != 5 || mark(&r, "TEXI") != 1)
        return 0;
    t->format = (int32_t)u32(&r);
    t->flags = (int32_t)u32(&r);
    t->tex_w = u32(&r);
    t->tex_h = u32(&r);
    deep = t->flags & 0x40; /* seen on colour lookup tables: one more number here and per mip */
    if (deep)
        u32(&r);
    t->img_w = u32(&r);
    t->img_h = u32(&r);
    u32(&r);
    v = mark(&r, "TEXB");
    if (v < 1 || v > 4)
        return 0;
    t->images = u32(&r);
    t->file = v >= 3 ? (int32_t)u32(&r) : -1;
    t->video = v >= 4 && u32(&r);
    if (r.bad || !t->images || t->images > (size_t)(r.end - r.p) / 4)
        return 0;
    back = r;
    n = pictures(t, &r, v, deep);
    if (r.bad || !n)
        return 0;
    t->mips = nat_alloc((size_t)n * sizeof *t->mips);
    t->first = nat_alloc(((size_t)t->images + 1) * sizeof *t->first);
    if (!t->mips || !t->first)
        goto no;
    pictures(t, &back, v, deep);
    /* Some files say "no video" for one: an MP4 has "ftyp" at byte 4. */
    if (!t->mips[0].unpacked && t->mips[0].raw.n > 8 && !memcmp(t->mips[0].raw.p + 4, "ftyp", 4))
        t->video = 1;
    if (!t->video && t->file == -1)
        for (i = 0; i < n; i++) {
            const TexMip *m = &t->mips[i];
            uint64_t need = pixels(t->format, m->w, m->h);
            if (!m->w || !m->h || m->w > 32768 || m->h > 32768 || (need && (m->unpacked ? m->unpacked : m->raw.n) < need))
                goto no;
        }
    if (r.end - r.p >= 13 && !memcmp(r.p, "TEXS", 4)) {
        int sv = mark(&r, "TEXS");
        uint32_t fw = 0, fh = 0;
        n = u32(&r);
        if (sv >= 3) {
            fw = u32(&r);
            fh = u32(&r);
        }
        if (!r.bad && n > (size_t)(r.end - r.p) / 32)
            n = (uint32_t)((r.end - r.p) / 32);
        if (!r.bad && n) {
            t->frames = nat_alloc((size_t)n * sizeof *t->frames);
            if (!t->frames)
                goto no;
            t->frame_count = n;
            for (i = 0; i < n; i++, r.p += 32) {
                TexFrame *e = &t->frames[i];
                int whole = sv < 2; /* TEXS0001: whole numbers */
                memcpy(&e->image, r.p, 4);
                e->time = real(r.p + 4, 0);
                e->x = real(r.p + 8, whole);
                e->y = real(r.p + 12, whole);
                e->w = real(r.p + 16, whole);
                e->h = real(r.p + 28, whole);
            }
            t->frame_w = fw ? (float)fw : t->frames[0].w;
            t->frame_h = fh ? (float)fh : t->frames[0].h;
        }
    }
    return 1;
no:
    tex_close(t);
    return 0;
}

void tex_close(Tex *t)
{
    nat_free(t->mips);
    nat_free(t->first);
    nat_free(t->frames);
    memset(t, 0, sizeof *t);
}

/* n bytes to o from `back` before it. The copy may run over itself: what is there already doubles each time. room: how
   far may be written, past n too (what is there is written again later). */
static void again(uint8_t *o, size_t back, size_t n, size_t room)
{
    const uint8_t *p = o - back;
    size_t k;
    if (back >= 8 && n <= 64 && room >= n + 8) {
        for (k = 0; k < n; k += 8)
            memcpy(o + k, p + k, 8);
        return;
    }
    while (n) {
        k = back < n ? back : n;
        memcpy(o, p, k);
        o += k;
        n -= k;
        back += k;
    }
}

/* LZ4's block format (as the LZ4 project describes it). */
int tex_unpack(const TexMip *m, uint8_t *out)
{
    const uint8_t *s = m->raw.p, *e = s + m->raw.n;
    uint8_t *o = out, *oe = out + m->unpacked;
    while (s < e) {
        uint32_t tok = *s++, b;
        size_t n = tok >> 4, back;
        if (n == 15)
            do {
                if (s == e)
                    return 0;
                n += b = *s++;
            } while (b == 255);
        if (n > (size_t)(e - s) || n > (size_t)(oe - o))
            return 0;
        if (n <= 16 && e - s >= 16 && oe - o >= 16)
            memcpy(o, s, 16);
        else
            memcpy(o, s, n);
        s += n;
        o += n;
        if (s == e) /* the last piece has no copy after it */
            break;
        if (e - s < 2)
            return 0;
        back = s[0] | (size_t)s[1] << 8;
        s += 2;
        n = tok & 15;
        if (n == 15)
            do {
                if (s == e)
                    return 0;
                n += b = *s++;
            } while (b == 255);
        n += 4;
        if (!back || back > (size_t)(o - out) || n > (size_t)(oe - o))
            return 0;
        again(o, back, n, (size_t)(oe - o));
        o += n;
    }
    return o == oe;
}
