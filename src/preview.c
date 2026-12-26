/* preview.c - see preview.h. Swaps an offscreen texture in as gfx's render
 * target, lets the normal source draw into it, and reads it back. */
#include "common.h"
#include "config.h"
#include "source.h"
#include "preview.h"
#include "deskwall.h"
#include "web.h"
#include <wincodec.h>

static BOOL own_device;

/* -check: after the first good frame, preview_render draws this many more
   and stores the average time per frame (waiting for the GPU each time). */
static UINT g_time_frames;
static double g_ms_per_frame;

/* -bootstill: draw the frame the engine starts with, with no pretend cursor. */
static BOOL g_no_mouse;

/* Fractional part, also for negative x. */
static double frac(double x)
{
    double c = x - (double)(LONGLONG)x;
    return c < 0 ? c + 1.0 : c;
}

/* Close to sin(2*pi*x), without the C runtime: two parabolas. */
static float wave(double x)
{
    double p = frac(x);
    return (float)(p < 0.5 ? 16.0 * p * (0.5 - p) : -16.0 * (p - 0.5) * (1.0 - p));
}

/* A pretend cursor for interactive wallpapers: it drifts around the middle
   and clicks every 3 s, so a series of snapshots shows them moving. At the
   thumbnail time (9 s) the last click was 0.6 s ago, in the centre. */
static void fake_mouse(FrameInfo *f, UINT w, UINT h, double at)
{
    double t = at - 8.4;
    double age = frac(t / 3.0) * 3.0;
    double c = t - age;
    f->mouse[0] = w * 0.5f + w * 0.25f * wave(t / 6.0);
    f->mouse[1] = h * 0.5f + h * 0.15f * wave(t / 3.0);
    f->click[0] = w * 0.5f + w * 0.25f * wave(c / 6.0);
    f->click[1] = h * 0.5f + h * 0.15f * wave(c / 3.0);
    f->click_age = (float)age;
    f->mouse_on = 1.0f;
}

BOOL preview_begin(void)
{
    if (gfx.dev)
        return TRUE;
    own_device = gfx_init(CARD_SCREEN);
    return own_device;
}

void preview_end(void)
{
    if (own_device)
        gfx_free();
    own_device = FALSE;
}

double preview_time(const WCHAR *id, double at)
{
    const Builtin *b = builtin_find(id);
    return b && b->breathes ? 4.5 : at; /* nearly breathed in, where it looks its best */
}

static const WCHAR *g_delete_after; /* a scene's snapshot, read by preview_render */

BOOL preview_render(const WCHAR *id, UINT w, UINT h, double at, BYTE *bgra)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11Texture2D *tex = NULL, *staging = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    const Source *s;
    SourceInfo info;
    FrameInfo f;
    BOOL ok = FALSE;
    UINT i, y;

    if (!gfx.dev || gfx.sc) /* never while a live swap chain owns gfx's target */
        return FALSE;
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &tex)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(gfx.dev, (ID3D11Resource *)tex, NULL, &rtv)))
        goto done;
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &staging)))
        goto done;

    gfx.backbuf = tex;
    gfx.rtv = rtv;
    gfx.ww = gfx.bw = w;
    gfx.wh = gfx.bh = h;
    gfx.scale = 1;
    gfx_clear();

    memset(&info, 0, sizeof info);
    memset(&f, 0, sizeof f);
    f.time = at;
    f.phase = phase_at(at);
    if (g_no_mouse)
        f.click_age = 1.0e4f; /* as the engine draws with no click yet */
    else
        fake_mouse(&f, w, h, at);

    /* A scene the C player can't show is drawn by the one in the web helper's view, which
       saves its frame at "at" as a PNG (web_snapshot); that picture is then
       drawn like any other. A web page has no frame of its own here (web.h):
       its package's preview picture stands in for it. */
    if (kind_of(id) == KIND_SCENE && !scene_in_page(id) && src_scene.open(id, &info)) {
        ok = scene_preview(at);
        if (!ok)
            src_scene.close();
    }
    if (ok) {
        ; /* the scene player in C has it (src_scene.c) */
    } else if (kind_of(id) == KIND_SCENE) {
        static WCHAR pic[MAX_PATH + 40];
        DWORD n = GetTempPathW(MAX_PATH, pic);
        if (!n || n >= MAX_PATH)
            goto done;
        wsprintfW(pic + n, L"livewall-scene-%u.png", GetCurrentProcessId());
        if (web_snapshot(id, pic, at, w, h) != WEB_EXIT_OK)
            goto done;
        id = pic;
        g_delete_after = pic;
    } else if (KIND_IN_HELPER(kind_of(id))) {
        static WCHAR pic[MAX_PATH];
        if (!web_preview_image(id, pic))
            goto done;
        id = pic;
    }
    s = source_for(kind_of(id));
    if (kind_of(id) != KIND_UNKNOWN && (ok || s->open(id, &info))) {
        ok = FALSE;
        if (s->play)
            s->play(TRUE);
        /* Video needs a moment to decode its first frame. A forced draw
           before that copies black, so wait for a real frame (up to 3 s). */
        BOOL wait_frame = kind_of(id) == KIND_VIDEO;
        if (wait_frame)
            video_preview_seek(at);
        for (i = 0; i < 100 && !ok; i++) {
            ok = s->draw(&f, !wait_frame || i == 99);
            if (!ok)
                Sleep(30);
        }
        if (ok && g_time_frames) {
            LARGE_INTEGER a, b, q;
            QueryPerformanceFrequency(&q);
            QueryPerformanceCounter(&a);
            for (i = 0; i < g_time_frames; i++) {
                f.time += 1.0 / 30.0;
                s->draw(&f, TRUE);
                /* Reading back a pixel waits until the GPU has really drawn it. */
                ID3D11DeviceContext_CopyResource(gfx.ctx, (ID3D11Resource *)staging, (ID3D11Resource *)tex);
                if (SUCCEEDED(ID3D11DeviceContext_Map(gfx.ctx, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &m)))
                    ID3D11DeviceContext_Unmap(gfx.ctx, (ID3D11Resource *)staging, 0);
            }
            QueryPerformanceCounter(&b);
            g_ms_per_frame = (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)q.QuadPart / g_time_frames;
            f.time = at;
            s->draw(&f, TRUE); /* the saved picture is the frame at `at` */
        }
        s->close();
    }
    if (ok) {
        ID3D11DeviceContext_CopyResource(gfx.ctx, (ID3D11Resource *)staging, (ID3D11Resource *)tex);
        ok = SUCCEEDED(ID3D11DeviceContext_Map(gfx.ctx, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &m));
        if (ok) {
            for (y = 0; y < h; y++)
                memcpy(bgra + (SIZE_T)y * w * 4, (BYTE *)m.pData + (SIZE_T)y * m.RowPitch, (SIZE_T)w * 4);
            ID3D11DeviceContext_Unmap(gfx.ctx, (ID3D11Resource *)staging, 0);
        }
    }

done:
    if (g_delete_after) { /* the scene's picture has been read */
        DeleteFileW(g_delete_after);
        g_delete_after = NULL;
    }
    gfx_unbind();
    gfx.backbuf = NULL;
    gfx.rtv = NULL;
    gfx.ww = gfx.wh = gfx.bw = gfx.bh = 0;
    RELEASE(staging);
    RELEASE(rtv);
    RELEASE(tex);
    return ok;
}

BOOL preview_save_png(const WCHAR *path, UINT w, UINT h, const BYTE *bgra)
{
    IWICImagingFactory *wic = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&wic);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateStream(wic, &stream);
    if (SUCCEEDED(hr)) hr = IWICStream_InitializeFromFilename(stream, path, GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &enc);
    if (SUCCEEDED(hr)) hr = IWICBitmapEncoder_Initialize(enc, (IStream *)stream, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = IWICBitmapEncoder_CreateNewFrame(enc, &frame, NULL);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_Initialize(frame, NULL);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_SetSize(frame, w, h);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_SetPixelFormat(frame, &fmt);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_WritePixels(frame, h, w * 4, w * h * 4, (BYTE *)bgra);
    if (SUCCEEDED(hr)) hr = IWICBitmapFrameEncode_Commit(frame);
    if (SUCCEEDED(hr)) hr = IWICBitmapEncoder_Commit(enc);
    RELEASE(frame);
    RELEASE(enc);
    RELEASE(stream);
    RELEASE(wic);
    return SUCCEEDED(hr);
}

/* livewall.exe -check <file> <out.png>: the gallery's safety check. Opens a
   wallpaper file exactly as the engine would, saves the frame at 8 s to
   out.png, and writes <out.png>.txt with what it found:
     ok=1|0  kind=shader|video|gif|image|unknown  us_per_frame=N  blank=1|0
   us_per_frame is the average of 30 frames at 960x540 on this machine's
   GPU (on a CI runner with no GPU: WARP, a CPU renderer, so much slower).
   Compiler errors go to the log as usual. Exit code 0 only if ok=1. */
int check_run(const WCHAR *file, const WCHAR *out)
{
    static const char *kinds[] = {"shader", "shader", "video", "gif", "image", "web", "scene", "model", "unknown"};
    const UINT w = 960, h = 540;
    static WCHAR txt[MAX_PATH + 8];
    static char line[200];
    BYTE *px;
    BOOL ok = FALSE, blank = TRUE;
    Kind k = kind_of(file);
    HANDLE f;
    DWORD put, i;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    px = (BYTE *)mem_alloc((SIZE_T)w * h * 4);
    g_time_frames = 30;
    g_ms_per_frame = 0;
    if (k != KIND_SHADER && px && preview_begin() && preview_render(file, w, h, 8.0, px)) {
        ok = preview_save_png(out, w, h, px);
        for (i = 4; i < (DWORD)w * h * 4 && blank; i += 4) /* every pixel the same colour */
            blank = px[i] == px[0] && px[i + 1] == px[1] && px[i + 2] == px[2];
    }
    g_time_frames = 0;
    preview_end();
    mem_free(px);
    CoUninitialize();

    wsprintfA(line, "ok=%d\r\nkind=%s\r\nus_per_frame=%u\r\nblank=%d\r\n", ok ? 1 : 0, kinds[k],
              (UINT)(g_ms_per_frame * 1000.0), ok && blank ? 1 : 0);
    str_copy(txt, out, MAX_PATH);
    str_cat(txt, L".txt", MAX_PATH + 8);
    f = CreateFileW(txt, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        WriteFile(f, line, (DWORD)lstrlenA(line), &put, NULL);
        CloseHandle(f);
    }
    log_line(L"check %s: %s", file, ok ? L"ok" : L"failed");
    return ok ? 0 : 1;
}

int snapshot_run(const WCHAR *id, const WCHAR *out, double at)
{
    const UINT w = 960, h = 540;
    BYTE *px;
    int code = 1;
    static WCHAR full[MAX_PATH];
    if (kind_of(id) == KIND_UNKNOWN) { /* allow "aurora" for "builtin:aurora" */
        str_copy(full, L"builtin:", MAX_PATH);
        str_copy(full + 8, id, MAX_PATH - 8);
        if (kind_of(full) != KIND_UNKNOWN)
            id = full;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    px = (BYTE *)mem_alloc((SIZE_T)w * h * 4);
    if (!px || !preview_begin())
        log_line(L"snapshot: no graphics device");
    else if (!preview_render(id, w, h, at, px))
        log_line(L"snapshot: rendering %s failed (kind %d)", id, (int)kind_of(id));
    else if (!preview_save_png(out, w, h, px))
        log_line(L"snapshot: could not write %s", out);
    else
        code = 0;
    preview_end();
    mem_free(px);
    CoUninitialize();
    return code;
}

/* What the sign-in picture is made from: when this changes, it is made again. */
void bootstill_sig(const Config *c, WCHAR *out)
{
    wsprintfW(out, L"%s|%u|%u|%ux%u", c->current, (UINT)c->fit, c->brightness,
              (UINT)GetSystemMetrics(SM_CXVIRTUALSCREEN), (UINT)GetSystemMetrics(SM_CYVIRTUALSCREEN));
}

/* livewall.exe -bootstill: started by the engine. Draws the first frame of
   the live wallpaper (what the engine shows when it starts) at the size of
   the whole desktop and gives it to Windows, so the desktop already looks
   right at sign-in, before the engine is running. Spanned across all
   monitors, as the engine's one window is. */
int bootstill_run(void)
{
    static Config cfg;
    static WCHAR path[MAX_PATH], prev[MAX_PATH], sig[MAX_PATH + 64], ini[MAX_PATH];
    Kind k;
    UINT w, h, mul, i;
    SIZE_T size;
    BYTE *px = NULL;
    BOOL ok = FALSE;
    HRESULT hr = E_FAIL;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    config_load(&cfg);
    k = kind_of(cfg.current);
    if (!cfg.autostart || k == KIND_IMAGE || KIND_IN_HELPER(k) || k == KIND_UNKNOWN || deskwall_spotlight())
        goto done;
    w = (UINT)GetSystemMetrics(SM_CXVIRTUALSCREEN);
    h = (UINT)GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (!w || !h || w > 16384 || h > 16384)
        goto done;
    size = (SIZE_T)w * h * 4;
    px = (BYTE *)mem_alloc(size);
    source_fit = cfg.fit;
    source_dim = 0; /* brightness is applied below, the same way for every kind */
    source_speed = cfg.speed / 100.0f;
    source_fps = cfg.fps;
    g_no_mouse = TRUE;
    gfx_screens(NULL);
    if (!px || !preview_begin() || !preview_render(cfg.current, w, h, 0.0, px)) {
        log_line(L"could not draw the sign-in picture for %s", cfg.current);
        goto done;
    }
    preview_end();
    mul = cfg.brightness * 256 / 100;
    for (i = 0; i < size; i += 4) {
        px[i] = (BYTE)(px[i] * mul >> 8);
        px[i + 1] = (BYTE)(px[i + 1] * mul >> 8);
        px[i + 2] = (BYTE)(px[i + 2] * mul >> 8);
        px[i + 3] = 255;
    }
    /* Two names in turn: Windows may keep using a file it has seen before
       under the same name, and its "Recent images" list gets at most two
       of ours. */
    deskwall_ini(ini);
    GetPrivateProfileStringW(L"desktop", L"ours", L"", prev, MAX_PATH, ini);
    app_dir(path);
    str_cat(path, str_ieq(path_file(prev), L"livewall_boot_a.png") ? L"\\livewall_boot_b.png" : L"\\livewall_boot_a.png",
            MAX_PATH);
    if (preview_save_png(path, w, h, px))
        hr = deskwall_set(path, DWPOS_SPAN);
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) { /* packaged: see still.c */
        GetTempPathW(MAX_PATH, path);
        str_cat(path, str_ieq(path_file(prev), L"livewall_boot_a.png") ? L"livewall_boot_b.png" : L"livewall_boot_a.png",
                MAX_PATH);
        if (preview_save_png(path, w, h, px))
            hr = deskwall_set(path, DWPOS_SPAN);
    }
    if (SUCCEEDED(hr)) {
        bootstill_sig(&cfg, sig);
        WritePrivateProfileStringW(L"desktop", L"boot_for", sig, ini);
        log_line(L"sign-in picture: the first frame of %s (%ux%u)", cfg.current, w, h);
        ok = TRUE;
    } else {
        log_line(L"Windows did not accept the sign-in picture (0x%08X)", (UINT)hr);
    }

done:
    preview_end();
    mem_free(px);
    CoUninitialize();
    return ok ? 0 : 1;
}
