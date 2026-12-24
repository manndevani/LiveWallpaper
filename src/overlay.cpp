/* overlay.cpp - see overlay.h. C++ because dcomp.h has no C version.
 *
 * It has a small software device of its own (1.2 MB): the wallpaper may have
 * none (a still picture, a web page) or change its own at any time, and the
 * graphics card isn't woken for the clock. */
#include "overlay.h"
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>

static struct {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGIFactory2 *fac;
    IDXGISwapChain1 *sc;
    IDCompositionDevice *dc;
    IDCompositionTarget *target;
    IDCompositionVisual *vis;
    int w, h;
} o;

typedef HRESULT(WINAPI *CreateFn)(IDXGIDevice *, REFIID, void **);

static HRESULT open_on(HWND wnd)
{
    IDXGIDevice *dx = NULL;
    IDXGIAdapter *ad = NULL;
    HMODULE lib = LoadLibraryExW(L"dcomp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32); /* there already: DXGI uses it */
    CreateFn create = lib ? (CreateFn)(void *)GetProcAddress(lib, "DCompositionCreateDevice") : NULL;
    HRESULT hr;
    if (!create)
        return E_NOINTERFACE;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED,
                           NULL, 0, D3D11_SDK_VERSION, &o.dev, NULL, &o.ctx);
    if (SUCCEEDED(hr))
        hr = o.dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&dx);
    if (SUCCEEDED(hr))
        hr = dx->GetAdapter(&ad);
    if (SUCCEEDED(hr))
        hr = ad->GetParent(__uuidof(IDXGIFactory2), (void **)&o.fac);
    if (SUCCEEDED(hr))
        hr = create(dx, __uuidof(IDCompositionDevice), (void **)&o.dc);
    if (SUCCEEDED(hr))
        hr = o.dc->CreateTargetForHwnd(wnd, TRUE, &o.target);
    if (SUCCEEDED(hr))
        hr = o.dc->CreateVisual(&o.vis);
    if (SUCCEEDED(hr))
        hr = o.target->SetRoot(o.vis);
    RELEASE(ad);
    RELEASE(dx);
    return hr;
}

BOOL overlay_open(HWND wnd)
{
    HRESULT hr;
    overlay_close(); /* the last window may have gone without it, with Explorer */
    hr = open_on(wnd);
    if (SUCCEEDED(hr))
        return TRUE;
    overlay_close();
    SetLastError((DWORD)hr);
    return FALSE;
}

BOOL overlay_draw(const void *px, int w, int h)
{
    ID3D11Texture2D *back = NULL;
    HRESULT hr = S_OK;
    if (!o.dev)
        return FALSE;
    if (!o.sc) {
        DXGI_SWAP_CHAIN_DESC1 d;
        memset(&d, 0, sizeof d);
        d.Width = (UINT)w;
        d.Height = (UINT)h;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 2;
        d.Scaling = DXGI_SCALING_STRETCH; /* the only one allowed here; the sizes are always the same */
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        hr = o.fac->CreateSwapChainForComposition(o.dev, &d, NULL, &o.sc);
        if (SUCCEEDED(hr))
            hr = o.vis->SetContent(o.sc);
    } else if (w != o.w || h != o.h) {
        hr = o.sc->ResizeBuffers(0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0);
    }
    if (SUCCEEDED(hr))
        hr = o.sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&back);
    if (SUCCEEDED(hr)) {
        o.w = w;
        o.h = h;
        o.ctx->UpdateSubresource(back, 0, NULL, px, (UINT)w * 4, 0);
        RELEASE(back);
        hr = o.sc->Present(0, 0);
    }
    if (SUCCEEDED(hr))
        hr = o.dc->Commit();
    if (FAILED(hr))
        SetLastError((DWORD)hr);
    return SUCCEEDED(hr);
}

void overlay_close(void)
{
    RELEASE(o.vis);
    RELEASE(o.target);
    RELEASE(o.dc);
    RELEASE(o.sc);
    RELEASE(o.fac);
    RELEASE(o.ctx);
    RELEASE(o.dev);
    o.w = o.h = 0;
}
