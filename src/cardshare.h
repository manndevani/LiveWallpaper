/* cardshare.h - a texture on the graphics card that the engine shares with a sandboxed helper (decoder.c,
 * scenehelp.c). The engine makes it and hands the helper a handle; the helper opens it on the same card. */
#pragma once
#include "common.h"
#include <d3d11_1.h>
#include <dxgi1_2.h>

/* The helper's side. A device on the graphics card `card`, which has to be the engine's to share a texture. */
HRESULT device_on(const LUID *card, UINT flags, ID3D11Device **dev, ID3D11DeviceContext **ctx);
/* The texture behind the handle the engine gave, which it closes. On failure both are NULL. */
HRESULT texture_open(ID3D11Device *dev, UINT64 handle, ID3D11Texture2D **tex, IDXGIKeyedMutex **km);

/* The engine's side (gfx.dev): a texture the helper can draw into, and the handle by which that process opens it.
   srv may be NULL. FALSE: what was made is left for the caller to release. */
BOOL texture_share(UINT w, UINT h, DXGI_FORMAT format, HANDLE helper, ID3D11Texture2D **tex,
                   ID3D11ShaderResourceView **srv, IDXGIKeyedMutex **km, UINT64 *theirs);
