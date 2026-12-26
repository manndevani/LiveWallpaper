/* src_video.c - video, decoded in a sandboxed helper process (decoder.c).
 * Anything Windows can play works (MP4/H.264, HEVC, WebM/VP9 and AV1 when
 * their codecs are installed), muted and looped.
 *
 * This side opens the file, starts the helper with that one file handle,
 * and shares a texture with it on the graphics card. Each new frame is one
 * copy on the card into our back buffer; nothing passes through memory, so
 * a 4K video costs what it did when we decoded it ourselves. Media
 * Foundation is never loaded into this process. */
#include "common.h"
#include "config.h"
#include "source.h"
#include "decoder.h"
#include "sandbox.h"
#include <d3d11_1.h>

#define FIRST_MS 5000 /* made ready ahead: with no picture by then it is shown as it is */

static struct Playing {
    Sandboxed helper;
    DecodeShare *sh;
    HANDLE kick;
    ID3D11Texture2D *tex;
    IDXGIKeyedMutex *km;
    UINT tex_w, tex_h;
    BOOL broken;
    BOOL told;            /* which player, logged once per file */
    BOOL elsewhere;       /* made ready for another graphics card than the one in use then */
    WCHAR path[MAX_PATH]; /* kept for v_park */
    double parked_at;
    DWORD opened;
} v, ahead; /* ahead: made ready while another wallpaper plays; it takes v's place for a moment to be worked on */

static const WCHAR *stage(LONG at)
{
    switch (at) {
    case DECODE_AT_DEVICE: return L"opening the graphics card";
    case DECODE_AT_ENGINE: return L"starting Media Foundation";
    case DECODE_AT_SOURCE: return L"opening the file";
    case DECODE_AT_PLAYBACK: return L"playing";
    case DECODE_AT_TEXTURE: return L"opening the shared picture";
    default: return L"starting";
    }
}

static void drop_texture(void)
{
    RELEASE(v.km);
    RELEASE(v.tex);
    v.tex_w = v.tex_h = 0;
}

static void v_close(void)
{
    if (v.sh) {
        v.sh->quit = 1;
        SetEvent(v.kick);
        if (v.helper.process)
            WaitForSingleObject(v.helper.process, 1000); /* let it close cleanly */
    }
    sandbox_end(&v.helper);
    drop_texture();
    if (v.sh)
        UnmapViewOfFile(v.sh);
    v.sh = NULL;
    if (v.kick)
        CloseHandle(v.kick);
    v.kick = NULL;
    /* Forget the video's buffer size; the engine resizes for whatever comes
       next (and v_draw asks again after a park). */
    gfx.fix_w = gfx.fix_h = 0;
}

static void swap(void)
{
    struct Playing p = v;
    v = ahead;
    ahead = p;
}

static void v_next_drop(void)
{
    UINT w = gfx.fix_w, h = gfx.fix_h;
    swap();
    v_close();
    swap();
    gfx.fix_w = w; /* those of the video that still plays */
    gfx.fix_h = h;
}

/* TRUE: the video made ready is the open one now. */
static BOOL next_taken(const WCHAR *path)
{
    LUID now;
    if (!ahead.sh)
        return FALSE;
    if (str_ieq(ahead.path, path) && gfx_adapter(&now) && !memcmp(&now, &ahead.sh->adapter, sizeof now)) {
        memset(&v, 0, sizeof v);
        swap();
        v.elsewhere = FALSE;
        return TRUE;
    }
    v_next_drop();
    return FALSE;
}

static BOOL open_on(const WCHAR *path, const LUID *card)
{
    SECURITY_ATTRIBUTES inh = {sizeof inh, NULL, TRUE};
    HANDLE file, map, self = NULL, pass[4];
    WCHAR args[96];
    BOOL ok;

    v.broken = FALSE;
    if (path != v.path) {
        v.told = FALSE; /* not again on each unpark */
        str_copy(v.path, path, MAX_PATH); /* remembered for v_park */
        v.parked_at = 0;
    }
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, &inh, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    map = CreateFileMappingW(INVALID_HANDLE_VALUE, &inh, PAGE_READWRITE, 0, sizeof(DecodeShare), NULL);
    v.kick = CreateEventW(&inh, FALSE, FALSE, NULL);
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE, TRUE, 0);
    v.sh = map ? (DecodeShare *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DecodeShare)) : NULL;
    ok = v.sh && v.kick && self && (card || gfx_adapter(&v.sh->adapter));
    v.elsewhere = card != NULL;
    v.opened = GetTickCount();
    if (ok) {
        if (card)
            v.sh->adapter = *card;
        v.sh->file = (UINT64)(ULONG_PTR)file;
        str_copy(v.sh->ext, path_ext(path), 16);
        v.sh->fit = source_fit;
        v.sh->speed = source_speed;
        v.sh->fps_cap = source_fps;
        v.sh->aloud = source_aloud;
        if (v.parked_at > 0) { /* back from a park: carry on where it stopped */
            v.sh->seek_to = v.parked_at;
            v.sh->seek_gen = 1;
        }
        wsprintfW(args, L"%s %u %u %u", DECODE_FLAG, (UINT)(ULONG_PTR)map, (UINT)(ULONG_PTR)v.kick,
                  (UINT)(ULONG_PTR)self);
        pass[0] = map;
        pass[1] = v.kick;
        pass[2] = self;
        pass[3] = file;
        ok = sandbox_start(args, pass, 4, SANDBOX_MB, &v.helper);
    }
    /* The helper has its own copies now. */
    CloseHandle(file);
    if (map)
        CloseHandle(map);
    if (self)
        CloseHandle(self);
    if (!ok) {
        log_line(L"video: cannot open %s", path);
        v_close();
        return FALSE;
    }
    return TRUE;
}

static BOOL v_open(const WCHAR *path, SourceInfo *info)
{
    if (!next_taken(path) && !open_on(path, NULL))
        return FALSE;
    info->animated = TRUE;
    info->full_res = TRUE;
    info->tick_fps = 60; /* check for new frames often; we only present when one arrives */
    return TRUE;
}

static BOOL v_next_open(const WCHAR *path, const LUID *card)
{
    BOOL ok;
    v_next_drop();
    swap();
    memset(&v, 0, sizeof v);
    ok = open_on(path, card);
    swap();
    return ok;
}

static void v_play(BOOL on)
{
    if (!v.sh)
        return;
    v.sh->speed = source_speed;
    v.sh->fps_cap = source_fps;
    v.sh->playing = on;
    SetEvent(v.kick);
}

/* A texture the size of our back buffer (or what that will be), shared with the helper. */
static BOOL make_texture(UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC d;
    IDXGIResource1 *res = NULL;
    HANDLE share = NULL, theirs = NULL;
    BOOL ok;

    drop_texture();
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; /* the helper draws into it */
    d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &v.tex)) &&
         SUCCEEDED(ID3D11Texture2D_QueryInterface(v.tex, &IID_IDXGIKeyedMutex, (void **)&v.km)) &&
         SUCCEEDED(ID3D11Texture2D_QueryInterface(v.tex, &IID_IDXGIResource1, (void **)&res)) &&
         SUCCEEDED(IDXGIResource1_CreateSharedHandle(res, NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                                                     NULL, &share)) &&
         DuplicateHandle(GetCurrentProcess(), share, v.helper.process, &theirs, 0, FALSE,
                         DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE);
    RELEASE(res);
    if (!ok) {
        if (share && !theirs)
            CloseHandle(share);
        drop_texture();
        if (!v.broken)
            log_line(L"video: cannot share a picture with the helper (0x%08X)", GetLastError());
        v.broken = TRUE;
        return FALSE;
    }
    v.tex_w = w;
    v.tex_h = h;
    v.sh->tex = (UINT64)(ULONG_PTR)theirs;
    v.sh->tex_w = v.tex_w;
    v.sh->tex_h = v.tex_h;
    InterlockedIncrement(&v.sh->tex_gen);
    SetEvent(v.kick);
    return TRUE;
}

static BOOL v_draw(const FrameInfo *f, BOOL force)
{
    BOOL asked = FALSE;
    HRESULT hr;
    (void)f;

    if (!v.sh || !gfx.backbuf || v.broken)
        return FALSE;
    if (!v.sh->video_w || !v.sh->video_h)
        return FALSE; /* not loaded yet */
    if (!v.told) {
        v.told = TRUE;
        if (v.sh->player == DECODE_PLAYER_ENGINE)
            log_line(L"video: %s plays on Media Foundation's media engine, which uses more memory (0x%08X)",
                     path_file(v.path), (UINT)v.sh->fallback);
    }
#if LW_TEST_SANDBOX
    {
        static BOOL told_test;
        if (!told_test) {
            told_test = TRUE;
            log_line(L"sandbox test: read a file %u, list a folder %u, connect %u (0 = it worked)", v.sh->test[0],
                     v.sh->test[1], v.sh->test[2]);
        }
    }
#endif
    /* A video smaller than the screen is drawn at its own size and the
       compositor stretches it (gfx_content_size). */
    if (!gfx_content_size(v.sh->video_w, v.sh->video_h) || !gfx.backbuf)
        return FALSE;
    v.sh->fps_cap = source_fps;
    if (v.sh->fit != (LONG)source_fit) {
        v.sh->fit = source_fit;
        InterlockedIncrement(&v.sh->redraw_gen);
        SetEvent(v.kick);
        asked = TRUE;
    }
    if (!v.tex || v.tex_w != gfx.bw || v.tex_h != gfx.bh) {
        if (!make_texture(gfx.bw, gfx.bh))
            return FALSE;
        asked = TRUE;
    }
    /* Key 1: a new frame. When the picture must be drawn now (a resize, a
       new fit, also while paused), wait a moment for the helper's redraw,
       or take the last frame again (key 0). */
    hr = IDXGIKeyedMutex_AcquireSync(v.km, 1, force && asked ? 250 : 0);
    if (hr != S_OK && force)
        hr = IDXGIKeyedMutex_AcquireSync(v.km, 0, 0);
    if (hr != S_OK && force)
        hr = IDXGIKeyedMutex_AcquireSync(v.km, 1, 20); /* the helper is drawing in it: that one, then */
    if (hr != S_OK)
        return FALSE;
    /* Same size and format, so a plain copy on the card. (Drawing it with a
       shader instead cost the same: FINDINGS.md.) */
    gfx_unbind();
    ID3D11DeviceContext_CopyResource(gfx.ctx, (ID3D11Resource *)gfx.backbuf, (ID3D11Resource *)v.tex);
    IDXGIKeyedMutex_ReleaseSync(v.km, 0);
    return TRUE;
}

static BOOL v_failed(void)
{
    DWORD code = 0;
    if (v.broken)
        return TRUE;
    if (!v.sh)
        return FALSE;
    if (v.sh->state == DECODE_FAILED) {
        log_line(L"video: %s failed while %s (0x%08X)", path_file(v.path), stage(v.sh->error_at),
                 (UINT)v.sh->error);
        v.broken = TRUE;
    } else if (v.helper.process && WaitForSingleObject(v.helper.process, 0) == WAIT_OBJECT_0) {
        GetExitCodeProcess(v.helper.process, &code);
        log_line(L"video: the helper for %s stopped (0x%08X)", path_file(v.path), code);
        v.broken = TRUE;
    }
    return v.broken;
}

/* The first picture is waited for, paused, and left in the texture for v_draw. */
static NextState v_next(double time, UINT *us)
{
    NextState n = NEXT_WAIT;
    UINT w, h;
    (void)time;
    *us = 0;
    swap();
    if (!v.sh || v_failed()) {
        n = NEXT_FAILED;
    } else if (GetTickCount() - v.opened > FIRST_MS) {
        n = NEXT_DREW;
    } else if (!v.sh->video_w || !v.sh->video_h) {
        n = NEXT_WAIT;
    } else if (v.elsewhere) {
        n = NEXT_DREW; /* its picture comes after the change of card */
    } else if (!v.tex) {
        gfx_content(v.sh->video_w, v.sh->video_h, &w, &h);
        make_texture(w ? w : gfx.ww, h ? h : gfx.wh);
    } else if (IDXGIKeyedMutex_AcquireSync(v.km, 1, 0) == S_OK) {
        IDXGIKeyedMutex_ReleaseSync(v.km, 1);
        n = NEXT_DREW;
    }
    swap();
    return n;
}

void video_preview_seek(double at)
{
    LONG gen;
    int i;
    for (i = 0; i < 100 && v.sh && v.sh->state != DECODE_FAILED && !(v.sh->length > 0); i++)
        Sleep(30);
    if (!v.sh || !(v.sh->length > 0))
        return;
    if (at > v.sh->length / 3)
        at = v.sh->length / 3;
    v.sh->seek_to = at;
    gen = InterlockedIncrement(&v.sh->seek_gen);
    SetEvent(v.kick);
    for (i = 0; i < 100 && v.sh->seek_done != gen && v.sh->state != DECODE_FAILED; i++)
        Sleep(30);
    /* Throw away a frame drawn before the jump. */
    if (v.km && IDXGIKeyedMutex_AcquireSync(v.km, 1, 0) == S_OK)
        IDXGIKeyedMutex_ReleaseSync(v.km, 0);
}

/* Parking ends the helper (Media Foundation's tens of MB and a dozen
   threads) while the video is paused for a long time. The swap chain keeps
   showing the last frame, so nothing visible changes. */
static void v_park(BOOL park)
{
    SourceInfo info;
    if (park) {
        if (!v.sh)
            return;
        v.parked_at = v.sh->now;
        v_close();
    } else if (!v.sh && v.path[0]) {
        memset(&info, 0, sizeof info);
        v_open(v.path, &info);
    }
}

const Source src_video = {v_open, v_close, v_draw, v_play, v_failed, v_park, NULL, v_next_open, v_next, v_next_drop};
