/* d3d.c - see d3d.h. Nothing is allocated while it draws, but for a program or a framebuffer the first time. */
#include "d3d.h"
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef GL_R16_EXT
#define GL_R16_EXT 0x822A
#endif
#ifndef GL_COMPRESSED_RED_GREEN_RGTC2_EXT
#define GL_COMPRESSED_RED_GREEN_RGTC2_EXT 0x8DBD
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT 0x8C4D
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT 0x8C4F
#endif
#ifndef GL_CLAMP_TO_BORDER_EXT
#define GL_CLAMP_TO_BORDER_EXT 0x812D
#define GL_TEXTURE_BORDER_COLOR_EXT 0x1004
#endif

#define TEXTURES 32   /* places for them, as with Direct3D's t0.. (stage.hlsl uses up to t25) */
#define LISTS 4       /* the vertex shader's */
#define CONSTS 4
#define SAMPLERS 4
#define UNITS 32
#define LIST_WIDE 1024 /* as in stage.hlsl */
#define PROGRAMS 64
#define TARGETS 48
#define POINTS 15     /* the sampler a shader names when it reads point by point */

typedef enum { BUFFER, TEXTURE, VIEW, SHADER, LAYOUT, SAMPLER, RASTER, DEPTH, BLEND, QUERY } Kind;
struct Thing {
    int refs;
    Kind kind;
    Thing *of;               /* VIEW: of this */
    GLuint name;             /* BUFFER, TEXTURE (a renderbuffer if it has more samples), SHADER, SAMPLER */
    /* TEXTURE, and a BUFFER that a shader reads as a list */
    DXGI_FORMAT format;
    GLenum target;
    GLsizei w, h, levels, samples;
    GLuint readable;         /* a depth picture's copy that can be read smoothly, */
    BOOL stale;              /* and it is older than the picture */
    BOOL lent;               /* it is somebody else's: not ours to delete */
    GLuint list;             /* BUFFER: the picture that holds the list */
    UINT size;
    int bind;
    BYTE *memory;            /* BUFFER: until it is a list; one that changes keeps it */
    BOOL changes, compares, points;
    union {
        struct { D3D11_INPUT_ELEMENT_DESC e[8]; UINT n; } layout;
        D3D11_RASTERIZER_DESC raster;
        D3D11_DEPTH_STENCIL_DESC depth;
        D3D11_BLEND_DESC blend;
        GLsync done;
    } u;
};

static const struct { GLenum inside, order, type; int bytes; BOOL depth; } kFormat[DXGI_FORMATS] = {
    [DXGI_FORMAT_R8_UNORM] = {GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1, 0},
    [DXGI_FORMAT_R8G8B8A8_UNORM] = {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 0},
    [DXGI_FORMAT_B8G8R8A8_UNORM] = {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4, 0}, /* nobody looks at its bytes */
    [DXGI_FORMAT_R10G10B10A2_UNORM] = {GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, 4, 0},
    [DXGI_FORMAT_R16_UNORM] = {GL_R16F, GL_RED, GL_HALF_FLOAT, 2, 0}, /* GL_R16 where there is one: d3d_start */
    [DXGI_FORMAT_R16G16B16A16_FLOAT] = {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8, 0},
    [DXGI_FORMAT_R32_FLOAT] = {GL_R32F, GL_RED, GL_FLOAT, 4, 0},
    [DXGI_FORMAT_R32_TYPELESS] = {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, 4, 1},
    [DXGI_FORMAT_D32_FLOAT] = {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, 4, 1},
    [DXGI_FORMAT_BC1_UNORM] = {GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 0, 0, 8, 0},
    [DXGI_FORMAT_BC1_UNORM_SRGB] = {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT, 0, 0, 8, 0},
    [DXGI_FORMAT_BC3_UNORM] = {GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 0, 0, 16, 0},
    [DXGI_FORMAT_BC3_UNORM_SRGB] = {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT, 0, 0, 16, 0},
    [DXGI_FORMAT_BC5_UNORM] = {GL_COMPRESSED_RED_GREEN_RGTC2_EXT, 0, 0, 16, 0},
    [DXGI_FORMAT_R32G32_FLOAT] = {GL_RG32F, GL_RG, GL_FLOAT, 8, 0},
    [DXGI_FORMAT_R32G32B32A32_FLOAT] = {GL_RGBA32F, GL_RGBA, GL_FLOAT, 16, 0},
    [DXGI_FORMAT_R32G32B32A32_UINT] = {GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, 16, 0},
};
static const GLenum kBlend[] = {GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};

typedef struct {
    Thing *vs, *ps;
    GLuint name;
    struct { BYTE place, sampler, vertex; GLenum type; } unit[UNITS]; /* what each texture unit shows */
    int units;
    BOOL consts_vs[CONSTS];  /* that block is the vertex shader's */
    BOOL consts[CONSTS];
} Program;
typedef struct { GLuint color[2], z, name; } Target;

static struct {
    BOOL ready, norm16, border, aniso;
    GLuint vao, no_color, copy, corner; /* copy: the program that makes a depth picture readable; corner: its vertex shader */
    GLuint none[4], no_consts, points, none_shadow; /* what is seen where nothing is bound: 0 */
    Program program[PROGRAMS];
    int programs;
    Target target[TARGETS];
    int targets;
    const char *trouble;
    /* as it was set */
    Thing *vs, *ps, *vt[LISTS], *pt[TEXTURES], *vc[CONSTS], *pc[CONSTS], *samp[SAMPLERS], *rt[2], *z, *raster, *depth, *blend, *vb[2], *ib,
        *layout;
    UINT stride[2], at[2];
    D3D11_VIEWPORT view;
    D3D11_RECT cut;
    /* as OpenGL has it now */
    GLuint used, tex[UNITS], sam[UNITS];
} g;

static void trouble(const char *what)
{
    if (!g.trouble)
        g.trouble = what;
}
const char *d3d_trouble(void)
{
    const char *t = g.trouble;
    GLenum e = glGetError();
    static char text[40];
    if (!t && e != GL_NO_ERROR) {
        snprintf(text, sizeof text, "OpenGL error 0x%x", e);
        t = text;
    }
    g.trouble = NULL;
    return t;
}

void d3d_forget(void)
{
    g.used = 0;
    memset(g.tex, 0xFF, sizeof g.tex);
    memset(g.sam, 0xFF, sizeof g.sam);
}

/* ---- things ---------------------------------------------------------------- */

static Thing *thing(Kind k)
{
    Thing *t = nat_alloc(sizeof *t);
    if (t)
        t->refs = 1, t->kind = k;
    return t;
}

static HRESULT give(Thing *t, Thing **o)
{
    if (t && glGetError() != GL_NO_ERROR) { /* no memory, mostly */
        d3d_release(t);
        t = NULL;
    }
    *o = t;
    return t ? S_OK : E_FAIL;
}

/* A picture's and a renderbuffer's number may be the same. */
static GLuint key(const Thing *t) { return !t ? 0 : t->samples > 1 ? t->name | 0x80000000u : t->name; }

static void drop_target(GLuint name)
{
    for (int i = 0; i < g.targets;)
        if (g.target[i].color[0] == name || g.target[i].color[1] == name || g.target[i].z == name) {
            glDeleteFramebuffers(1, &g.target[i].name);
            g.target[i] = g.target[--g.targets];
        } else {
            i++;
        }
}

static void forget_in(Thing **a, int n, const Thing *t)
{
    for (int i = 0; i < n; i++)
        if (a[i] == t)
            a[i] = NULL;
}

void d3d_release(Thing *t)
{
    if (!t || --t->refs > 0)
        return;
    forget_in(&g.vs, 1, t), forget_in(&g.ps, 1, t), forget_in(g.vt, LISTS, t), forget_in(g.pt, TEXTURES, t);
    forget_in(g.vc, CONSTS, t), forget_in(g.pc, CONSTS, t), forget_in(g.samp, SAMPLERS, t), forget_in(g.rt, 2, t);
    forget_in(&g.z, 1, t), forget_in(&g.raster, 1, t), forget_in(&g.depth, 1, t), forget_in(&g.blend, 1, t);
    forget_in(g.vb, 2, t), forget_in(&g.ib, 1, t), forget_in(&g.layout, 1, t);
    switch (t->kind) {
    case BUFFER:
        if (t->name)
            glDeleteBuffers(1, &t->name);
        if (t->list) {
            glDeleteTextures(1, &t->list);
            d3d_forget();
        }
        nat_free(t->memory);
        break;
    case TEXTURE:
        drop_target(key(t));
        if (t->samples > 1) {
            glDeleteRenderbuffers(1, &t->name);
        } else {
            if (!t->lent)
                glDeleteTextures(1, &t->name);
            if (t->readable) {
                drop_target(t->readable);
                glDeleteTextures(1, &t->readable);
            }
            d3d_forget(); /* the same number may soon be another picture's */
        }
        break;
    case SHADER:
        for (int i = 0; i < g.programs;)
            if (g.program[i].vs == t || g.program[i].ps == t) {
                glDeleteProgram(g.program[i].name);
                g.program[i] = g.program[--g.programs];
                g.used = 0;
            } else {
                i++;
            }
        glDeleteShader(t->name);
        break;
    case SAMPLER:
        glDeleteSamplers(1, &t->name);
        d3d_forget();
        break;
    case QUERY:
        if (t->u.done)
            glDeleteSync(t->u.done);
        break;
    default:
        break;
    }
    d3d_release(t->of);
    nat_free(t);
}

Thing *d3d_of(Thing *view)
{
    view->of->refs++;
    return view->of;
}

HRESULT d3d_buffer(const D3D11_BUFFER_DESC *d, const D3D11_SUBRESOURCE_DATA *s, Thing **o)
{
    Thing *t = thing(BUFFER);
    if (!t)
        return give(NULL, o);
    t->size = d->ByteWidth;
    t->changes = d->Usage == D3D11_USAGE_DYNAMIC;
    t->bind = d->BindFlags;
    if (d->BindFlags & D3D11_BIND_SHADER_RESOURCE) { /* a list: d3d_view knows of what */
        t->memory = nat_alloc((size_t)t->size + LIST_WIDE * 16); /* whole rows of any kind */
        if (!t->memory) {
            d3d_release(t);
            return give(NULL, o);
        }
        if (s)
            memcpy(t->memory, s->pSysMem, t->size);
        return give(t, o);
    }
    GLenum at = d->BindFlags & D3D11_BIND_INDEX_BUFFER ? GL_ELEMENT_ARRAY_BUFFER : d->BindFlags & D3D11_BIND_CONSTANT_BUFFER ? GL_UNIFORM_BUFFER : GL_ARRAY_BUFFER;
    glGenBuffers(1, &t->name);
    glBindBuffer(at, t->name);
    glBufferData(at, t->size, s ? s->pSysMem : NULL, s ? GL_STATIC_DRAW : GL_STREAM_DRAW);
    return give(t, o);
}

static void bind_unit0(GLenum target, GLuint name)
{
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(target, name);
    g.tex[0] = 0xFFFFFFFF;
}

HRESULT d3d_texture(const D3D11_TEXTURE2D_DESC *d, const D3D11_SUBRESOURCE_DATA *s, Thing **o)
{
    GLenum in = kFormat[d->Format].inside, order = kFormat[d->Format].order, type = kFormat[d->Format].type;
    int bytes = kFormat[d->Format].bytes;
    if (d->Format == DXGI_FORMAT_R16_UNORM && g.norm16)
        in = GL_R16_EXT, type = GL_UNSIGNED_SHORT;
    Thing *t = in ? thing(TEXTURE) : NULL;
    if (!t)
        return give(NULL, o);
    t->format = d->Format;
    t->w = (GLsizei)d->Width, t->h = (GLsizei)d->Height;
    t->samples = (GLsizei)max(d->SampleDesc.Count, 1u);
    t->levels = (GLsizei)d->MipLevels;
    if (!t->levels)
        for (UINT side = max(d->Width, d->Height); side; side >>= 1)
            t->levels++;
    t->stale = TRUE;
    if (t->samples > 1) {
        glGenRenderbuffers(1, &t->name);
        glBindRenderbuffer(GL_RENDERBUFFER, t->name);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, t->samples, in, t->w, t->h);
        return give(t, o);
    }
    t->target = d->ArraySize > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
    glGenTextures(1, &t->name);
    bind_unit0(t->target, t->name);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (!order) { /* packed for the card already */
        for (int l = 0; l < t->levels; l++) {
            int w = max(t->w >> l, 1), h = max(t->h >> l, 1);
            glCompressedTexImage2D(t->target, l, in, w, h, 0, (w + 3) / 4 * ((h + 3) / 4) * bytes, s[l].pSysMem);
        }
        glTexParameteri(t->target, GL_TEXTURE_MAX_LEVEL, t->levels - 1);
        return give(t, o);
    }
    if (d->ArraySize > 1)
        glTexStorage3D(t->target, t->levels, in, t->w, t->h, (GLsizei)d->ArraySize);
    else
        glTexStorage2D(t->target, t->levels, in, t->w, t->h);
    for (UINT i = 0; s && i < d->ArraySize; i++) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)s[i].SysMemPitch / bytes);
        if (d->ArraySize > 1)
            glTexSubImage3D(t->target, 0, 0, 0, (GLint)i, t->w, t->h, 1, order, type, s[i].pSysMem);
        else
            glTexSubImage2D(t->target, 0, 0, 0, t->w, t->h, order, type, s[i].pSysMem);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    return give(t, o);
}

static void fill_list(Thing *b)
{
    bind_unit0(GL_TEXTURE_2D, b->list);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    int items = (int)(b->size / (UINT)kFormat[b->format].bytes); /* only the rows that hold something */
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, LIST_WIDE, (items + LIST_WIDE - 1) / LIST_WIDE, kFormat[b->format].order, kFormat[b->format].type, b->memory);
}

HRESULT d3d_wrap(GLuint name, UINT w, UINT h, Thing **o)
{
    Thing *t = thing(TEXTURE);
    if (t) {
        t->lent = TRUE;
        t->name = name;
        t->format = DXGI_FORMAT_R8G8B8A8_UNORM;
        t->target = GL_TEXTURE_2D;
        t->w = (GLsizei)w, t->h = (GLsizei)h;
        t->samples = t->levels = 1;
    }
    return give(t, o);
}

HRESULT d3d_view(Thing *of, DXGI_FORMAT list, Thing **o)
{
    Thing *t = thing(VIEW);
    if (!t)
        return give(NULL, o);
    t->of = of;
    of->refs++;
    if (of->kind == BUFFER && !of->list) {
        int items = (int)(of->size / (UINT)kFormat[list].bytes);
        of->format = list;
        glGenTextures(1, &of->list);
        bind_unit0(GL_TEXTURE_2D, of->list);
        glTexStorage2D(GL_TEXTURE_2D, 1, kFormat[list].inside, LIST_WIDE, max((items + LIST_WIDE - 1) / LIST_WIDE, 1));
        if (!of->changes) {
            fill_list(of);
            nat_free(of->memory);
            of->memory = NULL;
        }
    }
    return give(t, o);
}

static GLuint compile(GLenum what, const char *text, GLint size)
{
    GLuint s = glCreateShader(what);
    GLint ok = 0;
    glShaderSource(s, 1, &text, &size);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok)
        return s;
    glDeleteShader(s);
    return 0;
}

HRESULT d3d_shader(BOOL vertex, const void *text, size_t size, Thing **o)
{
    Thing *t = thing(SHADER);
    if (t && !(t->name = compile(vertex ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER, text, (GLint)size))) {
        d3d_release(t);
        t = NULL;
    }
    return give(t, o);
}

HRESULT d3d_layout(const D3D11_INPUT_ELEMENT_DESC *e, UINT n, Thing **o)
{
    Thing *t = thing(LAYOUT);
    if (t)
        memcpy(t->u.layout.e, e, n * sizeof *e), t->u.layout.n = n;
    return give(t, o);
}

HRESULT d3d_sampler(const D3D11_SAMPLER_DESC *d, Thing **o)
{
    static const GLenum kEdge[] = {GL_REPEAT, GL_CLAMP_TO_BORDER_EXT, GL_CLAMP_TO_EDGE};
    Thing *t = thing(SAMPLER);
    if (!t)
        return give(NULL, o);
    GLenum edge = kEdge[d->AddressU];
    BOOL between = d->Filter == D3D11_FILTER_ANISOTROPIC || d->Filter == D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    glGenSamplers(1, &t->name);
    glSamplerParameteri(t->name, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(t->name, GL_TEXTURE_MIN_FILTER, between ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST);
    if (edge == GL_CLAMP_TO_BORDER_EXT && !g.border)
        edge = GL_CLAMP_TO_EDGE; /* the shadows' pictures are empty at their edges */
    glSamplerParameteri(t->name, GL_TEXTURE_WRAP_S, (GLint)edge);
    glSamplerParameteri(t->name, GL_TEXTURE_WRAP_T, (GLint)edge);
    if (edge == GL_CLAMP_TO_BORDER_EXT)
        glSamplerParameterfv(t->name, GL_TEXTURE_BORDER_COLOR_EXT, d->BorderColor);
    if (d->Filter == D3D11_FILTER_ANISOTROPIC && g.aniso) {
        GLfloat most = 1;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &most);
        glSamplerParameterf(t->name, GL_TEXTURE_MAX_ANISOTROPY_EXT, min((GLfloat)d->MaxAnisotropy, most));
    }
    if (d->Filter == D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT) {
        t->compares = TRUE;
        glSamplerParameteri(t->name, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glSamplerParameteri(t->name, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    }
    return give(t, o);
}

HRESULT d3d_raster(const D3D11_RASTERIZER_DESC *d, Thing **o)
{
    Thing *t = thing(RASTER);
    if (t)
        t->u.raster = *d;
    return give(t, o);
}
HRESULT d3d_depth(const D3D11_DEPTH_STENCIL_DESC *d, Thing **o)
{
    Thing *t = thing(DEPTH);
    if (t)
        t->u.depth = *d;
    return give(t, o);
}
HRESULT d3d_blend(const D3D11_BLEND_DESC *d, Thing **o)
{
    Thing *t = thing(BLEND);
    if (t)
        t->u.blend = *d;
    return give(t, o);
}
HRESULT d3d_query(Thing **o) { return give(thing(QUERY), o); }

HRESULT d3d_samples(DXGI_FORMAT f, UINT samples, UINT *quality)
{
    GLint n = 0, can[16];
    *quality = 0;
    glGetInternalformativ(GL_RENDERBUFFER, kFormat[f].inside, GL_NUM_SAMPLE_COUNTS, 1, &n);
    n = min(n, 16);
    glGetInternalformativ(GL_RENDERBUFFER, kFormat[f].inside, GL_SAMPLES, n, can);
    for (int i = 0; i < n; i++)
        if (can[i] == (GLint)samples)
            *quality = 1;
    return S_OK;
}

/* ---- what is set ------------------------------------------------------------- */

void d3d_set_shader(BOOL vertex, Thing *s) { *(vertex ? &g.vs : &g.ps) = s; }
void d3d_set_textures(BOOL vertex, UINT from, UINT n, Thing *const *t)
{
    for (UINT i = 0; i < n; i++)
        (vertex ? g.vt : g.pt)[from + i] = t[i];
}
void d3d_set_consts(BOOL vertex, UINT from, UINT n, Thing *const *b)
{
    for (UINT i = 0; i < n; i++)
        (vertex ? g.vc : g.pc)[from + i] = b[i];
}
void d3d_set_samplers(UINT from, UINT n, Thing *const *s)
{
    for (UINT i = 0; i < n; i++)
        g.samp[from + i] = s[i];
}
void d3d_set_targets(UINT n, Thing *const *rtv, Thing *z)
{
    g.rt[0] = n > 0 ? rtv[0] : NULL;
    g.rt[1] = n > 1 ? rtv[1] : NULL;
    g.z = z;
    for (int i = 0; i < TEXTURES; i++) /* nothing can be read while it is drawn into: as Direct3D does it */
        if (g.pt[i] && ((g.rt[0] && g.pt[i]->of == g.rt[0]->of) || (g.rt[1] && g.pt[i]->of == g.rt[1]->of) || (z && g.pt[i]->of == z->of)))
            g.pt[i] = NULL;
}
void d3d_set_corners(UINT slot, Thing *b, UINT stride, UINT at) { g.vb[slot] = b, g.stride[slot] = stride, g.at[slot] = at; }
void d3d_set_index(Thing *b) { g.ib = b; }
void d3d_set_layout(Thing *l) { g.layout = l; }
void d3d_set_states(Thing *const *raster, Thing *const *depth, Thing *const *blend)
{
    if (raster)
        g.raster = *raster;
    if (depth)
        g.depth = *depth;
    if (blend)
        g.blend = *blend;
}
void d3d_set_view(const D3D11_VIEWPORT *v) { g.view = *v; }
void d3d_set_scissor(const D3D11_RECT *r) { g.cut = *r; }

/* ---- drawing ------------------------------------------------------------------ */

static void attach(GLenum at, const Thing *t)
{
    if (t->samples > 1)
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, at, GL_RENDERBUFFER, t->name);
    else
        glFramebufferTexture2D(GL_FRAMEBUFFER, at, GL_TEXTURE_2D, t->name, 0);
}

/* The framebuffer for these pictures, bound. */
static GLuint target(const Thing *a, const Thing *b, const Thing *z)
{
    Target want = {{key(a), key(b)}, key(z), 0}, *t;
    static const GLenum kDraw[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}, kNo = GL_NONE;
    for (int i = 0; i < g.targets; i++) {
        t = &g.target[i];
        if (t->color[0] == want.color[0] && t->color[1] == want.color[1] && t->z == want.z) {
            glBindFramebuffer(GL_FRAMEBUFFER, t->name);
            return t->name;
        }
    }
    if (g.targets == TARGETS) {
        glDeleteFramebuffers(1, &g.target[0].name);
        g.target[0] = g.target[--g.targets];
    }
    t = &g.target[g.targets++];
    *t = want;
    glGenFramebuffers(1, &t->name);
    glBindFramebuffer(GL_FRAMEBUFFER, t->name);
    if (a)
        attach(GL_COLOR_ATTACHMENT0, a);
    if (b)
        attach(GL_COLOR_ATTACHMENT1, b);
    if (z)
        attach(GL_DEPTH_ATTACHMENT, z);
    if (a)
        glDrawBuffers(b ? 2 : 1, kDraw);
    else
        glDrawBuffers(1, &kNo);
    glReadBuffer(a ? GL_COLOR_ATTACHMENT0 : GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        trouble("the card can't draw into a picture of this kind");
    return t->name;
}
unsigned d3d_target(Thing *texture) { return target(texture, NULL, NULL); }

static GLuint link(GLuint vs, GLuint ps)
{
    GLuint p = glCreateProgram();
    GLint ok = 0;
    glAttachShader(p, vs);
    glAttachShader(p, ps);
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok)
        trouble("two shaders don't fit together");
    return p;
}

static Program *program(void)
{
    Program *p;
    for (int i = 0; i < g.programs; i++)
        if (g.program[i].vs == g.vs && g.program[i].ps == g.ps)
            return &g.program[i];
    if (g.programs == PROGRAMS) {
        trouble("too many shaders");
        return NULL;
    }
    p = &g.program[g.programs++];
    memset(p, 0, sizeof *p);
    p->vs = g.vs, p->ps = g.ps;
    p->name = link(g.vs->name, g.ps ? g.ps->name : g.no_color);
    glUseProgram(p->name);
    g.used = p->name;
    GLint n = 0;
    glGetProgramiv(p->name, GL_ACTIVE_UNIFORMS, &n);
    for (GLint i = 0; i < n; i++) {
        char name[64];
        GLint size;
        GLenum type;
        int place, sampler;
        glGetActiveUniform(p->name, (GLuint)i, sizeof name, NULL, &size, &type, name);
        BOOL vertex = name[0] == 'v';
        if (sscanf(name + vertex, "t%ds%d", &place, &sampler) != 2 || place >= (vertex ? LISTS : TEXTURES) || (sampler >= SAMPLERS && sampler != POINTS))
            continue; /* in a block */
        if (p->units == UNITS) {
            trouble("too many pictures in one shader");
            break;
        }
        p->unit[p->units].place = (BYTE)place;
        p->unit[p->units].sampler = (BYTE)sampler;
        p->unit[p->units].vertex = (BYTE)vertex;
        p->unit[p->units].type = type;
        glUniform1i(glGetUniformLocation(p->name, name), p->units++);
    }
    for (int i = 0; i < CONSTS; i++) {
        char name[4] = {'b', (char)('0' + i), 0, 0};
        GLuint b = glGetUniformBlockIndex(p->name, name);
        GLint vertex = 0;
        if (b == GL_INVALID_INDEX)
            continue;
        glUniformBlockBinding(p->name, b, (GLuint)i);
        glGetActiveUniformBlockiv(p->name, b, GL_UNIFORM_BLOCK_REFERENCED_BY_VERTEX_SHADER, &vertex);
        p->consts[i] = TRUE;
        p->consts_vs[i] = vertex != 0;
    }
    return p;
}

/* OpenGL ES reads depth pictures only point by point, unless it compares. */
static void make_readable(Thing *t)
{
    static const GLenum kDraw = GL_COLOR_ATTACHMENT0;
    if (!t->stale && t->readable)
        return;
    if (!t->readable) {
        glGenTextures(1, &t->readable);
        bind_unit0(GL_TEXTURE_2D, t->readable);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, t->w, t->h);
    }
    Thing to = {.name = t->readable, .samples = 1};
    target(&to, NULL, NULL);
    glDrawBuffers(1, &kDraw);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glColorMask(1, 1, 1, 1);
    glViewport(0, 0, t->w, t->h);
    glUseProgram(g.copy);
    g.used = g.copy;
    bind_unit0(GL_TEXTURE_2D, t->name);
    glBindSampler(0, g.points);
    g.sam[0] = g.points;
    glBindVertexArray(g.vao);
    for (GLuint i = 0; i < 8; i++)
        glDisableVertexAttribArray(i);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t->stale = FALSE;
}

static void corners(void)
{
    static const struct { GLint n; GLenum type; GLboolean norm; BOOL whole; } kCorner[DXGI_FORMATS] = {
        [DXGI_FORMAT_R32G32B32_FLOAT] = {3, GL_FLOAT, 0, 0},        [DXGI_FORMAT_R16G16B16A16_SNORM] = {4, GL_SHORT, 1, 0},
        [DXGI_FORMAT_R32G32_FLOAT] = {2, GL_FLOAT, 0, 0},           [DXGI_FORMAT_R8G8B8A8_UNORM] = {4, GL_UNSIGNED_BYTE, 1, 0},
        [DXGI_FORMAT_R16G16B16A16_UINT] = {4, GL_UNSIGNED_SHORT, 0, 1}};
    UINT n = g.layout ? g.layout->u.layout.n : 0;
    glBindVertexArray(g.vao);
    for (GLuint i = 0; i < 8; i++) {
        const D3D11_INPUT_ELEMENT_DESC *e = g.layout ? &g.layout->u.layout.e[i] : NULL;
        if (i >= n || !g.vb[e->slot]) {
            glDisableVertexAttribArray(i);
            continue;
        }
        const void *at = (const void *)(uintptr_t)(g.at[e->slot] + e->at);
        glBindBuffer(GL_ARRAY_BUFFER, g.vb[e->slot]->name);
        glEnableVertexAttribArray(i);
        if (kCorner[e->format].whole)
            glVertexAttribIPointer(i, kCorner[e->format].n, kCorner[e->format].type, (GLsizei)g.stride[e->slot], at);
        else
            glVertexAttribPointer(i, kCorner[e->format].n, kCorner[e->format].type, kCorner[e->format].norm, (GLsizei)g.stride[e->slot], at);
    }
    if (g.ib)
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ib->name);
}

static void on(GLenum what, BOOL is) { (is ? glEnable : glDisable)(what); }

/* All that was set, to OpenGL. FALSE: there is nothing to draw with. */
static BOOL apply(void)
{
    static const D3D11_RASTERIZER_DESC kRaster = {.CullMode = D3D11_CULL_BACK};
    static const D3D11_DEPTH_STENCIL_DESC kDepth = {TRUE, TRUE, D3D11_COMPARISON_LESS};
    const D3D11_RASTERIZER_DESC *r = g.raster ? &g.raster->u.raster : &kRaster;
    const D3D11_DEPTH_STENCIL_DESC *z = g.depth ? &g.depth->u.depth : &kDepth;
    Program *p;
    if (!g.vs || (!g.rt[0] && !g.z) || !(p = program()))
        return FALSE;
    for (int i = 0; i < p->units; i++) {
        Thing *t = p->unit[i].vertex ? NULL : g.pt[p->unit[i].place];
        if (t && kFormat[t->of->format].depth && p->unit[i].sampler != POINTS && p->unit[i].type != GL_SAMPLER_2D_SHADOW)
            make_readable(t->of);
    }
    target(g.rt[0] ? g.rt[0]->of : NULL, g.rt[1] ? g.rt[1]->of : NULL, g.z ? g.z->of : NULL);
    if (g.used != p->name) {
        glUseProgram(p->name);
        g.used = p->name;
    }
    for (int i = 0; i < p->units; i++) {
        BYTE s = p->unit[i].sampler;
        GLenum type = p->unit[i].type, kind = type == GL_SAMPLER_2D_ARRAY ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
        Thing *t = (p->unit[i].vertex ? g.vt : g.pt)[p->unit[i].place], *sam = s == POINTS ? NULL : g.samp[s];
        GLuint name, how = sam ? sam->name : g.points;
        if (!t) {
            name = g.none[type == GL_SAMPLER_2D_ARRAY ? 1 : type == GL_SAMPLER_2D_SHADOW ? 2 : type == GL_UNSIGNED_INT_SAMPLER_2D ? 3 : 0];
            how = type == GL_SAMPLER_2D_SHADOW ? g.none_shadow : g.points;
        } else if (t->of->kind == BUFFER) {
            name = t->of->list;
        } else {
            name = kFormat[t->of->format].depth && s != POINTS && type != GL_SAMPLER_2D_SHADOW ? t->of->readable : t->of->name;
        }
        if (g.tex[i] != name) {
            glActiveTexture(GL_TEXTURE0 + (GLenum)i);
            glBindTexture(kind, name);
            g.tex[i] = name;
        }
        if (g.sam[i] != how) {
            glBindSampler((GLuint)i, how);
            g.sam[i] = how;
        }
    }
    for (int i = 0; i < CONSTS; i++)
        if (p->consts[i]) {
            Thing *b = (p->consts_vs[i] ? g.vc : g.pc)[i];
            glBindBufferBase(GL_UNIFORM_BUFFER, (GLuint)i, b ? b->name : g.no_consts);
        }
    glViewport((GLint)g.view.TopLeftX, (GLint)g.view.TopLeftY, (GLsizei)g.view.Width, (GLsizei)g.view.Height);
    on(GL_SCISSOR_TEST, r->ScissorEnable);
    if (r->ScissorEnable)
        glScissor(g.cut.left, g.cut.top, g.cut.right - g.cut.left, g.cut.bottom - g.cut.top);
    on(GL_CULL_FACE, r->CullMode != D3D11_CULL_NONE);
    glCullFace(r->CullMode == D3D11_CULL_FRONT ? GL_FRONT : GL_BACK);
    glFrontFace(r->FrontCounterClockwise ? GL_CW : GL_CCW); /* everything is upside down here */
    on(GL_DEPTH_TEST, z->DepthEnable && g.z);
    glDepthMask(z->DepthWriteMask != 0);
    glDepthFunc(z->DepthFunc == D3D11_COMPARISON_LESS_EQUAL ? GL_LEQUAL : GL_LESS);
    if (g.z && z->DepthWriteMask)
        g.z->of->stale = TRUE;
    if (g.blend && g.blend->u.blend.RenderTarget[0].BlendEnable) {
        const D3D11_BLEND_DESC *b = &g.blend->u.blend;
        glEnable(GL_BLEND);
        glBlendFuncSeparate(kBlend[b->RenderTarget[0].SrcBlend], kBlend[b->RenderTarget[0].DestBlend],
                            kBlend[b->RenderTarget[0].SrcBlendAlpha], kBlend[b->RenderTarget[0].DestBlendAlpha]);
        glBlendEquationSeparate(b->RenderTarget[0].BlendOp == D3D11_BLEND_OP_MAX ? GL_MAX : GL_FUNC_ADD,
                                b->RenderTarget[0].BlendOpAlpha == D3D11_BLEND_OP_MAX ? GL_MAX : GL_FUNC_ADD);
    } else {
        glDisable(GL_BLEND);
    }
    glColorMask(1, 1, 1, 1);
    corners();
    return TRUE;
}

void d3d_draw(UINT n)
{
    if (apply())
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)n);
}
void d3d_draw_indexed(UINT n, UINT first)
{
    if (apply() && g.ib)
        glDrawElements(GL_TRIANGLES, (GLsizei)n, GL_UNSIGNED_INT, (const void *)((uintptr_t)first * 4));
}

void d3d_clear(Thing *rtv, const float c[4])
{
    target(rtv->of, NULL, NULL);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(1, 1, 1, 1);
    glClearBufferfv(GL_COLOR, 0, c);
}
void d3d_clear_depth(Thing *z, float to)
{
    target(NULL, NULL, z->of);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(1);
    glClearBufferfv(GL_DEPTH, 0, &to);
    z->of->stale = TRUE;
}

void d3d_update(Thing *b, const void *data)
{
    glBindBuffer(GL_UNIFORM_BUFFER, b->name);
    glBufferData(GL_UNIFORM_BUFFER, b->size, data, GL_STREAM_DRAW);
}
void *d3d_map(Thing *b) { return b->memory; }
void d3d_unmap(Thing *b) { fill_list(b); }

void d3d_copy(Thing *to, UINT x, UINT y, Thing *from, const D3D11_BOX *box)
{
    D3D11_BOX all = {0, 0, 0, (UINT)from->w, (UINT)from->h, 1};
    GLuint a, b;
    if (!box)
        box = &all;
    GLint x1 = (GLint)(x + box->right - box->left), y1 = (GLint)(y + box->bottom - box->top);
    a = target(from, NULL, NULL);
    b = target(to, NULL, NULL);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, a);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, b);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(1, 1, 1, 1);
    glBlitFramebuffer((GLint)box->left, (GLint)box->top, (GLint)box->right, (GLint)box->bottom, (GLint)x, (GLint)y, x1, y1, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
}
void d3d_mips(Thing *view)
{
    bind_unit0(GL_TEXTURE_2D, view->of->name);
    glGenerateMipmap(GL_TEXTURE_2D);
}
void d3d_flush(void) { glFlush(); }
void d3d_mark(Thing *q)
{
    if (q->u.done)
        glDeleteSync(q->u.done);
    q->u.done = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}
HRESULT d3d_marked(Thing *q)
{
    return q->u.done && glClientWaitSync(q->u.done, GL_SYNC_FLUSH_COMMANDS_BIT, 0) == GL_TIMEOUT_EXPIRED ? S_FALSE : S_OK;
}

/* ---- the start ------------------------------------------------------------------ */

static BOOL has(const char *extension)
{
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; i++)
        if (!strcmp((const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i), extension))
            return TRUE;
    return FALSE;
}

BOOL d3d_start(void)
{
    static const char kNone[] = "#version 300 es\nvoid main(){}";
    static const char kCorner[] = "#version 300 es\nvoid main(){gl_Position=vec4(vec2(gl_VertexID&1,gl_VertexID>>1)*4.0-1.0,0,1);}";
    static const char kCopy[] = "#version 300 es\nprecision highp float;uniform highp sampler2D t;out vec4 o;void main(){o=vec4(texelFetch(t,ivec2(gl_FragCoord.xy),0).x,0,0,1);}";
    static const BYTE kZero[4096]; /* more than any block of constants takes */
    static const float kFar = 0;
    GLint major = 0;
    memset(&g, 0, sizeof g);
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    if (major < 3 || glGetError() != GL_NO_ERROR || !has("GL_EXT_color_buffer_float") || !has("GL_OES_texture_float_linear") ||
        !has("GL_EXT_texture_compression_s3tc") || !has("GL_EXT_texture_compression_s3tc_srgb") || !has("GL_EXT_texture_compression_rgtc"))
        return FALSE;
    g.norm16 = has("GL_EXT_texture_norm16");
    g.border = has("GL_EXT_texture_border_clamp") || has("GL_OES_texture_border_clamp");
    g.aniso = has("GL_EXT_texture_filter_anisotropic");
    g.no_color = compile(GL_FRAGMENT_SHADER, kNone, sizeof kNone - 1);
    g.corner = compile(GL_VERTEX_SHADER, kCorner, sizeof kCorner - 1);
    GLuint copy = compile(GL_FRAGMENT_SHADER, kCopy, sizeof kCopy - 1);
    g.copy = link(g.corner, copy);
    glDeleteShader(copy);
    glGenVertexArrays(1, &g.vao);
    glGenBuffers(1, &g.no_consts);
    glBindBuffer(GL_UNIFORM_BUFFER, g.no_consts);
    glBufferData(GL_UNIFORM_BUFFER, sizeof kZero, kZero, GL_STATIC_DRAW);
    glGenTextures(4, g.none);
    bind_unit0(GL_TEXTURE_2D, g.none[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, kZero);
    bind_unit0(GL_TEXTURE_2D_ARRAY, g.none[1]);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 1, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, kZero);
    bind_unit0(GL_TEXTURE_2D, g.none[2]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &kFar);
    bind_unit0(GL_TEXTURE_2D, g.none[3]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32UI, 1, 1, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, kZero);
    GLuint *s[2] = {&g.points, &g.none_shadow};
    for (int i = 0; i < 2; i++) {
        glGenSamplers(1, s[i]);
        glSamplerParameteri(*s[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(*s[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(*s[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(*s[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glSamplerParameteri(g.none_shadow, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(g.none_shadow, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glDisable(GL_DITHER); /* the shaders have their own */
    d3d_forget();
    g.ready = !d3d_trouble();
    return g.ready;
}
