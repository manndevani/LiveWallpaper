/* room.c - see room.h. */
#include "room.h"
#include "rooms.h"
#include "scenepack.h"
#ifdef _WIN32
#include <wincodec.h>
#endif
#include "ps_settle.h"

#define DEF(n) {{ROOM##n##_EYE}, {ROOM##n##_AT}, ROOM##n##_ZOOM, {ROOM##n##_SUN}, ROOM##n##_SOFT, {ROOM##n##_BEAM}, {ROOM##n##_BASE}, {ROOM##n##_FITS}}
const RoomDef kRoom[ROOMS] = {DEF(0), DEF(1), DEF(2), DEF(3), DEF(4), DEF(5), DEF(6), DEF(7), DEF(8), DEF(9), DEF(10), DEF(11)};

/* The picture of its light, as tools/stage/bake.js lays it out. */
#define LIGHT_W ROOM_LIGHT_W
#define LIGHT_H 432
#define ALL_H ROOM_LIGHT_H
#define LIGHT_BYTES ROOM_LIGHT_BYTES
#define AROUND_W 256
#define AROUND_H 128
#define BLUR_W 64
#define BLUR_H 32
#define BLURS 5

#define TIMES 64       /* so many pictures are added up: the soft edge of the sun, and smooth edges */
#define FIRST_TIMES 8  /* ROOM_EARLY shows it after so many, and each time there are twice as many */
#define APART 11       /* and takes them in this order, every 11th: so the first few are spread out too */
#define SUN_TIMES 256
#define SUN_SIDE 256
#define STRIP 135      /* they are drawn so many rows at a time, so that the desktop can draw in between */
#define BITE_MOST 64   /* so many strips at a time at most, while the engine waits, */
#define BITE_MS 20     /* and about so long */

enum { WHAT_VIEW, WHAT_FAR, WHAT_SHAPE, WHAT_SUN }; /* as in rooms.hlsl */
typedef struct {
    RoomRays rays;
    float lit_mid[4], lit_x[4], lit_y[4], step[4];
} RoomConsts;

static struct {
    int nr; /* + 1; 0: none */
    ID3D11PixelShader *ps, *settle;
    ID3D11Buffer *cb;
    ID3D11BlendState *add;
    ID3D11RasterizerState *strips;
    ID3D11ShaderResourceView *light, *shape, *around, *blurred;
    float full;                /* 255 in light's picture is this much of 255 in the others */
} rm;

BOOL picture_target(UINT w, UINT h, DXGI_FORMAT f, UINT levels, ID3D11RenderTargetView **rtv, ID3D11ShaderResourceView **s)
{
    D3D11_TEXTURE2D_DESC d;
    ID3D11Texture2D *t = NULL;
    BOOL ok;
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.MipLevels = levels;
    d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = f;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = levels == 1 ? 0 : D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &t)) &&
         SUCCEEDED(ID3D11Device_CreateRenderTargetView(gfx.dev, (ID3D11Resource *)t, NULL, rtv)) &&
         SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)t, NULL, s));
    RELEASE(t);
    return ok;
}

static BOOL target(UINT w, UINT h, DXGI_FORMAT f, ID3D11RenderTargetView **rtv, ID3D11ShaderResourceView **s)
{
    return picture_target(w, h, f, 1, rtv, s);
}

/* n pictures of w x h, `apart` bytes from one to the next. */
static BOOL fixed(const BYTE *px, UINT w, UINT h, UINT n, UINT apart, ID3D11ShaderResourceView **s)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_SUBRESOURCE_DATA in[BLURS];
    ID3D11Texture2D *t = NULL;
    BOOL ok;
    UINT i;
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.ArraySize = n;
    d.MipLevels = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    for (i = 0; i < n; i++) {
        in[i].pSysMem = px + (SIZE_T)i * apart;
        in[i].SysMemPitch = LIGHT_W * 4;
        in[i].SysMemSlicePitch = 0;
    }
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, in, &t)) &&
         SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)t, NULL, s));
    RELEASE(t);
    return ok;
}

#ifdef _WIN32
/* The picture that comes with livewall (livewall.rc). */
BOOL room_unpack(int nr, BYTE *px)
{
    WCHAR name[16];
    HRSRC res;
    HGLOBAL mem;
    IWICImagingFactory *wic = NULL;
    IWICStream *st = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *c = NULL;
    UINT w = 0, h = 0;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), hr = E_FAIL;
    wsprintfW(name, L"ROOM%d", nr);
    res = FindResourceW(NULL, name, MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    mem = res ? LoadResource(NULL, res) : NULL;
    if (mem)
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateStream(wic, &st);
    if (SUCCEEDED(hr))
        hr = IWICStream_InitializeFromMemory(st, (BYTE *)LockResource(mem), SizeofResource(NULL, res));
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateDecoderFromStream(wic, (IStream *)st, NULL, WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr))
        hr = IWICBitmapDecoder_GetFrame(dec, 0, &fr);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateFormatConverter(wic, &c);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_Initialize(c, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                            NULL, 0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_GetSize(c, &w, &h);
    if (SUCCEEDED(hr))
        hr = w == LIGHT_W && h == ALL_H ? IWICFormatConverter_CopyPixels(c, NULL, LIGHT_W * 4, LIGHT_BYTES, px) : E_FAIL;
    RELEASE(c);
    RELEASE(fr);
    RELEASE(dec);
    RELEASE(st);
    RELEASE(wic);
    if (SUCCEEDED(com))
        CoUninitialize();
    return SUCCEEDED(hr);
}
#endif

/* One pass of the room's program over rows y0..y1 of the picture that is drawn into. */
static void pass(RoomConsts *c, int what, UINT time, UINT times, UINT w, UINT h, UINT y0, UINT y1)
{
    D3D11_VIEWPORT vp;
    D3D11_RECT r;
    c->step[0] = (float)what;
    c->step[1] = (float)time;
    c->step[2] = (float)times;
    c->step[3] = (float)h;
    c->lit_mid[3] = rm.full;
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)rm.cb, 0, NULL, c, 0, 0);
    memset(&vp, 0, sizeof vp);
    vp.Width = (float)w;
    vp.Height = (float)h;
    vp.MaxDepth = 1;
    r.left = 0;
    r.right = (LONG)w;
    r.top = (LONG)y0;
    r.bottom = (LONG)y1;
    ID3D11DeviceContext_RSSetViewports(gfx.ctx, 1, &vp);
    ID3D11DeviceContext_RSSetScissorRects(gfx.ctx, 1, &r);
    ID3D11DeviceContext_Draw(gfx.ctx, 3, 0);
}

/* The room's program is next, into these; new: they are empty yet. */
static void begin(ID3D11RenderTargetView *a, ID3D11RenderTargetView *b, BOOL new)
{
    static const float kNone[4] = {0, 0, 0, 0};
    ID3D11RenderTargetView *to[2];
    ID3D11ShaderResourceView *in[2];
    to[0] = a, to[1] = b;
    in[0] = rm.light, in[1] = b ? rm.shape : NULL;
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, b ? 2 : 1, to, NULL);
    if (new)
        ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, a, kNone);
    if (new && b)
        ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, b, kNone);
    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(gfx.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, gfx.vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, rm.ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(gfx.ctx, 3, 1, &rm.cb);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 2, in);
    ID3D11DeviceContext_RSSetState(gfx.ctx, rm.strips);
}

static void end(void)
{
    static ID3D11ShaderResourceView *none[2];
    static const float kNone[4] = {0, 0, 0, 0};
    gfx_unbind();
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 2, none);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, NULL, kNone, 0xFFFFFFFF);
    ID3D11DeviceContext_RSSetState(gfx.ctx, NULL);
}

void room_close(void)
{
    RELEASE(rm.ps);
    RELEASE(rm.settle);
    RELEASE(rm.cb);
    RELEASE(rm.add);
    RELEASE(rm.light);
    RELEASE(rm.shape);
    RELEASE(rm.around);
    RELEASE(rm.blurred);
    RELEASE(rm.strips);
    memset(&rm, 0, sizeof rm);
}

BOOL room_open(int nr)
{
    static RoomConsts c;
    D3D11_BUFFER_DESC bd;
    D3D11_BLEND_DESC b;
    D3D11_RASTERIZER_DESC r;
    ID3D11RenderTargetView *rtv = NULL;
    BYTE *px, *ps;
    DWORD size = 0;
    WCHAR name[16];
    BOOL ok;
    if (rm.nr == nr + 1)
        return TRUE;
    room_close();
    px = (BYTE *)mem_alloc(LIGHT_BYTES);
    if (!px || !room_unpack(nr, px)) {
        mem_free(px);
        return FALSE;
    }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = sizeof(RoomConsts);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    memset(&b, 0, sizeof b);
    b.RenderTarget[0].BlendEnable = TRUE;
    b.RenderTarget[0].SrcBlend = b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    b.RenderTarget[0].DestBlend = b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    b.RenderTarget[0].BlendOp = b.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    memset(&r, 0, sizeof r);
    r.FillMode = D3D11_FILL_SOLID;
    r.CullMode = D3D11_CULL_NONE;
    r.ScissorEnable = r.DepthClipEnable = TRUE;
    rm.full = px[((LIGHT_H + BLUR_H * 2 + BLUR_H / 2) * LIGHT_W + AROUND_W + BLUR_W / 2) * 4] / 255.0f;
    wsprintfW(name, L"room%d.cso", nr);
    ps = pack_file(L"ROOMPS", name, &size);
    ok = ps && SUCCEEDED(ID3D11Device_CreatePixelShader(gfx.dev, ps, size, NULL, &rm.ps)) &&
         SUCCEEDED(ID3D11Device_CreatePixelShader(gfx.dev, g_ps_settle, sizeof g_ps_settle, NULL, &rm.settle)) &&
         SUCCEEDED(ID3D11Device_CreateBuffer(gfx.dev, &bd, NULL, &rm.cb)) &&
         SUCCEEDED(ID3D11Device_CreateBlendState(gfx.dev, &b, &rm.add)) &&
         SUCCEEDED(ID3D11Device_CreateRasterizerState(gfx.dev, &r, &rm.strips)) &&
         fixed(px, LIGHT_W, LIGHT_H, 1, 0, &rm.light) &&
         fixed(px + LIGHT_H * LIGHT_W * 4, AROUND_W, AROUND_H, 1, 0, &rm.around) &&
         fixed(px + (LIGHT_H * LIGHT_W + AROUND_W) * 4, BLUR_W, BLUR_H, BLURS, BLUR_W * 4, &rm.blurred) &&
         target(LIGHT_W, LIGHT_H, DXGI_FORMAT_R16G16B16A16_FLOAT, &rtv, &rm.shape);
    mem_free(ps);
    mem_free(px);
    if (ok) {
        begin(rtv, NULL, TRUE);
        memset(&c, 0, sizeof c);
        pass(&c, WHAT_SHAPE, 0, 1, LIGHT_W, LIGHT_H, 0, LIGHT_H);
        end();
        rm.nr = nr + 1;
    } else {
        room_close();
    }
    RELEASE(rtv);
    return ok;
}

/* `times` pictures into a (and b), added up: the strips from..to of all of them. apart: picture i is number i * apart. */
static UINT strips(UINT times, UINT h) { return times * ((h + STRIP - 1) / STRIP); }
static void add_up(RoomConsts *c, int what, UINT times, UINT w, UINT h, ID3D11RenderTargetView *a, ID3D11RenderTargetView *b,
                   UINT from, UINT to, UINT apart)
{
    static const float kNone[4] = {0, 0, 0, 0};
    UINT i, high = strips(1, h);
    begin(a, b, !from);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, rm.add, kNone, 0xFFFFFFFF);
    for (i = from; i < to; i++) {
        UINT y = i % high * STRIP;
        pass(c, what, i / high * apart % times, times, w, h, y, min(y + STRIP, h));
        if (high > 1)
            ID3D11DeviceContext_Flush(gfx.ctx);
    }
    end();
}

void room_view_free(RoomView *o)
{
    RELEASE(o->rest);
    RELEASE(o->sun);
    RELEASE(o->far_);
    RELEASE(o->sum_to[0]);
    RELEASE(o->sum_to[1]);
    RELEASE(o->sum[0]);
    RELEASE(o->sum[1]);
    RELEASE(o->mark);
}

/* How many strips the card gets now, so that it is about done at the next call. 0: it is still busy. */
static UINT next_bite(RoomView *o)
{
    LARGE_INTEGER now, q;
    if (o->done && ID3D11DeviceContext_GetData(gfx.ctx, (ID3D11Asynchronous *)o->mark, NULL, 0, 0) == S_FALSE)
        return 0;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&q);
    if (o->done) {
        UINT ms = (UINT)((now.QuadPart - o->given) * 1000 / q.QuadPart);
        /* With a low frame limit the calls are further apart than BITE_MS however little the card had to do. */
        o->gap = min(o->gap, ms);
        o->bite = ms < max(BITE_MS, o->gap + BITE_MS / 2) ? min(o->bite * 2, BITE_MOST) : ms > BITE_MS * 2 ? max(o->bite / 2, o->least) : o->bite;
    }
    o->given = now.QuadPart;
    return o->bite;
}

RoomState room_view(RoomView *o, UINT w, UINT h, const RoomRays *rays, RoomHow how)
{
    static RoomConsts c;
    static ID3D11ShaderResourceView *none[2];
    ID3D11RenderTargetView *to[2] = {NULL, NULL}, *far_ = NULL;
    D3D11_QUERY_DESC qd = {D3D11_QUERY_EVENT, 0};
    D3D11_VIEWPORT vp;
    UINT all = strips(TIMES, h), goal, n;
    BOOL ok, last;
    if (!rm.nr)
        return ROOM_FAILED;
    if (!o->mark) {
        o->rays = *rays;
        o->bite = o->least = 1;
        o->gap = ~0u;
        o->done = 0;
        o->shows = how == ROOM_EARLY ? FIRST_TIMES : TIMES;
        if (!target(w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, &o->sum_to[0], &o->sum[0]) ||
            !target(w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, &o->sum_to[1], &o->sum[1]) ||
            FAILED(ID3D11Device_CreateQuery(gfx.dev, &qd, &o->mark))) {
            room_view_free(o);
            return ROOM_FAILED;
        }
    }
    memset(&c, 0, sizeof c);
    c.rays = o->rays;
    goal = strips(o->shows, h);
    last = goal == all;
    if (o->done < goal) {
        n = how == ROOM_ALL ? all : next_bite(o);
        if (!n)
            return ROOM_WAIT;
        n = min(n, goal - o->done);
        add_up(&c, WHAT_VIEW, TIMES, w, h, o->sum_to[0], o->sum_to[1], o->done, o->done + n,
               how == ROOM_EARLY ? APART : 1);
        o->done += n;
        ID3D11DeviceContext_End(gfx.ctx, (ID3D11Asynchronous *)o->mark);
        if (how != ROOM_ALL) {
            ID3D11DeviceContext_Flush(gfx.ctx);
            return ROOM_WAIT;
        }
    } else if (ID3D11DeviceContext_GetData(gfx.ctx, (ID3D11Asynchronous *)o->mark, NULL, 0, 0) == S_FALSE) {
        return ROOM_WAIT;
    }
    RELEASE(o->rest); /* the ones before, grainier */
    RELEASE(o->sun);
    RELEASE(o->far_);
    ok = target(w, h, DXGI_FORMAT_R10G10B10A2_UNORM, &to[0], &o->rest) &&
         target(w, h, DXGI_FORMAT_R10G10B10A2_UNORM, &to[1], &o->sun) && target(w, h, DXGI_FORMAT_R32_FLOAT, &far_, &o->far_);
    if (ok) {
        begin(far_, NULL, TRUE);
        pass(&c, WHAT_FAR, 0, 1, w, h, 0, h);
        end();
        c.step[0] = (float)TIMES / o->shows;
        ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)rm.cb, 0, NULL, &c, 0, 0);
        ID3D11DeviceContext_PSSetConstantBuffers(gfx.ctx, 3, 1, &rm.cb);
        ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 2, to, NULL);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 2, o->sum);
        ID3D11DeviceContext_PSSetShader(gfx.ctx, rm.settle, NULL, 0);
        memset(&vp, 0, sizeof vp);
        vp.Width = (float)w;
        vp.Height = (float)h;
        vp.MaxDepth = 1;
        ID3D11DeviceContext_RSSetViewports(gfx.ctx, 1, &vp);
        ID3D11DeviceContext_Draw(gfx.ctx, 3, 0);
        gfx_unbind();
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 2, none);
        if (last) {
            RELEASE(o->sum_to[0]);
            RELEASE(o->sum_to[1]);
            RELEASE(o->sum[0]);
            RELEASE(o->sum[1]);
            RELEASE(o->mark);
        }
        if (o->shows == FIRST_TIMES)
            o->least = max(o->bite / 2, 1);
        o->shows *= 2;
    } else {
        room_view_free(o);
    }
    RELEASE(to[0]);
    RELEASE(to[1]);
    RELEASE(far_);
    return !ok ? ROOM_FAILED : last ? ROOM_READY : ROOM_ROUGH;
}

BOOL room_part(RoomView *o, UINT x, UINT y, UINT w, UINT h)
{
    ID3D11ShaderResourceView **all[3];
    UINT i;
    all[0] = &o->rest, all[1] = &o->sun, all[2] = &o->far_;
    for (i = 0; i < 3; i++) {
        ID3D11Resource *from = NULL, *to = NULL;
        ID3D11RenderTargetView *rtv = NULL;
        ID3D11ShaderResourceView *s = NULL;
        D3D11_BOX b;
        if (!target(w, h, i < 2 ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R32_FLOAT, &rtv, &s)) {
            RELEASE(rtv);
            RELEASE(s);
            return FALSE;
        }
        b.left = x, b.top = y, b.front = 0;
        b.right = x + w, b.bottom = y + h, b.back = 1;
        ID3D11ShaderResourceView_GetResource(*all[i], &from);
        ID3D11ShaderResourceView_GetResource(s, &to);
        ID3D11DeviceContext_CopySubresourceRegion(gfx.ctx, to, 0, 0, 0, 0, from, 0, &b);
        RELEASE(from);
        RELEASE(to);
        RELEASE(rtv);
        RELEASE(*all[i]);
        *all[i] = s;
    }
    return TRUE;
}

BOOL room_sun(ID3D11ShaderResourceView **o, const float mid[3], const float x[3], const float y[3])
{
    static RoomConsts c;
    ID3D11RenderTargetView *rtv = NULL;
    BOOL ok;
    memset(&c, 0, sizeof c);
    memcpy(c.lit_mid, mid, 3 * sizeof(float));
    memcpy(c.lit_x, x, 3 * sizeof(float));
    memcpy(c.lit_y, y, 3 * sizeof(float));
    RELEASE(*o);
    ok = rm.nr && target(SUN_SIDE, SUN_SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT, &rtv, o);
    if (ok)
        add_up(&c, WHAT_SUN, SUN_TIMES, SUN_SIDE, SUN_SIDE, rtv, NULL, 0, strips(SUN_TIMES, SUN_SIDE), 1);
    RELEASE(rtv);
    return ok;
}

ID3D11ShaderResourceView *room_around(void) { return rm.around; }
ID3D11ShaderResourceView *room_blurred(void) { return rm.blurred; }
