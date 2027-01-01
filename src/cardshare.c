/* cardshare.c - see cardshare.h. */
#include "common.h"
#include "gfx.h"
#include "cardshare.h"

HRESULT device_on(const LUID *card, UINT flags, ID3D11Device **dev, ID3D11DeviceContext **ctx)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    IDXGIFactory1 *fac = NULL;
    IDXGIAdapter1 *ad = NULL;
    DXGI_ADAPTER_DESC1 d;
    UINT i;
    HRESULT hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&fac);
    for (i = 0; SUCCEEDED(hr) && IDXGIFactory1_EnumAdapters1(fac, i, &ad) == S_OK; i++) {
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &d)) && !memcmp(&d.AdapterLuid, card, sizeof *card))
            break;
        RELEASE(ad);
    }
    RELEASE(fac);
    if (!ad)
        return FAILED(hr) ? hr : DXGI_ERROR_NOT_FOUND;
    hr = D3D11CreateDevice((IDXGIAdapter *)ad, D3D_DRIVER_TYPE_UNKNOWN, NULL, flags, levels,
                           sizeof levels / sizeof levels[0], D3D11_SDK_VERSION, dev, NULL, ctx);
    RELEASE(ad);
    return hr;
}

HRESULT texture_open(ID3D11Device *dev, UINT64 handle, ID3D11Texture2D **tex, IDXGIKeyedMutex **km)
{
    ID3D11Device1 *d1 = NULL;
    HANDLE h = (HANDLE)(ULONG_PTR)handle;
    HRESULT hr = ID3D11Device_QueryInterface(dev, &IID_ID3D11Device1, (void **)&d1);
    if (SUCCEEDED(hr))
        hr = ID3D11Device1_OpenSharedResource1(d1, h, &IID_ID3D11Texture2D, (void **)tex);
    RELEASE(d1);
    CloseHandle(h); /* the texture keeps itself alive */
    if (SUCCEEDED(hr))
        hr = ID3D11Texture2D_QueryInterface(*tex, &IID_IDXGIKeyedMutex, (void **)km);
    if (FAILED(hr))
        RELEASE(*tex);
    return hr;
}

BOOL texture_share(UINT w, UINT h, DXGI_FORMAT format, HANDLE helper, ID3D11Texture2D **tex,
                   ID3D11ShaderResourceView **srv, IDXGIKeyedMutex **km, UINT64 *theirs)
{
    D3D11_TEXTURE2D_DESC d;
    IDXGIResource1 *res = NULL;
    HANDLE share = NULL, there = NULL;
    BOOL ok;
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = format;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; /* the helper draws into it */
    d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, tex)) &&
         (!srv || SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)*tex, NULL, srv))) &&
         SUCCEEDED(ID3D11Texture2D_QueryInterface(*tex, &IID_IDXGIKeyedMutex, (void **)km)) &&
         SUCCEEDED(ID3D11Texture2D_QueryInterface(*tex, &IID_IDXGIResource1, (void **)&res)) &&
         SUCCEEDED(IDXGIResource1_CreateSharedHandle(res, NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                                                     NULL, &share)) &&
         DuplicateHandle(GetCurrentProcess(), share, helper, &there, 0, FALSE,
                         DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE);
    RELEASE(res);
    if (!ok && share && !there)
        CloseHandle(share);
    *theirs = (UINT64)(ULONG_PTR)there;
    return ok;
}
