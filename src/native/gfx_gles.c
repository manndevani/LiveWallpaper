/* gfx_gles.c - drawing for the C scene player with OpenGL ES 3.0 (gfx.h), on whatever context is current.
 * Row 0 of a texture is the top of the picture here too: the shaders turn what they draw over (shader.c). */
#include "gfx.h"
#ifdef NAT_GLES /* Linux; Windows builds every file here, and draws with gfx_d3d11.c */
#define GL_GLEXT_PROTOTYPES
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 16384
#define STBI_ASSERT(x) ((void)0)
#define STBI_MALLOC(n) nat_alloc(n)
#define STBI_FREE(p) nat_free(p)
#define STBI_REALLOC_SIZED(p, old, n) regrow(p, old, n)
static void *regrow(void *p, size_t old, size_t n)
{
    void *q = nat_alloc(n);
    if (q && p)
        memcpy(q, p, old < n ? old : n);
    if (q)
        nat_free(p);
    return q;
}
#pragma GCC diagnostic ignored "-Wunused-function" /* said at the end of the file, so it can't be put back */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "stb_image.h"
#pragma GCC diagnostic pop

struct GfxTex {
    Gfx *g;
    GLuint t, fbo;
    GLuint many, flat;     /* GFX_SMOOTH: what fbo draws into, and the framebuffer of t, which is made from it when it is read (settle) */
    uint32_t w, h, id, with; /* with: the id of the depth picture its framebuffer has, or 0 */
    uint8_t format, foreign; /* foreign: made elsewhere, not ours to delete */
    uint8_t stale;         /* many has more than t */
};

/* What a drawing needs (its numbers, its corners) goes behind what the ones
   before it need, so nobody waits for the card. gfx_rest starts at the front again. */
typedef struct { GLuint b; uint32_t size, at; } Row;
#define ROW_MOST (1u << 20) /* bytes a row grows to; past that it waits for the card instead */

struct GfxProg {
    Gfx *g;
    GLuint p, vao;
    uint32_t put[2], turn[2]; /* where its numbers are in g->values, and in which of its turns they were put there */
    GLint at[16];          /* where each of the corners' numbers goes, in the order of kCorner */
    uint8_t *last[2];      /* the numbers put there last, so the same values aren't sent again */
    uint32_t size[2];
    uint16_t units;        /* textures it reads */
    uint8_t corners;       /* GFX_QUAD, GFX_SPRITES, GFX_ROPE or GFX_MESH */
    MeshPart mesh[MESH_PARTS]; /* what a mesh's corner holds, in stride bytes */
    uint32_t stride;
};

struct GfxMesh { GLuint corners, order; uint32_t count; uint8_t wide; };

typedef struct Made { struct Made *next; uint64_t key; uint32_t n, kind; const uint8_t *p; uint8_t *own; } Made;

struct Gfx {
    GLuint samplers[9], order; /* the last sampler compares */
    GfxTex *nothing;       /* what a unit without a picture reads: 0, 0, 0, 0 as in Direct3D (here it would be 0, 0, 0, 1) */
    Row values, corners, many; /* the shaders' numbers; a picture's 4 corners; particles' and ropes' */
    Row pixels;            /* WSL only: pictures go through it (pixels) */
    uint32_t values_turn, values_step, many_start, quad_start;
    uint8_t mapped, dxt, smooths; /* smooths: GFX_SMOOTH works */
    float quad[8];         /* what the corners hold in the place they were put last */
    GfxProg *prog;         /* what is set now */
    GfxTex *to;
    int blend, state, parted; /* parted: the last drawing went into a part of its picture */
    uint32_t ids;
    GfxTex *tex[GFX_UNITS];
    GLuint read[GFX_UNITS];
    uint64_t driver;       /* compiled shaders are only good for the driver that made them */
    int keeps;
    Bytes kept;
    Made *made;
    int fresh;
};

/* ---- textures ---- */

typedef struct { uint8_t format, drawn; GLenum inside, as, of; } Format;
static const Format kFormats[] = {
    { TEX_RGBA8, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE }, { TEX_RG8, 1, GL_RG8, GL_RG, GL_UNSIGNED_BYTE }, { TEX_R8, 1, GL_R8, GL_RED, GL_UNSIGNED_BYTE },
    { TEX_DXT1, 0, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 0, 8 }, { TEX_DXT3, 0, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, 0, 16 },
    { TEX_DXT5, 0, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 0, 16 }, { GFX_R16F, 1, GL_R16F, GL_RED, GL_HALF_FLOAT },
    { GFX_RG16F, 1, GL_RG16F, GL_RG, GL_HALF_FLOAT }, { GFX_RGBA16F, 1, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT },
    { GFX_DEPTH, 1, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT } };

static const Format *format_of(int f)
{
    uint32_t i;
    for (i = 0; i < sizeof kFormats / sizeof *kFormats; i++)
        if (kFormats[i].format == f)
            return &kFormats[i];
    return NULL;
}

static uint32_t bytes_of(const Format *f) /* a pixel's */
{
    return (f->as == GL_RGBA ? 4 : f->as == GL_RG ? 2 : 1) * (f->of == GL_HALF_FLOAT ? 2 : 1);
}

/* To change a texture it has to be on some unit: the first one, which then has to be set again. */
static void hold(Gfx *g, const GfxTex *t)
{
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, t->t);
    g->tex[0] = NULL;
}

static int aim(Gfx *g, GfxTex *t)
{
    if (t == g->to && !g->parted)
        return 1;
    if (!t->fbo) {
        const GLenum none = GL_NONE;
        glGenFramebuffers(1, &t->fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
        if (t->many)
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, t->format == GFX_DEPTH ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t->many);
        else
            glFramebufferTexture2D(GL_FRAMEBUFFER, t->format == GFX_DEPTH ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->t, 0);
        if (t->format == GFX_DEPTH) {
            glDrawBuffers(1, &none);
            glReadBuffer(GL_NONE);
        }
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glDeleteFramebuffers(1, &t->fbo);
            t->fbo = 0;
            glBindFramebuffer(GL_FRAMEBUFFER, g->to ? g->to->fbo : 0);
            return 0;
        }
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    }
    glViewport(0, 0, (GLsizei)t->w, (GLsizei)t->h);
    g->to = t;
    g->parted = 0;
    return 1;
}

/* What was drawn smoothly into t, as one colour a pixel into the framebuffer `to`. */
static void flatten(Gfx *g, GfxTex *t, GLuint to)
{
    glBindFramebuffer(GL_READ_FRAMEBUFFER, t->fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to);
    glBlitFramebuffer(0, 0, (GLint)t->w, (GLint)t->h, 0, 0, (GLint)t->w, (GLint)t->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    g->to = NULL;
}

static void settle(Gfx *g, GfxTex *t)
{
    if (!t->stale)
        return;
    if (!t->flat) {
        glGenFramebuffers(1, &t->flat);
        glBindFramebuffer(GL_FRAMEBUFFER, t->flat);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->t, 0);
    }
    flatten(g, t, t->flat);
    t->stale = 0;
}

/* Near and far, and far sides. The shaders turn the picture over, so what goes round one way here goes the other way in it. */
static void set_state(Gfx *g, int state)
{
    if (state & GFX_NEARER)
        glEnable(GL_DEPTH_TEST);
    else
        glDisable(GL_DEPTH_TEST);
    glDepthMask(state & GFX_MARKS ? GL_TRUE : GL_FALSE);
    if (state & GFX_FRONT)
        glEnable(GL_CULL_FACE);
    else
        glDisable(GL_CULL_FACE);
    if (state & GFX_SLOPE)
        glEnable(GL_POLYGON_OFFSET_FILL);
    else
        glDisable(GL_POLYGON_OFFSET_FILL);
    g->state = state;
}

static void clear(Gfx *g, const GfxTex *t, const float *rgba) /* what is aimed at */
{
    static const float kFar = 1;
    if (t->format == GFX_DEPTH) {
        glDepthMask(GL_TRUE);
        glClearBufferfv(GL_DEPTH, 0, &kFar);
        g->state = -1;
    } else {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        g->blend = -1;
        glClearBufferfv(GL_COLOR, 0, rgba);
        ((GfxTex *)t)->stale = t->many != 0;
    }
}

/* 16 bits from -1 to 1 aren't in OpenGL ES itself: kept as floats. */
/* The pixels of one size of the bound texture, or some of its rows; of blocks (4 rows) when as is 0. */
static void part(GLint level, GLsizei top, GLsizei w, GLsizei h, GLenum as, GLenum of, GLsizei bytes, const void *px)
{
    if (as)
        glTexSubImage2D(GL_TEXTURE_2D, level, 0, top, w, h, as, of, px);
    else
        glCompressedTexSubImage2D(GL_TEXTURE_2D, level, 0, top, w, h, of, bytes, px);
}

/* WSL's driver (d3d12) makes a buffer for every picture it is given and, most times, then waits forever for a lock it
   holds itself. It doesn't when the picture comes in a buffer of ours. Other drivers take the picture as it is. */
static void pixels(Gfx *g, GLint level, GLsizei w, GLsizei h, GLenum as, GLenum of, uint32_t line, const uint8_t *px)
{
    GLsizei unit = as ? 1 : 4, lines = (h + unit - 1) / unit, at = 0;
    if (!g->pixels.b) {
        part(level, 0, w, h, as, of, (GLsizei)line * lines, px);
        return;
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, g->pixels.b);
    while (at < lines) {
        uint32_t left = (g->pixels.size - g->pixels.at) / line, n = (uint32_t)(lines - at) < left ? (uint32_t)(lines - at) : left;
        void *to;
        if (!n) { /* full: from the front again, once the card has read all of it */
            glFinish();
            g->pixels.at = 0;
            continue;
        }
        to = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, (GLintptr)g->pixels.at, (GLsizeiptr)n * line, GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
        if (!to)
            break;
        memcpy(to, px + (size_t)at * line, (size_t)n * line);
        glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
        part(level, at * unit, w, at + (GLsizei)n < lines ? (GLsizei)n * unit : h - at * unit, as, of, (GLsizei)(n * line), (const void *)(uintptr_t)g->pixels.at);
        g->pixels.at += (n * line + 255) & ~255u;
        at += (GLsizei)n;
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glFlush(); /* with hundreds of pictures waiting it hung in the same way */
}

static GfxTex *exact(Gfx *g, uint32_t w, uint32_t h, const uint8_t *px)
{
    size_t i, n = (size_t)w * h * 4;
    float *f = px && w <= 16384 && h <= 16384 ? nat_alloc(n * sizeof *f) : NULL;
    GfxTex *t = f ? nat_alloc(sizeof *t) : NULL;
    if (t) {
        for (i = 0; i < n; i++) {
            int16_t v;
            memcpy(&v, px + i * 2, 2);
            f[i] = v < -32767 ? -1 : (float)(v / 32767.0);
        }
        t->g = g;
        t->w = w;
        t->h = h;
        t->format = GFX_RGBA16S;
        while (glGetError() != GL_NO_ERROR)
            ;
        glGenTextures(1, &t->t);
        hold(g, t);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, (GLsizei)w, (GLsizei)h);
        pixels(g, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_FLOAT, w * 16, (const uint8_t *)f);
        if (glGetError() != GL_NO_ERROR) {
            gfx_drop(t);
            t = NULL;
        }
    }
    nat_free(f);
    return t;
}

GfxTex *gfx_texture(Gfx *g, uint32_t w, uint32_t h, int format, const uint8_t *const *mips, uint32_t count, int how)
{
    static const float kNone[4] = { 0, 0, 0, 0 };
    const Format *f = format_of(format);
    GfxTex *t;
    uint32_t i, levels = count ? count : 1, most = 1;
    int make = how & GFX_MAKE_MIPS;
    if (format == GFX_RGBA16S)
        return exact(g, w, h, count ? mips[0] : NULL);
    if (!w || !h || w > 16384 || h > 16384 || count > 15 || !f || (!f->as && (!g->dxt || how)))
        return NULL;
    t = nat_alloc(sizeof *t);
    if (!t)
        return NULL;
    while ((w > h ? w : h) >> most)
        most++;
    if (make)
        levels = most;
    else if (levels > most)
        levels = most;
    t->g = g;
    t->w = w;
    t->h = h;
    t->format = (uint8_t)format;
    t->id = ++g->ids;
    while (glGetError() != GL_NO_ERROR)
        ;
    glGenTextures(1, &t->t);
    hold(g, t);
    if (format != GFX_DEPTH || !(how & GFX_SMOOTH && g->smooths)) /* that one is never read */
        glTexStorage2D(GL_TEXTURE_2D, (GLsizei)levels, f->inside, (GLsizei)w, (GLsizei)h);
    for (i = 0; i < (make && count ? 1 : count < levels ? count : levels); i++) {
        GLsizei x = w >> i ? (GLsizei)(w >> i) : 1, y = h >> i ? (GLsizei)(h >> i) : 1;
        if (f->as)
            pixels(g, (GLint)i, x, y, f->as, f->of, (uint32_t)x * bytes_of(f), mips[i]);
        else
            pixels(g, (GLint)i, x, y, 0, f->inside, (uint32_t)(x + 3) / 4 * f->of, mips[i]);
    }
    if (make && count)
        glGenerateMipmap(GL_TEXTURE_2D);
    if (how & GFX_SMOOTH && g->smooths) {
        glGenRenderbuffers(1, &t->many);
        glBindRenderbuffer(GL_RENDERBUFFER, t->many);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, GFX_SAMPLES, f->inside, (GLsizei)w, (GLsizei)h);
    }
    if (glGetError() != GL_NO_ERROR || (how && !aim(g, t))) {
        gfx_drop(t);
        return NULL;
    }
    if (!count && how)
        clear(g, t, kNone); /* it could hold anything */
    return t;
}

/* What is the same for all drawings here. */
static void ours(void)
{
    static const GLenum kOff[] = { GL_DITHER, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_RASTERIZER_DISCARD, GL_SAMPLE_COVERAGE, GL_SAMPLE_ALPHA_TO_COVERAGE };
    uint32_t i;
    for (i = 0; i < sizeof kOff / sizeof *kOff; i++)
        glDisable(kOff[i]);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBlendEquation(GL_FUNC_ADD);
    glDepthFunc(GL_LESS);
    glDepthRangef(0, 1);
    glCullFace(GL_BACK);
    glFrontFace(GL_CW);
    glPolygonOffset(4, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
}

unsigned gfx_lend(Gfx *g, GfxTex *t)
{
    uint32_t i;
    unsigned to = t && aim(g, t) ? t->fbo : 0;
    glBindVertexArray(0);
    glUseProgram(0);
    for (i = 0; i < GFX_UNITS; i++) /* they would go before what a texture itself says */
        glBindSampler(i, 0);
    set_state(g, GFX_MARKS);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBlendEquation(GL_FUNC_ADD);
    glFrontFace(GL_CCW);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    return to;
}

void gfx_forget(Gfx *g)
{
    memset(g->tex, 0, sizeof g->tex);
    memset(g->read, 0, sizeof g->read);
    memset(g->quad, 0, sizeof g->quad);
    g->to = NULL;
    g->prog = NULL;
    g->blend = -1;
    g->state = -1;
    ours();
}

GfxTex *gfx_wrap(Gfx *g, unsigned texture, uint32_t w, uint32_t h)
{
    GfxTex *t = nat_alloc(sizeof *t);
    if (!t)
        return NULL;
    t->g = g;
    t->t = texture;
    t->w = w;
    t->h = h;
    t->format = TEX_RGBA8;
    t->foreign = 1;
    if (!aim(g, t)) {
        gfx_drop(t);
        return NULL;
    }
    return t;
}

void gfx_drop(GfxTex *t)
{
    Gfx *g;
    int i;
    if (!t)
        return;
    g = t->g;
    for (i = 0; i < GFX_UNITS; i++)
        if (g->tex[i] == t)
            g->tex[i] = NULL;
    if (g->to == t)
        g->to = NULL;
    if (t->fbo)
        glDeleteFramebuffers(1, &t->fbo);
    if (t->flat)
        glDeleteFramebuffers(1, &t->flat);
    if (t->many)
        glDeleteRenderbuffers(1, &t->many);
    if (!t->foreign)
        glDeleteTextures(1, &t->t);
    nat_free(t);
}

void gfx_make_mips(Gfx *g, GfxTex *t)
{
    hold(g, t);
    glGenerateMipmap(GL_TEXTURE_2D);
}

void gfx_fill(Gfx *g, GfxTex *t, const float *rgba)
{
    if (aim(g, t))
        clear(g, t, rgba);
}

void gfx_copy(Gfx *g, GfxTex *to, GfxTex *from)
{
    if (from->stale && to->format == from->format && aim(g, to)) {
        flatten(g, from, to->fbo);
        return;
    }
    settle(g, from);
    if (from->flat) {
        glBindFramebuffer(GL_FRAMEBUFFER, from->flat);
        g->to = NULL;
    } else if (!aim(g, from)) {
        return;
    }
    hold(g, to);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, (GLsizei)to->w, (GLsizei)to->h);
}

uint8_t *gfx_decode(Gfx *g, Bytes file, uint32_t most, uint32_t *w, uint32_t *h)
{
    int x = 0, y = 0, n = 0;
    uint8_t *px;
    (void)g;
    if (!file.p || file.n > 0x7FFFFFFF || !stbi_info_from_memory(file.p, (int)file.n, &x, &y, &n) || x < 1 || y < 1 || (uint32_t)x > most || (uint32_t)y > most)
        return NULL;
    px = stbi_load_from_memory(file.p, (int)file.n, &x, &y, &n, 4);
    *w = (uint32_t)x;
    *h = (uint32_t)y;
    return px;
}

/* ---- shaders ---- */

static uint64_t hash(uint64_t h, const char *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ (uint8_t)p[i]) * 1099511628211ull;
    return h;
}

/* The file of compiled programs: this mark, then for each its key, its length, the driver's own kind and its bytes. */
static const char kMark[8] = { 'l', 'w', 's', 'h', 'g', 'l', '0', '1' };

void gfx_kept(Gfx *g, Bytes file)
{
    g->kept = file;
    if (!file.p || file.n < 8 || memcmp(file.p, kMark, 8))
        g->kept.n = 0;
}

static int linked(GLuint p)
{
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    return ok;
}

static void add_made(Gfx *g, uint64_t key, uint32_t kind, const uint8_t *p, uint32_t n, uint8_t *own)
{
    Made *m = nat_alloc(sizeof *m);
    if (!m) {
        nat_free(own);
        return;
    }
    m->key = key;
    m->kind = kind;
    m->p = p;
    m->n = n;
    m->own = own;
    m->next = g->made;
    g->made = m;
}

static GLuint compile(Gfx *g, const Shader *s, Str *why)
{
    uint64_t key = hash(hash(g->driver, s->vs.hlsl.p, s->vs.hlsl.n) ^ s->vs.hlsl.n, s->fs.hlsl.p, s->fs.hlsl.n);
    GLuint p = glCreateProgram();
    size_t at = 8;
    const Made *m;
    GLint n = 0;
    int half;
    for (m = g->made; m; m = m->next)
        if (m->key == key) {
            glProgramBinary(p, m->kind, m->p, (GLsizei)m->n);
            if (linked(p))
                return p;
            break;
        }
    while (!m && g->kept.n >= 16 && at <= g->kept.n - 16) {
        uint64_t k;
        uint32_t len, kind;
        memcpy(&k, g->kept.p + at, 8);
        memcpy(&len, g->kept.p + at + 8, 4);
        memcpy(&kind, g->kept.p + at + 12, 4);
        at += 16;
        if (len > g->kept.n - at)
            break;
        if (k == key) {
            glProgramBinary(p, kind, g->kept.p + at, (GLsizei)len);
            if (linked(p)) {
                add_made(g, key, kind, g->kept.p + at, len, NULL);
                return p;
            }
            break;
        }
        at += len;
    }
    glDeleteProgram(p); /* one that failed to load can't be used again on every driver */
    p = glCreateProgram();
    for (half = 0; half < 2; half++) {
        const Str *text = half ? &s->fs.hlsl : &s->vs.hlsl;
        GLuint sh = glCreateShader(half ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        GLint len = (GLint)text->n, ok = 0;
        glShaderSource(sh, 1, (const GLchar *const *)&text->p, &len);
        glCompileShader(sh);
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (!ok && why) {
            char said[512] = "";
            glGetShaderInfoLog(sh, sizeof said, NULL, said);
            str_z(why, said);
        }
        glAttachShader(p, sh);
        glDeleteShader(sh); /* it goes with the program */
        if (!ok)
            goto no;
    }
    if (g->keeps)
        glProgramParameteri(p, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    glLinkProgram(p);
    if (!linked(p)) {
        if (why) {
            char said[512] = "";
            glGetProgramInfoLog(p, sizeof said, NULL, said);
            str_z(why, said);
        }
        goto no;
    }
    if (g->keeps)
        glGetProgramiv(p, GL_PROGRAM_BINARY_LENGTH, &n);
    if (n > 0) {
        uint8_t *own = nat_alloc((size_t)n);
        GLenum kind = 0;
        GLsizei got = 0;
        if (own) {
            glGetProgramBinary(p, n, &got, &kind, own);
            if (got > 0) {
                add_made(g, key, kind, own, (uint32_t)got, own);
                g->fresh = 1;
            } else {
                nat_free(own);
            }
        }
    }
    return p;
no:
    glDeleteProgram(p);
    return 0;
}

int gfx_together(Gfx *g, Work *w) { (void)g; (void)w; return 1; }
int gfx_anywhere(Gfx *g) { (void)g; return 0; }

int gfx_keep(Gfx *g, Str *file)
{
    int fresh = g->fresh;
    str_add(file, kMark, 8);
    while (g->made) {
        Made *m = g->made;
        str_add(file, (const char *)&m->key, 8);
        str_add(file, (const char *)&m->n, 4);
        str_add(file, (const char *)&m->kind, 4);
        str_add(file, (const char *)m->p, m->n);
        g->made = m->next;
        nat_free(m->own);
        nat_free(m);
    }
    g->kept.p = NULL;
    g->kept.n = 0;
    g->fresh = 0;
    glReleaseShaderCompiler();
    return fresh && !file->bad;
}

static const struct { const char *name; uint8_t corners, at, n; } kCorner[] = { { "a_Position", GFX_QUAD, 0, 3 }, { "a_TexCoord", GFX_QUAD, 3, 2 },
    { "a_Position", GFX_SPRITES, 0, 3 }, { "a_TexCoordVec4", GFX_SPRITES, 3, 4 }, { "a_TexCoordC2", GFX_SPRITES, 7, 2 }, { "a_Color", GFX_SPRITES, 9, 4 },
    { "a_TexCoordVec4C1", GFX_SPRITES, 13, 4 }, { "a_PositionVec4", GFX_ROPE, 0, 4 }, { "a_TexCoordVec4", GFX_ROPE, 4, 4 }, { "a_TexCoordVec4C1", GFX_ROPE, 8, 4 },
    { "a_TexCoordVec4C2", GFX_ROPE, 12, 4 }, { "a_TexCoordVec4C3", GFX_ROPE, 16, 4 }, { "a_TexCoordC4", GFX_ROPE, 20, 2 }, { "a_Color", GFX_ROPE, 22, 4 } };
enum { CORNERS = sizeof kCorner / sizeof *kCorner };

static uint32_t floats_of(int corners) { return corners == GFX_QUAD ? 5 : corners == GFX_SPRITES ? GFX_SPRITE_FLOATS : GFX_ROPE_FLOATS; }

/* Where the corners' numbers are in the buffer that is set now, for the program whose list (vao) is set now. */
static void lay(const GfxProg *p, uint32_t start)
{
    uint32_t i;
    for (i = 0; p->corners == GFX_MESH && i < MESH_PARTS; i++) {
        const MeshPart *m = &p->mesh[i];
        const void *at = (const void *)(uintptr_t)m->at;
        if (m->input >= 0 && m->whole)
            glVertexAttribIPointer((GLuint)m->input, m->numbers, GL_UNSIGNED_BYTE, (GLsizei)p->stride, at);
        else if (m->input >= 0)
            glVertexAttribPointer((GLuint)m->input, m->numbers, GL_FLOAT, GL_FALSE, (GLsizei)p->stride, at);
    }
    for (i = 0; p->corners != GFX_MESH && i < CORNERS; i++)
        if (p->at[i] >= 0)
            glVertexAttribPointer((GLuint)p->at[i], kCorner[i].n, GL_FLOAT, GL_FALSE, (GLsizei)floats_of(p->corners) * 4,
                                  (const void *)(uintptr_t)(start + kCorner[i].at * 4u));
}

GfxProg *gfx_program(Gfx *g, const Shader *s, int corners, Str *why)
{
    uint32_t i, k;
    int half;
    GfxProg *p = nat_alloc(sizeof *p);
    if (!p)
        return NULL;
    p->g = g;
    p->corners = (uint8_t)corners;
    p->p = s->vs.input_count > 16 ? 0 : compile(g, s, why);
    if (!p->p)
        goto no;
    glUseProgram(p->p);
    glGenVertexArrays(1, &p->vao);
    glBindVertexArray(p->vao);
    g->prog = NULL;
    for (k = 0; k < CORNERS; k++) {
        p->at[k] = -1;
        for (i = 0; i < s->vs.input_count; i++)
            if (kCorner[k].corners == corners && s->vs.inputs[i].type == SV_FLOAT && s->vs.inputs[i].name.n == strlen(kCorner[k].name) &&
                !memcmp(s->vs.inputs[i].name.p, kCorner[k].name, s->vs.inputs[i].name.n)) {
                p->at[k] = (GLint)i; /* what these corners don't have reads as 0, 0, 0, 1 by itself */
                glEnableVertexAttribArray(i);
            }
    }
    if (corners == GFX_MESH) {
        p->stride = mesh_lay(s, p->mesh);
        for (i = 0; i < MESH_PARTS; i++)
            if (p->mesh[i].input >= 0)
                glEnableVertexAttribArray((GLuint)p->mesh[i].input);
    } else if (corners == GFX_QUAD) {
        glBindBuffer(GL_ARRAY_BUFFER, g->corners.b);
        lay(p, 0);
    } else {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->order);
    }
    for (half = 0; half < 2; half++) {
        const ShaderHalf *h = half ? &s->fs : &s->vs;
        for (i = 0; i < h->texture_count; i++) {
            char name[8] = "wl_v";
            uint32_t u = h->textures[i].unit;
            if (u >= GFX_UNITS)
                goto no;
            name[3] = half ? 'f' : 'v';
            name[4] = (char)('0' + (u > 9 ? u / 10 : u));
            name[5] = u > 9 ? (char)('0' + u % 10) : 0;
            glUniform1i(glGetUniformLocation(p->p, name), (GLint)u);
            p->units |= (uint16_t)(1 << u);
        }
        p->size[half] = h->const_size;
        if (h->const_size) {
            GLuint block = glGetUniformBlockIndex(p->p, half ? "WlF" : "WlV");
            GLint most = 0;
            glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &most);
            p->last[half] = nat_alloc(h->const_size);
            if (!p->last[half] || h->const_size > (uint32_t)most)
                goto no;
            if (block != GL_INVALID_INDEX)
                glUniformBlockBinding(p->p, block, (GLuint)half);
        }
    }
    return p;
no:
    gfx_program_free(p);
    return NULL;
}

GfxMesh *gfx_mesh(Gfx *g, const void *corners, uint32_t bytes, const void *order, uint32_t count, int wide)
{
    GfxMesh *m = bytes && count ? nat_alloc(sizeof *m) : NULL;
    if (!m)
        return NULL;
    while (glGetError() != GL_NO_ERROR)
        ;
    glBindVertexArray(0); /* which corners make a triangle is part of the list that is set */
    g->prog = NULL;
    glGenBuffers(1, &m->corners);
    glBindBuffer(GL_ARRAY_BUFFER, m->corners);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, corners, GL_STATIC_DRAW);
    glGenBuffers(1, &m->order);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->order);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)count * (wide ? 4 : 2), order, GL_STATIC_DRAW);
    m->count = count;
    m->wide = (uint8_t)wide;
    if (glGetError() != GL_NO_ERROR) {
        gfx_mesh_free(m);
        return NULL;
    }
    return m;
}

void gfx_mesh_free(GfxMesh *m)
{
    if (!m)
        return;
    glDeleteBuffers(1, &m->corners);
    glDeleteBuffers(1, &m->order);
    nat_free(m);
}

void gfx_program_free(GfxProg *p)
{
    int half;
    if (!p)
        return;
    if (p->g->prog == p)
        p->g->prog = NULL;
    for (half = 0; half < 2; half++)
        nat_free(p->last[half]);
    if (p->vao)
        glDeleteVertexArrays(1, &p->vao);
    if (p->p)
        glDeleteProgram(p->p);
    nat_free(p);
}

/* ---- drawing ---- */

static void *room(GLenum what, Row *r, uint32_t n)
{
    GLbitfield how = GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT; /* no "invalidate": WSL's driver (d3d12) then draws old numbers */
    glBindBuffer(what, r->b);
    if (n > r->size - r->at) {
        if (r->size < ROW_MOST || r->size < n) {
            do
                r->size *= 2;
            while (r->size < n * 2);
            glFinish(); /* seldom; WSL's driver (d3d12) can wait forever for itself when the card still uses the old one */
            glBufferData(what, (GLsizeiptr)r->size, NULL, GL_STREAM_DRAW);
        } else {
            how &= ~(GLbitfield)GL_MAP_UNSYNCHRONIZED_BIT;
        }
        r->at = 0;
    }
    return glMapBufferRange(what, (GLintptr)r->at, (GLsizeiptr)n, how);
}

static void row(GLenum what, Row *r, uint32_t size)
{
    glGenBuffers(1, &r->b);
    glBindBuffer(what, r->b);
    glBufferData(what, (GLsizeiptr)size, NULL, GL_STREAM_DRAW);
    r->size = size;
}

static void unmap(Gfx *g)
{
    if (g->mapped) {
        glBindBuffer(GL_ARRAY_BUFFER, g->many.b);
        glUnmapBuffer(GL_ARRAY_BUFFER);
    }
    g->mapped = 0;
}

void gfx_rest(Gfx *g)
{
    unmap(g);
    g->values.at = g->corners.at = g->many.at = 0;
    g->values_turn++;
    memset(g->quad, 0, sizeof g->quad);
}

float *gfx_corners(Gfx *g, int corners, uint32_t pieces)
{
    uint32_t n = pieces * 4 * floats_of(corners) * 4;
    void *at;
    unmap(g);
    if (!pieces || pieces > GFX_PIECES)
        return NULL;
    at = room(GL_ARRAY_BUFFER, &g->many, n);
    if (!at)
        return NULL;
    g->mapped = 1;
    g->many_start = g->many.at;
    g->many.at += n;
    return at;
}

int gfx_read(Gfx *g, GfxTex *t, uint8_t *rgba)
{
    if (t->format != TEX_RGBA8 || !aim(g, t))
        return 0;
    glReadPixels(0, 0, (GLsizei)t->w, (GLsizei)t->h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return glGetError() == GL_NO_ERROR;
}

/* A shader's numbers are sent when they aren't in the row already. */
static void put_values(Gfx *g, GfxProg *p, const GfxDraw *d, int moved)
{
    uint32_t half, tries, turn;
    for (tries = 0; tries < 2; tries++) { /* the second half can start a new turn, and the first has to go along */
        turn = g->values_turn;
        for (half = 0; half < 2; half++) {
            uint32_t n = p->size[half];
            if (!n)
                continue;
            if (p->turn[half] != g->values_turn || memcmp(p->last[half], d->values[half], n)) {
                uint32_t before = g->values.at;
                void *at = room(GL_UNIFORM_BUFFER, &g->values, n);
                if (!at)
                    return;
                memcpy(at, d->values[half], n);
                glUnmapBuffer(GL_UNIFORM_BUFFER);
                memcpy(p->last[half], d->values[half], n);
                if (g->values.at < before)
                    g->values_turn++;
                p->put[half] = g->values.at;
                p->turn[half] = g->values_turn;
                g->values.at += (n + g->values_step - 1) / g->values_step * g->values_step;
                if (g->values.at > g->values.size)
                    g->values.at = g->values.size;
            } else if (!moved) {
                continue;
            }
            glBindBufferRange(GL_UNIFORM_BUFFER, half, g->values.b, (GLintptr)p->put[half], (GLsizeiptr)n);
        }
        if (turn == g->values_turn)
            return;
    }
}

/* The picture drawn into, the depth picture that goes with it, and the part of them that is meant. */
static int aim_at(Gfx *g, const GfxDraw *d)
{
    GfxTex *to = d->to ? d->to : d->depth;
    uint32_t with = d->to && d->depth ? d->depth->id : 0;
    if (!to || !aim(g, to))
        return 0;
    if (with != to->with) {
        if (with && d->depth->many)
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, d->depth->many);
        else
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, with ? d->depth->t : 0, 0);
        to->with = with;
    }
    if (d->part[2]) {
        glViewport(d->part[0], d->part[1], d->part[2], d->part[3]);
        g->parted = 1;
    }
    return 1;
}

void gfx_put(Gfx *g, const GfxDraw *d)
{
    GfxProg *p = d->prog;
    uint32_t i;
    int moved = p != g->prog;
    if (p->corners == GFX_MESH) {
        if (!d->mesh)
            return;
    } else if (p->corners != GFX_QUAD) {
        unmap(g);
        if (!d->pieces || !g->many.at)
            return;
    }
    for (i = 0; i < GFX_UNITS; i++)
        if (d->tex[i] && d->tex[i] != d->to && p->units >> i & 1)
            settle(g, d->tex[i]);
    if (!aim_at(g, d))
        return;
    if (d->to)
        d->to->stale = d->to->many != 0;
    if (d->state != g->state)
        set_state(g, d->state);
    if (moved) {
        glUseProgram(p->p);
        glBindVertexArray(p->vao);
        g->prog = p;
    }
    put_values(g, p, d, moved);
    for (i = 0; i < GFX_UNITS; i++) {
        GfxTex *t = d->tex[i] && d->tex[i] != d->to && d->tex[i] != d->depth ? d->tex[i] : g->nothing;
        GLuint s = g->samplers[d->how[i] & GFX_COMPARE ? 8 : d->how[i] & 7];
        if (!(p->units >> i & 1))
            continue;
        if (t != g->tex[i]) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, t->t);
            g->tex[i] = t;
        }
        if (s != g->read[i]) {
            glBindSampler(i, s);
            g->read[i] = s;
        }
    }
    if (p->corners == GFX_QUAD && memcmp(g->quad, d->quad, sizeof g->quad)) {
        const float *q = d->quad;
        const float v[20] = { q[0], q[1], 0, q[4], q[5], q[2], q[1], 0, q[6], q[5], q[0], q[3], 0, q[4], q[7], q[2], q[3], 0, q[6], q[7] };
        void *at = room(GL_ARRAY_BUFFER, &g->corners, sizeof v);
        if (at) {
            memcpy(at, v, sizeof v);
            glUnmapBuffer(GL_ARRAY_BUFFER);
            memcpy(g->quad, d->quad, sizeof g->quad);
            g->quad_start = g->corners.at / 20;
            g->corners.at += sizeof v;
        }
    }
    if (d->alpha * GFX_BLENDS + d->blend != g->blend) {
        const GLenum rest = d->blend == GFX_ADD ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
        g->blend = d->alpha * GFX_BLENDS + d->blend;
        if (d->blend == GFX_COPY)
            glDisable(GL_BLEND);
        else
            glEnable(GL_BLEND);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, d->alpha != GFX_ALPHA_STAYS); /* gfx_fill puts it back: clearing obeys it */
        glBlendEquationSeparate(GL_FUNC_ADD, d->alpha == GFX_ALPHA_LARGER ? GL_MAX : GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, rest, GL_SRC_ALPHA, rest); /* GL_MAX has no factors */
    }
    if (p->corners == GFX_MESH) {
        glBindBuffer(GL_ARRAY_BUFFER, d->mesh->corners);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, d->mesh->order);
        lay(p, 0);
        glDrawElementsInstanced(GL_TRIANGLES, (GLsizei)d->mesh->count, d->mesh->wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, NULL, d->copies > 1 ? d->copies : 1);
    } else if (p->corners == GFX_QUAD) {
        glDrawArrays(GL_TRIANGLE_STRIP, (GLint)g->quad_start, 4);
    } else {
        glBindBuffer(GL_ARRAY_BUFFER, g->many.b);
        lay(p, g->many_start);
        glDrawElements(GL_TRIANGLES, (GLsizei)d->pieces * 6, GL_UNSIGNED_SHORT, NULL);
    }
}

static int has(const char *list, const char *name)
{
    size_t n = strlen(name);
    const char *p = list;
    while (p && (p = strstr(p, name)) != NULL) {
        if (p[n] == ' ' || !p[n])
            return 1;
        p += n;
    }
    return 0;
}

Gfx *gfx_open_gles(void)
{
    static const uint8_t kPiece[6] = { 0, 1, 2, 2, 1, 3 }, kNone[4] = { 0, 0, 0, 0 };
    static const GLenum kDriver[] = { GL_VENDOR, GL_RENDERER, GL_VERSION };
    const uint8_t *none = kNone;
    const char *version = (const char *)glGetString(GL_VERSION), *list = (const char *)glGetString(GL_EXTENSIONS);
    uint16_t *at;
    GLint major = 0, n = 0, step = 0;
    uint32_t i;
    Gfx *g;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    if (!version || major < 3)
        return NULL;
    g = nat_alloc(sizeof *g);
    if (!g)
        return NULL;
    g->dxt = (uint8_t)has(list, "GL_EXT_texture_compression_s3tc");
    g->driver = 14695981039346656037ull;
    for (i = 0; i < 3; i++) {
        const char *z = (const char *)glGetString(kDriver[i]);
        g->driver = hash(g->driver, z ? z : "", z ? strlen(z) : 0);
    }
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &n);
    g->keeps = n > 0;
    g->smooths = 1;
    for (i = 0; i < 3; i++) {
        static const GLenum kSmooth[3] = { GL_RGBA8, GL_RGBA16F, GL_DEPTH_COMPONENT32F };
        GLint most = 0; /* the first it says is the most */
        glGetInternalformativ(GL_RENDERBUFFER, kSmooth[i], GL_SAMPLES, 1, &most);
        if (most < GFX_SAMPLES)
            g->smooths = 0;
    }
    while (glGetError() != GL_NO_ERROR)
        ;
    ours();
    glGenSamplers(9, g->samplers);
    for (i = 0; i < 8; i++) {
        GLuint s = g->samplers[i];
        glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, i & GFX_POINT ? GL_NEAREST : GL_LINEAR_MIPMAP_LINEAR); /* "no smoothing" reads the picture itself, never a smaller copy */
        glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, i & GFX_POINT ? GL_NEAREST : GL_LINEAR);
        glSamplerParameteri(s, GL_TEXTURE_WRAP_S, i & GFX_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
        glSamplerParameteri(s, GL_TEXTURE_WRAP_T, i & GFX_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
        if (i & GFX_ANISO && !(i & GFX_POINT) && has(list, "GL_EXT_texture_filter_anisotropic"))
            glSamplerParameterf(s, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8);
    }
    glSamplerParameteri(g->samplers[8], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(g->samplers[8], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(g->samplers[8], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(g->samplers[8], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(g->samplers[8], GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(g->samplers[8], GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    row(GL_ARRAY_BUFFER, &g->corners, 8000);
    row(GL_ARRAY_BUFFER, &g->many, 32768);
    row(GL_UNIFORM_BUFFER, &g->values, 32768);
    if (!strncmp((const char *)glGetString(GL_RENDERER), "D3D12", 5)) {
        row(GL_PIXEL_UNPACK_BUFFER, &g->pixels, 8 << 20);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }
    glGenBuffers(1, &g->order);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &step);
    g->values_step = step > 16 ? (uint32_t)step : 16;
    g->values_turn = 1;
    at = nat_alloc(GFX_PIECES * 6 * sizeof *at); /* two triangles for every 4 corners */
    if (!at)
        goto no;
    for (i = 0; i < GFX_PIECES * 6; i++)
        at[i] = (uint16_t)(i / 6 * 4 + kPiece[i % 6]);
    glBindVertexArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g->order);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GFX_PIECES * 6 * sizeof *at, at, GL_STATIC_DRAW);
    nat_free(at);
    g->nothing = gfx_texture(g, 1, 1, TEX_RGBA8, &none, 1, 0);
    if (!g->nothing)
        goto no;
    g->blend = g->state = -1;
    return g;
no:
    gfx_close(g);
    return NULL;
}

void gfx_close(Gfx *g)
{
    Str s = { 0 };
    if (!g)
        return;
    gfx_keep(g, &s);
    str_free(&s);
    unmap(g);
    gfx_drop(g->nothing);
    glDeleteSamplers(9, g->samplers);
    glDeleteBuffers(1, &g->corners.b);
    glDeleteBuffers(1, &g->many.b);
    glDeleteBuffers(1, &g->order);
    glDeleteBuffers(1, &g->values.b);
    glDeleteBuffers(1, &g->pixels.b);
    nat_free(g);
}
#endif
