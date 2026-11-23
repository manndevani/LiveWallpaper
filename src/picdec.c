/* picdec.c - the picture helper: see picdec.h. Runs sandboxed. */
#include "common.h"
#include "picdec.h"
#include <wincodec.h>

static struct {
    PicShare *sh;
    IWICImagingFactory *wic;
    IWICBitmapDecoder *dec;
    IWICBitmapFrameDecode *f0;
    BYTE *pix;            /* the shared block */
    UINT w, h;            /* out size; for a GIF, its canvas */
    UINT src_w, src_h;    /* a still's own size */
    UINT frames, next;
    BYTE *canvas, *saved, *tmp;
    SIZE_T tmp_size;
    UINT disposal;
    RECT prev;
} p;

static UINT64 parse_u64(const WCHAR **s)
{
    UINT64 v = 0;
    while (**s == ' ')
        (*s)++;
    for (; **s >= '0' && **s <= '9'; (*s)++)
        v = v * 10 + (UINT64)(**s - '0');
    return v;
}

static UINT meta_uint(IWICMetadataQueryReader *r, const WCHAR *name, UINT def)
{
    PROPVARIANT v;
    UINT out = def;
    if (!r)
        return def;
    PropVariantInit(&v);
    if (SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(r, name, &v))) {
        if (v.vt == VT_UI1) out = v.bVal;
        else if (v.vt == VT_UI2) out = v.uiVal;
        else if (v.vt == VT_UI4) out = v.ulVal;
        PropVariantClear(&v);
    }
    return out;
}

static BOOL to_pbgra(IWICBitmapSource *s, UINT w, UINT h, BYTE *dst)
{
    IWICFormatConverter *c = NULL;
    HRESULT hr = IWICImagingFactory_CreateFormatConverter(p.wic, &c);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_Initialize(c, s, &GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0.0,
                                            WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_CopyPixels(c, NULL, w * 4, w * h * 4, dst);
    RELEASE(c);
    return SUCCEEDED(hr);
}

/* ---- sizes -------------------------------------------------------------- */

/* A still: scaled down to what covers the screen, and to PIC_MAX_STILL. */
static void still_size(UINT w, UINT h)
{
    float sw = (float)(p.sh->screen_w ? p.sh->screen_w : 1920), sh = (float)(p.sh->screen_h ? p.sh->screen_h : 1080);
    float s = sw / w > sh / h ? sw / w : sh / h; /* scale that covers the screen */
    p.src_w = w;
    p.src_h = h;
    if (s > 1.0f)
        s = 1.0f;
    if (w * s > PIC_MAX_STILL) s = (float)PIC_MAX_STILL / w;
    if (h * s > PIC_MAX_STILL) s = (float)PIC_MAX_STILL / h;
    p.w = max(1, (UINT)(w * s + 0.5f));
    p.h = max(1, (UINT)(h * s + 0.5f));
}

static BOOL gif_size(UINT w, UINT h)
{
    IWICMetadataQueryReader *r = NULL;
    p.w = w;
    p.h = h;
    if (SUCCEEDED(IWICBitmapDecoder_GetMetadataQueryReader(p.dec, &r))) {
        UINT lw = meta_uint(r, L"/logscrdesc/Width", 0), lh = meta_uint(r, L"/logscrdesc/Height", 0);
        if (lw && lh) {
            p.w = lw;
            p.h = lh;
        }
        RELEASE(r);
    }
    return p.w <= PIC_MAX_GIF && p.h <= PIC_MAX_GIF;
}

/* ---- pictures ----------------------------------------------------------- */

static BOOL still_write(void)
{
    IWICBitmapScaler *sc = NULL;
    IWICBitmapSource *src = (IWICBitmapSource *)p.f0;
    BOOL ok;
    if (p.w != p.src_w || p.h != p.src_h) {
        if (FAILED(IWICImagingFactory_CreateBitmapScaler(p.wic, &sc)) ||
            FAILED(IWICBitmapScaler_Initialize(sc, src, p.w, p.h, WICBitmapInterpolationModeFant))) {
            RELEASE(sc);
            return FALSE;
        }
        src = (IWICBitmapSource *)sc;
    }
    ok = to_pbgra(src, p.w, p.h, p.pix);
    RELEASE(sc);
    return ok;
}

static void clear_rect(const RECT *r)
{
    LONG y;
    for (y = r->top; y < r->bottom; y++)
        memset(p.canvas + ((SIZE_T)y * p.w + r->left) * 4, 0, (SIZE_T)(r->right - r->left) * 4);
}

/* Composites the next GIF frame onto the canvas and copies it out. Returns
   its delay in 1/100 s. */
static UINT gif_write(void)
{
    IWICBitmapFrameDecode *f = NULL;
    IWICMetadataQueryReader *r = NULL;
    SIZE_T size = (SIZE_T)p.w * p.h * 4, need;
    UINT left, top, fw = 0, fh = 0, delay = 10, disp = 0, x, y;

    if (p.next == 0) { /* loop restart: start from an empty canvas */
        memset(p.canvas, 0, size);
        p.disposal = 0;
    } else if (p.disposal == 2) {
        clear_rect(&p.prev);
    } else if (p.disposal == 3) {
        memcpy(p.canvas, p.saved, size);
    }

    if (SUCCEEDED(IWICBitmapDecoder_GetFrame(p.dec, p.next, &f))) {
        IWICBitmapFrameDecode_GetMetadataQueryReader(f, &r);
        left = meta_uint(r, L"/imgdesc/Left", 0);
        top = meta_uint(r, L"/imgdesc/Top", 0);
        delay = meta_uint(r, L"/grctlext/Delay", 10);
        disp = meta_uint(r, L"/grctlext/Disposal", 0);
        IWICBitmapFrameDecode_GetSize(f, &fw, &fh);
        if (disp == 3)
            memcpy(p.saved, p.canvas, size);
        if (fw > PIC_MAX_GIF || fh > PIC_MAX_GIF)
            fw = fh = 0;
        need = (SIZE_T)fw * fh * 4;
        if (need > p.tmp_size) {
            mem_free(p.tmp);
            p.tmp = (BYTE *)mem_alloc(need);
            p.tmp_size = p.tmp ? need : 0;
        }
        if (need && p.tmp && to_pbgra((IWICBitmapSource *)f, fw, fh, p.tmp)) {
            for (y = 0; y < fh && top + y < p.h; y++) {
                const DWORD *s = (const DWORD *)(p.tmp + (SIZE_T)y * fw * 4);
                DWORD *d = (DWORD *)(p.canvas + ((SIZE_T)(top + y) * p.w + left) * 4);
                for (x = 0; x < fw && left + x < p.w; x++)
                    if (s[x] >> 24) /* GIF pixels are fully opaque or fully transparent */
                        d[x] = s[x];
            }
        }
        p.prev.left = (LONG)min(left, p.w);
        p.prev.top = (LONG)min(top, p.h);
        p.prev.right = (LONG)min(left + fw, p.w);
        p.prev.bottom = (LONG)min(top + fh, p.h);
        p.disposal = disp;
        RELEASE(r);
        RELEASE(f);
    }
    p.next = (p.next + 1) % p.frames;
    memcpy(p.pix, p.canvas, size);
    return delay < 2 ? 10 : delay; /* like browsers: 0 or 1 means 100 ms */
}

/* ---- main --------------------------------------------------------------- */

static int fail(HRESULT hr)
{
    if (p.sh) {
        p.sh->error = hr;
        InterlockedExchange(&p.sh->state, PIC_FAILED);
    }
    return 1;
}

int picdec_run(const WCHAR *args)
{
    HANDLE share, kick, done, parent, waits[2];
    GUID fmt;
    UINT w = 0, h = 0;
    HRESULT hr;
    int code = 0;

    share = (HANDLE)(ULONG_PTR)parse_u64(&args);
    kick = (HANDLE)(ULONG_PTR)parse_u64(&args);
    done = (HANDLE)(ULONG_PTR)parse_u64(&args);
    parent = (HANDLE)(ULONG_PTR)parse_u64(&args);
    p.sh = (PicShare *)MapViewOfFile(share, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(PicShare));
    if (!p.sh)
        return 1;
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                              (void **)&p.wic);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateDecoderFromFileHandle(p.wic, (ULONG_PTR)p.sh->file, NULL,
                                                            WICDecodeMetadataCacheOnDemand, &p.dec);
    if (SUCCEEDED(hr))
        hr = IWICBitmapDecoder_GetFrameCount(p.dec, &p.frames);
    if (SUCCEEDED(hr))
        hr = IWICBitmapDecoder_GetFrame(p.dec, 0, &p.f0);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameDecode_GetSize(p.f0, &w, &h);
    if (SUCCEEDED(hr) && (!w || !h))
        hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        p.sh->gif = p.frames > 1 && SUCCEEDED(IWICBitmapDecoder_GetContainerFormat(p.dec, &fmt)) &&
                    !memcmp(&fmt, &GUID_ContainerFormatGif, sizeof fmt);
        if (p.sh->gif) {
            if (!gif_size(w, h))
                hr = E_INVALIDARG;
        } else {
            still_size(w, h);
        }
    }
    if (FAILED(hr)) {
        code = fail(hr);
        SetEvent(done);
        return code;
    }
    p.sh->out_w = p.w;
    p.sh->out_h = p.h;
    InterlockedExchange(&p.sh->state, PIC_SIZED);
    SetEvent(done);

    waits[0] = kick;
    waits[1] = parent;
    for (;;) {
        DWORD r = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (r != WAIT_OBJECT_0 || p.sh->quit)
            break;
        if (!p.pix && p.sh->pixels) {
            SIZE_T size = (SIZE_T)p.w * p.h * 4;
            p.pix = (BYTE *)MapViewOfFile((HANDLE)(ULONG_PTR)p.sh->pixels, FILE_MAP_WRITE, 0, 0, size);
            if (p.pix && p.sh->gif) {
                p.canvas = (BYTE *)mem_alloc(size);
                p.saved = (BYTE *)mem_alloc(size);
            }
            if (!p.pix || (p.sh->gif && (!p.canvas || !p.saved))) {
                code = fail(E_OUTOFMEMORY);
                SetEvent(done);
                break;
            }
            if (p.sh->gif)
                RELEASE(p.f0); /* a GIF reads each frame as it comes */
        }
        if (!p.pix)
            continue;
        while (p.sh->ready < p.sh->want && !p.sh->quit) {
            if (p.sh->gif) {
                p.sh->delay_cs = gif_write();
            } else if (!still_write()) {
                code = fail(E_FAIL);
                SetEvent(done);
                goto out;
            }
            InterlockedExchange(&p.sh->ready, p.sh->want);
            SetEvent(done);
            if (!p.sh->gif)
                break;
        }
    }
out:
    RELEASE(p.f0);
    RELEASE(p.dec);
    RELEASE(p.wic);
    CoUninitialize();
    return code;
}
