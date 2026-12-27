/* gfx.c - see gfx.h. */
#include "common.h"
#include "gfx.h"
#include <dxgi1_6.h>
#include "vs.h"
#include "ps_dim.h"
#include "ps_fade.h"

Gfx gfx;
Fit source_fit = FIT_COVER;
float source_dim;

/* Timestamp queries for gfx_time_*: a small ring, so results can be read a
   few frames later without stalling. Made once with the device. */
#define TIME_RING 4
static struct {
    ID3D11Query *disjoint, *start, *end;
    BOOL pending;
} times[TIME_RING];
static UINT time_next;
static BOOL time_open; /* begin was issued for times[time_next] */
float source_speed = 1.0f;
UINT source_fps = 30;
UINT source_breath = BREATH_CALM;
UINT source_look = LOOK_STUDIO;
BOOL source_ultra, source_sound, source_media, source_aloud, source_turn;
UINT source_w, source_h;

float phase_at(double t)
{
    double cyc = t / PERIOD_S;
    cyc -= (double)(LONGLONG)cyc;
    return (float)(cyc * 6.283185307179586);
}

float breath_at(double t, UINT rhythm)
{
    static const BYTE kSeconds[BREATHS][4] = {{5, 0, 5, 0}, {4, 4, 4, 4}, {4, 7, 8, 0}}; /* in, hold, out, hold */
    const BYTE *s = kSeconds[rhythm < BREATHS ? rhythm : BREATH_CALM];
    double all = s[0] + s[1] + s[2] + s[3];
    float x;
    t -= (double)(LONGLONG)(t / all) * all;
    if (t < s[0])
        x = (float)t / s[0];
    else if (t < s[0] + s[1])
        return 1.0f;
    else if (t < s[0] + s[1] + s[2])
        x = 1.0f - (float)(t - s[0] - s[1]) / s[2];
    else
        return 0.0f;
    return x * x * (3.0f - 2.0f * x); /* no sudden start or stop */
}

static IDXGIAdapter1 *card_by_preference(IDXGIFactory1 *f, DXGI_GPU_PREFERENCE want)
{
    IDXGIFactory6 *f6 = NULL;
    IDXGIAdapter1 *ad = NULL;
    if (SUCCEEDED(IDXGIFactory1_QueryInterface(f, &IID_IDXGIFactory6, (void **)&f6))) {
        IDXGIFactory6_EnumAdapterByGpuPreference(f6, 0, want, &IID_IDXGIAdapter1, (void **)&ad);
        RELEASE(f6);
    }
    return ad;
}

/* Pick the GPU that drives the primary monitor, so frames never cross
   between GPUs. CARD_SAVING picks the integrated one, CARD_FAST the fastest. */
static IDXGIAdapter1 *pick_adapter(Card card)
{
    IDXGIFactory1 *f = NULL;
    IDXGIAdapter1 *ad = NULL, *best = NULL;
    IDXGIOutput *out;
    DXGI_OUTPUT_DESC od;
    POINT origin = {0, 0};
    HMONITOR primary = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    UINT i, j;

    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f)))
        return NULL;
    if (card != CARD_SCREEN)
        best = card_by_preference(f, card == CARD_FAST ? DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE
                                                       : DXGI_GPU_PREFERENCE_MINIMUM_POWER);
    for (i = 0; !best && IDXGIFactory1_EnumAdapters1(f, i, &ad) == S_OK; i++) {
        for (j = 0; !best && IDXGIAdapter1_EnumOutputs(ad, j, &out) == S_OK; j++) {
            if (SUCCEEDED(IDXGIOutput_GetDesc(out, &od)) && od.Monitor == primary) {
                best = ad;
                ad = NULL;
            }
            RELEASE(out);
        }
        RELEASE(ad);
    }
    RELEASE(f);
    return best;
}

BOOL gfx_card(Card card, LUID *out)
{
    DXGI_ADAPTER_DESC1 d = {0};
    IDXGIAdapter1 *ad = pick_adapter(card);
    BOOL ok = ad && SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &d));
    *out = d.AdapterLuid;
    RELEASE(ad);
    return ok;
}

BOOL gfx_has_faster(void) { return gfx.dev && gfx.card != CARD_FAST && gfx_faster_than(&gfx.luid); }

BOOL gfx_faster_than(const LUID *card)
{
    IDXGIFactory1 *f = NULL;
    IDXGIAdapter1 *ad;
    DXGI_ADAPTER_DESC1 d;
    BOOL other = FALSE;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f)))
        return FALSE;
    ad = card_by_preference(f, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE);
    if (ad && SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &d)))
        other = !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && memcmp(&d.AdapterLuid, card, sizeof *card) != 0;
    RELEASE(ad);
    RELEASE(f);
    return other;
}

/* Testing aid: build with -DLW_FORCE_WARP=1 to skip the GPU entirely. */
#ifndef LW_FORCE_WARP
#define LW_FORCE_WARP 0
#endif

static HRESULT create_device(IDXGIAdapter *ad, D3D_DRIVER_TYPE type, ID3D11Device **dev, ID3D11DeviceContext **ctx)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    HRESULT hr = D3D11CreateDevice(ad, type, NULL, flags, levels, 3, D3D11_SDK_VERSION, dev, NULL, ctx);
    if (FAILED(hr)) /* no video support on this adapter: shaders and images still work */
        hr = D3D11CreateDevice(ad, type, NULL, flags & ~D3D11_CREATE_DEVICE_VIDEO_SUPPORT, levels, 3,
                               D3D11_SDK_VERSION, dev, NULL, ctx);
    return hr;
}

static HRESULT open_card(Card card, ID3D11Device **dev, ID3D11DeviceContext **ctx)
{
    IDXGIAdapter1 *pick = pick_adapter(card);
    HRESULT hr = create_device((IDXGIAdapter *)pick, pick ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, dev, ctx);
    RELEASE(pick);
    return hr;
}

/* Opening a card takes 60 to 400 ms. A change of card has it done by a thread, so the wallpaper goes on meanwhile. */
typedef struct {
    HANDLE thread;
    Card card;
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
} Early;
static Early *early;
static HANDLE early_last; /* the thread that closes the last one nobody needed */

static DWORD WINAPI early_open(void *p)
{
    Early *y = p;
    open_card(y->card, &y->dev, &y->ctx);
    return 0;
}

static DWORD WINAPI early_close(void *p)
{
    Early *y = p;
    if (y->thread) {
        WaitForSingleObject(y->thread, INFINITE);
        CloseHandle(y->thread);
    }
    RELEASE(y->ctx);
    RELEASE(y->dev);
    mem_free(y);
    return 0;
}

/* Not needed after all: closing it takes as long as opening it, so a thread does that too. */
void gfx_early_drop(void)
{
    HANDLE t;
    if (!early)
        return;
    t = CreateThread(NULL, 0, early_close, early, 0, NULL);
    if (!t)
        early_close(early);
    early = NULL;
    if (t && early_last)
        CloseHandle(early_last);
    if (t)
        early_last = t;
}

/* livewall ends: not while a driver is still at work. */
void gfx_early_end(void)
{
    gfx_early_drop();
    if (early_last)
        WaitForSingleObject(early_last, 2000);
}

void gfx_early(Card card)
{
    if (early && early->card == card)
        return;
    gfx_early_drop();
    early = LW_FORCE_WARP ? NULL : (Early *)mem_alloc(sizeof *early);
    if (!early)
        return;
    early->card = card;
    early->thread = CreateThread(NULL, 0, early_open, early, 0, NULL);
}

BOOL gfx_init(Card card)
{
    D3D11_BUFFER_DESC bd;
    D3D11_SAMPLER_DESC sd;
    D3D11_BLEND_DESC bl;
    IDXGIDevice1 *dd = NULL;
    IDXGIAdapter *ad = NULL;
    IDXGIAdapter1 *ad1 = NULL;
    DXGI_ADAPTER_DESC1 desc;
    HRESULT hr = E_FAIL;

    if (early && early->card == card && early->thread)
        WaitForSingleObject(early->thread, INFINITE);
    if (early && early->card == card && early->dev && ID3D11Device_GetDeviceRemovedReason(early->dev) == S_OK) {
        gfx.dev = early->dev;
        gfx.ctx = early->ctx;
        early->dev = NULL;
        early->ctx = NULL;
        hr = S_OK;
    }
    gfx_early_drop();
    if (!gfx.dev) {
        if (!LW_FORCE_WARP)
            hr = open_card(card, &gfx.dev, &gfx.ctx);
    }
    /* No GPU driver (some virtual machines, a broken or missing driver):
       Direct3D's own CPU renderer draws the same thing, just more slowly. */
    if (FAILED(hr))
        hr = create_device(NULL, D3D_DRIVER_TYPE_WARP, &gfx.dev, &gfx.ctx);
    if (FAILED(hr))
        return FALSE;

    /* Queue at most one frame, use the factory that owns the device, and
       note whether we ended up on a CPU renderer (WARP, or the
       "Microsoft Basic Render Driver" that Windows uses without a driver). */
    gfx.software = FALSE;
    gfx.card = card;
    memset(&gfx.luid, 0, sizeof gfx.luid);
    if (SUCCEEDED(ID3D11Device_QueryInterface(gfx.dev, &IID_IDXGIDevice1, (void **)&dd))) {
        IDXGIDevice1_SetMaximumFrameLatency(dd, 1);
        if (SUCCEEDED(IDXGIDevice1_GetAdapter(dd, &ad))) {
            IDXGIAdapter_GetParent(ad, &IID_IDXGIFactory2, (void **)&gfx.fac);
            if (SUCCEEDED(IDXGIAdapter_QueryInterface(ad, &IID_IDXGIAdapter1, (void **)&ad1)) &&
                SUCCEEDED(IDXGIAdapter1_GetDesc1(ad1, &desc))) {
                gfx.software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
                gfx.luid = desc.AdapterLuid;
            }
            RELEASE(ad1);
        }
        RELEASE(ad);
        RELEASE(dd);
    }
    if (gfx.software)
        log_line(L"no GPU driver available: drawing on the CPU (software rendering)");

    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = sizeof(FrameConsts);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    memset(&bl, 0, sizeof bl); /* dim pass: dst * (1 - alpha), keep dst alpha */
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    if (!gfx.fac ||
        FAILED(ID3D11Device_CreateVertexShader(gfx.dev, g_vs, sizeof g_vs, NULL, &gfx.vs)) ||
        FAILED(ID3D11Device_CreatePixelShader(gfx.dev, g_ps_dim, sizeof g_ps_dim, NULL, &gfx.ps_dim)) ||
        FAILED(ID3D11Device_CreatePixelShader(gfx.dev, g_ps_fade, sizeof g_ps_fade, NULL, &gfx.ps_fade)) ||
        FAILED(ID3D11Device_CreateBuffer(gfx.dev, &bd, NULL, &gfx.cb)) ||
        FAILED(ID3D11Device_CreateSamplerState(gfx.dev, &sd, &gfx.samp)) ||
        FAILED(ID3D11Device_CreateBlendState(gfx.dev, &bl, &gfx.blend))) {
        gfx_free();
        return FALSE;
    }

    { /* GPU timing for the speed guard; without it (unlikely) nothing is timed */
        D3D11_QUERY_DESC qd;
        UINT i;
        memset(&qd, 0, sizeof qd);
        for (i = 0; i < TIME_RING; i++) {
            qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            ID3D11Device_CreateQuery(gfx.dev, &qd, &times[i].disjoint);
            qd.Query = D3D11_QUERY_TIMESTAMP;
            ID3D11Device_CreateQuery(gfx.dev, &qd, &times[i].start);
            ID3D11Device_CreateQuery(gfx.dev, &qd, &times[i].end);
            times[i].pending = FALSE;
        }
        time_next = 0;
        time_open = FALSE;
        gfx.gpu_sum = 0;
        gfx.gpu_n = 0;
    }

    /* This pipeline state never changes, so bind it once. */
    ID3D11DeviceContext_IASetPrimitiveTopology(gfx.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, gfx.vs, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(gfx.ctx, 0, 1, &gfx.cb);
    ID3D11DeviceContext_PSSetSamplers(gfx.ctx, 0, 1, &gfx.samp);
    return TRUE;
}

void gfx_free(void)
{
    UINT i;
    gfx_detach();
    if (gfx.ctx)
        ID3D11DeviceContext_ClearState(gfx.ctx);
    for (i = 0; i < TIME_RING; i++) {
        RELEASE(times[i].disjoint);
        RELEASE(times[i].start);
        RELEASE(times[i].end);
        times[i].pending = FALSE;
    }
    time_open = FALSE;
    gfx_fade_free();
    RELEASE(gfx.ps_fade);
    RELEASE(gfx.blend);
    RELEASE(gfx.samp);
    RELEASE(gfx.cb);
    RELEASE(gfx.ps_dim);
    RELEASE(gfx.vs);
    RELEASE(gfx.fac);
    RELEASE(gfx.ctx);
    RELEASE(gfx.dev);
}

/* scale 0 means "Auto": as sharp as the screen, whatever its size (a stretched
   picture looks blurry). The engine's speed guard steps down a shader that is
   too heavy for the card. Two cases draw smaller and let the compositor scale:
   - software rendering, where every pixel costs CPU (1080p -> 640x360);
   - a desktop wider than the largest picture a card can hold. */
#define AUTO_MAX_PIXELS_SOFTWARE (640u * 360u)
static UINT pick_scale(UINT w, UINT h, UINT scale)
{
    UINT ease = gfx.ease > 1 ? gfx.ease : 1; /* the speed guard's extra step */
    if (!scale) {
        scale = 1;
        while (scale < 4 && ((gfx.software && (ULONGLONG)(w / scale) * (h / scale) > AUTO_MAX_PIXELS_SOFTWARE) ||
                             max(w, h) / scale >= D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION))
            scale++;
    }
    scale *= ease;
    return scale > 8 ? 8 : scale;
}

static void set_sizes(UINT w, UINT h, UINT scale)
{
    gfx.ww = w;
    gfx.wh = h;
    gfx.scale = pick_scale(w, h, scale);
    gfx.bw = max(1, (w + gfx.scale - 1) / gfx.scale);
    gfx.bh = max(1, (h + gfx.scale - 1) / gfx.scale);
    if (gfx.fix_w && gfx.fix_h) { /* the source asked for its own size (gfx_content_size) */
        gfx.bw = min(gfx.fix_w, w);
        gfx.bh = min(gfx.fix_h, h);
    }
}

static BOOL make_views(void)
{
    if (FAILED(IDXGISwapChain1_GetBuffer(gfx.sc, 0, &IID_ID3D11Texture2D, (void **)&gfx.backbuf)))
        return FALSE;
    return SUCCEEDED(ID3D11Device_CreateRenderTargetView(gfx.dev, (ID3D11Resource *)gfx.backbuf, NULL, &gfx.rtv));
}

BOOL gfx_attach(HWND wnd, UINT w, UINT h, UINT scale)
{
    DXGI_SWAP_CHAIN_DESC1 d;
    set_sizes(w, h, scale);
    memset(&d, 0, sizeof d);
    d.Width = gfx.bw;
    d.Height = gfx.bh;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.Scaling = DXGI_SCALING_STRETCH; /* the compositor upscales reduced-resolution shaders for free */
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    if (FAILED(IDXGIFactory2_CreateSwapChainForHwnd(gfx.fac, (IUnknown *)gfx.dev, wnd, &d, NULL, NULL, &gfx.sc)) ||
        !make_views()) {
        gfx_detach();
        return FALSE;
    }
    IDXGIFactory2_MakeWindowAssociation(gfx.fac, wnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
    return TRUE;
}

BOOL gfx_adapter(LUID *out)
{
    IDXGIDevice *dd = NULL;
    IDXGIAdapter *ad = NULL;
    DXGI_ADAPTER_DESC d;
    BOOL ok;
    memset(&d, 0, sizeof d);
    ok = SUCCEEDED(ID3D11Device_QueryInterface(gfx.dev, &IID_IDXGIDevice, (void **)&dd)) &&
              SUCCEEDED(IDXGIDevice_GetAdapter(dd, &ad)) && SUCCEEDED(IDXGIAdapter_GetDesc(ad, &d));
    RELEASE(ad);
    RELEASE(dd);
    if (ok)
        *out = d.AdapterLuid;
    return ok;
}

void gfx_unbind(void)
{
    if (gfx.ctx)
        ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 0, NULL, NULL);
}

void gfx_give_back(void)
{
    static const D3D11_QUERY_DESC kDone = {D3D11_QUERY_EVENT, 0};
    ID3D11Query *q = NULL;
    IDXGIDevice3 *d = NULL;
    BOOL done;
    UINT i;
    DWORD t;
    if (!gfx.dev || FAILED(ID3D11Device_CreateQuery(gfx.dev, &kDone, &q)))
        return;
    for (i = 0; i < 4; i++) { /* the driver looks at what it can free once per finished batch */
        ID3D11DeviceContext_End(gfx.ctx, (ID3D11Asynchronous *)q);
        ID3D11DeviceContext_Flush(gfx.ctx);
        t = GetTickCount();
        while (ID3D11DeviceContext_GetData(gfx.ctx, (ID3D11Asynchronous *)q, &done, sizeof done, 0) == S_FALSE &&
               GetTickCount() - t < 1000)
            Sleep(1);
    }
    RELEASE(q);
    if (SUCCEEDED(ID3D11Device_QueryInterface(gfx.dev, &IID_IDXGIDevice3, (void **)&d))) {
        IDXGIDevice3_Trim(d);
        RELEASE(d);
    }
}

void gfx_detach(void)
{
    gfx_unbind();
    if (gfx.ctx)
        ID3D11DeviceContext_Flush(gfx.ctx);
    if (gfx.sc) { /* views we created for a swap chain; preview targets clean up themselves */
        RELEASE(gfx.rtv);
        RELEASE(gfx.backbuf);
        RELEASE(gfx.sc);
    }
}

BOOL gfx_resize(UINT w, UINT h, UINT scale)
{
    UINT bw = gfx.bw, bh = gfx.bh;
    if (!gfx.sc)
        return FALSE;
    set_sizes(w, h, scale);
    if (gfx.backbuf && gfx.bw == bw && gfx.bh == bh)
        return TRUE; /* same buffer: nothing to rebuild */
    gfx_unbind();
    RELEASE(gfx.rtv);
    RELEASE(gfx.backbuf);
    return SUCCEEDED(IDXGISwapChain1_ResizeBuffers(gfx.sc, 0, gfx.bw, gfx.bh, DXGI_FORMAT_UNKNOWN, 0)) &&
           make_views();
}

/* Asked again whenever the window is made, moved or resized, never per frame. */
void gfx_screens(HWND wnd)
{
    static Screen all[SCREEN_MAX];
    POINT at = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN)};
    RECT win;
    int i, n = screens_list(all, SCREEN_MAX);
    if (wnd)
        GetWindowRect(wnd, &win);
    else
        SetRect(&win, at.x, at.y, at.x + GetSystemMetrics(SM_CXVIRTUALSCREEN), at.y + GetSystemMetrics(SM_CYVIRTUALSCREEN));
    gfx.parts = 0;
    for (i = 0; i < n; i++) {
        RECT both;
        if (!IntersectRect(&both, &all[i].rc, &win))
            continue;
        gfx.part[gfx.parts] = all[i].rc;
        OffsetRect(&gfx.part[gfx.parts++], -win.left, -win.top);
    }
    if (gfx.parts < 2)
        gfx.parts = 0;
}

/* Content of cw x ch (a video) that the fit mode would stretch up to fill
   the screen gets a back buffer at its own size instead: the compositor
   stretches it for free, as it does for half-resolution shaders, and every
   frame is converted and presented at the smaller size. Content as big as
   the screen or bigger keeps the full-size buffer. 0 x 0 forgets it (the
   next gfx_resize goes back to the window size). */
void gfx_content(UINT cw, UINT ch, UINT *w, UINT *h)
{
    float sx, sy;
    UINT fw = 0, fh = 0;
    if (cw && ch && gfx.ww && gfx.wh) {
        sx = (float)gfx.ww / (float)cw; /* screen pixels per content pixel */
        sy = (float)gfx.wh / (float)ch;
        if (source_fit != FIT_STRETCH) /* cover and contain keep the shape: one scale */
            sx = sy = source_fit == FIT_COVER ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
        fw = sx > 1.0f ? (UINT)((float)gfx.ww / sx + 0.5f) : gfx.ww;
        fh = sy > 1.0f ? (UINT)((float)gfx.wh / sy + 0.5f) : gfx.wh;
        if (fw >= gfx.ww && fh >= gfx.wh)
            fw = fh = 0; /* not smaller: the normal size */
    }
    *w = fw;
    *h = fh;
}

BOOL gfx_content_size(UINT cw, UINT ch)
{
    UINT fw, fh;
    gfx_content(cw, ch, &fw, &fh);
    if (fw == gfx.fix_w && fh == gfx.fix_h)
        return TRUE;
    gfx.fix_w = fw;
    gfx.fix_h = fh;
    return !gfx.sc || gfx_resize(gfx.ww, gfx.wh, 1); /* only full-resolution sources use this */
}

void gfx_consts(FrameConsts *c, const FrameInfo *f)
{
    double t = f->time;
    memset(c, 0, sizeof *c);
    t -= (double)(LONGLONG)(t / 86400.0) * 86400.0; /* keep float precision: wrap daily */
    c->res[0] = (float)gfx.bw;
    c->res[1] = (float)gfx.bh;
    c->phase = f->phase;
    c->dim = source_dim; /* the shader applies brightness, so gfx_dim can skip its pass */
    if (source_dim > 0.002f)
        gfx.dimmed = TRUE;
    c->time = (float)t;
    c->breath = breath_at(f->time, source_breath);
    c->mouse[0] = f->mouse[0];
    c->mouse[1] = f->mouse[1];
    c->click[0] = f->click[0];
    c->click[1] = f->click[1];
    c->click_age = f->click_age;
    c->mouse_on = f->mouse_on;
    c->fit[0] = c->fit[1] = 1.0f;
}

/* UV scale/offset so content of size cw x ch covers, fits inside, or is
   stretched over the back buffer. Contain leaves uv outside 0..1 (black). */
void gfx_fit(UINT cw, UINT ch, Fit fit, float o[4])
{
    float tw = (float)gfx.bw, th = (float)gfx.bh, sx, sy, s;
    o[0] = o[1] = 1.0f;
    o[2] = o[3] = 0.0f;
    if (fit == FIT_STRETCH || !cw || !ch)
        return;
    sx = tw / (float)cw;
    sy = th / (float)ch;
    s = fit == FIT_COVER ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
    o[0] = tw / ((float)cw * s);
    o[1] = th / ((float)ch * s);
    o[2] = (1.0f - o[0]) * 0.5f;
    o[3] = (1.0f - o[1]) * 0.5f;
}

void gfx_draw(ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, const FrameConsts *c)
{
    gfx_draw_in(ps, srv, c, 0, 0, (float)gfx.bw, (float)gfx.bh);
}

void gfx_draw_in(ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, const FrameConsts *c, float x, float y,
                 float w, float h)
{
    D3D11_VIEWPORT vp;
    vp.TopLeftX = x;
    vp.TopLeftY = y;
    vp.Width = w;
    vp.Height = h;
    vp.MinDepth = 0;
    vp.MaxDepth = 1;
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)gfx.cb, 0, NULL, c, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &gfx.rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(gfx.ctx, 1, &vp);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 0, 1, &srv);
    ID3D11DeviceContext_Draw(gfx.ctx, 3, 0);
}

void gfx_dim(float amount)
{
    static const float factor[4] = {0, 0, 0, 0};
    FrameConsts c;
    if (amount <= 0.002f || !gfx.rtv || gfx.dimmed)
        return; /* nothing to do, or the shader already did it (only video needs this pass) */
    memset(&c, 0, sizeof c);
    c.res[0] = (float)gfx.bw;
    c.res[1] = (float)gfx.bh;
    c.dim = amount > 1.0f ? 1.0f : amount;
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, gfx.blend, factor, 0xFFFFFFFF);
    gfx_draw(gfx.ps_dim, NULL, &c);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, NULL, factor, 0xFFFFFFFF);
}

void gfx_clear(void)
{
    static const float black[4] = {0, 0, 0, 1};
    if (gfx.rtv)
        ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, gfx.rtv, black);
}

/* One texture the size of the back buffer, made at a change and freed when
   the fade ends: nothing is kept or allocated while a wallpaper plays. */
BOOL gfx_fade_save(void)
{
    D3D11_TEXTURE2D_DESC d;
    ID3D11Texture2D *t = NULL;
    gfx_fade_free();
    if (!gfx.backbuf)
        return FALSE;
    ID3D11Texture2D_GetDesc(gfx.backbuf, &d);
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    d.CPUAccessFlags = 0;
    d.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &t)))
        return FALSE;
    gfx_unbind();
    ID3D11DeviceContext_CopyResource(gfx.ctx, (ID3D11Resource *)t, (ID3D11Resource *)gfx.backbuf);
    if (FAILED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)t, NULL, &gfx.fade)))
        gfx.fade = NULL;
    RELEASE(t); /* the view keeps it */
    return gfx.fade != NULL;
}

void gfx_fade_draw(float opacity)
{
    static const float factor[4] = {0, 0, 0, 0};
    static ID3D11ShaderResourceView *const none = NULL;
    FrameConsts c;
    if (!gfx.fade || !gfx.rtv || opacity <= 0.0f)
        return;
    memset(&c, 0, sizeof c);
    c.res[0] = (float)gfx.bw;
    c.res[1] = (float)gfx.bh;
    c.dim = opacity > 1.0f ? 1.0f : opacity;
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, gfx.blend, factor, 0xFFFFFFFF);
    gfx_draw(gfx.ps_fade, gfx.fade, &c);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, NULL, factor, 0xFFFFFFFF);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 0, 1, &none);
}

void gfx_fade_free(void) { RELEASE(gfx.fade); }

BYTE *gfx_fade_lift(UINT *w, UINT *h)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11Resource *from = NULL;
    ID3D11Texture2D *t = NULL;
    BYTE *px = NULL;
    UINT y;
    if (!gfx.fade)
        return NULL;
    ID3D11ShaderResourceView_GetResource(gfx.fade, &from);
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)from, &d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &t))) {
        ID3D11DeviceContext_CopyResource(gfx.ctx, (ID3D11Resource *)t, from);
        if (SUCCEEDED(ID3D11DeviceContext_Map(gfx.ctx, (ID3D11Resource *)t, 0, D3D11_MAP_READ, 0, &m))) {
            px = (BYTE *)mem_alloc((SIZE_T)d.Width * d.Height * 4);
            for (y = 0; px && y < d.Height; y++)
                memcpy(px + (SIZE_T)y * d.Width * 4, (BYTE *)m.pData + (SIZE_T)y * m.RowPitch, d.Width * 4);
            ID3D11DeviceContext_Unmap(gfx.ctx, (ID3D11Resource *)t, 0);
        }
    }
    RELEASE(t);
    RELEASE(from);
    *w = d.Width;
    *h = d.Height;
    return px;
}

void gfx_fade_put(const BYTE *px, UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_SUBRESOURCE_DATA s;
    ID3D11Texture2D *t = NULL;
    gfx_fade_free();
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; /* the back buffer's */
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    s.pSysMem = px;
    s.SysMemPitch = w * 4;
    s.SysMemSlicePitch = 0;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, &s, &t)) &&
        FAILED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)t, NULL, &gfx.fade)))
        gfx.fade = NULL;
    RELEASE(t);
}

#ifdef LW_TEST_FADE
/* Test builds only: the back buffer as it is now into dst (cap bytes), BGRA. */
BOOL gfx_test_grab(BYTE *dst, SIZE_T cap, UINT *w, UINT *h)
{
    static ID3D11Texture2D *t;
    static UINT tw, th;
    static ID3D11Device *on;
    D3D11_TEXTURE2D_DESC d;
    D3D11_MAPPED_SUBRESOURCE m;
    UINT y;
    if (!gfx.backbuf)
        return FALSE;
    ID3D11Texture2D_GetDesc(gfx.backbuf, &d);
    *w = d.Width;
    *h = d.Height;
    if (!dst || (SIZE_T)d.Width * d.Height * 4 > cap)
        return FALSE;
    if (!t || on != gfx.dev || tw != d.Width || th != d.Height) {
        RELEASE(t);
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        d.MiscFlags = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &t)))
            return FALSE;
        on = gfx.dev;
        tw = d.Width;
        th = d.Height;
    }
    ID3D11DeviceContext_CopyResource(gfx.ctx, (ID3D11Resource *)t, (ID3D11Resource *)gfx.backbuf);
    if (FAILED(ID3D11DeviceContext_Map(gfx.ctx, (ID3D11Resource *)t, 0, D3D11_MAP_READ, 0, &m)))
        return FALSE;
    for (y = 0; y < th; y++)
        memcpy(dst + (SIZE_T)y * tw * 4, (BYTE *)m.pData + (SIZE_T)y * m.RowPitch, tw * 4);
    ID3D11DeviceContext_Unmap(gfx.ctx, (ID3D11Resource *)t, 0);
    return TRUE;
}
#endif

HRESULT gfx_present(void) { return gfx.sc ? IDXGISwapChain1_Present(gfx.sc, 0, 0) : E_FAIL; }

/* Collects the frames the GPU has finished, without waiting. */
static void time_collect(void)
{
    UINT i;
    for (i = 0; i < TIME_RING; i++) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 t0, t1;
        if (!times[i].pending)
            continue;
        if (ID3D11DeviceContext_GetData(gfx.ctx, (ID3D11Asynchronous *)times[i].disjoint, &dj, sizeof dj,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
            continue; /* not done yet */
        /* On a busy card the two times can come after the rest: they are asked for again then. */
        if (ID3D11DeviceContext_GetData(gfx.ctx, (ID3D11Asynchronous *)times[i].start, &t0, sizeof t0,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            ID3D11DeviceContext_GetData(gfx.ctx, (ID3D11Asynchronous *)times[i].end, &t1, sizeof t1,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
            continue;
        times[i].pending = FALSE;
        if (dj.Disjoint || !dj.Frequency || t1 < t0)
            continue; /* the GPU clock changed mid-frame: skip this one */
        gfx.gpu_sum += (double)(t1 - t0) / (double)dj.Frequency;
        gfx.gpu_n++;
    }
}

void gfx_time_begin(void)
{
    if (!gfx.ctx || !times[0].end)
        return;
    time_collect();
    time_open = !times[time_next].pending;
    if (time_open) {
        ID3D11DeviceContext_Begin(gfx.ctx, (ID3D11Asynchronous *)times[time_next].disjoint);
        ID3D11DeviceContext_End(gfx.ctx, (ID3D11Asynchronous *)times[time_next].start);
    }
}

void gfx_time_end(void)
{
    if (!time_open)
        return;
    ID3D11DeviceContext_End(gfx.ctx, (ID3D11Asynchronous *)times[time_next].end);
    ID3D11DeviceContext_End(gfx.ctx, (ID3D11Asynchronous *)times[time_next].disjoint);
    times[time_next].pending = TRUE;
    time_next = (time_next + 1) % TIME_RING;
    time_open = FALSE;
}
