/* gfx_d3d11.c - drawing for the C scene player with Direct3D 11 (gfx.h). */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <string.h>
#include "gfx.h"

#define FREE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

struct GfxTex {
    Gfx *g;
    ID3D11Texture2D *t, *many; /* many: GFX_SMOOTH draws into this one, and t is made from it when it is read (settle) */
    ID3D11ShaderResourceView *srv;
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv;
    uint32_t w, h;
    DXGI_FORMAT format;
    uint8_t stale;         /* many has more than t */
};

struct GfxProg {
    Gfx *g;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11InputLayout *layout;
    ID3D11Buffer *values[2];
    uint8_t *last[2];      /* what the buffers hold, so the same values aren't sent again */
    uint32_t size[2];
    uint16_t units[2];     /* textures each half reads */
    uint8_t corners;       /* GFX_QUAD, GFX_SPRITES, GFX_ROPE or GFX_MESH */
    UINT stride;           /* a mesh's corner in bytes */
    struct Made *half[2];  /* until gfx_together: what it is made from, */
    D3D11_INPUT_ELEMENT_DESC *in; /* what its corners hold, */
    UINT ins;
    GfxProg *next;         /* and the next that waits */
};

struct GfxMesh { ID3D11Buffer *corners, *order; uint32_t count; uint8_t wide; };

/* A compiled shader. text: its source, while a thread is to make it (Work); shader: made there too. */
typedef struct Made {
    Job job;
    struct Made *next;
    Gfx *g;
    uint64_t key;
    uint32_t n;
    int half, fresh;
    ID3DBlob *blob;
    const uint8_t *p;
    Str text;
    ID3D11DeviceChild *shader;
} Made;

struct Gfx {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IWICImagingFactory *wic;
    HMODULE compiler;
    pD3DCompile compile;
    ID3D11SamplerState *samplers[9]; /* the last compares */
    ID3D11BlendState *blends[GFX_ALPHAS * GFX_BLENDS];
    ID3D11RasterizerState *raster[4]; /* bit 0: without far sides, bit 1: GFX_SLOPE */
    ID3D11DepthStencilState *depths[4]; /* GFX_NEARER and GFX_MARKS */
    ID3D11Buffer *corners, *nothing;
    ID3D11Buffer *many, *order; /* the corners of particles, filled from front to back and then again; which make a piece */
    uint32_t many_size, many_at, many_start;
    uint8_t mapped, laid;  /* laid: what the corners are laid out for now */
    float quad[8];         /* what the corners hold */
    GfxProg *prog;         /* what is set now */
    GfxTex *to, *depth;
    int blend, state, parted;
    GfxTex *tex[GFX_UNITS];
    ID3D11SamplerState *read[GFX_UNITS];
    uint8_t level;         /* which kLevel the card can do */
    uint8_t smooths;       /* GFX_SMOOTH works */
    Bytes kept;
    Made *made;
    SRWLOCK loading;       /* of the compiler */
    Work *work;            /* gfx_together */
    GfxProg *waiting;
};

/* ---- textures ---- */

static DXGI_FORMAT format_of(int f)
{
    switch (f) {
    case TEX_RGBA8: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case TEX_RG8: return DXGI_FORMAT_R8G8_UNORM;
    case TEX_R8: return DXGI_FORMAT_R8_UNORM;
    case TEX_DXT1: return DXGI_FORMAT_BC1_UNORM;
    case TEX_DXT3: return DXGI_FORMAT_BC2_UNORM;
    case TEX_DXT5: return DXGI_FORMAT_BC3_UNORM;
    case GFX_R16F: return DXGI_FORMAT_R16_FLOAT;
    case GFX_RG16F: return DXGI_FORMAT_R16G16_FLOAT;
    case GFX_RGBA16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case GFX_RGBA16S: return DXGI_FORMAT_R16G16B16A16_SNORM;
    case GFX_DEPTH: return DXGI_FORMAT_R32_TYPELESS;
    }
    return DXGI_FORMAT_UNKNOWN;
}

static UINT row_of(int f, uint32_t w)
{
    return f == TEX_RGBA8 ? w * 4 : f == GFX_RGBA16S ? w * 8 : f == TEX_RG8 ? w * 2 : f == TEX_R8 ? w : f == TEX_DXT1 ? (w + 3) / 4 * 8 : (w + 3) / 4 * 16;
}

GfxTex *gfx_texture(Gfx *g, uint32_t w, uint32_t h, int format, const uint8_t *const *mips, uint32_t count, int how)
{
    D3D11_TEXTURE2D_DESC d = { 0 };
    D3D11_SUBRESOURCE_DATA data[16];
    GfxTex *t;
    uint32_t i;
    int make = how & GFX_MAKE_MIPS, deep = format == GFX_DEPTH, smooth = how & GFX_SMOOTH && g->smooths;
    D3D11_SHADER_RESOURCE_VIEW_DESC r = { DXGI_FORMAT_R32_FLOAT, D3D11_SRV_DIMENSION_TEXTURE2D };
    D3D11_DEPTH_STENCIL_VIEW_DESC v = { DXGI_FORMAT_D32_FLOAT, D3D11_DSV_DIMENSION_TEXTURE2D };
    r.Texture2D.MipLevels = 1;
    if (smooth)
        v.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
    if (!w || !h || w > 16384 || h > 16384 || count > 15 || format_of(format) == DXGI_FORMAT_UNKNOWN)
        return NULL;
    t = nat_alloc(sizeof *t);
    if (!t)
        return NULL;
    t->g = g;
    t->w = w;
    t->h = h;
    d.Width = w;
    d.Height = h;
    d.MipLevels = make ? 0 : count ? count : 1;
    d.ArraySize = 1;
    d.Format = t->format = format_of(format);
    d.SampleDesc.Count = smooth && deep ? GFX_SAMPLES : 1;
    d.Usage = count && !make ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
    d.BindFlags = (smooth && deep ? 0 : D3D11_BIND_SHADER_RESOURCE) | (deep ? D3D11_BIND_DEPTH_STENCIL : how ? D3D11_BIND_RENDER_TARGET : 0);
    d.MiscFlags = make ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
    for (i = 0; i < count; i++) {
        data[i].pSysMem = mips[i];
        data[i].SysMemPitch = row_of(format, w >> i ? w >> i : 1);
        data[i].SysMemSlicePitch = 0;
    }
    if (FAILED(ID3D11Device_CreateTexture2D(g->dev, &d, count && !make ? data : NULL, &t->t)))
        goto no;
    if (smooth && !deep) {
        d.SampleDesc.Count = GFX_SAMPLES;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (FAILED(ID3D11Device_CreateTexture2D(g->dev, &d, NULL, &t->many)))
            goto no;
    }
    if ((!(smooth && deep) && FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource *)t->t, deep ? &r : NULL, &t->srv))) ||
        (deep && FAILED(ID3D11Device_CreateDepthStencilView(g->dev, (ID3D11Resource *)t->t, &v, &t->dsv))) ||
        (!deep && (how & GFX_TARGET) && FAILED(ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource *)(t->many ? t->many : t->t), NULL, &t->rtv))))
        goto no;
    if (make && count) {
        ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource *)t->t, 0, NULL, mips[0], data[0].SysMemPitch, 0);
        ID3D11DeviceContext_GenerateMips(g->ctx, t->srv);
    }
    return t;
no:
    gfx_drop(t);
    return NULL;
}

/* What was drawn smoothly, as one colour a pixel. */
static void settle(Gfx *g, GfxTex *t)
{
    if (t->stale)
        ID3D11DeviceContext_ResolveSubresource(g->ctx, (ID3D11Resource *)t->t, 0, (ID3D11Resource *)t->many, 0, t->format);
    t->stale = 0;
}

void *gfx_device(Gfx *g) { return g->dev; }

GfxTex *gfx_wrap(Gfx *g, void *texture)
{
    D3D11_TEXTURE2D_DESC d;
    GfxTex *t = nat_alloc(sizeof *t);
    if (!t)
        return NULL;
    t->g = g;
    t->t = texture;
    ID3D11Texture2D_AddRef(t->t);
    ID3D11Texture2D_GetDesc(t->t, &d);
    t->w = d.Width;
    t->h = d.Height;
    t->format = d.Format;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource *)t->t, NULL, &t->srv)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource *)t->t, NULL, &t->rtv))) {
        gfx_drop(t);
        return NULL;
    }
    return t;
}

/* A texture can't be read and drawn into at once: what is about to be drawn into is taken off its units. */
static void unread(Gfx *g, const GfxTex *t)
{
    ID3D11ShaderResourceView *none = NULL;
    UINT i;
    for (i = 0; i < GFX_UNITS; i++)
        if (g->tex[i] == t) {
            ID3D11DeviceContext_PSSetShaderResources(g->ctx, i, 1, &none);
            ID3D11DeviceContext_VSSetShaderResources(g->ctx, i, 1, &none);
            g->tex[i] = NULL;
        }
}

static void aim(Gfx *g, GfxTex *t, GfxTex *depth, const uint16_t *part)
{
    D3D11_VIEWPORT v = { 0 };
    const GfxTex *size = t ? t : depth;
    int some = part && part[2];
    if (t != g->to || depth != g->depth) {
        if (t)
            unread(g, t);
        if (depth)
            unread(g, depth);
        ID3D11DeviceContext_OMSetRenderTargets(g->ctx, t ? 1 : 0, t ? &t->rtv : NULL, depth ? depth->dsv : NULL);
        g->to = t;
        g->depth = depth;
    } else if (!some && !g->parted) {
        return;
    }
    if (size) {
        v.TopLeftX = some ? part[0] : 0.0f;
        v.TopLeftY = some ? part[1] : 0.0f;
        v.Width = some ? part[2] : (float)size->w;
        v.Height = some ? part[3] : (float)size->h;
        v.MaxDepth = 1;
        ID3D11DeviceContext_RSSetViewports(g->ctx, 1, &v);
    }
    g->parted = some;
}

void gfx_handed_over(GfxTex *t)
{
    unread(t->g, t);
    if (t->g->to == t)
        aim(t->g, NULL, NULL, NULL); /* the next drawing into it binds it again */
}

void gfx_drop(GfxTex *t)
{
    if (!t)
        return;
    unread(t->g, t);
    if (t->g->to == t || t->g->depth == t)
        aim(t->g, NULL, NULL, NULL);
    FREE(t->rtv);
    FREE(t->dsv);
    FREE(t->srv);
    FREE(t->many);
    FREE(t->t);
    nat_free(t);
}

void gfx_make_mips(Gfx *g, GfxTex *t)
{
    if (g->to == t)
        aim(g, NULL, NULL, NULL);
    ID3D11DeviceContext_GenerateMips(g->ctx, t->srv);
}

void gfx_fill(Gfx *g, GfxTex *t, const float *rgba)
{
    if (t->dsv)
        ID3D11DeviceContext_ClearDepthStencilView(g->ctx, t->dsv, D3D11_CLEAR_DEPTH, 1, 0);
    else
        ID3D11DeviceContext_ClearRenderTargetView(g->ctx, t->rtv, rgba);
    t->stale = t->many != NULL;
}

void gfx_copy(Gfx *g, GfxTex *to, GfxTex *from)
{
    if (from->stale && to->format == from->format) {
        ID3D11DeviceContext_ResolveSubresource(g->ctx, (ID3D11Resource *)to->t, 0, (ID3D11Resource *)from->many, 0, from->format);
        return;
    }
    settle(g, from);
    ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource *)to->t, 0, 0, 0, 0, (ID3D11Resource *)from->t, 0, NULL);
}

uint8_t *gfx_decode(Gfx *g, Bytes file, uint32_t most, uint32_t *w, uint32_t *h)
{
    IWICStream *s = NULL;
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *f = NULL;
    IWICFormatConverter *c = NULL;
    uint8_t *px = NULL;
    UINT x = 0, y = 0;
    if (file.p && file.n < 0x7FFFFFFF && SUCCEEDED(IWICImagingFactory_CreateStream(g->wic, &s)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(s, (BYTE *)file.p, (DWORD)file.n)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(g->wic, (IStream *)s, NULL, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &f)) && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(g->wic, &c)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(c, (IWICBitmapSource *)f, &GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_GetSize(c, &x, &y)) && x && y && x <= most && y <= most && (px = nat_alloc((size_t)x * y * 4)) != NULL &&
        FAILED(IWICFormatConverter_CopyPixels(c, NULL, x * 4, x * y * 4, px))) {
        nat_free(px);
        px = NULL;
    }
    FREE(c);
    FREE(f);
    FREE(d);
    FREE(s);
    *w = x;
    *h = y;
    return px;
}

/* ---- shaders ---- */

static uint64_t key_of(const Str *s, int half)
{
    uint64_t h = 14695981039346656037ull + (uint64_t)half;
    size_t i;
    for (i = 0; i < s->n; i++)
        h = (h ^ (uint8_t)s->p[i]) * 1099511628211ull;
    return h ^ (uint64_t)s->n << 40;
}

/* The file of compiled shaders: a mark, then for each its key, its length and its bytes. The mark and the shaders are
   for a level of graphics card: Direct3D 11, 10.1 (Intel's of 2011) or 10. */
static const struct { char mark[9]; const char *target[2]; } kLevel[] = { { "lwshdx01", { "vs_5_0", "ps_5_0" } }, { "lwshdx41", { "vs_4_1", "ps_4_1" } },
    { "lwshdx40", { "vs_4_0", "ps_4_0" } } };

void gfx_kept(Gfx *g, Bytes file)
{
    g->kept = file;
    if (!file.p || file.n < 8 || memcmp(file.p, kLevel[g->level].mark, 8))
        g->kept.n = 0;
}

/* Finds a shader in the kept file or compiles it. Only m changes, so threads can do this side by side. */
static int make(Gfx *g, Made *m, const Str *hlsl, Str *why)
{
    size_t at = 8;
    ID3DBlob *said = NULL;
    while (!m->p && g->kept.n >= 12 && at <= g->kept.n - 12) {
        uint64_t k;
        uint32_t len;
        memcpy(&k, g->kept.p + at, 8);
        memcpy(&len, g->kept.p + at + 8, 4);
        at += 12;
        if (len > g->kept.n - at)
            break;
        if (k == m->key) {
            m->p = g->kept.p + at;
            m->n = len;
        }
        at += len;
    }
    if (!m->p) {
        AcquireSRWLockExclusive(&g->loading);
        if (!g->compile && (g->compiler = LoadLibraryExW(L"d3dcompiler_47.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32)) != NULL)
            g->compile = (pD3DCompile)(void *)GetProcAddress(g->compiler, "D3DCompile");
        ReleaseSRWLockExclusive(&g->loading);
        if (!g->compile || FAILED(g->compile(hlsl->p, hlsl->n, NULL, NULL, NULL, "wl_entry", kLevel[g->level].target[m->half != 0],
                                             D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &m->blob, &said))) {
            if (said && why)
                str_z(why, ID3D10Blob_GetBufferPointer(said));
            FREE(said);
            return 0;
        }
        FREE(said);
        m->p = ID3D10Blob_GetBufferPointer(m->blob);
        m->n = (uint32_t)ID3D10Blob_GetBufferSize(m->blob);
        m->fresh = 1;
    }
    return 1;
}

static void make_there(Job *j)
{
    Made *m = (Made *)j;
    Gfx *g = m->g;
    HRESULT hr = E_FAIL;
    if (make(g, m, &m->text, NULL))
        hr = m->half ? ID3D11Device_CreatePixelShader(g->dev, m->p, m->n, NULL, (ID3D11PixelShader **)&m->shader)
                     : ID3D11Device_CreateVertexShader(g->dev, m->p, m->n, NULL, (ID3D11VertexShader **)&m->shader);
    if (FAILED(hr))
        m->shader = NULL;
}

/* The shader, handed to the threads the first time. */
static Made *made_there(Gfx *g, const Str *hlsl, int half)
{
    uint64_t key = key_of(hlsl, half);
    Made *m;
    for (m = g->made; m; m = m->next)
        if (m->key == key)
            break;
    if (!m) {
        m = nat_alloc(sizeof *m);
        if (!m)
            return NULL;
        m->key = key;
        m->half = half;
        m->next = g->made;
        g->made = m;
    }
    if (!m->job.state) { /* new, or only compiled so far */
        m->g = g;
        str_add(&m->text, hlsl->p, hlsl->n);
        if (m->text.bad)
            return NULL;
        m->job.run = make_there;
        work_add(g->work, &m->job);
    }
    return m;
}

int gfx_compiled(Gfx *g, const Str *hlsl, int half, const uint8_t **p, uint32_t *n, Str *why)
{
    uint64_t key = key_of(hlsl, half);
    Made *m;
    for (m = g->made; m; m = m->next)
        if (m->key == key) {
            if (g->work && m->job.state)
                work_wait(g->work, &m->job);
            if (!m->p)
                return 0;
            goto have;
        }
    m = nat_alloc(sizeof *m);
    if (!m)
        return 0;
    m->key = key;
    m->half = half;
    if (!make(g, m, hlsl, why)) {
        nat_free(m);
        return 0;
    }
    m->next = g->made;
    g->made = m;
have:
    *p = m->p;
    *n = m->n;
    return 1;
}

int gfx_keep(Gfx *g, Str *file)
{
    int fresh = 0;
    str_add(file, kLevel[g->level].mark, 8);
    while (g->made) {
        Made *m = g->made;
        if (m->p) {
            str_add(file, (const char *)&m->key, 8);
            str_add(file, (const char *)&m->n, 4);
            str_add(file, (const char *)m->p, m->n);
            fresh |= m->fresh;
        }
        g->made = m->next;
        str_free(&m->text);
        FREE(m->shader);
        FREE(m->blob);
        nat_free(m);
    }
    g->kept.p = NULL;
    g->kept.n = 0;
    if (g->compiler)
        FreeLibrary(g->compiler);
    g->compiler = NULL;
    g->compile = NULL;
    return fresh && !file->bad;
}

static int is(Bytes a, const char *b)
{
    size_t n = strlen(b);
    return a.n == n && !memcmp(a.p, b, n);
}

static UINT stride_of(int corners) { return corners == GFX_QUAD ? 20 : corners == GFX_SPRITES ? GFX_SPRITE_FLOATS * 4 : GFX_ROPE_FLOATS * 4; }

static ID3D11Buffer *buffer(Gfx *g, uint32_t n, UINT bind, const void *data)
{
    D3D11_BUFFER_DESC d = { 0 };
    D3D11_SUBRESOURCE_DATA s = { data, 0, 0 };
    ID3D11Buffer *b = NULL;
    d.ByteWidth = n;
    d.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DYNAMIC;
    d.BindFlags = bind;
    d.CPUAccessFlags = data ? 0 : D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(g->dev, &d, data ? &s : NULL, &b);
    return b;
}

GfxProg *gfx_program(Gfx *g, const Shader *s, int corners, Str *why)
{
    static const struct { const char *name; uint8_t corners, at, n; } kCorner[] = { { "a_Position", GFX_QUAD, 0, 3 }, { "a_TexCoord", GFX_QUAD, 3, 2 },
        { "a_Position", GFX_SPRITES, 0, 3 }, { "a_TexCoordVec4", GFX_SPRITES, 3, 4 }, { "a_TexCoordC2", GFX_SPRITES, 7, 2 }, { "a_Color", GFX_SPRITES, 9, 4 },
        { "a_TexCoordVec4C1", GFX_SPRITES, 13, 4 }, { "a_PositionVec4", GFX_ROPE, 0, 4 }, { "a_TexCoordVec4", GFX_ROPE, 4, 4 }, { "a_TexCoordVec4C1", GFX_ROPE, 8, 4 },
        { "a_TexCoordVec4C2", GFX_ROPE, 12, 4 }, { "a_TexCoordVec4C3", GFX_ROPE, 16, 4 }, { "a_TexCoordC4", GFX_ROPE, 20, 2 }, { "a_Color", GFX_ROPE, 22, 4 } };
    static const DXGI_FORMAT kFloats[4] = { DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT };
    static const DXGI_FORMAT kWhole[2][4] = {
        { DXGI_FORMAT_R32_SINT, DXGI_FORMAT_R32G32_SINT, DXGI_FORMAT_R32G32B32_SINT, DXGI_FORMAT_R32G32B32A32_SINT },
        { DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32G32B32_UINT, DXGI_FORMAT_R32G32B32A32_UINT } };
    D3D11_INPUT_ELEMENT_DESC in[16] = { 0 };
    const uint8_t *code[2];
    uint32_t n[2], i, k;
    int half;
    MeshPart part[MESH_PARTS];
    GfxProg *p = nat_alloc(sizeof *p);
    if (!p)
        return NULL;
    p->g = g;
    p->corners = (uint8_t)corners;
    if (s->vs.input_count > 16)
        goto no;
    if (g->work) {
        p->half[0] = made_there(g, &s->vs.hlsl, 0);
        p->half[1] = made_there(g, &s->fs.hlsl, 1);
        if (!p->half[0] || !p->half[1])
            goto no;
    } else if (!gfx_compiled(g, &s->vs.hlsl, 0, &code[0], &n[0], why) || !gfx_compiled(g, &s->fs.hlsl, 1, &code[1], &n[1], why)) {
        goto no;
    }
    if (corners == GFX_MESH)
        p->stride = mesh_lay(s, part);
    for (i = 0; i < s->vs.input_count; i++) {
        const ShaderInput *v = &s->vs.inputs[i];
        in[i].SemanticName = "A";
        in[i].SemanticIndex = i;
        for (k = 0; k < sizeof kCorner / sizeof *kCorner; k++)
            if (kCorner[k].corners == corners && is(v->name, kCorner[k].name)) {
                in[i].Format = kFloats[kCorner[k].n - 1];
                in[i].AlignedByteOffset = kCorner[k].at * 4u;
                break;
            }
        for (k = 0; corners == GFX_MESH && k < MESH_PARTS; k++)
            if (part[k].input == (int16_t)i) {
                in[i].Format = part[k].whole ? DXGI_FORMAT_R8G8B8A8_UINT : kFloats[part[k].numbers - 1];
                in[i].AlignedByteOffset = part[k].at;
            }
        if (!in[i].Format) { /* what these corners don't have reads as 0, 0, 0, 1 */
            in[i].InputSlot = 1;
            in[i].Format = v->type == SV_FLOAT ? DXGI_FORMAT_R32G32B32A32_FLOAT : kWhole[v->type != SV_INT][(v->cols - 1) & 3];
        }
    }
    if (g->work) {
        p->in = nat_alloc(sizeof in);
        if (!p->in)
            goto no;
        memcpy(p->in, in, sizeof in);
        p->ins = i;
    } else if (FAILED(ID3D11Device_CreateVertexShader(g->dev, code[0], n[0], NULL, &p->vs)) ||
        FAILED(ID3D11Device_CreatePixelShader(g->dev, code[1], n[1], NULL, &p->ps)) ||
        (i && FAILED(ID3D11Device_CreateInputLayout(g->dev, in, i, code[0], n[0], &p->layout))))
        goto no;
    for (half = 0; half < 2; half++) {
        const ShaderHalf *h = half ? &s->fs : &s->vs;
        for (i = 0; i < h->texture_count; i++)
            if (h->textures[i].unit < GFX_UNITS && !h->textures[i].cube3d)
                p->units[half] |= (uint16_t)(1 << h->textures[i].unit);
        p->size[half] = h->const_size;
        if (h->const_size) {
            p->values[half] = buffer(g, (h->const_size + 15) & ~15u, D3D11_BIND_CONSTANT_BUFFER, NULL);
            p->last[half] = nat_alloc(h->const_size + 1);
            if (!p->values[half] || !p->last[half])
                goto no;
            p->last[half][h->const_size] = 1; /* nothing sent yet */
        }
    }
    if (g->work) {
        p->next = g->waiting;
        g->waiting = p;
    }
    return p;
no:
    gfx_program_free(p);
    return NULL;
}

int gfx_anywhere(Gfx *g) { return !(ID3D11Device_GetCreationFlags(g->dev) & D3D11_CREATE_DEVICE_SINGLETHREADED); }

int gfx_together(Gfx *g, Work *w)
{
    int half, ok = 1;
    Made *m, **at;
    while (g->waiting) {
        GfxProg *p = g->waiting;
        for (half = 0; half < 2; half++) {
            m = p->half[half];
            work_wait(g->work, &m->job);
            ok &= m->shader != NULL;
            if (m->shader && !half)
                ok &= SUCCEEDED(ID3D11DeviceChild_QueryInterface(m->shader, &IID_ID3D11VertexShader, (void **)&p->vs));
            else if (m->shader)
                ok &= SUCCEEDED(ID3D11DeviceChild_QueryInterface(m->shader, &IID_ID3D11PixelShader, (void **)&p->ps));
        }
        m = p->half[0];
        ok = ok && (!p->ins || SUCCEEDED(ID3D11Device_CreateInputLayout(g->dev, p->in, p->ins, m->p, m->n, &p->layout)));
        nat_free(p->in);
        p->in = NULL;
        g->waiting = p->next;
    }
    for (at = &g->made; *at && !w;) {
        m = *at;
        if (m->job.state)
            work_wait(g->work, &m->job);
        m->job.state = 0;
        str_free(&m->text);
        FREE(m->shader); /* the programs have their own hold on it */
        if (m->p) {
            at = &m->next;
        } else {
            *at = m->next;
            nat_free(m);
        }
    }
    g->work = w && gfx_anywhere(g) ? w : NULL;
    return ok;
}

GfxMesh *gfx_mesh(Gfx *g, const void *corners, uint32_t bytes, const void *order, uint32_t count, int wide)
{
    GfxMesh *m = bytes && count ? nat_alloc(sizeof *m) : NULL;
    if (!m)
        return NULL;
    m->corners = buffer(g, bytes, D3D11_BIND_VERTEX_BUFFER, corners);
    m->order = buffer(g, count * (wide ? 4 : 2), D3D11_BIND_INDEX_BUFFER, order);
    m->count = count;
    m->wide = (uint8_t)wide;
    if (!m->corners || !m->order) {
        gfx_mesh_free(m);
        return NULL;
    }
    return m;
}

void gfx_mesh_free(GfxMesh *m)
{
    if (!m)
        return;
    FREE(m->corners);
    FREE(m->order);
    nat_free(m);
}

void gfx_program_free(GfxProg *p)
{
    int half;
    if (!p)
        return;
    if (p->g->prog == p)
        p->g->prog = NULL;
    FREE(p->vs);
    FREE(p->ps);
    FREE(p->layout);
    nat_free(p->in);
    for (half = 0; half < 2; half++) {
        FREE(p->values[half]);
        nat_free(p->last[half]);
    }
    nat_free(p);
}

/* ---- drawing ---- */

static void send(Gfx *g, ID3D11Buffer *b, const void *data, size_t n)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(g->ctx, (ID3D11Resource *)b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, data, n);
        ID3D11DeviceContext_Unmap(g->ctx, (ID3D11Resource *)b, 0);
    }
}

static void unmap(Gfx *g)
{
    if (g->mapped)
        ID3D11DeviceContext_Unmap(g->ctx, (ID3D11Resource *)g->many, 0);
    g->mapped = 0;
}

static int piece_order(Gfx *g) /* two triangles for every 4 corners */
{
    static const uint8_t kPiece[6] = { 0, 1, 2, 2, 1, 3 };
    uint16_t *at = nat_alloc(GFX_PIECES * 6 * sizeof *at);
    uint32_t i;
    for (i = 0; at && i < GFX_PIECES * 6; i++)
        at[i] = (uint16_t)(i / 6 * 4 + kPiece[i % 6]);
    if (at)
        g->order = buffer(g, GFX_PIECES * 6 * sizeof *at, D3D11_BIND_INDEX_BUFFER, at);
    nat_free(at);
    return g->order != NULL;
}

float *gfx_corners(Gfx *g, int corners, uint32_t pieces)
{
    uint32_t n = pieces * 4 * stride_of(corners);
    D3D11_MAPPED_SUBRESOURCE m;
    unmap(g);
    if (!pieces || pieces > GFX_PIECES || (!g->order && !piece_order(g)))
        return NULL;
    if (g->many_size < n * 2) { /* room for a few drawings before it starts over */
        uint32_t size = g->many_size ? g->many_size : 32768;
        while (size < n * 2)
            size *= 2;
        FREE(g->many);
        g->many_size = 0;
        g->laid = GFX_QUAD;
        g->many = buffer(g, size, D3D11_BIND_VERTEX_BUFFER, NULL);
        if (!g->many)
            return NULL;
        g->many_size = size;
        g->many_at = size;
    }
    if (n > g->many_size - g->many_at)
        g->many_at = 0;
    if (FAILED(ID3D11DeviceContext_Map(g->ctx, (ID3D11Resource *)g->many, 0, g->many_at ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return NULL;
    g->mapped = 1;
    g->many_start = g->many_at;
    g->many_at += n;
    return (float *)(void *)((uint8_t *)m.pData + g->many_start);
}

int gfx_read(Gfx *g, GfxTex *t, uint8_t *rgba)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11Texture2D *copy = NULL;
    uint32_t y;
    int ok = 0;
    settle(g, t);
    ID3D11Texture2D_GetDesc(t->t, &d);
    if (d.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
        return 0;
    d.MipLevels = 1;
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = d.MiscFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(ID3D11Device_CreateTexture2D(g->dev, &d, NULL, &copy)))
        return 0;
    ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource *)copy, 0, 0, 0, 0, (ID3D11Resource *)t->t, 0, NULL);
    if (SUCCEEDED(ID3D11DeviceContext_Map(g->ctx, (ID3D11Resource *)copy, 0, D3D11_MAP_READ, 0, &m))) {
        for (y = 0; y < t->h; y++)
            memcpy(rgba + (size_t)y * t->w * 4, (uint8_t *)m.pData + (size_t)y * m.RowPitch, (size_t)t->w * 4);
        ID3D11DeviceContext_Unmap(g->ctx, (ID3D11Resource *)copy, 0);
        ok = 1;
    }
    FREE(copy);
    return ok;
}

/* The corners as this drawing's program reads them. */
static void lay(Gfx *g, const GfxProg *p, const GfxMesh *m)
{
    int corners = p->corners;
    ID3D11Buffer *b = m ? m->corners : corners == GFX_QUAD ? g->corners : g->many;
    UINT stride = m ? p->stride : stride_of(corners), at = m || corners == GFX_QUAD ? 0 : g->many_start;
    if (corners == GFX_QUAD && g->laid == GFX_QUAD)
        return;
    if ((corners == GFX_QUAD) != (g->laid == GFX_QUAD))
        ID3D11DeviceContext_IASetPrimitiveTopology(g->ctx, corners == GFX_QUAD ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (m)
        ID3D11DeviceContext_IASetIndexBuffer(g->ctx, m->order, m->wide ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, 0);
    else if (corners != GFX_QUAD && (g->laid == GFX_QUAD || g->laid == GFX_MESH))
        ID3D11DeviceContext_IASetIndexBuffer(g->ctx, g->order, DXGI_FORMAT_R16_UINT, 0);
    ID3D11DeviceContext_IASetVertexBuffers(g->ctx, 0, 1, &b, &stride, &at);
    g->laid = (uint8_t)corners;
}

/* Near and far, and far sides; made when the first drawing asks for them. */
static void set_state(Gfx *g, int state)
{
    int i = (state & GFX_FRONT ? 1 : 0) | (state & GFX_SLOPE ? 2 : 0), k = state & (GFX_NEARER | GFX_MARKS);
    if (!g->raster[i]) {
        D3D11_RASTERIZER_DESC r = { D3D11_FILL_SOLID };
        r.CullMode = i & 1 ? D3D11_CULL_BACK : D3D11_CULL_NONE;
        r.FrontCounterClockwise = TRUE;
        r.SlopeScaledDepthBias = i & 2 ? 4.0f : 0;
        r.DepthClipEnable = TRUE;
        ID3D11Device_CreateRasterizerState(g->dev, &r, &g->raster[i]);
    }
    if (!g->depths[k]) {
        D3D11_DEPTH_STENCIL_DESC s = { 0 };
        s.DepthEnable = (k & GFX_NEARER) != 0;
        s.DepthWriteMask = k & GFX_MARKS ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        s.DepthFunc = D3D11_COMPARISON_LESS;
        ID3D11Device_CreateDepthStencilState(g->dev, &s, &g->depths[k]);
    }
    ID3D11DeviceContext_RSSetState(g->ctx, g->raster[i]);
    ID3D11DeviceContext_OMSetDepthStencilState(g->ctx, g->depths[k], 0);
    g->state = state;
}

void gfx_put(Gfx *g, const GfxDraw *d)
{
    GfxProg *p = d->prog;
    UINT i;
    int half;
    if (p->corners == GFX_MESH) {
        if (!d->mesh)
            return;
    } else if (p->corners != GFX_QUAD) {
        unmap(g);
        if (!d->pieces || !g->many)
            return;
    }
    for (i = 0; i < GFX_UNITS; i++)
        if (d->tex[i] && d->tex[i] != d->to && (p->units[0] | p->units[1]) >> i & 1)
            settle(g, d->tex[i]);
    aim(g, d->to, d->depth, d->part);
    if (d->to)
        d->to->stale = d->to->many != NULL;
    if (d->state != g->state)
        set_state(g, d->state);
    lay(g, p, p->corners == GFX_MESH ? d->mesh : NULL);
    if (p != g->prog) {
        ID3D11DeviceContext_VSSetShader(g->ctx, p->vs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g->ctx, p->ps, NULL, 0);
        ID3D11DeviceContext_IASetInputLayout(g->ctx, p->layout);
        ID3D11DeviceContext_VSSetConstantBuffers(g->ctx, 0, 1, &p->values[0]);
        ID3D11DeviceContext_PSSetConstantBuffers(g->ctx, 0, 1, &p->values[1]);
        g->prog = p;
    }
    for (half = 0; half < 2; half++) {
        uint32_t n = p->size[half];
        if (n && (p->last[half][n] || memcmp(p->last[half], d->values[half], n))) {
            send(g, p->values[half], d->values[half], n);
            memcpy(p->last[half], d->values[half], n);
            p->last[half][n] = 0;
        }
    }
    for (i = 0; i < GFX_UNITS; i++) {
        ID3D11SamplerState *s = g->samplers[d->how[i] & GFX_COMPARE ? 8 : d->how[i] & 7];
        ID3D11ShaderResourceView *srv;
        GfxTex *t = d->tex[i] == d->to || d->tex[i] == d->depth ? NULL : d->tex[i];
        if (!((p->units[0] | p->units[1]) >> i & 1))
            continue;
        if (t != g->tex[i]) {
            srv = t ? t->srv : NULL;
            ID3D11DeviceContext_PSSetShaderResources(g->ctx, i, 1, &srv);
            ID3D11DeviceContext_VSSetShaderResources(g->ctx, i, 1, &srv);
            g->tex[i] = t;
        }
        if (s != g->read[i]) {
            ID3D11DeviceContext_PSSetSamplers(g->ctx, i, 1, &s);
            ID3D11DeviceContext_VSSetSamplers(g->ctx, i, 1, &s);
            g->read[i] = s;
        }
    }
    if (p->corners == GFX_QUAD && memcmp(g->quad, d->quad, sizeof g->quad)) {
        const float *q = d->quad;
        const float v[20] = { q[0], q[1], 0, q[4], q[5], q[2], q[1], 0, q[6], q[5], q[0], q[3], 0, q[4], q[7], q[2], q[3], 0, q[6], q[7] };
        send(g, g->corners, v, sizeof v);
        memcpy(g->quad, d->quad, sizeof g->quad);
    }
    if (d->alpha * GFX_BLENDS + d->blend != g->blend) {
        g->blend = d->alpha * GFX_BLENDS + d->blend;
        ID3D11DeviceContext_OMSetBlendState(g->ctx, g->blends[g->blend], NULL, ~0u);
    }
    if (p->corners == GFX_MESH && d->copies > 1)
        ID3D11DeviceContext_DrawIndexedInstanced(g->ctx, d->mesh->count, d->copies, 0, 0, 0);
    else if (p->corners == GFX_MESH)
        ID3D11DeviceContext_DrawIndexed(g->ctx, d->mesh->count, 0, 0);
    else if (p->corners == GFX_QUAD)
        ID3D11DeviceContext_Draw(g->ctx, 4, 0);
    else
        ID3D11DeviceContext_DrawIndexed(g->ctx, d->pieces * 6, 0, 0);
}

Gfx *gfx_open_d3d11(void *device, void *context, void *wic)
{
    static const float kNothing[4] = { 0, 0, 0, 1 };
    UINT i, sizes[2] = { 20, 0 }, at[2] = { 0, 0 };
    ID3D11Buffer *vb[2];
    Gfx *g = nat_alloc(sizeof *g);
    if (!g)
        return NULL;
    g->dev = device;
    g->ctx = context;
    g->wic = wic;
    i = (UINT)ID3D11Device_GetFeatureLevel(g->dev);
    g->level = i >= D3D_FEATURE_LEVEL_11_0 ? 0 : i >= D3D_FEATURE_LEVEL_10_1 ? 1 : 2;
    g->smooths = 1;
    for (i = 0; i < 3; i++) {
        static const DXGI_FORMAT kSmooth[3] = { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_D32_FLOAT };
        UINT kinds = 0;
        if (FAILED(ID3D11Device_CheckMultisampleQualityLevels(g->dev, kSmooth[i], GFX_SAMPLES, &kinds)) || !kinds)
            g->smooths = 0;
    }
    for (i = 0; i < 9; i++) {
        D3D11_SAMPLER_DESC s = { 0 };
        s.Filter = i & GFX_POINT ? D3D11_FILTER_MIN_MAG_MIP_POINT : i & GFX_ANISO ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = s.AddressV = s.AddressW = i & GFX_CLAMP ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
        s.MaxAnisotropy = i & GFX_ANISO && !(i & GFX_POINT) ? 8 : 1;
        s.ComparisonFunc = D3D11_COMPARISON_NEVER;
        if (i == 8) {
            s.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
            s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            s.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        }
        s.MaxLOD = i & GFX_POINT ? 0 : D3D11_FLOAT32_MAX; /* "no smoothing" reads the picture itself, never a smaller copy */
        if (FAILED(ID3D11Device_CreateSamplerState(g->dev, &s, &g->samplers[i])))
            goto no;
    }
    for (i = 0; i < GFX_ALPHAS * GFX_BLENDS; i++) {
        const int blend = i % GFX_BLENDS, alpha = i / GFX_BLENDS;
        D3D11_BLEND_DESC b = { 0 };
        D3D11_RENDER_TARGET_BLEND_DESC *t = &b.RenderTarget[0];
        t->BlendEnable = blend != GFX_COPY;
        t->SrcBlend = D3D11_BLEND_SRC_ALPHA;
        t->DestBlend = blend == GFX_ADD ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
        t->SrcBlendAlpha = alpha == GFX_ALPHA_LARGER ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA;
        t->DestBlendAlpha = blend == GFX_ADD || alpha == GFX_ALPHA_LARGER ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
        t->BlendOp = D3D11_BLEND_OP_ADD;
        t->BlendOpAlpha = alpha == GFX_ALPHA_LARGER ? D3D11_BLEND_OP_MAX : D3D11_BLEND_OP_ADD;
        t->RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (alpha == GFX_ALPHA_STAYS)
            t->RenderTargetWriteMask &= ~D3D11_COLOR_WRITE_ENABLE_ALPHA;
        if (FAILED(ID3D11Device_CreateBlendState(g->dev, &b, &g->blends[i])))
            goto no;
    }
    g->corners = buffer(g, 80, D3D11_BIND_VERTEX_BUFFER, NULL);
    g->nothing = buffer(g, 16, D3D11_BIND_VERTEX_BUFFER, kNothing);
    if (!g->corners || !g->nothing)
        goto no;
    vb[0] = g->corners;
    vb[1] = g->nothing;
    ID3D11DeviceContext_IASetVertexBuffers(g->ctx, 0, 2, vb, sizes, at);
    ID3D11DeviceContext_IASetPrimitiveTopology(g->ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    g->blend = -1;
    set_state(g, 0);
    return g;
no:
    gfx_close(g);
    return NULL;
}

void gfx_close(Gfx *g)
{
    Str s = { 0 };
    UINT i;
    if (!g)
        return;
    gfx_keep(g, &s);
    str_free(&s);
    for (i = 0; i < 9; i++)
        FREE(g->samplers[i]);
    for (i = 0; i < 3; i++)
        FREE(g->blends[i]);
    for (i = 0; i < 4; i++) {
        FREE(g->raster[i]);
        FREE(g->depths[i]);
    }
    unmap(g);
    FREE(g->corners);
    FREE(g->nothing);
    FREE(g->many);
    FREE(g->order);
    nat_free(g);
}
