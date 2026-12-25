/* src_scene.c - a Steam scene, played by the scene player in C in a sandboxed
 * helper process (scenehelp.h).
 *
 * This side opens the scene's two files, starts the helper with them, and
 * shares a texture with it on the graphics card. Every tick it shows the frame
 * asked for a tick ago and asks for the next one, so nobody waits and the
 * scene pauses, and keeps to the frame cap, like everything else here.
 *
 * A scene the C player can't show (all of) yet is shown by the browser player
 * instead (web.c). Finding that out takes a moment, so it is remembered, for
 * these files, these settings and this livewall. */
#include "common.h"
#include "config.h"
#include "source.h"
#include "sandbox.h"
#include "scenehelp.h"
#include "audiocap.h"
#include "props.h"

#define FRESH_MAX (32 << 20)  /* compiled shaders kept for one scene: the most taken from a helper */
#define KEPT_FILES 40         /* scenes whose compiled shaders are kept */
#define PREVIEW_LOAD_MS 60000
#ifndef STUCK_MS
#define STUCK_MS 60000         /* no sign of life for so long: the browser player takes over */
#endif
#define PREVIEW_DRAW_MS 120000 /* a graphics card done by the processor is slow */
#define LETTERS 65536          /* as web.c gives a page */

static struct {
    Sandboxed helper;
    SceneShare *sh;
    HANDLE kick;
    ID3D11Texture2D *tex;
    IDXGIKeyedMutex *km;
    ID3D11ShaderResourceView *srv;
    ID3D11PixelShader *ps;
    UINT tex_w, tex_h;
    BOOL have;       /* a frame has been in the texture */
    BOOL redraw;     /* something but the time changed: a paused scene is drawn again too */
    BOOL playing, listening, broken;
    HANDLE fresh;    /* the memory the helper puts its shaders in */
    LONG fresh_size;
    DWORD opened;
    DWORD waited, looked; /* ms without a sign of life, and when that was looked at last */
    LONG seen;       /* the frames it had drawn then */
    WCHAR path[MAX_PATH];
} sc;

static WCHAR page_for[MAX_PATH]; /* shown by the browser player until another scene is chosen */

/* ---- what is kept: %LOCALAPPDATA%\livewall\scenes ----------------------- */

static DWORD hash_bytes(DWORD h, const void *p, SIZE_T n)
{
    const BYTE *b = (const BYTE *)p;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

static DWORD hash_path(const WCHAR *path)
{
    static WCHAR low[MAX_PATH];
    str_copy(low, path, MAX_PATH);
    CharLowerW(low);
    return hash_bytes(2166136261u, low, (SIZE_T)str_len(low) * sizeof(WCHAR));
}

static BOOL scenes_dir(WCHAR *out)
{
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", out, MAX_PATH);
    if (!n || n >= MAX_PATH - 48)
        return FALSE;
    str_cat(out, L"\\livewall", MAX_PATH);
    CreateDirectoryW(out, NULL);
    str_cat(out, L"\\scenes", MAX_PATH);
    CreateDirectoryW(out, NULL);
    return TRUE;
}

static BOOL kept_file(WCHAR *out)
{
    WCHAR name[24];
    if (!scenes_dir(out))
        return FALSE;
    wsprintfW(name, L"\\%08x.shaders", hash_path(sc.path));
    str_cat(out, name, MAX_PATH);
    return TRUE;
}

/* The oldest go when there are more than KEPT_FILES. */
static void kept_tidy(void)
{
    static WCHAR dir[MAX_PATH], look[MAX_PATH], old[MAX_PATH];
    WIN32_FIND_DATAW f;
    FILETIME first;
    HANDLE h;
    int n = 0;
    if (!scenes_dir(dir))
        return;
    str_copy(look, dir, MAX_PATH);
    str_cat(look, L"\\*.shaders", MAX_PATH);
    h = FindFirstFileW(look, &f);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!n++ || CompareFileTime(&f.ftLastWriteTime, &first) < 0) {
            first = f.ftLastWriteTime;
            str_copy(old, dir, MAX_PATH);
            str_cat(old, L"\\", MAX_PATH);
            str_cat(old, f.cFileName, MAX_PATH);
        }
    } while (FindNextFileW(h, &f));
    FindClose(h);
    if (n > KEPT_FILES)
        DeleteFileW(old);
}

/* The scene's package: the one .pkg beside its project.json. */
static BOOL package_of(const WCHAR *path, WCHAR *out)
{
    static WCHAR look[MAX_PATH];
    WIN32_FIND_DATAW f;
    HANDLE h;
    int dir = (int)(path_file(path) - path);
    if (dir + 8 >= MAX_PATH)
        return FALSE;
    str_copy(look, path, dir + 1);
    str_copy(out, look, MAX_PATH);
    str_cat(look, L"*.pkg", MAX_PATH);
    h = FindFirstFileW(look, &f);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(h);
    str_cat(out, f.cFileName, MAX_PATH);
    return TRUE;
}

static void user_settings(const WCHAR *path, char *out) /* SCENE_SETTINGS bytes */
{
    WCHAR *w = (WCHAR *)mem_alloc(LETTERS * sizeof(WCHAR));
    out[0] = 0;
    if (w) {
        props_values_json(path, w, LETTERS);
        if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, SCENE_SETTINGS, NULL, NULL))
            out[0] = 0;
    }
    mem_free(w);
}

/* What the answer "the C player can't show it" depends on. */
static void page_stamp(const WCHAR *path, WCHAR out[9])
{
    static WCHAR file[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA a;
    DWORD h = 2166136261u;
    char *said = (char *)mem_alloc(SCENE_SETTINGS);
    int i;
    for (i = 0; i < 3; i++) {
        if (i == 0)
            GetModuleFileNameW(NULL, file, MAX_PATH);
        else if (i == 1)
            str_copy(file, path, MAX_PATH);
        else if (!package_of(path, file))
            break;
        if (GetFileAttributesExW(file, GetFileExInfoStandard, &a)) {
            h = hash_bytes(h, &a.ftLastWriteTime, sizeof a.ftLastWriteTime);
            h = hash_bytes(h, &a.nFileSizeLow, sizeof a.nFileSizeLow);
        }
    }
    if (said) {
        user_settings(path, said);
        h = hash_bytes(h, said, (SIZE_T)lstrlenA(said));
    }
    mem_free(said);
    wsprintfW(out, L"%08x", h);
}

static BOOL page_ini(const WCHAR *path, WCHAR *ini, WCHAR key[9])
{
    if (!scenes_dir(ini))
        return FALSE;
    str_cat(ini, L"\\scenes.ini", MAX_PATH);
    wsprintfW(key, L"%08x", hash_path(path));
    return TRUE;
}

BOOL scene_in_page(const WCHAR *path)
{
    static WCHAR ini[MAX_PATH];
    WCHAR key[9], had[9], now[9];
#ifdef LW_TEST_SCENE
    if (GetEnvironmentVariableW(L"LW_SCENE_PAGE", had, 9)) /* to measure the browser player beside it */
        return TRUE;
#endif
    if (str_ieq(page_for, path))
        return TRUE;
    page_for[0] = 0; /* another one was shown since: try it in C again */
    if (!page_ini(path, ini, key) || !GetPrivateProfileStringW(L"page", key, L"", had, 9, ini))
        return FALSE;
    page_stamp(path, now);
    return str_ieq(had, now);
}

static void use_page(BOOL remember)
{
    static WCHAR ini[MAX_PATH];
    WCHAR key[9], now[9];
    str_copy(page_for, sc.path, MAX_PATH);
    if (remember && page_ini(sc.path, ini, key)) {
        page_stamp(sc.path, now);
        WritePrivateProfileStringW(L"page", key, now, ini);
    }
}

/* ---- the helper --------------------------------------------------------- */

static void drop_texture(void)
{
    RELEASE(sc.srv);
    RELEASE(sc.km);
    RELEASE(sc.tex);
    sc.tex_w = sc.tex_h = 0;
    sc.have = FALSE;
}

static void listen_update(void)
{
    BOOL want = sc.playing && sc.sh && sc.sh->hears && source_sound;
    if (want == sc.listening)
        return;
    if (want) {
        sc.listening = audiocap_start();
        if (sc.listening)
            log_line(L"scene: listening to the sound this PC plays");
    } else {
        audiocap_stop();
        sc.listening = FALSE;
        if (sc.sh)
            memset(sc.sh->sound, 0, sizeof sc.sh->sound);
    }
}

static void s_close(void)
{
    sc.playing = FALSE;
    listen_update();
#ifdef LW_TEST_SCENE
    if (sc.sh && sc.sh->drawn)
        log_line(L"scene: loaded in %d ms; %d frames, %d us each, slowest %d us; asked for %d", sc.sh->load_ms, sc.sh->drawn,
                 sc.sh->total_us / sc.sh->drawn, sc.sh->slowest_us, sc.sh->want);
#endif
    if (sc.sh) {
        sc.sh->quit = 1;
        SetEvent(sc.kick);
    }
    sandbox_end(&sc.helper);
    drop_texture();
    RELEASE(sc.ps);
    if (sc.sh)
        UnmapViewOfFile(sc.sh);
    if (sc.kick)
        CloseHandle(sc.kick);
    if (sc.fresh)
        CloseHandle(sc.fresh);
    sc.sh = NULL;
    sc.kick = sc.fresh = NULL;
}

static HANDLE open_file(const WCHAR *path)
{
    SECURITY_ATTRIBUTES inh = {sizeof inh, NULL, TRUE};
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inh, OPEN_EXISTING, 0, NULL);
    return h == INVALID_HANDLE_VALUE ? NULL : h;
}

static BOOL s_open(const WCHAR *path, SourceInfo *info)
{
    static WCHAR file[MAX_PATH];
    SECURITY_ATTRIBUTES inh = {sizeof inh, NULL, TRUE};
    HANDLE map, self = NULL, pass[6], files[3];
    WCHAR args[96];
    BOOL ok;
    UINT i, n = 0;

    memset(&sc, 0, sizeof sc);
    str_copy(sc.path, path, MAX_PATH);
    sc.opened = sc.looked = GetTickCount();
    files[0] = open_file(path);
    files[1] = package_of(path, file) ? open_file(file) : NULL;
    files[2] = kept_file(file) ? open_file(file) : NULL;
    map = CreateFileMappingW(INVALID_HANDLE_VALUE, &inh, PAGE_READWRITE, 0, sizeof(SceneShare), NULL);
    sc.kick = CreateEventW(&inh, FALSE, FALSE, NULL);
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE, TRUE, 0);
    sc.sh = map ? (SceneShare *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SceneShare)) : NULL;
    sc.ps = picture_shader();
    ok = files[0] && files[1] && sc.sh && sc.kick && self && sc.ps && gfx_adapter(&sc.sh->adapter);
    if (ok) {
        sc.sh->project = (UINT64)(ULONG_PTR)files[0];
        sc.sh->package = (UINT64)(ULONG_PTR)files[1];
        sc.sh->kept = (UINT64)(ULONG_PTR)files[2];
        sc.sh->ultra = source_ultra;
        sc.sh->mouse[0] = sc.sh->mouse[1] = 0.5f;
        user_settings(path, sc.sh->settings);
        wsprintfW(args, L"%s %u %u %u", SCENE_FLAG, (UINT)(ULONG_PTR)map, (UINT)(ULONG_PTR)sc.kick, (UINT)(ULONG_PTR)self);
        pass[n++] = map;
        pass[n++] = sc.kick;
        pass[n++] = self;
        for (i = 0; i < 3; i++)
            if (files[i])
                pass[n++] = files[i];
        ok = sandbox_start(args, pass, n, &sc.helper);
    }
    /* The helper has its own copies now. */
    for (i = 0; i < 3; i++)
        if (files[i])
            CloseHandle(files[i]);
    if (map)
        CloseHandle(map);
    if (self)
        CloseHandle(self);
    if (!ok) {
        s_close();
        use_page(FALSE); /* loose files, say: the browser player reads those */
        return FALSE;
    }
    info->animated = TRUE;
    info->full_res = TRUE;
    info->interactive = TRUE;
    info->breathes = TRUE; /* scenes play at their own speed */
    return TRUE;
}

static void s_play(BOOL on)
{
    sc.playing = on;
    listen_update();
}

/* A texture the size of our back buffer, shared with the helper. */
static BOOL make_texture(void)
{
    D3D11_TEXTURE2D_DESC d;
    IDXGIResource1 *res = NULL;
    HANDLE h = NULL, theirs = NULL;
    BOOL ok;

    drop_texture();
    memset(&d, 0, sizeof d);
    d.Width = gfx.bw;
    d.Height = gfx.bh;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; /* the scene player's own order: it copies whole pictures */
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &sc.tex)) &&
         SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)sc.tex, NULL, &sc.srv)) &&
         SUCCEEDED(ID3D11Texture2D_QueryInterface(sc.tex, &IID_IDXGIKeyedMutex, (void **)&sc.km)) &&
         SUCCEEDED(ID3D11Texture2D_QueryInterface(sc.tex, &IID_IDXGIResource1, (void **)&res)) &&
         SUCCEEDED(IDXGIResource1_CreateSharedHandle(res, NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                                                     NULL, &h)) &&
         DuplicateHandle(GetCurrentProcess(), h, sc.helper.process, &theirs, 0, FALSE,
                         DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE);
    RELEASE(res);
    if (!ok) {
        if (h && !theirs)
            CloseHandle(h);
        drop_texture();
        if (!sc.broken)
            log_line(L"scene: cannot share a picture with the helper (0x%08X)", GetLastError());
        sc.broken = TRUE;
        return FALSE;
    }
    sc.tex_w = gfx.bw;
    sc.tex_h = gfx.bh;
    sc.sh->tex = (UINT64)(ULONG_PTR)theirs;
    InterlockedIncrement(&sc.sh->tex_gen);
    return TRUE;
}

/* The helper compiled shaders: they are kept, so the next start is quick. It
   may not write files; it puts them in memory made for it, a tick or two later. */
static void keep_shaders(void)
{
    static WCHAR path[MAX_PATH];
    HANDLE theirs, f;
    const void *p;
    DWORD put;
    BOOL ok;
    if (sc.fresh_size < 0 || !sc.sh->fresh_size)
        return;
    if (!sc.fresh) {
        sc.fresh_size = sc.sh->fresh_size; /* read once: the helper could change it */
        if (sc.fresh_size > 0 && sc.fresh_size <= FRESH_MAX)
            sc.fresh = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)sc.fresh_size, NULL);
        if (sc.fresh && DuplicateHandle(GetCurrentProcess(), sc.fresh, sc.helper.process, &theirs, 0, FALSE, DUPLICATE_SAME_ACCESS))
            sc.sh->fresh = (UINT64)(ULONG_PTR)theirs;
        else
            sc.fresh_size = -1;
        return;
    }
    if (!sc.sh->fresh_done)
        return;
    p = MapViewOfFile(sc.fresh, FILE_MAP_READ, 0, 0, (SIZE_T)sc.fresh_size);
    if (p && kept_file(path)) {
        f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            ok = WriteFile(f, p, (DWORD)sc.fresh_size, &put, NULL) && put == (DWORD)sc.fresh_size;
            CloseHandle(f);
            if (!ok)
                DeleteFileW(path); /* half a file is no use */
            kept_tidy();
        }
    }
    if (p)
        UnmapViewOfFile(p);
    CloseHandle(sc.fresh);
    sc.fresh = NULL;
    sc.fresh_size = -1; /* done */
}

static void ask(const FrameInfo *f)
{
    if (f) {
        sc.sh->time = f->time;
        if (f->mouse_on > 0) {
            sc.sh->mouse[0] = f->mouse[0] / gfx.bw;
            sc.sh->mouse[1] = f->mouse[1] / gfx.bh;
        }
    }
    if (sc.listening)
        audiocap_read(sc.sh->sound);
    sc.sh->want++;
    SetEvent(sc.kick);
}

static BOOL take(LONG key, DWORD ms) { return IDXGIKeyedMutex_AcquireSync(sc.km, key, ms) == S_OK; }

static BOOL s_draw(const FrameInfo *f, BOOL force)
{
    static ID3D11ShaderResourceView *const none = NULL;
    FrameConsts c;
    BOOL got, next;

    if (!sc.sh || !gfx.rtv || sc.broken || sc.sh->state != SCENE_READY)
        return FALSE;
    keep_shaders();
    listen_update();
    if (!sc.tex || sc.tex_w != gfx.bw || sc.tex_h != gfx.bh) {
        if (!make_texture())
            return FALSE;
        sc.redraw = TRUE;
    }
    if (force && sc.redraw) {
        /* A frame asked for before the change is let go, and one with it waited for. */
        if (sc.sh->want != sc.sh->drawn && take(1, 250))
            IDXGIKeyedMutex_ReleaseSync(sc.km, 0);
        ask(f);
    }
    got = take(1, force && sc.redraw ? 250 : 0);
    next = got;
    if (!got && sc.sh->want == sc.sh->drawn) {
        got = take(1, 0); /* it came between the two looks */
        next = TRUE;
    }
    if (!got && force && sc.have)
        got = take(0, 0); /* the last one again */
    if (got) {
        gfx_consts(&c, f);
        gfx_draw(sc.ps, sc.srv, &c);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 0, 1, &none);
        IDXGIKeyedMutex_ReleaseSync(sc.km, 0);
        if (!sc.have)
            log_line(L"scene: %s, first picture %u ms after opening", sc.path, GetTickCount() - sc.opened);
        sc.have = TRUE;
        sc.redraw = FALSE;
    }
    if (next)
        ask(f);
    return got;
}

/* config.ini may have changed. */
static void s_again(void)
{
    char *now;
    int i;
    if (!sc.sh)
        return;
    listen_update();
    if (sc.sh->ultra != source_ultra) {
        sc.sh->ultra = source_ultra;
        sc.redraw = TRUE;
    }
    now = (char *)mem_alloc(SCENE_SETTINGS);
    if (!now)
        return;
    user_settings(sc.path, now);
    if (lstrcmpA(now, sc.sh->settings)) {
        /* Not while the helper reads the last change (it does so between two frames). */
        for (i = 0; i < 50 && sc.sh->state == SCENE_READY && sc.sh->settings_seen != sc.sh->settings_gen; i++)
            Sleep(5);
        memcpy(sc.sh->settings, now, (SIZE_T)lstrlenA(now) + 1);
        InterlockedIncrement(&sc.sh->settings_gen);
        SetEvent(sc.kick);
        sc.redraw = TRUE;
    }
    mem_free(now);
}

static const WCHAR *stage(LONG at)
{
    static const WCHAR *const kAt[] = {L"starting", L"opening the graphics card", L"reading its files", L"making its layers",
                                       L"opening the shared picture", L"playing"};
    return at > 0 && at < (LONG)(sizeof kAt / sizeof kAt[0]) ? kAt[at] : kAt[0];
}

/* TRUE: the helper hangs (a graphics driver can). At most a second for each look, so a PC that slept doesn't count. */
static BOOL stuck(LONG state)
{
    DWORD now = GetTickCount(), gone = now - sc.looked;
    LONG drawn = sc.sh->drawn;
    sc.looked = now;
    if (state == SCENE_READY && (drawn != sc.seen || drawn == sc.sh->want))
        sc.waited = 0;
    else
        sc.waited += gone < 1000 ? gone : 1000;
    sc.seen = drawn;
    return sc.waited > STUCK_MS;
}

/* TRUE: this copy is done. The engine opens the scene again: with the browser
   player if scene_in_page says so now, else in C (a setting needs that). */
static BOOL s_failed(void)
{
    static WCHAR why[1024];
    DWORD code = 0;
    LONG state;
    int i;
    if (!sc.sh)
        return FALSE;
    state = sc.sh->state;
    if (state == SCENE_AGAIN || ID3D11Device_GetDeviceRemovedReason(gfx.dev) != S_OK)
        return TRUE; /* not the scene's fault */
    if (state == SCENE_CANNOT) {
        sc.sh->cannot[sizeof sc.sh->cannot - 1] = 0;
        MultiByteToWideChar(CP_UTF8, 0, sc.sh->cannot, -1, why, 1024);
        why[1023] = 0;
        for (i = 0; why[i]; i++)
            if (why[i] < ' ')
                why[i] = why[i + 1] ? ';' : ' ';
        why[200] = 0; /* a log line holds no more */
        log_line(L"scene: %s needs the browser player: %s", sc.path, why);
        use_page(TRUE);
        return TRUE;
    }
    if (state == SCENE_FAILED)
        log_line(L"scene: %s failed while %s (0x%08X)", sc.path, stage(sc.sh->error_at), (UINT)sc.sh->error);
    else if (sc.helper.process && WaitForSingleObject(sc.helper.process, 0) == WAIT_OBJECT_0 && sc.sh->state == state) {
        GetExitCodeProcess(sc.helper.process, &code);
        log_line(L"scene: the helper for %s stopped (0x%08X)", sc.path, code);
    } else if (stuck(state))
        log_line(L"scene: the helper for %s doesn't answer any more", sc.path);
    else if (!sc.broken)
        return FALSE;
    use_page(FALSE);
    return TRUE;
}

BOOL scene_preview(double at)
{
    LONG want;
    DWORD t = GetTickCount();
    if (!sc.sh)
        return FALSE;
    while (sc.sh->state == SCENE_STARTING && GetTickCount() - t < PREVIEW_LOAD_MS && WaitForSingleObject(sc.helper.process, 10) == WAIT_TIMEOUT)
        ;
    if (sc.sh->state != SCENE_READY) {
        s_failed(); /* says why, and remembers it */
        return FALSE;
    }
    sc.sh->run_to = sc.sh->time = at;
    if (!make_texture())
        return FALSE;
    ask(NULL);
    want = sc.sh->want;
    t = GetTickCount();
    while (sc.sh->drawn != want && GetTickCount() - t < PREVIEW_DRAW_MS && WaitForSingleObject(sc.helper.process, 5) == WAIT_TIMEOUT)
        ;
    sc.redraw = FALSE; /* it is there: s_draw takes it as it is */
    return sc.sh->drawn == want;
}

const Source src_scene = {s_open, s_close, s_draw, s_play, s_failed, NULL, s_again};
