/* natscene.c - draws one scene with the C scene player (src/native) into a PNG, or measures it. Built and run by
 * tools/native/scenes.ps1.
 *   natscene <scene folder> <base.pkg> <base_random.bin> <out.png or -> <width> <height> <seconds> [name=value ...]
 *     shaders=<file>   compiled shaders kept between runs      settings=<file>  the scene's settings, {"name": value}
 *     jump=<seconds>   a last frame that much later, as after a hiccup
 *     change=<file>    settings changed after loading           list=1           every picture it holds
 *     gpu=high         the stronger graphics card               live=<seconds>   then plays on at 30 a second and measures
 *     click=<seconds>  its button, pressed then (hold=<seconds>: for so long)
 *     ptr=<x>,<y>      the mouse, as a part of the screen       ultra=1          HDR scenes in floating point
 *     path=<file>      the mouse led along: lines of time, x, y and (if given) 1 or 0 for its button; for a time alone a
 *                      picture is kept (<out>-1.png, ...)
 *     real=1           no faster than the clock on the wall, for scenes with a clock or a script that counts real time
 *     sound=<file>     what the PC plays: rows of 129 floats, a time and the 128 bands spectrum.c made then
 *     song=<file>      what another app plays: lines of time, kind (scene.h's SONG_*) and the change; for the cover its file, or -
 * The scene is played from 0 to the time asked for in steps of 1/30 second. */
#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wincodec.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/native/scene.h"

void *nat_alloc(size_t n) { return calloc(1, n ? n : 1); }
void nat_free(void *p) { free(p); }

#define CK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("line %d: %08lx\n", __LINE__, h_); exit(3); } } while (0)

static ID3D11Device *dev;
static ID3D11DeviceContext *ctx;
static IWICImagingFactory *wic;

static Bytes map_file(const char *path) /* mapped, not read: its pages aren't this program's memory */
{
    Bytes b = { 0 };
    WCHAR w[600];
    HANDLE f, m;
    LARGE_INTEGER n;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 600);
    f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return b;
    if (GetFileSizeEx(f, &n) && n.QuadPart && (m = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL)) != NULL) {
        b.p = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
        b.n = b.p ? (size_t)n.QuadPart : 0;
        CloseHandle(m);
    }
    CloseHandle(f);
    return b;
}

static Pkg g_scene, g_base;
static Bytes g_project;
static Bytes g_before;
static const char *g_fonts = "C:/Windows/Fonts", *g_engine_fonts, *g_own;
static Bytes find(void *with, const char *name, size_t len)
{
    Bytes b;
    (void)with;
    if (len == 12 && !memcmp(name, "project.json", 12))
        return g_project;
    if (len > 9 && !memcmp(name, "livewall/", 9)) { /* livewall's own; for tests with something in front (before=) */
        b = pkg_get(&g_base, name, len);
        if (len == 19 && !memcmp(name, "livewall/scripts.js", 19) && g_before.p && b.p) {
            char *z = calloc(1, g_before.n + b.n + 1);
            memcpy(z, g_before.p, g_before.n);
            memcpy(z + g_before.n, b.p, b.n);
            b.p = (const uint8_t *)z;
            b.n += g_before.n;
        }
        return b;
    }
    b = pkg_get(&g_scene, name, len);
    return b.p ? b : pkg_get(&g_base, name, len);
}

static Bytes font(void *with, const char *name, size_t len) /* Windows' own, from fonts=<folder>, or Wallpaper Engine's, from enginefonts=<folder> */
{
    char path[600];
    Bytes b;
    (void)with;
    snprintf(path, sizeof path, "%s/%.*s", g_fonts, (int)len, name);
    b = map_file(path);
    if (!b.p && g_engine_fonts) {
        snprintf(path, sizeof path, "%s/%.*s", g_engine_fonts, (int)len, name);
        b = map_file(path);
    }
    if (!b.p) { /* those that come with livewall */
        snprintf(path, sizeof path, "%s/../fonts/%.*s", g_own, (int)len, name);
        b = map_file(path);
    }
    return b;
}

static double ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER n;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&n);
    return n.QuadPart * 1000.0 / f.QuadPart;
}

static double cpu_ms(void)
{
    FILETIME a, b, k, u;
    GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
    return ((((uint64_t)k.dwHighDateTime << 32) + k.dwLowDateTime) + (((uint64_t)u.dwHighDateTime << 32) + u.dwLowDateTime)) / 1e4;
}

static void save(ID3D11Texture2D *t, const char *path, UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC d;
    ID3D11Texture2D *r;
    D3D11_MAPPED_SUBRESOURCE m;
    IWICStream *s;
    IWICBitmapEncoder *e;
    IWICBitmapFrameEncode *f;
    WICPixelFormatGUID g = GUID_WICPixelFormat24bppBGR;
    BYTE *o = malloc((size_t)w * h * 3);
    WCHAR wide[600];
    UINT x, y;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 600);
    ID3D11Texture2D_GetDesc(t, &d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    CK(ID3D11Device_CreateTexture2D(dev, &d, NULL, &r));
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)r, (ID3D11Resource *)t);
    CK(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)r, 0, D3D11_MAP_READ, 0, &m));
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const BYTE *p = (BYTE *)m.pData + y * m.RowPitch + x * 4;
            BYTE *q = o + ((size_t)y * w + x) * 3;
            q[0] = p[2];
            q[1] = p[1];
            q[2] = p[0];
        }
    CK(IWICImagingFactory_CreateStream(wic, &s));
    CK(IWICStream_InitializeFromFilename(s, wide, GENERIC_WRITE));
    CK(IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &e));
    CK(IWICBitmapEncoder_Initialize(e, (IStream *)s, WICBitmapEncoderNoCache));
    CK(IWICBitmapEncoder_CreateNewFrame(e, &f, NULL));
    CK(IWICBitmapFrameEncode_Initialize(f, NULL));
    CK(IWICBitmapFrameEncode_SetSize(f, w, h));
    CK(IWICBitmapFrameEncode_SetPixelFormat(f, &g));
    CK(IWICBitmapFrameEncode_WritePixels(f, h, w * 3, w * h * 3, o));
    CK(IWICBitmapFrameEncode_Commit(f));
    CK(IWICBitmapEncoder_Commit(e));
    IWICBitmapFrameEncode_Release(f);
    IWICBitmapEncoder_Release(e);
    IWICStream_Release(s);
    ID3D11Texture2D_Release(r);
    free(o);
}

static const char *option(int argc, char **argv, const char *name)
{
    int i;
    size_t n = strlen(name);
    for (i = 8; i < argc; i++)
        if (!strncmp(argv[i], name, n) && argv[i][n] == '=')
            return argv[i] + n + 1;
    return NULL;
}

int main(int argc, char **argv)
{
    IDXGIFactory6 *f6;
    IDXGIAdapter1 *card;
    IDXGIAdapter3 *a3;
    DXGI_ADAPTER_DESC1 about;
    DXGI_QUERY_VIDEO_MEMORY_INFO mem;
    PROCESS_MEMORY_COUNTERS_EX own = { sizeof own };
    SceneHost host = { 0 };
    Scene *s;
    char path[600];
    const char *o, *said;
    Bytes pkg, base, kept = { 0 };
    Js project = { 0 };
    char *file = path, main_file[200] = "scene.json";
    UINT w, h, frames = 0;
    D3D_FEATURE_LEVEL level;
    double hold = 0.1, click = -1, led_t = 0;
    float led_x = 0, led_y = 0;
    int led_n = 0, led_b = 0, shots = 0;
    FILE *led = NULL, *heard = NULL;
    float row[1 + SOUND_IN];
    int row_n = 0;
    char line[80], name[MAX_PATH];
    double end, t = 0, start, loaded, played;
    FILE *song = NULL;
    static char told[9000];
    double told_t = 0;
    int told_kind = 0, told_at = 0, told_n = 0;
    GfxTex *out;
    struct { void *g; ID3D11Texture2D *t; } *inside; /* the start of GfxTex */
    if (argc < 8)
        return 2;
    w = (UINT)atoi(argv[5]);
    h = (UINT)atoi(argv[6]);
    end = atof(argv[7]);
    CK(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    CK(CreateDXGIFactory1(&IID_IDXGIFactory6, (void **)&f6));
    o = option(argc, argv, "gpu");
    CK(IDXGIFactory6_EnumAdapterByGpuPreference(f6, 0, o && *o == 'h' ? DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE : DXGI_GPU_PREFERENCE_MINIMUM_POWER,
                                                &IID_IDXGIAdapter1, (void **)&card));
    IDXGIAdapter1_GetDesc1(card, &about);
    CK(IDXGIAdapter1_QueryInterface(card, &IID_IDXGIAdapter3, (void **)&a3));
    o = option(argc, argv, "level"); /* 10.1 or 10: as an older card */
    level = !o ? D3D_FEATURE_LEVEL_11_0 : strchr(o, '.') ? D3D_FEATURE_LEVEL_10_1 : D3D_FEATURE_LEVEL_10_0;
    CK(D3D11CreateDevice((IDXGIAdapter *)card, D3D_DRIVER_TYPE_UNKNOWN, NULL,
                         (option(argc, argv, "debug") ? D3D11_CREATE_DEVICE_DEBUG : 0) | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS,
                         &level, 1, D3D11_SDK_VERSION, &dev, NULL, &ctx));
    CK(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic));
    snprintf(path, sizeof path, "%s\\project.json", argv[1]);
    g_project = map_file(path);
    if (js_open(&project, g_project))
        js_str(&project, js_get(&project, 1, "file"), main_file, sizeof main_file);
    js_close(&project);
    if (strrchr(main_file, '.'))
        *strrchr(main_file, '.') = 0;
    snprintf(path, sizeof path, "%s\\%s.pkg", argv[1], main_file);
    pkg = map_file(path);
    base = map_file(argv[2]);
    if (!pkg_open(&g_scene, pkg) || !pkg_open(&g_base, base)) {
        printf("no package: %s\n", file);
        return 2;
    }
    start = ms();
    host.find = find;
    host.font = font;
    host.w = w;
    host.h = h;
    if (option(argc, argv, "day"))
        host.day = atof(option(argc, argv, "day"));
    if (option(argc, argv, "before"))
        g_before = map_file(option(argc, argv, "before"));
    if (option(argc, argv, "fonts"))
        g_fonts = option(argc, argv, "fonts");
    g_engine_fonts = option(argc, argv, "enginefonts");
    g_own = argv[3];
    host.random = map_file(argv[3]);
    host.gfx = gfx_open_d3d11(dev, ctx, wic);
    o = option(argc, argv, "settings");
    if (o) {
        Bytes b = map_file(o);
        char *z = calloc(1, b.n + 1);
        if (b.p)
            memcpy(z, b.p, b.n);
        host.settings = z;
    }
    if (option(argc, argv, "song")) {
        song = fopen(option(argc, argv, "song"), "rb");
        host.media = song != NULL;
    }
    o = option(argc, argv, "ultra");
    host.ultra = o && *o == '1';
    o = option(argc, argv, "shaders");
    if (o)
        kept = map_file(o);
    gfx_kept(host.gfx, kept);
    s = host.gfx ? scene_open(&host) : NULL;
    if (!s) {
        printf("no scene\n");
        return 2;
    }
    {
        Str k = { 0 };
        int fresh = gfx_keep(host.gfx, &k);
        if (kept.p)
            UnmapViewOfFile(kept.p);
        if (o && fresh) {
            FILE *f = fopen(o, "wb");
            if (f) {
                fwrite(k.p, 1, k.n, f);
                fclose(f);
            }
        }
        str_free(&k);
    }
    loaded = ms() - start;
    if (option(argc, argv, "day"))
        scene_clock(s, host.day);
    said = scene_cannot(s);
    for (; *said; said = strchr(said, '\n') + 1)
        printf("  can't: %.*s\n", (int)(strchr(said, '\n') - said), said);
    if (option(argc, argv, "ptr")) {
        float x = 0.5f, y = 0.5f;
        sscanf(option(argc, argv, "ptr"), "%f,%f", &x, &y);
        scene_pointer(s, x, y);
    }
    o = option(argc, argv, "click");
    if (o)
        click = atof(o);
    if (option(argc, argv, "hold"))
        hold = atof(option(argc, argv, "hold"));
    o = option(argc, argv, "change");
    if (o) /* as if the user changed them while it plays */
        printf("  settings changed: %d\n", scene_set(s, map_file(o)));
    if (scene_keeps_files(s) != KEEP_ALL) {
        pkg_close(&g_scene);
        pkg_close(&g_base);
        UnmapViewOfFile(base.p);
    }
    if (!scene_keeps_files(s))
        UnmapViewOfFile(pkg.p);
    out = gfx_texture(host.gfx, w, h, TEX_RGBA8, NULL, 0, GFX_TARGET);
    start = ms();
    inside = (void *)out;
    if (option(argc, argv, "path"))
        led = fopen(option(argc, argv, "path"), "r");
    if (option(argc, argv, "sound"))
        heard = fopen(option(argc, argv, "sound"), "rb");
    while (t + 1 / 30.0 <= end + 1e-6) {
        t += 1 / 30.0;
        for (; heard && (row_n || (row_n = (int)fread(row, sizeof row, 1, heard)) == 1) && row[0] <= t; row_n = 0)
            scene_sound(s, row + 1);
        for (; song && scene_asks(s) && (told_n || (told_n = fgets(told, sizeof told, song) && sscanf(told, "%lf %d %n", &told_t, &told_kind, &told_at) == 2)) && told_t <= t; told_n = 0) {
            Bytes b;
            told[strcspn(told, "\r\n")] = 0;
            b.p = (const uint8_t *)told + told_at;
            b.n = strlen(told + told_at);
            if (told_kind == SONG_COVER) {
                double from = ms();
                scene_cover(s, told[told_at] == '-' ? (Bytes){ 0 } : map_file(told + told_at));
                printf("  a cover in %.1f ms\n", ms() - from);
            } else {
                scene_song(s, told_kind, b);
            }
        }
        for (; led; led_n = 0) { /* what of the path came before this frame */
            if (!led_n && (!fgets(line, sizeof line, led) || (led_n = sscanf(line, "%lf %f %f %d", &led_t, &led_x, &led_y, &led_b)) < 1)) {
                fclose(led);
                led = NULL;
                break;
            }
            if (led_t > t)
                break;
            if (led_n >= 3) {
                scene_pointer(s, led_x, led_y);
                if (led_n == 4)
                    scene_button(s, led_b);
            } else { /* the screen still shows the frame before */
                snprintf(name, sizeof name, "%s-%d.png", argv[4], ++shots);
                save(inside->t, name, w, h);
            }
        }
        if (click >= 0) /* down for a tenth of a second, or for hold= seconds */
            scene_button(s, t >= click && t < click + hold);
        scene_videos(s, t + 1 / 30.0 <= end + 1e-6 && !option(argc, argv, "every") ? VIDEOS_WAIT : VIDEOS_LIVE); /* every: decode each of a video's frames */
        scene_frame(s, t, 1 / 30.0, out, w, h);
        if (++frames % 8 == 0 || option(argc, argv, "real"))
            ID3D11DeviceContext_Flush(ctx);
        if (option(argc, argv, "real") && ms() - start < t * 1000)
            Sleep((DWORD)(t * 1000 - (ms() - start)));
    }
    o = option(argc, argv, "jump");
    if (o) { /* as after the PC slept: the time goes on by so much, the scene moves on by a quarter of a second */
        t += atof(o);
        scene_frame(s, t, 0.25, out, w, h);
    }
    if (argv[4][0] != '-')
        save(inside->t, argv[4], w, h);
    played = ms() - start;
    said = scene_notes(s);
    if (*said)
        printf("  its scripts say: %s\n", said);
    if (s->scripts)
        printf("  scripts hold %.1f MB\n", scripts_memory(s) / 1048576.0);
    o = option(argc, argv, "live");
    if (o) { /* frames at their pace, each shown to nobody but finished: what playing costs */
        double until = atof(o) * 1000, from, c0;
        UINT n = 0;
        D3D11_QUERY_DESC q = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
        ID3D11Query *all, *a, *b;
        double gpu = 0;
        UINT counted = 0;
        CK(ID3D11Device_CreateQuery(dev, &q, &all));
        q.Query = D3D11_QUERY_TIMESTAMP;
        CK(ID3D11Device_CreateQuery(dev, &q, &a));
        CK(ID3D11Device_CreateQuery(dev, &q, &b));
        c0 = cpu_ms();
        from = ms();
        while (ms() - from < until) {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d;
            UINT64 x, y;
            t += 1 / 30.0;
            ID3D11DeviceContext_Begin(ctx, (ID3D11Asynchronous *)all);
            ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)a);
            scene_frame(s, t, 1 / 30.0, out, w, h);
            ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)b);
            ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)all);
            ID3D11DeviceContext_Flush(ctx);
            n++;
            while (ms() - from < n * 1000 / 30.0)
                Sleep(4);
            if (ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)all, &d, sizeof d, 0) == S_OK && !d.Disjoint &&
                ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)a, &x, 8, 0) == S_OK &&
                ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)b, &y, 8, 0) == S_OK) {
                gpu += (double)(y - x) * 1000 / d.Frequency;
                counted++;
            }
        }
        printf("  %u frames: processor %.1f ms a second, card %.2f ms a frame\n", n, (cpu_ms() - c0) * 1000 / (ms() - from), counted ? gpu / counted : 0);
    }
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&own, sizeof own);
    IDXGIAdapter3_QueryVideoMemoryInfo(a3, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &mem);
    printf("  %ls: loaded in %.0f ms, %u frames in %.0f ms, memory %.1f MB, card %.1f MB, %u drawings a frame noted, %u links\n", about.Description, loaded, frames, played,
           own.PrivateUsage / 1048576.0, mem.CurrentUsage / 1048576.0, s->notes, s->links);
    if (option(argc, argv, "list")) { /* every picture held, and what for */
        uint32_t i;
        for (i = 0; i < s->pics; i++)
            printf("  %s %ux%u format %d%s%s\n", s->pic[i]->target ? "working" : "file   ", s->pic[i]->w, s->pic[i]->h, s->pic[i]->format, s->pic[i]->held ? " held" : "",
                   s->pic[i]->in_use ? " in use" : "");
    }
    gfx_drop(out);
    scene_close(s);
    gfx_close(host.gfx);
    return 0;
}
