/* scenehelp.c - see scenehelp.h. Never include src/gfx.h here: the scene
 * player has a gfx.h of its own (src/native). */
#include "common.h"
#include "scenehelp.h"
#include "scenepack.h"
#include "libc.h"
#include "native/scene.h"
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wincodec.h>

#define STEP (1.0 / 30.0)  /* previews play up to their moment in these steps */
#define LONGEST_STEP 0.25  /* after a hiccup the scene moves on by this at most, as there */
#define SETTLE_MS 5000     /* playing: what only loading needed goes back to Windows after this, and scripts' mistakes are told */
#define NO_LIBC 0xC06D007F /* what libc.c raises when a function it doesn't have is called */
#define CARD_MS 10000      /* Windows resets a stuck card well before this */
#define IDLE_MS 2000       /* paused: memory goes back after this */

static SceneShare *sh;
static ID3D11Device *dev;
static ID3D11DeviceContext *ctx;
static IWICImagingFactory *wic;
static Gfx *g;
static Scene *scene;
static IDXGIKeyedMutex *km;
static GfxTex *out;
static UINT out_w, out_h;
static double at, last; /* the scene's own time; the engine's at the last frame */
static LONG frames;

static int fail(LONG where, HRESULT hr)
{
    sh->error = FAILED(hr) ? hr : E_FAIL;
    sh->error_at = where;
    InterlockedExchange(&sh->state, SCENE_FAILED);
    return 1;
}

static void say(char to[SCENE_SAID], const char *what)
{
    int n;
    for (n = 0; what[n] && n < SCENE_SAID - 1; n++)
        to[n] = what[n];
    to[n] = 0;
}

/* Only watched for when Windows' C library couldn't be loaded: just scripts and text call it. */
static LONG CALLBACK libc_missed(EXCEPTION_POINTERS *x)
{
    if (x->ExceptionRecord->ExceptionCode != NO_LIBC)
        return EXCEPTION_CONTINUE_SEARCH;
    TerminateProcess(GetCurrentProcess(), (UINT)fail(SCENE_AT_LIBRARY, HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND)));
    return EXCEPTION_CONTINUE_SEARCH;
}

static HANDLE next_handle(const WCHAR **s)
{
    UINT64 v = 0;
    while (**s == ' ')
        (*s)++;
    for (; **s >= '0' && **s <= '9'; (*s)++)
        v = v * 10 + (UINT64)(**s - '0');
    return (HANDLE)(ULONG_PTR)v;
}

/* The device has to be on the engine's graphics card to share a texture. */
static HRESULT make_device(void)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    IDXGIFactory1 *fac = NULL;
    IDXGIAdapter1 *ad = NULL;
    DXGI_ADAPTER_DESC1 d;
    UINT i;
    HRESULT hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&fac);
    for (i = 0; SUCCEEDED(hr) && IDXGIFactory1_EnumAdapters1(fac, i, &ad) == S_OK; i++) {
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &d)) && d.AdapterLuid.LowPart == sh->adapter.LowPart &&
            d.AdapterLuid.HighPart == sh->adapter.HighPart)
            break;
        RELEASE(ad);
    }
    RELEASE(fac);
    if (!ad)
        return FAILED(hr) ? hr : DXGI_ERROR_NOT_FOUND;
    /* One thread draws, here and in the driver: a wallpaper's frames are small, and each thread costs memory. Several
       make shaders and textures while the scene opens (work.h). */
    hr = D3D11CreateDevice((IDXGIAdapter *)ad, D3D_DRIVER_TYPE_UNKNOWN, NULL,
                           D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS,
                           levels, sizeof levels / sizeof levels[0], D3D11_SDK_VERSION, &dev, NULL, &ctx);
    RELEASE(ad);
    return hr;
}

/* A file as memory: its pages are the file's own, not this program's. */
static Bytes map_memory(UINT64 handle, UINT64 n)
{
    HANDLE m = (HANDLE)(ULONG_PTR)handle;
    Bytes b = {0};
    b.p = m ? (const uint8_t *)MapViewOfFile(m, FILE_MAP_READ, 0, 0, (SIZE_T)n) : NULL;
    b.n = b.p ? (size_t)n : 0;
    if (m)
        CloseHandle(m);
    return b;
}

static Bytes map_file(UINT64 handle)
{
    HANDLE f = (HANDLE)(ULONG_PTR)handle, m;
    LARGE_INTEGER n;
    Bytes b = {0};
    if (f && GetFileSizeEx(f, &n) && n.QuadPart > 0 && (m = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL)) != NULL) {
        b.p = (const uint8_t *)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
        b.n = b.p ? (size_t)n.QuadPart : 0;
        CloseHandle(m);
    }
    if (f)
        CloseHandle(f);
    return b;
}

/* The same, copied: this one stays open while the scene plays, and a mapped file can't be updated by Steam. */
static Bytes copy_file(UINT64 handle)
{
    Bytes m = map_file(handle), b = {0};
    BYTE *p = m.p ? (BYTE *)mem_alloc(m.n) : NULL;
    if (p) {
        memcpy(p, m.p, m.n);
        b.p = p;
        b.n = m.n;
    }
    if (m.p)
        UnmapViewOfFile(m.p);
    return b;
}

typedef struct {
    Bytes project;
    Pkg scene, base;
} Files;

static Bytes find(void *with, const char *name, size_t len)
{
    Files *f = (Files *)with;
    Bytes b;
    if (len == 12 && !memcmp(name, "project.json", 12))
        return f->project;
    if (len >= 9 && !memcmp(name, "livewall", 8) && (name[8] == '/' || name[8] == '\\'))
        return pkg_get(&f->base, name, len); /* livewall's own: never the scene's */
    b = pkg_get(&f->scene, name, len);
    return b.p ? b : pkg_get(&f->base, name, len);
}

static Bytes fonts[SCENE_FONTS];
static BOOL font_asked[SCENE_FONTS];

static Bytes own_font(const WCHAR *name) /* one that comes with livewall */
{
    Bytes b = {0};
    DWORD n;
    b.p = pack_file(L"FONTS", name, &n);
    b.n = b.p ? n : 0;
    return b;
}

/* One of the fonts the engine has opened for us, or that come with livewall. The name can come from the scene: it is only looked up. */
static Bytes font(void *with, const char *name, size_t len)
{
    Bytes none = {0};
    UINT i;
    (void)with;
    for (i = 0; i < SCENE_FONTS; i++) {
        const WCHAR *is = kSceneFonts[i];
        size_t k = 0;
        while (k < len && is[k] && is[k] == (WCHAR)(BYTE)name[k])
            k++;
        if (k < len || is[k])
            continue;
        if (!font_asked[i]) {
            font_asked[i] = TRUE;
            fonts[i] = i < SCENE_WINDOWS_FONTS ? map_file(sh->font[i]) : own_font(is);
        }
        return fonts[i];
    }
    return none;
}

/* The scene is open: only Windows' own are still asked for, when a text gets letters its font hasn't. Those that were asked for
   stay mapped, as its texts may need them; their pages are Windows' to take back. */
static void fonts_done(void)
{
    UINT i;
    for (i = SCENE_WINDOWS_FONTS; i < SCENE_FONTS; i++)
        font_asked[i] = TRUE;
}

/* What the scripts keep for the next time, until the engine can take it. */
static char stored[SCENE_STORED];
static LONG stored_n;

static void store(void *with, const char *text, size_t n)
{
    (void)with;
    if (!n || n > sizeof stored)
        return;
    memcpy(stored, text, n);
    stored_n = (LONG)n;
}

static void give_stored(void)
{
    if (!stored_n || sh->stored_seen != sh->stored_gen)
        return;
    memcpy(sh->stored, stored, (size_t)stored_n);
    sh->stored_size = stored_n;
    stored_n = 0;
    InterlockedIncrement(&sh->stored_gen);
}

static double time_of_day(void) /* 0 to 1 */
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    return (t.wHour * 3600 + t.wMinute * 60 + t.wSecond + t.wMilliseconds / 1000.0) / 86400;
}

static Str fresh; /* compiled shaders to keep, until the engine has taken them */

static int load(void)
{
    static Files f;
    SceneHost host = {0};
    SceneBase base;
    Bytes pkg = sh->loose ? map_memory(sh->package, sh->loose) : map_file(sh->package), kept = map_file(sh->kept), b;

    f.project = copy_file(sh->project);
    if (!pkg.p || !f.project.p || !scene_base_open(&base))
        return fail(SCENE_AT_FILES, HRESULT_FROM_WIN32(GetLastError()));
    b.p = base.base;
    b.n = base.base_size;
    if (!pkg_open(&f.scene, pkg) || !pkg_open(&f.base, b))
        return fail(SCENE_AT_FILES, HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
    g = gfx_open_d3d11(dev, ctx, wic);
    if (!g)
        return fail(SCENE_AT_DEVICE, E_OUTOFMEMORY);
    host.find = find;
    host.with = &f;
    host.random.p = base.random;
    host.random.n = base.random_size;
    host.gfx = g;
    host.settings = sh->settings;
    host.ultra = sh->ultra != 0;
    host.w = sh->w;
    host.h = sh->h;
    host.day = time_of_day();
    host.media = sh->media != 0;
    host.aloud = sh->aloud != 0;
    host.stored = sh->stored[0] ? sh->stored : NULL;
    host.store = store;
    host.font = font;
    gfx_kept(g, kept);
    scene = scene_open(&host);
    if (!scene)
        return fail(SCENE_AT_SCENE, E_FAIL);
    say(sh->cannot, scene_cannot(scene));
    fonts_done();
    if (gfx_keep(g, &fresh) && fresh.n && fresh.n < 0x7FFFFFFF)
        sh->fresh_size = (LONG)fresh.n;
    else
        str_free(&fresh);
    if (kept.p)
        UnmapViewOfFile(kept.p);
    if (scene_keeps_files(scene) != KEEP_ALL) {
        pkg_close(&f.scene);
        pkg_close(&f.base);
        mem_free(base.all);
    }
    if (!scene_keeps_files(scene))
        UnmapViewOfFile(pkg.p);
    sh->hears = scene_hears(scene);
    sh->asks = scene_asks(scene);
    return 0;
}

static void give_shaders(void)
{
    void *to;
    if (!fresh.p || !sh->fresh)
        return;
    to = MapViewOfFile((HANDLE)(ULONG_PTR)sh->fresh, FILE_MAP_WRITE, 0, 0, fresh.n);
    if (to) {
        memcpy(to, fresh.p, fresh.n);
        UnmapViewOfFile(to);
        InterlockedExchange(&sh->fresh_done, 1);
    }
    CloseHandle((HANDLE)(ULONG_PTR)sh->fresh);
    str_free(&fresh);
}

static HRESULT open_texture(void)
{
    ID3D11Device1 *d1 = NULL;
    ID3D11Texture2D *t = NULL;
    D3D11_TEXTURE2D_DESC d;
    HANDLE h = (HANDLE)(ULONG_PTR)sh->tex;
    HRESULT hr;
    gfx_drop(out);
    out = NULL;
    RELEASE(km);
    hr = ID3D11Device_QueryInterface(dev, &IID_ID3D11Device1, (void **)&d1);
    if (SUCCEEDED(hr))
        hr = ID3D11Device1_OpenSharedResource1(d1, h, &IID_ID3D11Texture2D, (void **)&t);
    if (SUCCEEDED(hr))
        hr = ID3D11Texture2D_QueryInterface(t, &IID_IDXGIKeyedMutex, (void **)&km);
    if (SUCCEEDED(hr)) {
        ID3D11Texture2D_GetDesc(t, &d);
        out_w = d.Width;
        out_h = d.Height;
        out = gfx_wrap(g, t);
        hr = out ? S_OK : E_FAIL;
    }
    RELEASE(t);
    RELEASE(d1);
    CloseHandle(h);
    return hr;
}

static HRESULT own_texture(void)
{
    ID3D11Texture2D *t = NULL;
    D3D11_TEXTURE2D_DESC d = {0};
    HRESULT hr;
    d.Width = out_w = sh->w;
    d.Height = out_h = sh->h;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture2D(dev, &d, NULL, &t);
    if (SUCCEEDED(hr))
        out = gfx_wrap(g, t);
    RELEASE(t);
    return SUCCEEDED(hr) && !out ? E_FAIL : hr;
}

static void step(double to, double dt)
{
    scene_clock(scene, time_of_day());
    at = to;
    scene_frame(scene, at, dt, out, out_w, out_h);
}

/* Until the graphics card has done all it was given. The keyed mutex alone doesn't see to that: on an Intel card
   the engine got a texture not drawn yet (white) when much was queued (2026-12-25). */
static HRESULT card_done(void)
{
    static IDXGIDevice2 *d2;
    static HANDLE done;
    HRESULT hr = S_OK;
    if (!d2)
        hr = ID3D11Device_QueryInterface(dev, &IID_IDXGIDevice2, (void **)&d2);
    if (!done)
        done = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (SUCCEEDED(hr))
        hr = IDXGIDevice2_EnqueueSetEvent(d2, done); /* this also sends what is waiting to the card */
    if (SUCCEEDED(hr) && WaitForSingleObject(done, CARD_MS) != WAIT_OBJECT_0)
        hr = DXGI_ERROR_DEVICE_HUNG;
    return hr;
}

/* S_FALSE: the engine had the texture; try again. */
static HRESULT draw(void)
{
    double dt = frames ? sh->time - last : 0;
    HRESULT hr = S_OK;
    if (!out && sh->alone)
        hr = own_texture();
    if (FAILED(hr))
        return hr;
    if (!out)
        return S_OK; /* asked for before there is a texture: the engine asks again */
    if (km)
        hr = IDXGIKeyedMutex_AcquireSync(km, 0, 100);
    if (hr != S_OK)
        hr = IDXGIKeyedMutex_AcquireSync(km, 1, 100); /* a frame nobody took */
    if (hr != S_OK)
        return FAILED(hr) ? hr : S_FALSE;
    last = sh->time;
    if (!(dt > 0))
        dt = 0;
    scene_pointer(scene, sh->mouse[0], sh->mouse[1]);
    scene_button(scene, sh->button);
    if (sh->hears)
        scene_sound(scene, sh->sound);
    if (!frames && sh->run_to > 0) {
        LONG n = 0;
        while (at + STEP <= sh->run_to + 1e-6) {
            scene_videos(scene, at + 2 * STEP <= sh->run_to + 1e-6 ? VIDEOS_WAIT : VIDEOS_EXACT); /* only the last frame is seen */
            step(at + STEP, STEP);
            if (++n % 8 == 0)
                ID3D11DeviceContext_Flush(ctx);
        }
        if (!n)
            step(at, 0);
        scene_videos(scene, VIDEOS_LIVE);
    } else {
        step(at + dt, dt < LONGEST_STEP ? dt : LONGEST_STEP);
    }
    frames++;
    hr = card_done();
    if (SUCCEEDED(hr) && km)
        hr = IDXGIKeyedMutex_ReleaseSync(km, 1);
    gfx_handed_over(out);
    return FAILED(hr) ? hr : ID3D11Device_GetDeviceRemovedReason(dev);
}

/* News of the playing song. */
static void hear_song(void)
{
    static char text[SCENE_SONG]; /* scripts get their own copy, so a second look can't differ */
    Bytes b;
    HANDLE h = (HANDLE)(ULONG_PTR)sh->cover;
    int kind, from = 0;
    memcpy(text, sh->song, sizeof text);
    text[SCENE_SONG - 1] = 0;
    for (kind = 0; kind < SONG_COVER && from < SCENE_SONG; kind++, from += (int)b.n + 1) {
        b.p = (const uint8_t *)text + from;
        b.n = strlen(text + from);
        if (b.n)
            scene_song(scene, kind, b);
    }
    if (sh->cover_n >= 0) {
        b.n = (size_t)sh->cover_n;
        b.p = b.n ? (const uint8_t *)MapViewOfFile(h, FILE_MAP_READ, 0, 0, b.n) : NULL;
        if (!b.p)
            b.n = 0;
        scene_cover(scene, b);
        if (b.p)
            UnmapViewOfFile(b.p);
        if (h)
            CloseHandle(h);
    }
    InterlockedExchange(&sh->song_seen, sh->song_gen);
}

static void give_back(void)
{
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

int scenehelp_run(const WCHAR *args)
{
    HANDLE share = next_handle(&args), waits[2];
    LONG tex_gen = 0, settings_gen = 0, playing = 0, ultra;
    BOOL settled = FALSE, idle = FALSE;
    DWORD ready, r;
    HRESULT hr;

    waits[0] = next_handle(&args);
    waits[1] = next_handle(&args);
    sh = (SceneShare *)MapViewOfFile(share, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SceneShare));
    if (!sh)
        return 1;
    sh->when[SCENE_UP] = GetTickCount();
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    if (!libc_load())
        AddVectoredExceptionHandler(1, libc_missed);
#ifdef LW_TEST_SCENE
    ready = GetTickCount();
#endif
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic);
    if (SUCCEEDED(hr))
        hr = make_device();
    if (FAILED(hr))
        return fail(SCENE_AT_DEVICE, hr);
    sh->when[SCENE_CARD] = GetTickCount();
    ultra = sh->ultra;
    if (load())
        return 1;
#ifdef LW_TEST_SCENE
    sh->load_ms = (LONG)(GetTickCount() - ready);
#endif
    ready = sh->when[SCENE_LOADED] = GetTickCount();
    InterlockedExchange(&sh->state, SCENE_READY);

    for (;;) {
        r = WaitForMultipleObjects(2, waits, FALSE, idle ? INFINITE : IDLE_MS);
        if (r == WAIT_TIMEOUT) { /* paused */
            give_back();
            idle = TRUE;
            continue;
        }
        if (r != WAIT_OBJECT_0 || sh->quit)
            break; /* the engine is gone or done with us */
        give_shaders();
        if (sh->playing != playing) {
            playing = sh->playing;
            scene_hush(scene, !playing);
        }
        if (sh->tex_gen != tex_gen) {
            tex_gen = sh->tex_gen;
            hr = open_texture();
            if (FAILED(hr))
                return fail(SCENE_AT_TEXTURE, hr);
        }
        if (sh->ultra != ultra) {
            ultra = sh->ultra;
            scene_ultra(scene, ultra);
        }
        if (sh->settings_gen != settings_gen) {
            Bytes b;
            int said;
            settings_gen = sh->settings_gen;
            b.p = (const uint8_t *)sh->settings;
            b.n = strlen(sh->settings);
            said = scene_set(scene, b);
            InterlockedExchange(&sh->settings_seen, settings_gen);
            if (said == 2) {
                InterlockedExchange(&sh->state, SCENE_AGAIN);
                break;
            }
        }
        if (sh->song_gen != sh->song_seen)
            hear_song();
        if (sh->want != sh->drawn) {
            LONG want = sh->want;
            LARGE_INTEGER a, b, q;
            QueryPerformanceFrequency(&q);
            QueryPerformanceCounter(&a);
            hr = draw();
            if (FAILED(hr))
                return fail(SCENE_AT_FRAME, hr);
            QueryPerformanceCounter(&b);
            sh->took_us = (LONG)((b.QuadPart - a.QuadPart) * 1000000 / q.QuadPart);
#ifdef LW_TEST_SCENE
            sh->total_us += sh->took_us;
            if (sh->took_us > sh->slowest_us && want > 1)
                sh->slowest_us = sh->took_us;
#endif
            idle = FALSE;
            if (hr == S_FALSE) {
                SetEvent(waits[0]);
                continue;
            }
            sh->hears = scene_hears(scene);
            sh->asks = scene_asks(scene);
            give_stored();
            if (!sh->when[SCENE_DREW])
                sh->when[SCENE_DREW] = GetTickCount();
            InterlockedExchange(&sh->drawn, want);
            if (!settled && GetTickCount() - ready > SETTLE_MS) {
                say(sh->notes, scene_notes(scene));
                say(sh->cannot, scene_cannot(scene)); /* a script may have made more layers by now */
                InterlockedExchange(&sh->notes_there, 1);
                give_back();
                settled = TRUE;
            }
        }
    }
    return 0; /* ending the process frees the rest, faster than piece by piece */
}
