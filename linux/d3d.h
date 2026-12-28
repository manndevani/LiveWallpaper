/* d3d.h - the few Direct3D 11 calls that drawing 3D models takes (../src/src_model.c, ../src/room.c), answered with
 * OpenGL ES 3 (d3d.c), so that Windows and Linux draw with the same code. Only what those two files use is here.
 *
 * Every object is a Thing with a count of who holds it, whatever it is called. Pictures lie in memory as with
 * Direct3D, their first row on top: the vertex shaders turn everything over (tools/stage/glsl.js), and whoever shows
 * the finished picture has to know. The names of textures and constants in the shaders say where they are bound. */
#pragma once
#include "../src/plain.h"

typedef struct Thing Thing;
typedef Thing ID3D11Device, ID3D11DeviceContext, ID3D11Resource, ID3D11Buffer, ID3D11Texture2D, ID3D11ShaderResourceView,
    ID3D11RenderTargetView, ID3D11DepthStencilView, ID3D11VertexShader, ID3D11PixelShader, ID3D11InputLayout, ID3D11SamplerState,
    ID3D11RasterizerState, ID3D11DepthStencilState, ID3D11BlendState, ID3D11Query, ID3D11Asynchronous, IDXGIFactory2, IDXGISwapChain1;

typedef int32_t HRESULT;
#define S_OK 0
#define S_FALSE 1
#define E_FAIL ((HRESULT)0x80004005)
#define SUCCEEDED(hr) ((hr) >= 0)
#define FAILED(hr) ((hr) < 0)
#define RELEASE(p) (d3d_release(p), (p) = NULL)

typedef enum {
    DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM,
    DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT,
    DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, DXGI_FORMAT_BC5_UNORM,
    DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_UINT, /* lists of numbers, */
    DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R16G16B16A16_UINT, DXGI_FORMAT_R32_UINT, /* corners */
    DXGI_FORMATS
} DXGI_FORMAT;

enum { D3D11_USAGE_DEFAULT, D3D11_USAGE_IMMUTABLE, D3D11_USAGE_DYNAMIC };
enum { D3D11_BIND_VERTEX_BUFFER = 1, D3D11_BIND_INDEX_BUFFER = 2, D3D11_BIND_CONSTANT_BUFFER = 4, D3D11_BIND_SHADER_RESOURCE = 8,
       D3D11_BIND_RENDER_TARGET = 32, D3D11_BIND_DEPTH_STENCIL = 64 };
enum { D3D11_CPU_ACCESS_WRITE = 1, D3D11_RESOURCE_MISC_GENERATE_MIPS = 1, D3D11_MAP_WRITE_DISCARD = 4, D3D11_CLEAR_DEPTH = 1 };
enum { D3D11_SRV_DIMENSION_BUFFER, D3D11_SRV_DIMENSION_TEXTURE2D, D3D11_DSV_DIMENSION_TEXTURE2D, D3D11_DSV_DIMENSION_TEXTURE2DMS };
enum { D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D11_INPUT_PER_VERTEX_DATA, D3D11_QUERY_EVENT };
enum { D3D11_FILTER_ANISOTROPIC, D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT,
       D3D11_FILTER_MIN_MAG_MIP_LINEAR };
enum { D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_BORDER, D3D11_TEXTURE_ADDRESS_CLAMP };
enum { D3D11_COMPARISON_NEVER, D3D11_COMPARISON_LESS, D3D11_COMPARISON_LESS_EQUAL };
enum { D3D11_FILL_SOLID, D3D11_CULL_NONE = 1, D3D11_CULL_FRONT, D3D11_CULL_BACK };
enum { D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_SRC_COLOR, D3D11_BLEND_INV_SRC_COLOR, D3D11_BLEND_SRC_ALPHA,
       D3D11_BLEND_INV_SRC_ALPHA }; /* and no blend factor: WSL's driver takes it for 0 */
enum { D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_MAX, D3D11_COLOR_WRITE_ENABLE_ALL = 15 };
#define D3D11_FLOAT32_MAX 3.402823466e+38f

typedef struct { UINT Count, Quality; } DXGI_SAMPLE_DESC;
typedef struct { UINT ByteWidth; int Usage; UINT BindFlags, CPUAccessFlags; } D3D11_BUFFER_DESC;
typedef struct { const void *pSysMem; UINT SysMemPitch, SysMemSlicePitch; } D3D11_SUBRESOURCE_DATA;
typedef struct { void *pData; } D3D11_MAPPED_SUBRESOURCE;
typedef struct {
    UINT Width, Height, MipLevels, ArraySize;
    DXGI_FORMAT Format;
    DXGI_SAMPLE_DESC SampleDesc;
    int Usage;
    UINT BindFlags, CPUAccessFlags, MiscFlags;
} D3D11_TEXTURE2D_DESC;
typedef struct {
    DXGI_FORMAT Format;
    int ViewDimension;
    struct { UINT NumElements; } Buffer;
    struct { UINT MipLevels; } Texture2D;
} D3D11_SHADER_RESOURCE_VIEW_DESC;
typedef struct { DXGI_FORMAT Format; int ViewDimension; } D3D11_DEPTH_STENCIL_VIEW_DESC;
typedef struct { const char *name; UINT index; DXGI_FORMAT format; UINT slot, at; int per; UINT step; } D3D11_INPUT_ELEMENT_DESC;
typedef struct { int Filter, AddressU, AddressV, AddressW, ComparisonFunc; UINT MaxAnisotropy; float BorderColor[4], MaxLOD; } D3D11_SAMPLER_DESC;
typedef struct { int FillMode, CullMode; BOOL FrontCounterClockwise, DepthClipEnable, ScissorEnable, MultisampleEnable; } D3D11_RASTERIZER_DESC;
typedef struct { BOOL DepthEnable, DepthWriteMask; int DepthFunc; } D3D11_DEPTH_STENCIL_DESC;
typedef struct {
    struct { BOOL BlendEnable; int SrcBlend, DestBlend, BlendOp, SrcBlendAlpha, DestBlendAlpha, BlendOpAlpha; UINT RenderTargetWriteMask; } RenderTarget[1];
} D3D11_BLEND_DESC;
typedef struct { int Query; UINT MiscFlags; } D3D11_QUERY_DESC;
typedef struct { float TopLeftX, TopLeftY, Width, Height, MinDepth, MaxDepth; } D3D11_VIEWPORT;
typedef struct { UINT left, top, front, right, bottom, back; } D3D11_BOX;
typedef RECT D3D11_RECT;

BOOL d3d_start(void);         /* the OpenGL ES context is there: can it draw all this? */
void d3d_forget(void);        /* someone else drew with it: nothing is bound as it was */
const char *d3d_trouble(void); /* what went wrong while drawing, or NULL; asked once */
unsigned d3d_target(Thing *texture); /* the framebuffer that draws into it */
HRESULT d3d_wrap(unsigned name, UINT w, UINT h, Thing **o); /* somebody else's picture, to draw into */
void d3d_release(Thing *t);

HRESULT d3d_buffer(const D3D11_BUFFER_DESC *d, const D3D11_SUBRESOURCE_DATA *s, Thing **o);
HRESULT d3d_texture(const D3D11_TEXTURE2D_DESC *d, const D3D11_SUBRESOURCE_DATA *s, Thing **o);
HRESULT d3d_view(Thing *of, DXGI_FORMAT list, Thing **o);
HRESULT d3d_shader(BOOL vertex, const void *text, size_t size, Thing **o);
HRESULT d3d_layout(const D3D11_INPUT_ELEMENT_DESC *e, UINT n, Thing **o);
HRESULT d3d_sampler(const D3D11_SAMPLER_DESC *d, Thing **o);
HRESULT d3d_raster(const D3D11_RASTERIZER_DESC *d, Thing **o);
HRESULT d3d_depth(const D3D11_DEPTH_STENCIL_DESC *d, Thing **o);
HRESULT d3d_blend(const D3D11_BLEND_DESC *d, Thing **o);
HRESULT d3d_query(Thing **o);
HRESULT d3d_samples(DXGI_FORMAT f, UINT samples, UINT *quality);
Thing *d3d_of(Thing *view); /* held once more */

void d3d_set_shader(BOOL vertex, Thing *s);
void d3d_set_textures(BOOL vertex, UINT from, UINT n, Thing *const *t);
void d3d_set_consts(BOOL vertex, UINT from, UINT n, Thing *const *b);
void d3d_set_samplers(UINT from, UINT n, Thing *const *s);
void d3d_set_targets(UINT n, Thing *const *rtv, Thing *z);
void d3d_set_corners(UINT slot, Thing *b, UINT stride, UINT at);
void d3d_set_states(Thing *const *raster, Thing *const *depth, Thing *const *blend); /* NULL: as it is */
void d3d_set_index(Thing *b);
void d3d_set_layout(Thing *l);
void d3d_set_view(const D3D11_VIEWPORT *v);
void d3d_set_scissor(const D3D11_RECT *r);
void d3d_draw(UINT n);
void d3d_draw_indexed(UINT n, UINT first);
void d3d_clear(Thing *rtv, const float c[4]);
void d3d_clear_depth(Thing *z, float to);
void d3d_update(Thing *buffer, const void *data);
void *d3d_map(Thing *buffer);
void d3d_unmap(Thing *buffer);
void d3d_copy(Thing *to, UINT x, UINT y, Thing *from, const D3D11_BOX *box); /* also from one with more samples: their average */
void d3d_mips(Thing *view);
void d3d_flush(void);
void d3d_mark(Thing *query);
HRESULT d3d_marked(Thing *query); /* S_FALSE: not yet */

#define ID3D11Device_CreateBuffer(dev, d, s, o) d3d_buffer(d, s, o)
#define ID3D11Device_CreateTexture2D(dev, d, s, o) d3d_texture(d, s, o)
#define ID3D11Device_CreateShaderResourceView(dev, of, d, o) d3d_srv(of, d, o)
#define ID3D11Device_CreateRenderTargetView(dev, of, d, o) d3d_view(of, DXGI_FORMAT_UNKNOWN, o)
#define ID3D11Device_CreateDepthStencilView(dev, of, d, o) ((void)(d), d3d_view(of, DXGI_FORMAT_UNKNOWN, o))
#define ID3D11Device_CreateVertexShader(dev, p, n, l, o) d3d_shader(TRUE, p, n, o)
#define ID3D11Device_CreatePixelShader(dev, p, n, l, o) d3d_shader(FALSE, p, n, o)
#define ID3D11Device_CreateInputLayout(dev, e, n, p, size, o) d3d_layout(e, n, o)
#define ID3D11Device_CreateSamplerState(dev, d, o) d3d_sampler(d, o)
#define ID3D11Device_CreateRasterizerState(dev, d, o) d3d_raster(d, o)
#define ID3D11Device_CreateDepthStencilState(dev, d, o) d3d_depth(d, o)
#define ID3D11Device_CreateBlendState(dev, d, o) d3d_blend(d, o)
#define ID3D11Device_CreateQuery(dev, d, o) ((void)(d), d3d_query(o))
#define ID3D11Device_CheckMultisampleQualityLevels(dev, f, n, q) d3d_samples(f, n, q)
#define ID3D11ShaderResourceView_GetResource(v, o) (*(o) = d3d_of(v))
#define ID3D11RenderTargetView_GetResource(v, o) (*(o) = d3d_of(v))
#define ID3D11DeviceContext_VSSetShader(c, s, i, n) d3d_set_shader(TRUE, s)
#define ID3D11DeviceContext_PSSetShader(c, s, i, n) d3d_set_shader(FALSE, s)
#define ID3D11DeviceContext_VSSetShaderResources(c, from, n, t) d3d_set_textures(TRUE, from, n, t)
#define ID3D11DeviceContext_PSSetShaderResources(c, from, n, t) d3d_set_textures(FALSE, from, n, t)
#define ID3D11DeviceContext_VSSetConstantBuffers(c, from, n, b) d3d_set_consts(TRUE, from, n, b)
#define ID3D11DeviceContext_PSSetConstantBuffers(c, from, n, b) d3d_set_consts(FALSE, from, n, b)
#define ID3D11DeviceContext_PSSetSamplers(c, from, n, s) d3d_set_samplers(from, n, s)
#define ID3D11DeviceContext_OMSetRenderTargets(c, n, r, z) d3d_set_targets(n, r, z)
#define ID3D11DeviceContext_OMSetBlendState(c, b, f, m) ((void)(f), d3d_set_blend(b))
#define ID3D11DeviceContext_OMSetDepthStencilState(c, s, r) d3d_set_depth(s)
#define ID3D11DeviceContext_RSSetState(c, s) d3d_set_raster(s)
#define ID3D11DeviceContext_RSSetViewports(c, n, v) d3d_set_view(v)
#define ID3D11DeviceContext_RSSetScissorRects(c, n, r) d3d_set_scissor(r)
#define ID3D11DeviceContext_IASetVertexBuffers(c, slot, n, b, stride, at) d3d_set_corners(slot, *(b), *(stride), *(at))
#define ID3D11DeviceContext_IASetIndexBuffer(c, b, f, at) d3d_set_index(b)
#define ID3D11DeviceContext_IASetInputLayout(c, l) d3d_set_layout(l)
#define ID3D11DeviceContext_IASetPrimitiveTopology(c, t) ((void)0)
#define ID3D11DeviceContext_Draw(c, n, first) d3d_draw(n)
#define ID3D11DeviceContext_DrawIndexed(c, n, first, base) d3d_draw_indexed(n, first)
#define ID3D11DeviceContext_ClearRenderTargetView(c, r, f) d3d_clear(r, f)
#define ID3D11DeviceContext_ClearDepthStencilView(c, z, f, to, s) d3d_clear_depth(z, to)
#define ID3D11DeviceContext_UpdateSubresource(c, b, sub, box, p, row, slice) d3d_update(b, p)
#define ID3D11DeviceContext_Map(c, b, sub, how, f, m) (((m)->pData = d3d_map(b)) ? S_OK : E_FAIL)
#define ID3D11DeviceContext_Unmap(c, b, sub) d3d_unmap(b)
#define ID3D11DeviceContext_CopySubresourceRegion(c, to, ts, x, y, z, from, fs, box) d3d_copy(to, x, y, from, box)
#define ID3D11DeviceContext_ResolveSubresource(c, to, ts, from, fs, f) d3d_copy(to, 0, 0, from, NULL)
#define ID3D11DeviceContext_GenerateMips(c, v) d3d_mips(v)
#define ID3D11DeviceContext_Flush(c) d3d_flush()
#define ID3D11DeviceContext_End(c, q) d3d_mark(q)
#define ID3D11DeviceContext_GetData(c, q, p, n, f) d3d_marked(q)

static inline HRESULT d3d_srv(Thing *of, const D3D11_SHADER_RESOURCE_VIEW_DESC *d, Thing **o)
{
    return d3d_view(of, d && d->ViewDimension == D3D11_SRV_DIMENSION_BUFFER ? d->Format : DXGI_FORMAT_UNKNOWN, o);
}
static inline void d3d_set_raster(Thing *s) { d3d_set_states(&s, NULL, NULL); }
static inline void d3d_set_depth(Thing *s) { d3d_set_states(NULL, &s, NULL); }
static inline void d3d_set_blend(Thing *s) { d3d_set_states(NULL, NULL, &s); }
