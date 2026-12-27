/* src_scene.c - a Steam scene, played by the scene player in C in a sandboxed
 * helper process (scenehelp.h).
 *
 * This side opens the scene's two files, starts the helper with them, and
 * shares a texture with it on the graphics card. Every tick it shows the frame
 * asked for a tick ago and asks for the next one, so nobody waits and the
 * scene pauses, and keeps to the frame cap, like everything else here. What the
 * scene's scripts keep for the next time is written here too: the helper may not.
 *
 * What of a scene can't be shown is left out, and the log says so. One whose
 * helper crashes or hangs is opened once more, then given up. */
#include "common.h"
#include "config.h"
#include "source.h"
#include "sandbox.h"
#include "scenehelp.h"
#include "scenefold.h"
#include "audiocap.h"
#include "nowplaying.h"
#include "props.h"

#define FRESH_MAX (32 << 20)  /* compiled shaders kept for one scene: the most taken from a helper */
#define KEPT_FILES 40         /* scenes whose compiled shaders are kept */
#define PREVIEW_LOAD_MS 60000
#ifndef STUCK_MS
#define STUCK_MS 60000         /* no sign of life for so long: it counts as failed */
#endif
#define TRIES 2                /* a scene that fails is opened this often */
#define TRIES_MS 600000        /* unless the time before was longer ago */
#define HELPER_MB 3072         /* the largest scene seen has 2.2 GB of pictures, which Windows counts as the helper's too */
#define PREVIEW_DRAW_MS 120000 /* a graphics card done by the processor is slow */
#define STORE_MS 5000          /* what scripts keep is written this often at most */
#define SAID_MOST 600          /* letters of what the helper says that go into a line of the log */
#define LETTERS 65536          /* as web.c gives a page */

static struct Playing {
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
    char *stored;    /* what the scripts keep, taken from the helper */
    DWORD stored_n;  /* that many bytes are to be written */
    DWORD saved, saved_at; /* the file: a sum of what is in it, and when it was written */
    BOOL preview;    /* only a picture of it: nothing is kept */
    BOOL reopen;     /* a setting takes opening it again */
    BOOL told_start; /* how long its first picture took is in the log */
    BOOL told;       /* the scripts' mistakes are in the log */
    BOOL hears;      /* the scene uses the sound this PC plays */
    BOOL asks, watching, deaf; /* it shows the playing song; that is read now; it can't be */
    DWORD sent;      /* a sum of the settings it was given last */
    BOOL elsewhere;  /* made ready for another graphics card than the one in use then */
    WCHAR path[MAX_PATH];
} sc, ahead, spare; /* ahead: made ready while another wallpaper plays; spare: the same scene on the fastest card, in case
                       ahead turns out too slow. Each takes sc's place for a moment to be worked on */

static WCHAR fast_for[MAX_PATH]; /* drawn on the fastest card, also when a setting of it changes, until another is chosen */
static struct { WCHAR path[MAX_PATH]; DWORD at; int n; } bad; /* the scene that failed last, when, and how often in a row */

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

static BOOL kept_file(WCHAR *out, const WCHAR *kind)
{
    WCHAR name[24];
    if (!scenes_dir(out))
        return FALSE;
    wsprintfW(name, L"\\%08x.%s", hash_path(sc.path), kind);
    str_cat(out, name, MAX_PATH);
    return TRUE;
}

static BOOL write_file(const WCHAR *path, const void *p, DWORD n)
{
    DWORD put;
    BOOL ok;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = WriteFile(f, p, n, &put, NULL) && put == n;
    CloseHandle(f);
    if (!ok)
        DeleteFileW(path); /* half a file is no use */
    return ok;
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

/* What the scene's scripts kept the last time, for the helper. */
static void stored_read(void)
{
    static WCHAR path[MAX_PATH];
    char *text;
    int n;
    if (!kept_file(path, L"saved") || !file_read(path, SCENE_STORED, &text, &n))
        return;
    memcpy(sc.sh->stored, text, (SIZE_T)n); /* a 0 follows: the memory was all zeros */
    sc.saved = hash_bytes(2166136261u, text, (SIZE_T)n);
    mem_free(text);
}

/* The helper has something new to keep. */
static void stored_take(void)
{
    LONG gen = sc.sh->stored_gen, n;
    if (sc.preview || gen == sc.sh->stored_seen)
        return;
    n = sc.sh->stored_size; /* read once: the helper could change it */
    if (n > 0 && n <= SCENE_STORED) {
        if (!sc.stored)
            sc.stored = (char *)mem_alloc(SCENE_STORED);
        if (sc.stored) {
            memcpy(sc.stored, sc.sh->stored, (SIZE_T)n);
            sc.stored_n = (DWORD)n;
        }
    }
    InterlockedExchange(&sc.sh->stored_seen, gen);
}

/* Written beside the old file and then put in its place, so there is always a whole one. */
static void stored_write(BOOL now)
{
    static WCHAR path[MAX_PATH], next[MAX_PATH];
    DWORD t = GetTickCount(), sum;
    if (!sc.stored_n || (!now && sc.saved_at && t - sc.saved_at < STORE_MS))
        return;
    sum = hash_bytes(2166136261u, sc.stored, sc.stored_n);
    if (sum != sc.saved) {
        sc.saved_at = t ? t : 1;
        if (!kept_file(path, L"saved") || !kept_file(next, L"saving") || !write_file(next, sc.stored, sc.stored_n))
            return; /* tried again later */
        if (!MoveFileExW(next, path, MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(next);
            return;
        }
        sc.saved = sum;
    }
    sc.stored_n = 0;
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

/* What is remembered about a scene in scenes.ini depends on this: can the C player show it, is it slow. */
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
        else if (!package_of(path, file)) {
            DWORD all = scenefold_stamp(path);
            h = hash_bytes(h, &all, sizeof all);
            break;
        }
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

static BOOL page_ini(const WCHAR *path, WCHAR *ini, WCHAR key[10])
{
    if (!scenes_dir(ini))
        return FALSE;
    str_cat(ini, L"\\scenes.ini", MAX_PATH);
    wsprintfW(key, L"%08x", hash_path(path));
    return TRUE;
}

static BOOL noted(const WCHAR *what, const WCHAR *path)
{
    static WCHAR ini[MAX_PATH];
    WCHAR key[10], had[9], now[9];
    if (!page_ini(path, ini, key) || !GetPrivateProfileStringW(what, key, L"", had, 9, ini))
        return FALSE;
    page_stamp(path, now);
    return str_ieq(had, now);
}

static void note(const WCHAR *what, const WCHAR *path)
{
    static WCHAR ini[MAX_PATH];
    WCHAR key[10], now[9];
    if (page_ini(path, ini, key)) {
        page_stamp(path, now);
        WritePrivateProfileStringW(what, key, now, ini);
    }
}

BOOL scene_on_fast(const WCHAR *path)
{
    if (!str_ieq(fast_for, path))
        str_copy(fast_for, noted(L"fast", path) ? path : L"", MAX_PATH);
    return fast_for[0] != 0;
}

void scene_to_fast(const WCHAR *path)
{
    str_copy(fast_for, path, MAX_PATH);
    note(L"fast", path);
}

/* It kept up on the card in use: no need to time it again (engine.c, next_tick). */
BOOL scene_was_fine(const WCHAR *path) { return noted(L"fine", path); }
void scene_is_fine(const WCHAR *path) { note(L"fine", path); }

/* It failed. A crash of a graphics driver can be a one-off, so it is opened again TRIES times in all; then s_open says no,
   and the engine shows a built-in wallpaper. */
static void went_wrong(void)
{
    DWORD now = GetTickCount();
    if (!str_ieq(bad.path, sc.path) || now - bad.at > TRIES_MS)
        bad.n = 0;
    str_copy(bad.path, sc.path, MAX_PATH);
    bad.at = now;
    bad.n++;
}

static BOOL given_up(const WCHAR *path)
{
    if (!str_ieq(bad.path, path) || bad.n < TRIES)
        return FALSE;
    bad.n = 0; /* choosing it once more tries again */
    return TRUE;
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
    BOOL want;
    if (sc.sh && sc.sh->hears) /* never less again: the helper isn't trusted to switch it to and fro */
        sc.hears = TRUE;
    want = sc.playing && sc.sh && sc.hears && source_sound;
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

/* ---- the playing song (nowplaying.c), while the user allows it and the scene shows it ---- */

static struct {
    HWND wnd;
    char *text[NOW_KINDS]; /* news the helper hasn't been given yet: only the newest of each kind counts */
    HANDLE cover;          /* the same for the cover: its file, in memory */
    LONG cover_n;          /* its size; -1: no news */
} song;

static void song_text(int kind, const WCHAR *json)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, json, -1, NULL, 0, NULL, NULL);
    char *t = n > 1 ? (char *)mem_alloc((SIZE_T)n) : NULL;
    if (!t)
        return;
    WideCharToMultiByte(CP_UTF8, 0, json, -1, t, n, NULL, NULL);
    mem_free(song.text[kind]);
    song.text[kind] = t;
}

static void song_cover(const BYTE *file, DWORD n)
{
    void *to = NULL;
    if (song.cover)
        CloseHandle(song.cover);
    song.cover = n ? CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, n, NULL) : NULL;
    if (song.cover)
        to = MapViewOfFile(song.cover, FILE_MAP_WRITE, 0, 0, n);
    if (to) {
        memcpy(to, file, n);
        UnmapViewOfFile(to);
    }
    song.cover_n = to ? (LONG)n : 0;
}

static void song_forget(void)
{
    int i;
    for (i = 0; i < NOW_KINDS; i++) {
        mem_free(song.text[i]);
        song.text[i] = NULL;
    }
    if (song.cover)
        CloseHandle(song.cover);
    song.cover = NULL;
    song.cover_n = -1;
}

static LRESULT CALLBACK song_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m != WM_APP)
        return DefWindowProcW(h, m, wp, lp);
    np_handle(wp, lp);
    return 0;
}

static void song_update(void)
{
    BOOL want;
    if (sc.sh && sc.sh->asks) /* never less again, as with hears */
        sc.asks = TRUE;
    want = sc.playing && sc.sh && sc.asks && source_media && !sc.deaf;
    if (want == sc.watching)
        return;
    sc.watching = FALSE;
    song_forget();
    if (want) {
        song.wnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
        if (song.wnd)
            SetWindowLongPtrW(song.wnd, GWLP_WNDPROC, (LONG_PTR)song_proc);
        sc.watching = song.wnd && np_start(song.wnd, WM_APP, song_text, song_cover);
        sc.deaf = !sc.watching; /* not tried again for this scene */
        if (sc.watching)
            log_line(L"scene: showing what is playing on this PC");
    } else {
        np_stop();
    }
    if (!sc.watching && song.wnd) {
        DestroyWindow(song.wnd);
        song.wnd = NULL;
    }
}

/* The news, once the helper has taken the last. */
static void song_give(void)
{
    int i, n, at = 0;
    BOOL any = song.cover_n >= 0;
    HANDLE theirs = NULL;
    for (i = 0; i < NOW_KINDS; i++)
        any |= song.text[i] != NULL;
    if (!sc.watching || !any || sc.sh->song_seen != sc.sh->song_gen)
        return;
    for (i = 0; i < NOW_KINDS; i++) {
        n = song.text[i] ? lstrlenA(song.text[i]) : 0;
        if (at + n + NOW_KINDS - i > SCENE_SONG)
            n = 0;
        memcpy(sc.sh->song + at, song.text[i], (SIZE_T)n);
        sc.sh->song[at + n] = 0;
        at += n + 1;
    }
    if (song.cover_n > 0 && !DuplicateHandle(GetCurrentProcess(), song.cover, sc.helper.process, &theirs, FILE_MAP_READ, FALSE, 0))
        song.cover_n = 0;
    sc.sh->cover = (UINT64)(ULONG_PTR)theirs;
    sc.sh->cover_n = song.cover_n;
    song_forget();
    InterlockedIncrement(&sc.sh->song_gen);
}

static void s_close(void)
{
    sc.playing = FALSE;
    listen_update();
    song_update();
#ifdef LW_TEST_SCENE
    if (sc.sh && sc.sh->drawn)
        log_line(L"scene: loaded in %d ms; %d frames, %d us each, slowest %d us; asked for %d", sc.sh->load_ms, sc.sh->drawn,
                 sc.sh->total_us / sc.sh->drawn, sc.sh->slowest_us, sc.sh->want);
#endif
    if (sc.sh) {
        stored_take();
        stored_write(TRUE);
        sc.sh->quit = 1;
        SetEvent(sc.kick);
    }
    sandbox_end(&sc.helper);
    drop_texture();
    RELEASE(sc.ps);
    mem_free(sc.stored);
    sc.stored = NULL;
    sc.stored_n = 0;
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

/* Windows' fonts that scenes use, opened here because the helper may be kept from them. */
static void open_fonts(HANDLE out[SCENE_FONTS])
{
    static WCHAR file[MAX_PATH];
    UINT i, n = GetWindowsDirectoryW(file, MAX_PATH);
    for (i = 0; i < SCENE_FONTS; i++) {
        out[i] = NULL;
        if (i >= SCENE_WINDOWS_FONTS || !n || n >= MAX_PATH - 24)
            continue;
        file[n] = 0;
        str_cat(file, L"\\Fonts\\", MAX_PATH);
        str_cat(file, kSceneFonts[i], MAX_PATH);
        out[i] = open_file(file);
    }
}

static void swap_with(struct Playing *q)
{
    struct Playing p = sc;
    sc = *q;
    *q = p;
}

static void swap(void) { swap_with(&ahead); }

static void drop(struct Playing *q)
{
    swap_with(q);
    s_close();
    swap_with(q);
}

void scene_spare_drop(void) { drop(&spare); }

static void s_next_drop(void)
{
    drop(&ahead);
    drop(&spare);
}

static BOOL opened(SourceInfo *info)
{
    info->animated = TRUE;
    info->full_res = TRUE;
    info->interactive = TRUE;
    info->breathes = TRUE; /* scenes play at their own speed */
    return TRUE;
}

/* TRUE: the scene made ready is the open one now. */
static BOOL next_taken(const WCHAR *path)
{
    LUID now;
    scene_spare_drop();
    if (!ahead.sh)
        return FALSE;
    if (str_ieq(ahead.path, path) && gfx_adapter(&now) && !memcmp(&now, &ahead.sh->adapter, sizeof now)) {
        DWORD t = GetTickCount();
        memset(&sc, 0, sizeof sc);
        swap();
        if (sc.elsewhere) { /* from now on into a texture of this card */
            while (sc.sh->state == SCENE_READY && sc.sh->want != sc.sh->drawn && GetTickCount() - t < 250)
                Sleep(1);
            sc.sh->alone = 0;
            sc.elsewhere = FALSE;
        }
        if (!sc.ps)
            sc.ps = picture_shader();
        if (sc.ps)
            return TRUE;
        s_close();
        return FALSE;
    }
    s_next_drop();
    return FALSE;
}

static BOOL open_on(const WCHAR *path, const LUID *card)
{
    static WCHAR file[MAX_PATH];
    SECURITY_ATTRIBUTES inh = {sizeof inh, NULL, TRUE};
    HANDLE map, self = NULL, pass[6 + SCENE_FONTS], files[3], fonts[SCENE_FONTS];
    WCHAR args[96];
    BOOL ok;
    UINT64 loose = 0;
    UINT i, n = 0;

    if (given_up(path))
        return FALSE;
    memset(&sc, 0, sizeof sc);
    sc.elsewhere = card != NULL;
    str_copy(sc.path, path, MAX_PATH);
    log_line(L"scene: opening %s", path); /* "Report it" takes what follows (settings.cpp) */
    sc.opened = sc.looked = GetTickCount();
    files[0] = open_file(path);
    files[1] = package_of(path, file) ? open_file(file) : scenefold_pack(path, &loose);
    files[2] = kept_file(file, L"shaders") ? open_file(file) : NULL;
    open_fonts(fonts);
    map = CreateFileMappingW(INVALID_HANDLE_VALUE, &inh, PAGE_READWRITE, 0, sizeof(SceneShare), NULL);
    sc.kick = CreateEventW(&inh, FALSE, FALSE, NULL);
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE, TRUE, 0);
    sc.sh = map ? (SceneShare *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SceneShare)) : NULL;
    sc.ps = card ? NULL : picture_shader(); /* made when that card is in use */
    ok = files[0] && files[1] && sc.sh && sc.kick && self && (card || (sc.ps && gfx_adapter(&sc.sh->adapter)));
    if (ok) {
        if (card)
            sc.sh->adapter = *card;
        sc.sh->project = (UINT64)(ULONG_PTR)files[0];
        sc.sh->package = (UINT64)(ULONG_PTR)files[1];
        sc.sh->loose = loose;
        sc.sh->kept = (UINT64)(ULONG_PTR)files[2];
        sc.sh->ultra = source_ultra;
        sc.sh->media = source_media;
        sc.sh->aloud = source_aloud;
        /* At sign-in there is no window yet, and after a change of screens it still has the old size. */
        sc.sh->w = source_w ? source_w : gfx.ww ? gfx.ww : (UINT)GetSystemMetrics(SM_CXSCREEN);
        sc.sh->h = source_h ? source_h : gfx.wh ? gfx.wh : (UINT)GetSystemMetrics(SM_CYSCREEN);
        stored_read();
        sc.sh->mouse[0] = sc.sh->mouse[1] = 0.5f;
        user_settings(path, sc.sh->settings);
        sc.sent = hash_bytes(2166136261u, sc.sh->settings, (SIZE_T)lstrlenA(sc.sh->settings));
        wsprintfW(args, L"%s %u %u %u", SCENE_FLAG, (UINT)(ULONG_PTR)map, (UINT)(ULONG_PTR)sc.kick, (UINT)(ULONG_PTR)self);
        pass[n++] = map;
        pass[n++] = sc.kick;
        pass[n++] = self;
        for (i = 0; i < 3; i++)
            if (files[i])
                pass[n++] = files[i];
        for (i = 0; i < SCENE_FONTS; i++)
            if (fonts[i]) {
                sc.sh->font[i] = (UINT64)(ULONG_PTR)fonts[i];
                pass[n++] = fonts[i];
            }
        ok = sandbox_start(args, pass, n, HELPER_MB, &sc.helper);
    }
    /* The helper has its own copies now. */
    for (i = 0; i < 3; i++)
        if (files[i])
            CloseHandle(files[i]);
    for (i = 0; i < SCENE_FONTS; i++)
        if (fonts[i])
            CloseHandle(fonts[i]);
    if (map)
        CloseHandle(map);
    if (self)
        CloseHandle(self);
    if (!ok) {
        s_close();
        log_line(L"scene: %s can't be opened: its files can't be read, or its helper didn't start (0x%08X)", path, GetLastError());
        return FALSE;
    }
    return TRUE;
}

static BOOL s_open(const WCHAR *path, SourceInfo *info)
{
    return (next_taken(path) || open_on(path, NULL)) && opened(info);
}

static BOOL s_next_open(const WCHAR *path, const LUID *card)
{
    BOOL ok;
    s_next_drop();
    swap();
    ok = open_on(path, card);
    swap();
    return ok;
}

BOOL scene_spare_open(const WCHAR *path, const LUID *card)
{
    BOOL ok;
    scene_spare_drop();
    swap_with(&spare);
    ok = open_on(path, card);
    swap_with(&spare);
    return ok;
}

BOOL scene_spare_take(void)
{
    if (!spare.sh)
        return FALSE;
    drop(&ahead);
    ahead = spare;
    memset(&spare, 0, sizeof spare);
    return TRUE;
}

static void s_play(BOOL on)
{
    sc.playing = on;
    if (sc.sh) {
        sc.sh->playing = on;
        SetEvent(sc.kick);
    }
    listen_update();
    song_update();
    if (!on && sc.sh) { /* a pause can last, and end with the PC being turned off */
        stored_take();
        stored_write(TRUE);
    }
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
                                                     NULL, &share)) &&
         DuplicateHandle(GetCurrentProcess(), share, sc.helper.process, &theirs, 0, FALSE,
                         DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE);
    RELEASE(res);
    if (!ok) {
        if (share && !theirs)
            CloseHandle(share);
        drop_texture();
        if (!sc.broken)
            log_line(L"scene: cannot share a picture with the helper (0x%08X)", GetLastError());
        sc.broken = TRUE;
        return FALSE;
    }
    sc.tex_w = w;
    sc.tex_h = h;
    sc.sh->tex = (UINT64)(ULONG_PTR)theirs;
    InterlockedIncrement(&sc.sh->tex_gen);
    return TRUE;
}

/* The helper compiled shaders: they are kept, so the next start is quick. It
   may not write files; it puts them in memory made for it, a tick or two later. */
static void keep_shaders(void)
{
    static WCHAR path[MAX_PATH];
    HANDLE theirs;
    const void *p;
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
    if (p && kept_file(path, L"shaders") && write_file(path, p, (DWORD)sc.fresh_size))
        kept_tidy();
    if (p)
        UnmapViewOfFile(p);
    CloseHandle(sc.fresh);
    sc.fresh = NULL;
    sc.fresh_size = -1; /* done */
}

/* What the helper said, as one line for the log. */
static const WCHAR *in_a_line(const char *said)
{
    static char copy[SCENE_SAID]; /* the helper can still write there */
    static WCHAR out[SCENE_SAID];
    int i;
    memcpy(copy, said, SCENE_SAID);
    copy[SCENE_SAID - 1] = 0;
    out[0] = 0;
    MultiByteToWideChar(CP_UTF8, 0, copy, -1, out, SCENE_SAID);
    out[SCENE_SAID - 1] = 0;
    for (i = 0; out[i]; i++)
        if (out[i] < ' ')
            out[i] = out[i + 1] ? ';' : ' ';
    out[SAID_MOST] = 0;
    return out;
}

static void tell_cannot(void)
{
    const WCHAR *said = in_a_line(sc.sh->cannot);
    if (said[0])
        log_line(L"scene: %s is shown without: %s", sc.path, said);
}

/* Once, after its first seconds: what isn't shown, and what its scripts did wrong. */
static void tell_notes(void)
{
    const WCHAR *said;
    if (sc.told || !sc.sh->notes_there)
        return;
    sc.told = TRUE;
    tell_cannot();
    said = in_a_line(sc.sh->notes);
    if (said[0])
        log_line(L"scene: the scripts of %s: %s", sc.path, said);
}

static void ask(const FrameInfo *f)
{
    if (f) {
        sc.sh->time = f->time;
        sc.sh->button = f->held;
        if (f->mouse_on > 0 || f->held) { /* a drag that began on the desktop is followed off it */
            sc.sh->mouse[0] = f->mouse[0] / gfx.bw;
            sc.sh->mouse[1] = f->mouse[1] / gfx.bh;
        }
    }
    if (sc.listening)
        audiocap_read(sc.sh->sound);
    sc.sh->want++;
    SetEvent(sc.kick);
}

static void tell_start(void)
{
    DWORD at[SCENE_WHENS], i;
    sc.told_start = TRUE;
    for (i = 0; i < SCENE_WHENS; i++)
        at[i] = sc.sh->when[i] - sc.opened;
    log_line(L"scene: %s, first picture %u ms after opening (helper runs at %u, graphics card ready %u, loaded %u, drawn %u)", sc.path,
             GetTickCount() - sc.opened, at[SCENE_UP], at[SCENE_CARD], at[SCENE_LOADED], at[SCENE_DREW]);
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
    song_update();
    song_give();
    stored_take();
    stored_write(FALSE);
    tell_notes();
    if (!sc.tex || sc.tex_w != gfx.bw || sc.tex_h != gfx.bh) {
        if (!make_texture(gfx.bw, gfx.bh))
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
    if (!got && force && sc.have) {
        got = take(0, 0); /* the last one again */
        if (!got)
            next = got = take(1, 250); /* the helper is drawing in it: that one, then */
    }
    if (got) {
        gfx_consts(&c, f);
        gfx_draw(sc.ps, sc.srv, &c);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 0, 1, &none);
        IDXGIKeyedMutex_ReleaseSync(sc.km, 0);
        if (!sc.have && !sc.told_start)
            tell_start();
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
    DWORD sum;
    int i;
    if (!sc.sh)
        return;
    listen_update();
    if ((sc.sh->media != 0) != (source_media != 0)) { /* a scene asks for it while it opens */
        sc.reopen = TRUE;
        return;
    }
    if (sc.sh->ultra != source_ultra) {
        sc.sh->ultra = source_ultra;
        sc.redraw = TRUE;
    }
    now = (char *)mem_alloc(SCENE_SETTINGS);
    if (!now)
        return;
    user_settings(sc.path, now);
    sum = hash_bytes(2166136261u, now, (SIZE_T)lstrlenA(now));
    if (sum != sc.sent) { /* not against what is there: the helper can write there */
        sc.sent = sum;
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
                                       L"opening the shared picture", L"playing", L"running its scripts or text, for which Windows' C library is missing"};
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

/* TRUE: this copy is done, and the engine opens the scene again: a setting needs that, or it failed (went_wrong). */
static BOOL s_failed(void)
{
    DWORD code = 0;
    LONG state;
    if (!sc.sh)
        return FALSE;
    state = sc.sh->state;
    if (state == SCENE_AGAIN || sc.reopen || ID3D11Device_GetDeviceRemovedReason(gfx.dev) != S_OK)
        return TRUE; /* not the scene's fault */
    if (state == SCENE_FAILED)
        log_line(L"scene: %s failed while %s (0x%08X)", sc.path, stage(sc.sh->error_at), (UINT)sc.sh->error);
    else if (sc.helper.process && WaitForSingleObject(sc.helper.process, 0) == WAIT_OBJECT_0 && sc.sh->state == state) {
        GetExitCodeProcess(sc.helper.process, &code);
        log_line(L"scene: the helper for %s stopped (0x%08X)", sc.path, code);
    } else if (stuck(state))
        log_line(L"scene: the helper for %s doesn't answer any more", sc.path);
    else if (!sc.broken)
        return FALSE;
    went_wrong();
    return TRUE;
}

/* One tick of a scene that is made ready: takes its last frame, unseen, and asks for the next. */
static NextState step(struct Playing *q, double time, UINT *us)
{
    NextState n = NEXT_WAIT;
    swap_with(q);
    if (!sc.sh || s_failed()) {
        n = NEXT_FAILED;
    } else if (sc.sh->state != SCENE_READY) {
        n = NEXT_WAIT;
    } else if (sc.elsewhere ? !sc.sh->alone : !sc.tex) { /* the first */
        sc.sh->time = time;
        sc.sh->alone = sc.elsewhere;
        if (sc.elsewhere || make_texture(gfx.ww, gfx.wh))
            ask(NULL);
    } else if (sc.sh->drawn == sc.sh->want && (sc.elsewhere || take(1, 0))) {
        if (!sc.elsewhere)
            IDXGIKeyedMutex_ReleaseSync(sc.km, 0);
        if (!sc.told_start)
            tell_start();
        sc.have = !sc.elsewhere;
        *us = (UINT)sc.sh->took_us;
        n = NEXT_DREW;
        sc.sh->time = time;
        ask(NULL);
    }
    swap_with(q);
    return n;
}

static NextState s_next(double time, UINT *us) { return step(&ahead, time, us); }

NextState scene_spare_step(double time)
{
    UINT us;
    return step(&spare, time, &us);
}

UINT scene_preview_frames;

static BOOL preview_frame(DWORD nap)
{
    LONG want;
    DWORD t = GetTickCount();
    ask(NULL);
    want = sc.sh->want;
    while (sc.sh->drawn != want && GetTickCount() - t < PREVIEW_DRAW_MS && WaitForSingleObject(sc.helper.process, nap) == WAIT_TIMEOUT)
        if (!nap)
            SwitchToThread();
    return sc.sh->drawn == want;
}

BOOL scene_preview(double at)
{
    BOOL ok;
    UINT i;
    DWORD t = GetTickCount();
    if (!sc.sh)
        return FALSE;
    sc.preview = TRUE;
    while (sc.sh->state == SCENE_STARTING && GetTickCount() - t < PREVIEW_LOAD_MS && WaitForSingleObject(sc.helper.process, 10) == WAIT_TIMEOUT)
        ;
    if (sc.sh->state != SCENE_READY) {
        s_failed(); /* says why */
        return FALSE;
    }
    sc.sh->run_to = sc.sh->time = at;
    if (!make_texture(gfx.bw, gfx.bh))
        return FALSE;
    ok = preview_frame(5);
    for (i = 0; ok && i < scene_preview_frames; i++) {
        if (take(1, 100)) /* as s_draw does; the last one is left for it */
            IDXGIKeyedMutex_ReleaseSync(sc.km, 0);
        sc.sh->time = at + (i + 1) / 60.0;
        ok = preview_frame(0); /* a nap can be 16 ms long */
    }
    if (!ok) {
        s_failed();
        return FALSE;
    }
    tell_cannot();
    sc.redraw = FALSE; /* it is there: s_draw takes it as it is */
    return TRUE;
}

const Source src_scene = {s_open, s_close, s_draw, s_play, s_failed, NULL, s_again, s_next_open, s_next, s_next_drop};
