/* clip_mf.c - a video inside a scene, with Media Foundation (clip.h).
 * A source reader decodes on the graphics card, as in the video helper (src/decoder.c), and a shader here turns each
 * frame into ordinary colours as browsers do. (The card's own video processor sharpens on the way: dark rims around
 * letters, and other ones on each maker's cards.) It has a graphics device of its own, because the scene's is for one
 * thread only and Media Foundation has several; the picture is shared between the two. Where the card can't decode it,
 * Windows does it all without the card and the frames are sent there. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define INITGUID
#include <windows.h>
#include <d3d11_1.h>
#include <d3d10.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <string.h>
#include "clip.h"

#define FREE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)
#define STREAM ((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM)
#define SECOND 10000000.0 /* Media Foundation counts in 100 ns */

typedef HRESULT(WINAPI *ReaderFn)(IMFByteStream *, IMFAttributes *, IMFSourceReader **);
struct Clips {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IMFDXGIDeviceManager *manager;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;     /* NULL: the card can't */
    ID3D11SamplerState *smooth;
    ID3D11Buffer *colors;
    ReaderFn reader;
};

enum { VIEWS = 32 };
struct Clip {
    Clips *all;
    GfxTex *tex;
    ID3D11Texture2D *own;                /* the picture as our device has it */
    IDXGIKeyedMutex *lock, *scene_lock;  /* whose turn it is: the scene has it, but for the moment a frame goes in */
    IMFSourceReader *rd;
    IMFSample *next;                     /* read, but its time hasn't come */
    double next_at, shown_at, length, start; /* start: what the file calls the time of its first frame */
    ID3D11RenderTargetView *to;
    struct { ID3D11Texture2D *t; UINT slice; ID3D11ShaderResourceView *v[2]; } view[VIEWS]; /* the brightness and the colour of a frame */
    float colors[16];
    uint32_t views, w, h, full_w, full_h; /* full: with the rows and columns no one is to see */
    RECT seen;
    int on_card, ended, taken;
};

/* ---- the MP4 as a stream, which Media Foundation reads from threads of its own ---- */

typedef struct { IStream s; LONG held; Bytes b; SRWLOCK lock; ULONGLONG at; } Mem;

static HRESULT STDMETHODCALLTYPE mem_ask(IStream *t, REFIID r, void **o)
{
    int ok = IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_ISequentialStream) || IsEqualIID(r, &IID_IStream);
    *o = ok ? t : NULL;
    if (ok)
        IStream_AddRef(t);
    return ok ? S_OK : E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE mem_hold(IStream *t) { return (ULONG)InterlockedIncrement(&((Mem *)t)->held); }
static ULONG STDMETHODCALLTYPE mem_let_go(IStream *t)
{
    LONG n = InterlockedDecrement(&((Mem *)t)->held);
    if (!n)
        nat_free(t);
    return (ULONG)n;
}
static HRESULT STDMETHODCALLTYPE mem_read(IStream *t, void *to, ULONG n, ULONG *got)
{
    Mem *m = (Mem *)t;
    ULONGLONG at;
    AcquireSRWLockExclusive(&m->lock);
    at = m->at < m->b.n ? m->at : m->b.n;
    if (n > m->b.n - at)
        n = (ULONG)(m->b.n - at);
    m->at = at + n;
    ReleaseSRWLockExclusive(&m->lock);
    memcpy(to, m->b.p + at, n);
    if (got)
        *got = n;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE mem_seek(IStream *t, LARGE_INTEGER by, DWORD from, ULARGE_INTEGER *now)
{
    Mem *m = (Mem *)t;
    LONGLONG at;
    HRESULT hr = S_OK;
    AcquireSRWLockExclusive(&m->lock);
    at = by.QuadPart + (from == STREAM_SEEK_CUR ? (LONGLONG)m->at : from == STREAM_SEEK_END ? (LONGLONG)m->b.n : 0);
    if (at < 0)
        hr = STG_E_INVALIDFUNCTION;
    else
        m->at = (ULONGLONG)at;
    if (now)
        now->QuadPart = m->at;
    ReleaseSRWLockExclusive(&m->lock);
    return hr;
}
static HRESULT STDMETHODCALLTYPE mem_stat(IStream *t, STATSTG *s, DWORD flags)
{
    (void)flags;
    memset(s, 0, sizeof *s);
    s->type = STGTY_STREAM;
    s->cbSize.QuadPart = ((Mem *)t)->b.n;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE mem_write(IStream *t, const void *b, ULONG n, ULONG *w) { (void)t; (void)b; (void)n; (void)w; return STG_E_ACCESSDENIED; }
static HRESULT STDMETHODCALLTYPE mem_size(IStream *t, ULARGE_INTEGER n) { (void)t; (void)n; return STG_E_ACCESSDENIED; }
static HRESULT STDMETHODCALLTYPE mem_copy(IStream *t, IStream *d, ULARGE_INTEGER n, ULARGE_INTEGER *r, ULARGE_INTEGER *w) { (void)t; (void)d; (void)n; (void)r; (void)w; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE mem_commit(IStream *t, DWORD f) { (void)t; (void)f; return S_OK; }
static HRESULT STDMETHODCALLTYPE mem_revert(IStream *t) { (void)t; return S_OK; }
static HRESULT STDMETHODCALLTYPE mem_region(IStream *t, ULARGE_INTEGER a, ULARGE_INTEGER b, DWORD c) { (void)t; (void)a; (void)b; (void)c; return STG_E_INVALIDFUNCTION; }
static HRESULT STDMETHODCALLTYPE mem_clone(IStream *t, IStream **o) { (void)t; *o = NULL; return E_NOTIMPL; }
static IStreamVtbl kMem = { mem_ask, mem_hold, mem_let_go, mem_read, mem_write, mem_seek, mem_size, mem_copy, mem_commit, mem_revert, mem_region, mem_region, mem_stat, mem_clone };

struct IStream *memory_stream(Bytes b) /* also for sounds (voice_mf.c) */
{
    Mem *m = nat_alloc(sizeof *m);
    if (!m)
        return NULL;
    m->s.lpVtbl = &kMem;
    m->held = 1;
    m->b = b;
    return &m->s;
}

/* ---- what they share ---- */

void clips_close(Clips *a)
{
    if (!a)
        return;
    FREE(a->manager);
    FREE(a->colors);
    FREE(a->smooth);
    FREE(a->ps);
    FREE(a->vs);
    FREE(a->ctx);
    FREE(a->dev);
    MFShutdown();
    nat_free(a);
}

/* One triangle over the whole picture. The colour has half the rows and columns and is read smoothly in between. */
static const char kColors[] =
    "Texture2DArray<float> y : register(t0); Texture2DArray<float2> uv : register(t1); SamplerState s : register(s0);\n"
    "cbuffer c : register(b0) { float4 part, r, g, b; };\n"
    "struct V { float4 p : SV_Position; float2 t : T; };\n"
    "#ifdef PIXEL\n"
    "float4 wl_entry(V v) : SV_Target { float4 c = float4(y.SampleLevel(s, float3(v.t, 0), 0), uv.SampleLevel(s, float3(v.t, 0), 0), 1);\n"
    "return float4(dot(c, r), dot(c, g), dot(c, b), 1); }\n"
    "#else\n"
    "V wl_entry(uint i : SV_VertexID) { V v; float2 a = float2(i & 1, i >> 1) * 2; v.p = float4(a.x * 2 - 1, 1 - a.y * 2, 0, 1); v.t = part.xy + a * part.zw; return v; }\n"
    "#endif\n";

static int shader(Clips *a, Gfx *g)
{
    D3D11_SAMPLER_DESC s = { D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP };
    D3D11_BUFFER_DESC b = { 64, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    const uint8_t *code[2];
    uint32_t n[2];
    int i, ok = 1;
    for (i = 0; i < 2 && ok; i++) {
        Str t = { 0 };
        str_z(&t, i ? "#define PIXEL\n" : "");
        str_z(&t, kColors);
        ok = !t.bad && gfx_compiled(g, &t, i, &code[i], &n[i], NULL);
        str_free(&t);
    }
    return ok && SUCCEEDED(ID3D11Device_CreateVertexShader(a->dev, code[0], n[0], NULL, &a->vs)) && SUCCEEDED(ID3D11Device_CreatePixelShader(a->dev, code[1], n[1], NULL, &a->ps)) &&
           SUCCEEDED(ID3D11Device_CreateSamplerState(a->dev, &s, &a->smooth)) && SUCCEEDED(ID3D11Device_CreateBuffer(a->dev, &b, NULL, &a->colors));
}

static Clips *shared(Gfx *g)
{
    static const D3D_FEATURE_LEVEL kLevel[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    IDXGIDevice *same = NULL;
    IDXGIAdapter *card = NULL;
    ID3D10Multithread *mt = NULL;
    HMODULE lib;
    UINT token = 0;
    HRESULT hr;
    Clips *a = nat_alloc(sizeof *a);
    if (!a)
        return NULL;
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        nat_free(a);
        return NULL;
    }
    lib = LoadLibraryExW(L"mfreadwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32); /* only for scenes with videos */
    a->reader = lib ? (ReaderFn)(void *)GetProcAddress(lib, "MFCreateSourceReaderFromByteStream") : NULL;
    hr = a->reader ? ID3D11Device_QueryInterface((ID3D11Device *)gfx_device(g), &IID_IDXGIDevice, (void **)&same) : E_FAIL;
    if (SUCCEEDED(hr))
        hr = IDXGIDevice_GetAdapter(same, &card);
    if (SUCCEEDED(hr)) {
        hr = D3D11CreateDevice(card, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, kLevel, 3,
                               D3D11_SDK_VERSION, &a->dev, NULL, &a->ctx);
        if (FAILED(hr))
            hr = D3D11CreateDevice(card, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, kLevel, 3, D3D11_SDK_VERSION, &a->dev, NULL, &a->ctx);
    }
    FREE(card);
    FREE(same);
    if (SUCCEEDED(hr) && SUCCEEDED(ID3D11Device_QueryInterface(a->dev, &IID_ID3D10Multithread, (void **)&mt))) {
        ID3D10Multithread_SetMultithreadProtected(mt, TRUE);
        FREE(mt);
    }
    if (FAILED(hr)) {
        clips_close(a);
        return NULL;
    }
    if (FAILED(MFCreateDXGIDeviceManager(&token, &a->manager)) || FAILED(IMFDXGIDeviceManager_ResetDevice(a->manager, (IUnknown *)a->dev, token)) || !shader(a, g))
        FREE(a->ps);
    return a;
}

/* ---- one video ---- */

static void no_views(Clip *c)
{
    while (c->views) {
        c->views--;
        FREE(c->view[c->views].v[0]);
        FREE(c->view[c->views].v[1]);
        FREE(c->view[c->views].t);
    }
}

static void no_reader(Clip *c)
{
    FREE(c->next);
    no_views(c);
    FREE(c->rd);
}

void clip_close(Clip *c)
{
    if (!c)
        return;
    no_reader(c);
    FREE(c->scene_lock);
    FREE(c->lock);
    gfx_drop(c->tex);
    FREE(c->to);
    FREE(c->own);
    nat_free(c);
}

static UINT32 word_of(IMFMediaType *a, IMFMediaType *b, const GUID *what)
{
    UINT32 v = 0;
    if (FAILED(IMFMediaType_GetUINT32(a, what, &v)) && b)
        IMFMediaType_GetUINT32(b, what, &v);
    return v;
}

/* What turns brightness and colour into red, green and blue: the matrix and range the file names; without a word, BT.709
   from 720 rows up and BT.601 below, as browsers and players do. */
static void colors(Clip *c, UINT32 matrix, UINT32 range)
{
    int hd = matrix == MFVideoTransferMatrix_BT709 || (matrix != MFVideoTransferMatrix_BT601 && c->full_h >= 720), full = range == MFNominalRange_0_255;
    float r = hd ? 0.2126f : 0.299f, b = hd ? 0.0722f : 0.114f, g = 1 - r - b, *o = c->colors, k = full ? 1.0f : 255.0f / 219, u = full ? 1.0f : 255.0f / 224;
    float low = full ? 0.0f : 16.0f / 255, mid = 128.0f / 255, m[3][2];
    int i;
    m[0][0] = 0;
    m[0][1] = 2 * (1 - r) * u;
    m[1][0] = -2 * (1 - b) * b / g * u;
    m[1][1] = -2 * (1 - r) * r / g * u;
    m[2][0] = 2 * (1 - b) * u;
    m[2][1] = 0;
    o[0] = (float)c->seen.left / c->full_w;
    o[1] = (float)c->seen.top / c->full_h;
    o[2] = (float)(c->seen.right - c->seen.left) / c->full_w;
    o[3] = (float)(c->seen.bottom - c->seen.top) / c->full_h;
    for (i = 0; i < 3; i++) {
        o[4 + i * 4] = k;
        o[5 + i * 4] = m[i][0];
        o[6 + i * 4] = m[i][1];
        o[7 + i * 4] = -low * k - mid * (m[i][0] + m[i][1]);
    }
}

/* The picture both devices have, made once: a file whose size changes on the way is drawn at the first size. */
static HRESULT picture(Clip *c, Gfx *g)
{
    D3D11_TEXTURE2D_DESC d = { 0 };
    IDXGIResource *r = NULL;
    ID3D11Texture2D *theirs = NULL;
    HANDLE name = NULL;
    HRESULT hr;
    d.Width = c->w;
    d.Height = c->h;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    hr = ID3D11Device_CreateTexture2D(c->all->dev, &d, NULL, &c->own);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateRenderTargetView(c->all->dev, (ID3D11Resource *)c->own, NULL, &c->to);
    if (SUCCEEDED(hr))
        hr = ID3D11Texture2D_QueryInterface(c->own, &IID_IDXGIKeyedMutex, (void **)&c->lock);
    if (SUCCEEDED(hr))
        hr = ID3D11Texture2D_QueryInterface(c->own, &IID_IDXGIResource, (void **)&r);
    if (SUCCEEDED(hr))
        hr = IDXGIResource_GetSharedHandle(r, &name);
    FREE(r);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_OpenSharedResource((ID3D11Device *)gfx_device(g), name, &IID_ID3D11Texture2D, (void **)&theirs);
    if (SUCCEEDED(hr))
        hr = ID3D11Texture2D_QueryInterface(theirs, &IID_IDXGIKeyedMutex, (void **)&c->scene_lock);
    if (SUCCEEDED(hr) && (c->tex = gfx_wrap(g, theirs)) == NULL)
        hr = E_FAIL;
    FREE(theirs);
    return hr;
}

static HRESULT kind(Clip *c, Gfx *g) /* what the reader gives from now on */
{
    IMFMediaType *t = NULL, *file = NULL;
    MFVideoArea a;
    UINT64 v = 0;
    HRESULT hr = IMFSourceReader_GetCurrentMediaType(c->rd, STREAM, &t);
    if (FAILED(hr))
        return hr;
    IMFSourceReader_GetNativeMediaType(c->rd, STREAM, (DWORD)MF_SOURCE_READER_CURRENT_TYPE_INDEX, &file);
    hr = IMFMediaType_GetUINT64(t, &MF_MT_FRAME_SIZE, &v);
    c->full_w = (uint32_t)(v >> 32);
    c->full_h = (uint32_t)v;
    if (SUCCEEDED(hr) && (!c->full_w || !c->full_h || c->full_w > 16384 || c->full_h > 16384))
        hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        SetRect(&c->seen, 0, 0, (int)c->full_w, (int)c->full_h);
        if (SUCCEEDED(IMFMediaType_GetBlob(t, &MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8 *)&a, sizeof a, NULL)) && a.OffsetX.value >= 0 && a.OffsetY.value >= 0 &&
            a.Area.cx > 0 && a.Area.cy > 0 && a.OffsetX.value + a.Area.cx <= (LONG)c->full_w && a.OffsetY.value + a.Area.cy <= (LONG)c->full_h)
            SetRect(&c->seen, a.OffsetX.value, a.OffsetY.value, a.OffsetX.value + a.Area.cx, a.OffsetY.value + a.Area.cy);
        if (!c->tex) {
            c->w = (uint32_t)(c->seen.right - c->seen.left);
            c->h = (uint32_t)(c->seen.bottom - c->seen.top);
            hr = picture(c, g);
        }
    }
    no_views(c);
    if (SUCCEEDED(hr))
        colors(c, word_of(t, file, &MF_MT_YUV_MATRIX), word_of(t, file, &MF_MT_VIDEO_NOMINAL_RANGE));
    FREE(file);
    FREE(t);
    return hr;
}

/* The next frame into c->next; at the end of the file there is none (c->ended). */
static HRESULT read_on(Clip *c)
{
    int tries;
    FREE(c->next);
    for (tries = 0; tries < 64 && !c->ended; tries++) { /* a gap in the stream gives no frame */
        DWORD i = 0, flags = 0;
        LONGLONG t = 0;
        HRESULT hr = IMFSourceReader_ReadSample(c->rd, STREAM, 0, &i, &flags, &t, &c->next);
        if (SUCCEEDED(hr) && flags & MF_SOURCE_READERF_ERROR)
            hr = E_FAIL;
        if (SUCCEEDED(hr) && flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)
            hr = kind(c, NULL);
        if (FAILED(hr))
            return hr;
        c->next_at = (double)t / SECOND - c->start;
        c->ended = !c->next && flags & MF_SOURCE_READERF_ENDOFSTREAM;
        if (c->next)
            break;
    }
    return S_OK;
}

static HRESULT go_to(Clip *c, double t) /* to the key frame before it */
{
    static const GUID kTime = { 0 }; /* 100 ns units */
    PROPVARIANT p = { 0 };
    p.vt = VT_I8;
    p.hVal.QuadPart = (LONGLONG)((t + c->start) * SECOND);
    c->ended = 0;
    c->shown_at = -1;
    FREE(c->next);
    return IMFSourceReader_SetCurrentPosition(c->rd, &kTime, &p);
}

static ID3D11ShaderResourceView **view_of(Clip *c, IMFMediaBuffer *b)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC d = { DXGI_FORMAT_R8_UNORM, D3D11_SRV_DIMENSION_TEXTURE2DARRAY };
    IMFDXGIBuffer *on_card = NULL;
    ID3D11Texture2D *t = NULL;
    UINT slice = 0;
    uint32_t i;
    if (SUCCEEDED(IMFMediaBuffer_QueryInterface(b, &IID_IMFDXGIBuffer, (void **)&on_card)) && SUCCEEDED(IMFDXGIBuffer_GetResource(on_card, &IID_ID3D11Texture2D, (void **)&t)))
        IMFDXGIBuffer_GetSubresourceIndex(on_card, &slice);
    FREE(on_card);
    if (!t)
        return NULL;
    for (i = 0; i < c->views; i++)
        if (c->view[i].t == t && c->view[i].slice == slice) {
            FREE(t);
            return c->view[i].v;
        }
    if (c->views == VIEWS)
        no_views(c);
    i = c->views++;
    c->view[i].t = t;
    c->view[i].slice = slice;
    d.Texture2DArray.MipLevels = d.Texture2DArray.ArraySize = 1;
    d.Texture2DArray.FirstArraySlice = slice;
    if (SUCCEEDED(ID3D11Device_CreateShaderResourceView(c->all->dev, (ID3D11Resource *)t, &d, &c->view[i].v[0]))) {
        d.Format = DXGI_FORMAT_R8G8_UNORM;
        if (SUCCEEDED(ID3D11Device_CreateShaderResourceView(c->all->dev, (ID3D11Resource *)t, &d, &c->view[i].v[1])))
            return c->view[i].v;
    }
    no_views(c);
    return NULL;
}

/* Media Foundation's threads use the same device, so all that a drawing needs is set each time, in one go. */
static void draw_colors(Clip *c, ID3D11ShaderResourceView **from)
{
    Clips *a = c->all;
    ID3D11DeviceContext *x = a->ctx;
    ID3D11ShaderResourceView *none[2] = { NULL, NULL };
    ID3D11RenderTargetView *nowhere = NULL;
    D3D11_VIEWPORT v = { 0 };
    v.Width = (float)c->w;
    v.Height = (float)c->h;
    v.MaxDepth = 1;
    ID3D11DeviceContext_UpdateSubresource(x, (ID3D11Resource *)a->colors, 0, NULL, c->colors, 0, 0);
    ID3D11DeviceContext_RSSetViewports(x, 1, &v);
    ID3D11DeviceContext_OMSetRenderTargets(x, 1, &c->to, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(x, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(x, a->vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(x, a->ps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(x, 0, 1, &a->colors);
    ID3D11DeviceContext_PSSetConstantBuffers(x, 0, 1, &a->colors);
    ID3D11DeviceContext_PSSetSamplers(x, 0, 1, &a->smooth);
    ID3D11DeviceContext_PSSetShaderResources(x, 0, 2, from);
    ID3D11DeviceContext_Draw(x, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(x, 0, 2, none);
    ID3D11DeviceContext_OMSetRenderTargets(x, 1, &nowhere, NULL);
}

static HRESULT draw(Clip *c, IMFSample *s)
{
    IMFMediaBuffer *b = NULL;
    HRESULT hr = IMFSample_GetBufferByIndex(s, 0, &b);
    if (FAILED(hr))
        return hr;
    if (c->on_card) {
        ID3D11ShaderResourceView **from = view_of(c, b);
        if (from)
            draw_colors(c, from);
        else
            hr = E_FAIL;
    } else {
        IMF2DBuffer *flat = NULL;
        BYTE *p = NULL;
        LONG pitch = 0;
        hr = IMFMediaBuffer_QueryInterface(b, &IID_IMF2DBuffer, (void **)&flat);
        if (SUCCEEDED(hr) && SUCCEEDED(hr = IMF2DBuffer_Lock2D(flat, &p, &pitch))) {
            D3D11_BOX all = { 0, 0, 0, c->w, c->h, 1 };
            if (pitch > 0 && c->full_w >= c->w + c->seen.left && c->full_h >= c->h + c->seen.top)
                ID3D11DeviceContext_UpdateSubresource(c->all->ctx, (ID3D11Resource *)c->own, 0, &all, p + c->seen.top * pitch + c->seen.left * 4, (UINT)pitch, 0);
            else
                hr = E_FAIL;
            IMF2DBuffer_Unlock2D(flat);
        }
        FREE(flat);
    }
    FREE(b);
    return hr;
}

static HRESULT put(Clip *c, IMFSample *s) /* the scene lends its picture for a moment */
{
    HRESULT hr;
    if (c->taken)
        IDXGIKeyedMutex_ReleaseSync(c->scene_lock, 0);
    gfx_handed_over(c->tex);
    c->taken = 0;
    hr = IDXGIKeyedMutex_AcquireSync(c->lock, 0, 2000);
    if (hr != S_OK)
        return E_FAIL;
    hr = draw(c, s);
    IDXGIKeyedMutex_ReleaseSync(c->lock, 0);
    c->taken = IDXGIKeyedMutex_AcquireSync(c->scene_lock, 0, 2000) == S_OK;
    return c->taken ? hr : E_FAIL;
}

int clip_show(Clip *c, double t, double rate, int exact)
{
    IMFSample *due = NULL;
    double due_at = 0;
    HRESULT hr = S_OK;
    int n = 0;
    (void)rate;
    (void)exact; /* it always is */
    if (t >= c->shown_at && c->shown_at >= 0 && (c->ended || (c->next && t < c->next_at)))
        return 1;
    if (t < c->shown_at || t > (c->next ? c->next_at : c->shown_at) + 2) /* back, or far ahead: from the nearest key frame */
        hr = go_to(c, t > 0 ? t : 0);
    if (SUCCEEDED(hr) && !c->next)
        hr = read_on(c);
    while (SUCCEEDED(hr) && c->next && (c->next_at <= t + 1e-4 || (!due && c->shown_at < 0)) && n++ < 3000) {
        FREE(due);
        due = c->next;
        due_at = c->next_at;
        c->next = NULL;
        hr = read_on(c);
    }
    if (SUCCEEDED(hr) && due && SUCCEEDED(hr = put(c, due)))
        c->shown_at = due_at < t ? due_at : t;
    FREE(due);
    return SUCCEEDED(hr);
}

static HRESULT open(Clip *c, Gfx *g, IStream *in, int on_card)
{
    IMFAttributes *how = NULL, *about = NULL;
    IMFByteStream *bytes = NULL;
    IMFMediaType *want = NULL;
    PROPVARIANT length = { 0 };
    LARGE_INTEGER start = { 0 };
    HRESULT hr = MFCreateAttributes(&how, 4);
    c->on_card = on_card;
    c->ended = 0;
    c->shown_at = -1;
    c->start = 0;
    IStream_Seek(in, start, STREAM_SEEK_SET, NULL);
    if (SUCCEEDED(hr) && on_card) {
        hr = IMFAttributes_SetUnknown(how, &MF_SOURCE_READER_D3D_MANAGER, (IUnknown *)c->all->manager);
        IMFAttributes_SetUINT32(how, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        IMFAttributes_SetUINT32(how, &MF_SOURCE_READER_D3D11_BIND_FLAGS, D3D11_BIND_SHADER_RESOURCE);
        IMFAttributes_SetUINT32(how, &MF_LOW_LATENCY, TRUE); /* few frames at a time: half the graphics memory (FINDINGS.md) */
    } else if (SUCCEEDED(hr)) {
        hr = IMFAttributes_SetUINT32(how, &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    }
    if (SUCCEEDED(hr))
        hr = MFCreateMFByteStreamOnStream(in, &bytes);
    if (SUCCEEDED(hr) && SUCCEEDED(IMFByteStream_QueryInterface(bytes, &IID_IMFAttributes, (void **)&about))) {
        IMFAttributes_SetString(about, &MF_BYTESTREAM_CONTENT_TYPE, L"video/mp4");
        FREE(about);
    }
    if (SUCCEEDED(hr))
        hr = c->all->reader(bytes, how, &c->rd);
    if (SUCCEEDED(hr)) {
        IMFSourceReader_SetStreamSelection(c->rd, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        hr = IMFSourceReader_SetStreamSelection(c->rd, STREAM, TRUE);
    }
    if (SUCCEEDED(hr))
        hr = MFCreateMediaType(&want);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(want, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(want, &MF_MT_SUBTYPE, on_card ? &MFVideoFormat_NV12 : &MFVideoFormat_RGB32);
        hr = IMFSourceReader_SetCurrentMediaType(c->rd, STREAM, NULL, want);
    }
    if (SUCCEEDED(hr))
        hr = kind(c, g);
    if (SUCCEEDED(hr) && SUCCEEDED(IMFSourceReader_GetPresentationAttribute(c->rd, (DWORD)MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &length)) && length.vt == VT_UI8)
        c->length = (double)length.uhVal.QuadPart / SECOND;
    if (SUCCEEDED(hr)) /* the first frame shows whether this way works */
        hr = read_on(c);
    if (SUCCEEDED(hr))
        hr = c->next ? put(c, c->next) : E_FAIL;
    if (SUCCEEDED(hr)) {
        c->shown_at = 0;
        c->start = c->next_at;
        FREE(c->next);
        hr = read_on(c);
    }
    FREE(want);
    FREE(bytes);
    FREE(how);
    if (FAILED(hr))
        no_reader(c);
    return hr;
}

void clips_rest(Clips *all, int every) { (void)all; (void)every; } /* they decode only what is asked for */

Clip *clip_open(Clips **all, Gfx *g, Bytes mp4, GfxTex **tex, uint32_t *w, uint32_t *h, double *length)
{
    Clip *c;
    IStream *m;
    HRESULT hr;
    if (!*all && (*all = shared(g)) == NULL)
        return NULL;
    c = nat_alloc(sizeof *c);
    m = memory_stream(mp4);
    if (!c || !m) {
        nat_free(c);
        if (m)
            IStream_Release(m);
        return NULL;
    }
    c->all = *all;
    hr = c->all->ps ? open(c, g, m, 1) : E_FAIL;
    if (FAILED(hr))
        hr = open(c, g, m, 0);
    IStream_Release(m);
    if (FAILED(hr)) {
        clip_close(c);
        return NULL;
    }
    *tex = c->tex;
    *w = c->w;
    *h = c->h;
    *length = c->length;
    return c;
}
