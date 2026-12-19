/* web.c - see web.h. The helper process for web page wallpapers.
 *
 * WebView2 without WebView2Loader.dll: like the open-source loaders
 * (OpenWebView2Loader, webview/webview), we find the installed Evergreen
 * runtime in the registry and call CreateWebViewEnvironmentWithOptionsInternal
 * in its EmbeddedBrowserWebView.dll, which is what WebView2Loader.dll does.
 * See docs/FINDINGS.md.
 *
 * Our window is a child of Explorer's desktop window, behind the icons, just
 * like the engine's own (desktop.h). WebView2 itself is parented to our
 * window, in this process. The page's folder is served as
 * https://wallpaper.livewall/ so pages that load their own files work, while
 * it can't read anything outside that folder. Sound is off; new windows and
 * pop-ups are refused.
 *
 * A scene (KIND_SCENE, the project.json of a Wallpaper Engine scene) is shown
 * by the scene player (src\scene, docs/SCENES.md), a page of our own: it is
 * unpacked from livewall.exe (scenepack.h) and served as https://player.livewall/.
 * It reads the scene's folder (wallpaper.livewall) and Windows' fonts
 * (fonts.livewall), read-only; nothing else, never Wallpaper Engine's own
 * folder (the player has its own versions of those files, base.js), and
 * never the internet. */
#include "common.h"
#include "desktop.h"
#include "audiocap.h"
#include "nowplaying.h"
#include "config.h"
#include "props.h"
#include "scenepack.h"
#include "web.h"
#include <objbase.h> /* "interface", which WebView2.h uses */
#include "../third_party/webview2/WebView2.h"

#define HOST L"wallpaper.livewall"
/* Scenes only: the player and Windows' fonts. */
#define HOST_PLAYER L"player.livewall"
#define HOST_FONTS L"fonts.livewall"
#define HOST_FILES L"file.livewall" /* files the user picked for the page's settings (serve_picked) */

static const IID kEnvDone = {0x4e8a3389, 0xc9d8, 0x4bd2, {0xb6, 0xb5, 0x12, 0x4f, 0xee, 0x6c, 0xc1, 0x4d}};
static const IID kCtlDone = {0x6c4819f3, 0xc9b7, 0x4260, {0x81, 0x27, 0xc9, 0xf5, 0xbd, 0xe7, 0xf6, 0x8c}};
static const IID kCtl2 = {0xc979903e, 0xd4ca, 0x4228, {0x92, 0xeb, 0x47, 0xee, 0x3f, 0xa9, 0x6e, 0xab}};
static const IID kWv3 = {0xa0d6df20, 0x3b92, 0x416d, {0xaa, 0x0c, 0x43, 0x7a, 0x9c, 0x72, 0x78, 0x57}};
static const IID kWv8 = {0xe9632730, 0x6e1e, 0x43ab, {0xb7, 0xb8, 0x7b, 0x2c, 0x9e, 0x62, 0xe0, 0x94}};
static const IID kWv19 = {0x6921f954, 0x79b0, 0x437f, {0xa9, 0x97, 0xc8, 0x58, 0x11, 0x89, 0x7c, 0x68}};
static const IID kSuspendDone = {0x00f206a7, 0x9d17, 0x4605, {0x91, 0xf6, 0x4e, 0x8e, 0x4d, 0xe1, 0x92, 0xe3}};
static const IID kNavDone = {0xd33a35bf, 0x1c49, 0x4f98, {0x93, 0xab, 0x00, 0x6e, 0x05, 0x33, 0xfe, 0x1c}};
static const IID kNewWindow = {0xd4c185fe, 0xc81c, 0x4989, {0x97, 0xaf, 0x2d, 0x3f, 0xa7, 0xab, 0x56, 0x51}};
static const IID kNavStart = {0x9adbe429, 0xf36d, 0x432b, {0x9d, 0xdc, 0xf8, 0x88, 0x1f, 0xbd, 0x76, 0xe3}};
static const IID kWv4 = {0x20d02d59, 0x6df2, 0x42dc, {0xbd, 0x06, 0xf9, 0x8a, 0x69, 0x4b, 0x13, 0x02}};
static const IID kDownload = {0xefedc989, 0xc396, 0x41ca, {0x83, 0xf7, 0x07, 0xf8, 0x45, 0xa5, 0x57, 0x24}};
static const IID kProcFailed ={0x79e0aea4, 0x990b, 0x42d9, {0x9a, 0x1d, 0x0f, 0xcc, 0x2e, 0x5b, 0xc7, 0xf1}};
static const IID kResReq = {0xab00b74c, 0x15f1, 0x4646, {0x80, 0xe8, 0xe7, 0x63, 0x41, 0xd2, 0x5d, 0x71}};
static const IID kScriptDone = {0x49511172, 0xcc67, 0x4bca, {0x99, 0x23, 0x13, 0x71, 0x12, 0xf4, 0xc4, 0xcc}};
static const IID kCaptureDone = {0x697e05e9, 0x3d8f, 0x45fa, {0x96, 0xf4, 0x8f, 0xfe, 0x1e, 0xde, 0xda, 0xf5}};
static const IID kUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

typedef HRESULT(STDMETHODCALLTYPE *CreateEnvFn)(BOOL, int, PCWSTR, IUnknown *,
                                                 ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);

static struct {
    HWND wnd, host, icons, msg;
    HMODULE dll;
    ICoreWebView2Environment *env;
    ICoreWebView2Controller *ctl;
    ICoreWebView2 *wv;
    WCHAR file[MAX_PATH], dir[MAX_PATH];
    UINT bright, wm_pause, wm_bright, wm_props;
    RECT area;     /* screen coordinates */
    BOOL has_area; /* FALSE: the whole desktop */
    BOOL one;      /* it shows one screen (a -screen engine's page) */
    BOOL online;   /* the page may use the internet ([web] internet) */
    BOOL paused, loaded;
    BOOL props;    /* the page has its own settings (page_properties) */
    UINT fps;      /* frame cap for the page's requestAnimationFrame; 0 = none */
    BOOL scene;    /* w.file is a scene's project.json: the scene player shows it */
    BOOL ultra;    /* [scene] ultra, handed to the player */
    BOOL sound;    /* [scene] sound: the user lets scenes hear what the PC plays */
    BOOL hears;    /* the scene uses sound (its report says so) */
    BOOL listening; /* audiocap is running and feeding the player */
    BOOL media;    /* [scene] media: the user lets scenes show what another app is playing */
    BOOL asks;     /* the scene has media callbacks (its report says so) */
    BOOL watching; /* nowplaying is running and feeding the player */
    BOOL tracking; /* MOUSE_TIMER runs */
    BOOL was_down; /* the left button was down at the last poll */
    BOOL sent_down; /* a press went to the page; its release must follow */
    POINT last;    /* the cursor at the last poll, screen coordinates */
    WCHAR player[MAX_PATH], fonts[MAX_PATH];
    UINT polls;    /* REPORT_TIMER ticks since the page loaded */
    BOOL reported; /* the report is in the log */
    const WCHAR *cap_out; /* web_snapshot: the PNG to write; NULL when on the desktop */
    double cap_at;
    const WCHAR *cap_options; /* web_snapshot_with: more of the player's options, or NULL */
    UINT cap_w, cap_h;
    IStream *cap_stream;
    int exit_code;
} w;

/* ---- finding the runtime ------------------------------------------------ */

static BOOL file_exists(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* <runtime folder>\EBWebView\x64\EmbeddedBrowserWebView.dll. The runtime's
   updater records the folder as "EBWebView" under ClientState, per machine
   or per user. */
static BOOL runtime_dll(WCHAR *out)
{
    static const WCHAR key[] = L"Software\\Microsoft\\EdgeUpdate\\ClientState\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
    static const HKEY roots[] = {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER};
    UINT i;
    for (i = 0; i < 4; i++) { /* machine, user; each in the 32-bit and 64-bit view */
        DWORD size = MAX_PATH * sizeof(WCHAR);
        DWORD flags = RRF_RT_REG_SZ | (i & 1 ? RRF_SUBKEY_WOW6464KEY : RRF_SUBKEY_WOW6432KEY);
        if (RegGetValueW(roots[i / 2], key, L"EBWebView", flags, NULL, out, &size) != ERROR_SUCCESS || !out[0])
            continue;
        str_cat(out, L"\\EBWebView\\x64\\EmbeddedBrowserWebView.dll", MAX_PATH);
        if (file_exists(out))
            return TRUE;
    }
    return FALSE;
}

BOOL web_runtime_present(void)
{
    WCHAR p[MAX_PATH];
    return runtime_dll(p);
}

BOOL web_preview_image(const WCHAR *html, WCHAR *out)
{
    static const WCHAR *names[] = {L"preview.jpg", L"preview.png", L"preview.gif", L"thumbnail.jpg",
                                   L"thumbnail.png"};
    UINT i;
    int n;
    str_copy(out, html, MAX_PATH);
    n = (int)(path_file(out) - out);
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        out[n] = 0;
        str_cat(out, names[i], MAX_PATH);
        if (file_exists(out))
            return TRUE;
    }
    out[0] = 0;
    return FALSE;
}

/* ---- COM objects for WebView2's callbacks --------------------------------
   Each is a static object: a vtable pointer and nothing else. They live as
   long as the process, so AddRef and Release do nothing. */

#define HANDLER(name, iface, iid, ...)                                                                            \
    static HRESULT STDMETHODCALLTYPE name##_qi(iface *self, REFIID riid, void **out)                              \
    {                                                                                                             \
        if (IsEqualIID(riid, &kUnknown) || IsEqualIID(riid, &iid)) {                                              \
            *out = self;                                                                                          \
            return S_OK;                                                                                          \
        }                                                                                                         \
        *out = NULL;                                                                                              \
        return E_NOINTERFACE;                                                                                     \
    }                                                                                                             \
    static ULONG STDMETHODCALLTYPE name##_ref(iface *self)                                                        \
    {                                                                                                             \
        (void)self;                                                                                               \
        return 1;                                                                                                 \
    }                                                                                                             \
    static HRESULT STDMETHODCALLTYPE name##_invoke(iface *self, __VA_ARGS__);                                     \
    static iface##Vtbl name##_vtbl = {name##_qi, name##_ref, name##_ref, name##_invoke};                         \
    static iface name = {&name##_vtbl};

static void configure(void);
static void quit(int code)
{
    w.exit_code = code;
    PostQuitMessage(code);
}

HANDLER(on_env, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, kEnvDone, HRESULT hr,
        ICoreWebView2Environment *env)
HANDLER(on_ctl, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, kCtlDone, HRESULT hr,
        ICoreWebView2Controller *ctl)
HANDLER(on_nav, ICoreWebView2NavigationCompletedEventHandler, kNavDone, ICoreWebView2 *sender,
        ICoreWebView2NavigationCompletedEventArgs *args)
HANDLER(on_popup, ICoreWebView2NewWindowRequestedEventHandler, kNewWindow, ICoreWebView2 *sender,
        ICoreWebView2NewWindowRequestedEventArgs *args)
HANDLER(on_go, ICoreWebView2NavigationStartingEventHandler, kNavStart, ICoreWebView2 *sender,
        ICoreWebView2NavigationStartingEventArgs *args)
HANDLER(on_download, ICoreWebView2DownloadStartingEventHandler, kDownload, ICoreWebView2 *sender,
        ICoreWebView2DownloadStartingEventArgs *args)
HANDLER(on_crash, ICoreWebView2ProcessFailedEventHandler, kProcFailed, ICoreWebView2 *sender,
        ICoreWebView2ProcessFailedEventArgs *args)
HANDLER(on_request, ICoreWebView2WebResourceRequestedEventHandler, kResReq, ICoreWebView2 *sender,
        ICoreWebView2WebResourceRequestedEventArgs *args)
HANDLER(on_suspend, ICoreWebView2TrySuspendCompletedHandler, kSuspendDone, HRESULT hr, BOOL ok)
HANDLER(on_report, ICoreWebView2ExecuteScriptCompletedHandler, kScriptDone, HRESULT hr, LPCWSTR json)
HANDLER(on_capture, ICoreWebView2CapturePreviewCompletedHandler, kCaptureDone, HRESULT hr)
HANDLER(on_hears, ICoreWebView2ExecuteScriptCompletedHandler, kScriptDone, HRESULT hr, LPCWSTR json)

/* After a scene loads, the player's report (window.sceneReport) is asked for
   every REPORT_MS until it says it is ready, and written to the log once:
   what was drawn, and what the player couldn't show and why. A snapshot is
   taken then. A web page has no report: its snapshot is taken cap_at
   seconds after it loaded. */
#define REPORT_TIMER 2
#define REPORT_MS 250
#define REPORT_GIVE_UP (120 * 1000 / REPORT_MS)
#define CAPTURE_TIMER 3 /* a snapshot that takes longer than this gives up */
#define AUDIO_TIMER 4   /* hands the newest sound spectrum to the player or page */
#define MOUSE_TIMER 5   /* passes the mouse on to the page (mouse_tick) */
#define PAGE_AUDIO_HZ 30 /* Wallpaper Engine hands pages sound about 30 times a second */
#define CAPTURE_GIVE_UP_MS (150 * 1000)

static BOOL find_text(const WCHAR *s, const WCHAR *what)
{
    int n = str_len(what);
    for (; *s; s++)
        if (CompareStringOrdinal(s, n, what, n, FALSE) == CSTR_EQUAL)
            return TRUE;
    return FALSE;
}

static UINT screen_hz(void);
static WCHAR *cat(WCHAR *o, const WCHAR *s);
static void mouse_update(void);

/* The PC's sound goes to the player only while it can make a difference:
   the user allowed it, the scene uses it, and it is on screen. Stopping hands
   the player silence, so nothing stays raised. */
static void sound_update(void)
{
    BOOL want = w.sound && w.hears && !w.paused && w.wv && !w.cap_out;
    if (want == w.listening)
        return;
    if (want && !audiocap_start())
        return;
    w.listening = want;
    if (want) {
        UINT hz = w.fps && w.fps < screen_hz() ? w.fps : screen_hz(); /* as often as the scene draws */
        if (!w.scene && hz > PAGE_AUDIO_HZ)
            hz = PAGE_AUDIO_HZ;
        SetTimer(w.wnd, AUDIO_TIMER, 1000 / (hz ? hz : 60), NULL);
        log_line(L"web: listening to the sound this PC plays");
    } else {
        audiocap_stop();
        KillTimer(w.wnd, AUDIO_TIMER);
        ICoreWebView2_ExecuteScript(w.wv, w.scene ? L"window.livewallAudio&&livewallAudio([])"
                                                  : L"window.__livewall_audio&&__livewall_audio(new Array(128).fill(0))",
                                    NULL);
    }
}

/* What another app is playing (nowplaying.c), for a scene with media callbacks, while the user
   allows it and the scene shows. Without the switch, the scene hears once that it is off. */
#define WM_MEDIA (WM_APP + 21)
static void run_script(const WCHAR *js)
{
    if (w.wv)
        ICoreWebView2_ExecuteScript(w.wv, js, NULL);
}
static void media_update(void)
{
    BOOL want = w.scene && w.media && w.asks && !w.paused && w.wv && !w.cap_out;
    if (want == w.watching)
        return;
    if (want && !np_start(w.wnd, WM_MEDIA, run_script))
        return;
    w.watching = want;
    if (want)
        log_line(L"web: showing what is playing on this PC");
    else
        np_stop();
    if (!want && !w.media && w.asks)
        run_script(L"window.livewallMedia&&livewallMedia({kind:'status',enabled:false})");
}

/* Values go in as whole millionths, so they need no float formatting. */
static void sound_tick(void)
{
    static float v[AUDIOCAP_VALUES];
    static WCHAR js[AUDIOCAP_VALUES * 12 + 96];
    WCHAR *o;
    int i;
    if (!w.listening || !audiocap_read(v))
        return;
    o = js + wsprintfW(js, w.scene ? L"window.livewallAudio&&livewallAudio([" : L"window.__livewall_audio&&__livewall_audio([");
    for (i = 0; i < AUDIOCAP_VALUES; i++) {
        float x = v[i] > 0.0f ? v[i] : 0.0f;
        o += wsprintfW(o, i ? L",%u" : L"%u", x < 1000.0f ? (UINT)(x * 1.0e6f + 0.5f) : 1000000000u);
    }
    cat(o, L"].map(function(x){return x/1e6;}))");
    ICoreWebView2_ExecuteScript(w.wv, js, NULL);
}

static void capture(void)
{
    KillTimer(w.wnd, REPORT_TIMER);
    if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &w.cap_stream)) ||
        FAILED(ICoreWebView2_CapturePreview(w.wv, COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, w.cap_stream,
                                            &on_capture))) {
        log_line(L"web: the snapshot could not be started");
        quit(WEB_EXIT_FAILED);
    }
}

/* The PNG WebView2 wrote into the memory stream, saved to cap_out. */
static BOOL save_capture(void)
{
    HGLOBAL g = NULL;
    STATSTG st;
    const void *bytes;
    DWORD wrote = 0;
    HANDLE f;
    if (FAILED(GetHGlobalFromStream(w.cap_stream, &g)) || FAILED(IStream_Stat(w.cap_stream, &st, STATFLAG_NONAME)) ||
        !st.cbSize.QuadPart)
        return FALSE;
    bytes = GlobalLock(g);
    if (!bytes)
        return FALSE;
    f = CreateFileW(w.cap_out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        WriteFile(f, bytes, (DWORD)st.cbSize.QuadPart, &wrote, NULL);
        CloseHandle(f);
    }
    GlobalUnlock(g);
    return wrote == (DWORD)st.cbSize.QuadPart;
}

static void report_tick(void)
{
    if (!w.wv)
        return;
    if (++w.polls > REPORT_GIVE_UP) {
        KillTimer(w.wnd, REPORT_TIMER);
        log_line(L"web: the scene was not ready after %u s", REPORT_GIVE_UP * REPORT_MS / 1000);
        if (w.cap_out)
            quit(WEB_EXIT_FAILED);
        return;
    }
    if (w.scene)
        ICoreWebView2_ExecuteScript(w.wv,
                                    L"(function(r){if(!r||!r.ready)return'';var o={layers:r.layers,drawn:r.drawn,"
                                    L"ms:r.ms,audio:r.audio,media:r.media,fromBase:(r.fromBase||[]).length};"
                                    L"['error','missing','skipped','shaderErrors','scriptErrors','frameErrors'].forEach("
                                    L"function(k){var v=r[k];if(v&&(typeof v!=='object'||Object.keys(v).length))"
                                    L"o[k]=v;});return JSON.stringify(o);})(window.sceneReport)",
                                    &on_report);
    else if (w.cap_out && w.polls * REPORT_MS >= (UINT)(w.cap_at * 1000))
        capture();
}

static HRESULT STDMETHODCALLTYPE on_report_invoke(ICoreWebView2ExecuteScriptCompletedHandler *self, HRESULT hr,
                                                  LPCWSTR json)
{
    static WCHAR line[900];
    (void)self;
    /* json is the report as a JSON string ("\"{...}\""), or "\"\"" while not ready. */
    if (FAILED(hr) || !json || str_len(json) < 4 || w.reported)
        return S_OK;
    w.reported = TRUE;
    KillTimer(w.wnd, REPORT_TIMER);
    str_copy(line, json, 900);
    log_line(L"web: the scene player's report: %s", line);
    w.hears = find_text(json, L"audio\\\":true");
    w.asks = find_text(json, L"media\\\":true");
    sound_update();
    media_update();
    if (w.asks && !w.media)
        run_script(L"window.livewallMedia&&livewallMedia({kind:'status',enabled:false})");
    if (w.cap_out)
        capture();
    return S_OK;
}

/* A web page's answer to "did you ask for the PC's sound?" (page_sound). */
static HRESULT STDMETHODCALLTYPE on_hears_invoke(ICoreWebView2ExecuteScriptCompletedHandler *self, HRESULT hr,
                                                 LPCWSTR json)
{
    (void)self;
    if (SUCCEEDED(hr) && json && !lstrcmpW(json, L"true") && !w.hears) {
        w.hears = TRUE;
        log_line(L"web: the page listens to sound");
        sound_update();
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_capture_invoke(ICoreWebView2CapturePreviewCompletedHandler *self, HRESULT hr)
{
    BOOL ok;
    (void)self;
    ok = SUCCEEDED(hr) && save_capture();
    RELEASE(w.cap_stream);
    if (!ok)
        log_line(L"web: the snapshot could not be written to %s (0x%08X)", w.cap_out, (UINT)hr);
    quit(ok ? WEB_EXIT_OK : WEB_EXIT_FAILED);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_env_invoke(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *self,
                                               HRESULT hr, ICoreWebView2Environment *env)
{
    (void)self;
    if (FAILED(hr) || !env) {
        log_line(L"web: WebView2 did not start (0x%08X)", (UINT)hr);
        quit(WEB_EXIT_FAILED);
        return S_OK;
    }
    w.env = env;
    ICoreWebView2Environment_AddRef(env);
    hr = ICoreWebView2Environment_CreateCoreWebView2Controller(env, w.wnd, &on_ctl);
    if (FAILED(hr)) {
        log_line(L"web: no WebView2 view (0x%08X)", (UINT)hr);
        quit(WEB_EXIT_FAILED);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_ctl_invoke(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *self,
                                               HRESULT hr, ICoreWebView2Controller *ctl)
{
    (void)self;
    if (FAILED(hr) || !ctl) {
        log_line(L"web: no WebView2 view (0x%08X)", (UINT)hr);
        quit(WEB_EXIT_FAILED);
        return S_OK;
    }
    w.ctl = ctl;
    ICoreWebView2Controller_AddRef(ctl);
    configure();
    return S_OK;
}

/* Brightness below 100%: a black layer over the page, which clicks pass
   through. Added again after every page load. */
static void apply_brightness(void)
{
    static WCHAR js[512];
    UINT dim = w.bright >= 100 ? 0 : 100 - w.bright;
    if (!w.wv || !w.loaded)
        return;
    wsprintfW(js,
              L"(function(){var d=document.getElementById('__livewall_dim');"
              L"if(!d){d=document.createElement('div');d.id='__livewall_dim';"
              L"d.style.cssText='position:fixed;left:0;top:0;right:0;bottom:0;background:#000;pointer-events:none;"
              L"z-index:2147483647';(document.body||document.documentElement).appendChild(d);}"
              L"d.style.opacity='%u.%02u';})();",
              dim / 100, dim % 100);
    ICoreWebView2_ExecuteScript(w.wv, js, NULL);
}

static HRESULT STDMETHODCALLTYPE on_nav_invoke(ICoreWebView2NavigationCompletedEventHandler *self,
                                               ICoreWebView2 *sender, ICoreWebView2NavigationCompletedEventArgs *args)
{
    BOOL ok = FALSE;
    (void)self;
    (void)sender;
    ICoreWebView2NavigationCompletedEventArgs_get_IsSuccess(args, &ok);
    if (!ok) {
        COREWEBVIEW2_WEB_ERROR_STATUS why = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
        ICoreWebView2NavigationCompletedEventArgs_get_WebErrorStatus(args, &why);
        if (why == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED)
            return S_OK; /* on_go stopped it; the page is still there */
        log_line(L"web: %s did not load", w.file);
    }
    w.loaded = TRUE;
    if (!w.scene && w.hears) { /* a new page has to ask again */
        w.hears = FALSE;
        sound_update();
    }
    apply_brightness();
    mouse_update();
    if (w.scene || w.cap_out) {
        w.polls = 0;
        w.reported = FALSE;
        SetTimer(w.wnd, REPORT_TIMER, REPORT_MS, NULL);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_popup_invoke(ICoreWebView2NewWindowRequestedEventHandler *self,
                                                 ICoreWebView2 *sender, ICoreWebView2NewWindowRequestedEventArgs *args)
{
    (void)self;
    (void)sender;
    ICoreWebView2NewWindowRequestedEventArgs_put_Handled(args, TRUE); /* no pop-up windows */
    return S_OK;
}

/* The wallpaper stays its own page (for a scene, the player's): it may not
   take itself to a website. */
static HRESULT STDMETHODCALLTYPE on_go_invoke(ICoreWebView2NavigationStartingEventHandler *self,
                                              ICoreWebView2 *sender, ICoreWebView2NavigationStartingEventArgs *args)
{
    LPWSTR uri = NULL;
    (void)self;
    (void)sender;
    if (FAILED(ICoreWebView2NavigationStartingEventArgs_get_Uri(args, &uri)) || !uri ||
        !str_starts(uri, w.scene ? L"https://" HOST_PLAYER L"/" : L"https://" HOST L"/")) {
        ICoreWebView2NavigationStartingEventArgs_put_Cancel(args, TRUE);
        static BOOL said;
        if (!said++)
            log_line(L"web: the page tried to leave for another address; stopped");
    }
    CoTaskMemFree(uri);
    return S_OK;
}

/* Nor save files on the PC. */
static HRESULT STDMETHODCALLTYPE on_download_invoke(ICoreWebView2DownloadStartingEventHandler *self,
                                                    ICoreWebView2 *sender, ICoreWebView2DownloadStartingEventArgs *args)
{
    (void)self;
    (void)sender;
    ICoreWebView2DownloadStartingEventArgs_put_Cancel(args, TRUE);
    ICoreWebView2DownloadStartingEventArgs_put_Handled(args, TRUE);
    static BOOL said;
    if (!said++)
        log_line(L"web: the page tried to download a file; stopped");
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_crash_invoke(ICoreWebView2ProcessFailedEventHandler *self, ICoreWebView2 *sender,
                                                 ICoreWebView2ProcessFailedEventArgs *args)
{
    COREWEBVIEW2_PROCESS_FAILED_KIND kind = 0;
    (void)self;
    (void)sender;
    ICoreWebView2ProcessFailedEventArgs_get_ProcessFailedKind(args, &kind);
    log_line(L"web: a WebView2 process stopped (kind %d)", (int)kind);
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
        kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED ||
        kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE)
        quit(WEB_EXIT_FAILED); /* the engine starts us again */
    return S_OK;
}

/* The page's own folder, and for a scene the player's other hosts. */
static BOOL ours(const WCHAR *uri)
{
    return str_starts(uri, L"https://" HOST L"/") ||
           (w.scene && (str_starts(uri, L"https://" HOST_PLAYER L"/") || str_starts(uri, L"https://" HOST_FONTS L"/")));
}

/* https://file.livewall/<key>/<hash>.<ext>: the file the user picked in
   Settings for the page's Wallpaper Engine "file" setting <key>, and nothing
   else (props_picked_file). The page gets this address in place of the path
   (props_page_json); the hash makes a new pick a new address. A picture is
   sent whole (up to FILE_WHOLE); a video asks for parts ("Range"), and gets
   at most FILE_PART at a time, so a large video is never held in memory. */
#define FILE_WHOLE (64u * 1024 * 1024)
#define FILE_PART (4u * 1024 * 1024)
static const WCHAR *file_type(const WCHAR *path)
{
    static const WCHAR *const t[][2] = {
        {L".jpg", L"image/jpeg"}, {L".jpeg", L"image/jpeg"}, {L".png", L"image/png"},  {L".gif", L"image/gif"},
        {L".webp", L"image/webp"}, {L".bmp", L"image/bmp"},  {L".svg", L"image/svg+xml"}, {L".mp4", L"video/mp4"},
        {L".webm", L"video/webm"}, {L".mov", L"video/quicktime"}, {L".mp3", L"audio/mpeg"}, {L".ogg", L"audio/ogg"},
    };
    UINT i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++)
        if (str_ieq(path_ext(path), t[i][0]))
            return t[i][1];
    return L"application/octet-stream";
}

/* "bytes=<from>-[<to>]": the part asked for. FALSE if there is no such header. */
static BOOL range_of(ICoreWebView2WebResourceRequest *req, ULONGLONG *from, ULONGLONG *to)
{
    ICoreWebView2HttpRequestHeaders *h = NULL;
    LPWSTR v = NULL;
    const WCHAR *p;
    BOOL ok = FALSE;
    if (req && SUCCEEDED(ICoreWebView2WebResourceRequest_get_Headers(req, &h)) &&
        SUCCEEDED(ICoreWebView2HttpRequestHeaders_GetHeader(h, L"Range", &v)) && v && str_starts(v, L"bytes=")) {
        p = v + 6;
        *from = 0;
        *to = (ULONGLONG)-1;
        if (*p >= '0' && *p <= '9') {
            for (; *p >= '0' && *p <= '9'; p++)
                *from = *from * 10 + (ULONGLONG)(*p - '0');
            if (*p == '-') {
                ok = TRUE;
                if (p[1] >= '0' && p[1] <= '9')
                    for (*to = 0, p++; *p >= '0' && *p <= '9'; p++)
                        *to = *to * 10 + (ULONGLONG)(*p - '0');
            }
        }
    }
    CoTaskMemFree(v);
    RELEASE(h);
    return ok;
}

static void serve_picked(const WCHAR *uri, ICoreWebView2WebResourceRequest *req,
                         ICoreWebView2WebResourceRequestedEventArgs *args)
{
    static WCHAR key[64], path[MAX_PATH], head[320];
    const WCHAR *k = uri + str_len(L"https://" HOST_FILES L"/");
    ICoreWebView2WebResourceResponse *resp = NULL;
    IStream *st = NULL;
    HGLOBAL mem = NULL;
    HANDLE f;
    LARGE_INTEGER size, at;
    ULONGLONG from = 0, to = 0, total = 0;
    BOOL part = FALSE;
    DWORD got = 0, len = 0;
    int n = 0, status = 404;
    while (k[n] && k[n] != '/' && n < 63) {
        key[n] = k[n];
        n++;
    }
    key[n] = 0;
    if (props_picked_file(w.file, key, path)) {
        f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart <= 0xFFFFFFFFLL) { /* up to 4 GB */
                total = (ULONGLONG)size.QuadPart;
                part = range_of(req, &from, &to) || total > FILE_WHOLE; /* too big to send whole: its start */
                if (!part)
                    to = total - 1;
                if (to >= total)
                    to = total - 1;
                if (part && to - from + 1 > FILE_PART && from < total)
                    to = from + FILE_PART - 1;
                if (from < total) {
                    len = (DWORD)(to - from + 1);
                    at.QuadPart = (LONGLONG)from;
                    if (SetFilePointerEx(f, at, NULL, FILE_BEGIN) && (mem = GlobalAlloc(GMEM_MOVEABLE, len)) != NULL) {
                        void *p = GlobalLock(mem);
                        BOOL ok = p && ReadFile(f, p, len, &got, NULL) && got == len;
                        GlobalUnlock(mem);
                        if (!ok || FAILED(CreateStreamOnHGlobal(mem, TRUE, &st))) {
                            GlobalFree(mem);
                            st = NULL;
                        }
                    }
                } else {
                    status = 416; /* asked for a part past the end */
                }
            }
            CloseHandle(f);
        }
    }
    if (st)
        status = part ? 206 : 200;
    n = wsprintfW(head, L"Content-Type: %s\r\nAccept-Ranges: bytes\r\nCache-Control: no-store\r\n"
                        L"Access-Control-Allow-Origin: *",
                  file_type(path));
    if (status == 206 || status == 416) { /* sizes fit 32 bits (the 4 GB limit above) */
        if (status == 206)
            wsprintfW(head + n, L"\r\nContent-Range: bytes %u-%u/%u", (UINT)from, (UINT)to, (UINT)total);
        else
            wsprintfW(head + n, L"\r\nContent-Range: bytes */%u", (UINT)total);
    }
    if (SUCCEEDED(ICoreWebView2Environment_CreateWebResourceResponse(
            w.env, st, status, status == 200 ? L"OK" : status == 206 ? L"Partial Content" : status == 416 ? L"Range Not Satisfiable" : L"Not Found",
            head, &resp)))
        ICoreWebView2WebResourceRequestedEventArgs_put_Response(args, resp);
    if (!st && status != 416)
        log_line(L"web: the file picked for the page's setting \"%s\" can't be read", key);
    RELEASE(resp);
    RELEASE(st);
}

/* Offline: anything but the page's own folder gets "403 Blocked". The
   browser's traffic also goes to a proxy that isn't there (web_run), which
   covers what this event doesn't see, such as WebSockets. A picked file is
   served first, online or not (serve_picked). */
static HRESULT STDMETHODCALLTYPE on_request_invoke(ICoreWebView2WebResourceRequestedEventHandler *self,
                                                   ICoreWebView2 *sender, ICoreWebView2WebResourceRequestedEventArgs *args)
{
    ICoreWebView2WebResourceRequest *req = NULL;
    ICoreWebView2WebResourceResponse *resp = NULL;
    LPWSTR uri = NULL;
    (void)self;
    (void)sender;
    if (SUCCEEDED(ICoreWebView2WebResourceRequestedEventArgs_get_Request(args, &req)) &&
        SUCCEEDED(ICoreWebView2WebResourceRequest_get_Uri(req, &uri)) && uri &&
        str_starts(uri, L"https://" HOST_FILES L"/") && !w.scene) {
        serve_picked(uri, req, args);
    } else if (uri && !w.online && !ours(uri) &&
        SUCCEEDED(ICoreWebView2Environment_CreateWebResourceResponse(w.env, NULL, 403, L"Blocked", L"", &resp))) {
        static BOOL said;
        ICoreWebView2WebResourceRequestedEventArgs_put_Response(args, resp);
        if (!said++)
            log_line(L"web: the page tried to go online; blocked");
    }
    RELEASE(resp);
    CoTaskMemFree(uri);
    RELEASE(req);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_suspend_invoke(ICoreWebView2TrySuspendCompletedHandler *self, HRESULT hr, BOOL ok)
{
    (void)self;
    (void)hr;
    (void)ok;
    return S_OK;
}

/* ---- the view ----------------------------------------------------------- */

/* "my page.html" -> "my%20page.html"; '\' -> '/'. */
static void url_path(const WCHAR *in, WCHAR *out, int cap)
{
    static const WCHAR hex[] = L"0123456789ABCDEF";
    int n = 0;
    char u[4];
    for (; *in && n < cap - 10; in++) {
        WCHAR c = *in;
        int k, len;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~' || c == '/') {
            out[n++] = c;
            continue;
        }
        if (c == '\\') {
            out[n++] = '/';
            continue;
        }
        len = WideCharToMultiByte(CP_UTF8, 0, &c, 1, u, 4, NULL, NULL);
        for (k = 0; k < len; k++) {
            out[n++] = '%';
            out[n++] = hex[(BYTE)u[k] >> 4];
            out[n++] = hex[(BYTE)u[k] & 15];
        }
    }
    out[n] = 0;
}

static void fit_view(void)
{
    RECT rc;
    if (!w.ctl)
        return;
    GetClientRect(w.wnd, &rc);
    ICoreWebView2Controller_put_Bounds(w.ctl, rc);
}

/* The refresh rate of the screen the page is on; 60 if Windows doesn't say. */
static UINT screen_hz(void)
{
    MONITORINFOEXW mi;
    DEVMODEW dm;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (GetMonitorInfoW(MonitorFromWindow(w.wnd, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&mi) &&
        EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
        return dm.dmDisplayFrequency;
    return 60;
}

/* The frame cap (Settings' frame cap, as for livewall's own wallpapers). A
   page draws from requestAnimationFrame, which the browser calls at the
   screen's rate. This script, run before the page's own, hands the page's
   callbacks at most fps frames a second, on a steady schedule; the frames
   in between have nothing new to draw. CSS animations and videos keep the
   screen's rate. Not added when the cap is at or above the screen's rate. */
static void frame_cap(void)
{
    static WCHAR js[1024];
    if (!w.fps || w.fps >= screen_hz())
        return;
    wsprintfW(js,
              L"(function(){var I=1000/%u,raf=window.requestAnimationFrame.bind(window),q=new Map(),n=0,on=false,"
              L"next=0;function pump(t){if(t<next-2){raf(pump);return;}next=Math.max(next+I,t+I-2);on=false;"
              L"var l=Array.from(q.values());q.clear();"
              L"for(var i=0;i<l.length;i++){try{l[i](t);}catch(e){setTimeout(function(){throw e;});}}}"
              L"window.requestAnimationFrame=function(f){var k=++n;q.set(k,f);if(!on){on=true;raf(pump);}return k;};"
              L"window.cancelAnimationFrame=function(k){q.delete(k);};})();",
              w.fps);
    ICoreWebView2_AddScriptToExecuteOnDocumentCreated(w.wv, js, NULL);
}

/* Wallpaper Engine's sound call for every web page: the page hands in its
   callbacks, and sound_tick calls them with 128 values (64 left, 64 right,
   bass to treble), as Wallpaper Engine does. Capture starts only once a page
   has asked (check asks it, on_hears answers) and [scene] sound allows it. */
static void page_sound(void)
{
    static const WCHAR js[] =
        L"(function(){var c=[];window.wallpaperRegisterAudioListener=function(f){if(typeof f==='function')c.push(f);};"
        L"Object.defineProperty(window,'__livewall_hears',{get:function(){return c.length>0;}});"
        L"Object.defineProperty(window,'__livewall_audio',{value:function(a){for(var i=0;i<c.length;i++)"
        L"{try{c[i](a);}catch(e){setTimeout(function(){throw e;});}}}});})();";
    if (!w.scene)
        ICoreWebView2_AddScriptToExecuteOnDocumentCreated(w.wv, js, NULL);
}

/* ---- the mouse ------------------------------------------------------------
   The page sits behind the desktop icons, so Windows never sends it the
   mouse. While it shows, the cursor and left button are polled at the page's
   frame rate (no hook) and handed to the page with the DevTools call
   Input.dispatchMouseEvent: real (trusted) mouse and pointer events that
   never touch a window, so the desktop keeps its own clicks and drags.
   Posting mouse messages to WebView2's window (as Lively does) let WebView2
   take the desktop's mouse capture; WebView2's visual hosting put a window
   of its own over the page (FINDINGS.md "Mouse for web pages"). Moves while
   the cursor is over the desktop and this page; a press only when it starts
   there; its release always, wherever it is. Like Wallpaper Engine: no right
   button, wheel or keyboard. Points are in CSS pixels. */
enum { MOUSE_MOVE, MOUSE_DOWN, MOUSE_UP };

static void mouse_send(int what, BOOL held, POINT c)
{
    static const WCHAR *const type[] = {L"mouseMoved", L"mousePressed", L"mouseReleased"};
    static WCHAR json[192];
    UINT dpi = GetDpiForWindow(w.wnd);
    BOOL button = what != MOUSE_MOVE || held;
    if (!dpi)
        dpi = 96;
    wsprintfW(json, L"{\"type\":\"%s\",\"x\":%d,\"y\":%d,\"button\":\"%s\",\"buttons\":%d,\"clickCount\":%d}",
              type[what], MulDiv(c.x, 96, (int)dpi), MulDiv(c.y, 96, (int)dpi), button ? L"left" : L"none", held ? 1 : 0,
              button ? 1 : 0);
    ICoreWebView2_CallDevToolsProtocolMethod(w.wv, L"Input.dispatchMouseEvent", json, NULL);
}

static void mouse_tick(void)
{
    POINT pt, c;
    RECT r;
    BOOL down, over, moved;
    GetCursorPos(&pt);
    down = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
    c = pt;
    ScreenToClient(w.wnd, &c);
    GetClientRect(w.wnd, &r);
    over = PtInRect(&r, c) && desktop_under(pt);
    moved = pt.x != w.last.x || pt.y != w.last.y;
    if (moved && (over || w.sent_down))
        mouse_send(MOUSE_MOVE, w.sent_down, c);
    if (down && !w.was_down && over) {
        mouse_send(MOUSE_DOWN, TRUE, c);
        w.sent_down = TRUE;
    } else if (!down && w.sent_down) {
        mouse_send(MOUSE_UP, FALSE, c);
        w.sent_down = FALSE;
    }
    w.was_down = down;
    w.last = pt;
}

static void mouse_update(void)
{
    BOOL want = w.wv && w.loaded && !w.paused && !w.cap_out;
    UINT hz;
    POINT c;
    if (want == w.tracking)
        return;
    w.tracking = want;
    if (want) {
        hz = w.fps && w.fps < screen_hz() ? w.fps : screen_hz();
        if (hz > 60)
            hz = 60;
        w.was_down = TRUE; /* a button already held when we start is not a press here */
        SetTimer(w.wnd, MOUSE_TIMER, 1000 / (hz ? hz : 60), NULL);
    } else {
        KillTimer(w.wnd, MOUSE_TIMER);
        if (w.sent_down) {
            c = w.last;
            ScreenToClient(w.wnd, &c);
            mouse_send(MOUSE_UP, FALSE, c);
        }
        w.sent_down = FALSE;
    }
}

/* Appends s to o; returns the new end. */
static WCHAR *cat(WCHAR *o, const WCHAR *s)
{
    while (*s)
        *o++ = *s++;
    *o = 0;
    return o;
}

/* Appends n characters of text as the inside of a JavaScript string. */
static WCHAR *cat_esc(WCHAR *o, const WCHAR *text, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        WCHAR c = text[i];
        if (c == '\\' || c == '"') {
            *o++ = '\\';
            *o++ = c;
        } else if (c < 0x20 || c == 0x2028 || c == 0x2029) {
            o += wsprintfW(o, L"\\u%04x", c);
        } else {
            *o++ = c;
        }
    }
    *o = 0;
    return o;
}

/* The settings an imported page comes with (props.h). Wallpaper Engine keeps
   them in project.json under general.properties and gives them to the page's
   window.wallpaperPropertyListener.applyUserProperties, with the frame cap
   through applyGeneralProperties({fps}); Lively keeps them in
   LivelyProperties.json and calls the page's livelyPropertyListener(name,
   value) once for each. Both apps do this after the page has loaded; so do
   we, with the values the user picked in Settings in place of the defaults.
   The script keeps window.__livewall_props(json) for later changes
   (send_props): it tells the page only what changed, as those apps do. The
   file's text and the user's values go in as strings for JSON.parse, so
   nothing in them runs. Wallpaper Engine's random-file call does nothing
   here, so pages that call it keep working; its sound call is page_sound's. */
/* Wallpaper Engine hands a "file" setting's value as a path, and pages add
   "file:///" in front (WebGL Fluid: url("file:///" + value)). A page on
   https may not load file:///, so the value is our address instead
   (serve_picked), and this script, run before the page's own, drops the
   "file:///" put in front of it wherever pages set an address. Measured
   2026-12-19 with WebGL Fluid's background picture (docs/FINDINGS.md). */
static const WCHAR kFileShim[] =
    L"(function(){var R=/file:\\/\\/\\/(?=https:\\/\\/" HOST_FILES L"\\/)/g;"
    L"function f(v){return typeof v==='string'?v.replace(R,''):v;}"
    L"function wrap(o,k){var d;while(o&&!(d=Object.getOwnPropertyDescriptor(o,k)))o=Object.getPrototypeOf(o);"
    L"if(!d||!d.set)return;"
    L"Object.defineProperty(o,k,{configurable:true,enumerable:d.enumerable,get:d.get,"
    L"set:function(v){d.set.call(this,f(v));}});}"
    L"var C=CSSStyleDeclaration.prototype;wrap(C,'cssText');var sp=C.setProperty;C.setProperty=function(n,v,p){return sp.call(this,n,f(v),p);};"
    L"[HTMLImageElement,HTMLMediaElement,HTMLSourceElement,HTMLScriptElement].forEach(function(T){wrap(T.prototype,'src');});"
    L"var sa=Element.prototype.setAttribute;Element.prototype.setAttribute=function(n,v){return sa.call(this,n,f(v));};"
    L"var fe=window.fetch;if(fe)window.fetch=function(u,o){return fe.call(this,f(u),o);};"
    L"var xo=XMLHttpRequest.prototype.open;XMLHttpRequest.prototype.open=function(m,u){arguments[1]=f(u);"
    L"return xo.apply(this,arguments);};"
    /* style.background and the like aren't setters in Chromium (it looks them
       up by name), so the style attribute they change is fixed as it changes,
       before the next frame is drawn. */
    L"new MutationObserver(function(l){l.forEach(function(r){var e=r.target,v=e.getAttribute('style');"
    L"if(v&&v.indexOf('file:///https://" HOST_FILES L"/')>=0)e.setAttribute('style',f(v));});})"
    L".observe(document,{attributes:true,attributeFilter:['style'],subtree:true});})();";

static void page_properties(void)
{
    static const WCHAR common[] =
        L"function want(O,k){if(O&&Object.prototype.hasOwnProperty.call(O,k)){try{return JSON.parse(O[k]);}"
        L"catch(e){}}return D[k];}"
        L"function same(a,b){return JSON.stringify(a)===JSON.stringify(b);}"
        L"function oops(e){setTimeout(function(){throw e;});}";
    static const WCHAR we_head[] =
        L"(function(){window.wallpaperRequestRandomFileForProperty=function(){};var P,D={},on=false;try{P=JSON.parse(\"";
    static const WCHAR we_mid[] =
        L"\");P=(P.general&&P.general.properties)||{};}catch(e){return;}"
        L"for(var k in P)if(P[k]&&typeof P[k]==='object')D[k]=P[k].value;";
    static const WCHAR we_set[] =
        L"function set(O,tell){var c={},n=0;for(var k in P){if(!P[k]||typeof P[k]!=='object')continue;"
        L"var v=want(O,k);if(!same(v,P[k].value)){P[k].value=v;c[k]=P[k];n++;}}"
        L"var l=window.wallpaperPropertyListener;"
        L"if(tell&&n&&l&&l.applyUserProperties)try{l.applyUserProperties(c);}catch(e){oops(e);}}"
        L"try{set(JSON.parse(\"";
    static const WCHAR we_tail[] =
        L"\"),false);}catch(e){}"
        L"Object.defineProperty(window,'__livewall_props',{value:function(s){try{set(JSON.parse(s),on);}catch(e){}}});"
        L"window.addEventListener('load',function(){setTimeout(function(){on=true;var l=window.wallpaperPropertyListener;"
        L"if(!l)return;try{if(l.applyGeneralProperties)l.applyGeneralProperties({fps:%u});}catch(e){oops(e);}"
        L"try{if(l.applyUserProperties)l.applyUserProperties(P);}catch(e){oops(e);}},0);});})();";
    static const WCHAR lively_head[] = L"(function(){var P,D={},on=false;try{P=JSON.parse(\"";
    static const WCHAR lively_mid[] =
        L"\");}catch(e){return;}"
        L"function skip(p){return !p||typeof p!=='object'||p.type==='button'||p.type==='label';}"
        L"for(var k in P)if(!skip(P[k]))D[k]=P[k].value;"
        L"function tell(k){var p=P[k],v=p.value;if(p.type==='folderDropdown')v=v?(p.folder?p.folder+'/':'')+v:null;"
        L"if(typeof window.livelyPropertyListener==='function')try{window.livelyPropertyListener(k,v);}"
        L"catch(e){oops(e);}}";
    static const WCHAR lively_set[] =
        L"function set(O,t){for(var k in P){if(skip(P[k]))continue;var v=want(O,k);"
        L"if(!same(v,P[k].value)){P[k].value=v;if(t)tell(k);}}}"
        L"try{set(JSON.parse(\"";
    static const WCHAR lively_tail[] =
        L"\"),false);}catch(e){}"
        L"Object.defineProperty(window,'__livewall_props',{value:function(s){try{set(JSON.parse(s),on);}catch(e){}}});"
        L"window.addEventListener('load',function(){setTimeout(function(){on=true;"
        L"for(var k in P)if(!skip(P[k]))tell(k);},0);});})();";
    static WCHAR file[MAX_PATH], tail[1024];
    WCHAR *text, *user, *js, *o;
    int n = 0, u;
    BOOL lively;
    UINT hz;

    if (!props_file(w.file, file, &lively))
        return;
    text = props_read(file, &n);
    if (!text)
        return;
    user = (WCHAR *)mem_alloc(65536 * sizeof(WCHAR));
    js = (WCHAR *)mem_alloc(((SIZE_T)n * 6 + 65536 * 6 + 4096) * sizeof(WCHAR));
    if (user && js) {
        u = props_page_json(w.file, user, 65536, L"https://" HOST_FILES L"/");
        hz = screen_hz();
        if (lively)
            str_copy(tail, lively_tail, 1024);
        else
            wsprintfW(tail, we_tail, w.fps && w.fps < hz ? w.fps : hz);
        o = cat(js, lively ? lively_head : we_head);
        o = cat_esc(o, text, n);
        o = cat(o, lively ? lively_mid : we_mid);
        o = cat(o, common);
        o = cat(o, lively ? lively_set : we_set);
        o = cat_esc(o, user, u);
        cat(o, tail);
        ICoreWebView2_AddScriptToExecuteOnDocumentCreated(w.wv, js, NULL);
        if (!lively)
            ICoreWebView2_AddScriptToExecuteOnDocumentCreated(w.wv, kFileShim, NULL);
        w.props = TRUE;
        log_line(L"web: the page's own settings: %s", file);
    }
    mem_free(js);
    mem_free(user);
    mem_free(text);
}

/* The user changed a value in Settings: hand the page all of them again; its
   script tells the page what changed. */
static void send_props(void)
{
    static const WCHAR head[] = L"window.__livewall_props&&window.__livewall_props(\"";
    WCHAR *user, *js, *o;
    int u;
    if (!w.wv || !w.props)
        return;
    user = (WCHAR *)mem_alloc(65536 * sizeof(WCHAR));
    js = (WCHAR *)mem_alloc((65536 * 6 + 128) * sizeof(WCHAR));
    if (user && js) {
        u = props_page_json(w.file, user, 65536, L"https://" HOST_FILES L"/");
        o = cat(js, head);
        o = cat_esc(o, user, u);
        cat(o, L"\")");
        ICoreWebView2_ExecuteScript(w.wv, js, NULL);
    }
    mem_free(js);
    mem_free(user);
}
static void configure(void)
{
    static WCHAR url[MAX_PATH * 3 + 32], rel[MAX_PATH * 3];
    ICoreWebView2Controller2 *c2 = NULL;
    ICoreWebView2Settings *st = NULL;
    ICoreWebView2_3 *wv3 = NULL;
    ICoreWebView2_4 *wv4 = NULL;
    ICoreWebView2_8 *wv8 = NULL;
    EventRegistrationToken tok;

    if (SUCCEEDED(ICoreWebView2Controller_QueryInterface(w.ctl, &kCtl2, (void **)&c2))) {
        COREWEBVIEW2_COLOR black = {255, 0, 0, 0}; /* no white flash while the page loads */
        ICoreWebView2Controller2_put_DefaultBackgroundColor(c2, black);
        RELEASE(c2);
    }
    fit_view();
    if (FAILED(ICoreWebView2Controller_get_CoreWebView2(w.ctl, &w.wv)) || !w.wv) {
        quit(WEB_EXIT_FAILED);
        return;
    }
    if (SUCCEEDED(ICoreWebView2_get_Settings(w.wv, &st))) {
        ICoreWebView2Settings_put_AreDefaultContextMenusEnabled(st, FALSE);
        ICoreWebView2Settings_put_AreDevToolsEnabled(st, FALSE);
        ICoreWebView2Settings_put_IsStatusBarEnabled(st, FALSE);
        ICoreWebView2Settings_put_IsZoomControlEnabled(st, FALSE);
        RELEASE(st);
    }
    if (SUCCEEDED(ICoreWebView2_QueryInterface(w.wv, &kWv8, (void **)&wv8))) {
        ICoreWebView2_8_put_IsMuted(wv8, TRUE); /* a wallpaper should never make a sound */
        RELEASE(wv8);
    }
    ICoreWebView2_add_NavigationCompleted(w.wv, &on_nav, &tok);
    ICoreWebView2_add_NewWindowRequested(w.wv, &on_popup, &tok);
    ICoreWebView2_add_NavigationStarting(w.wv, &on_go, &tok);
    ICoreWebView2_add_ProcessFailed(w.wv, &on_crash, &tok);
    if (!w.online)
        ICoreWebView2_AddWebResourceRequestedFilter(w.wv, L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    else if (!w.scene)
        ICoreWebView2_AddWebResourceRequestedFilter(w.wv, L"https://" HOST_FILES L"/*",
                                                    COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    if (!w.online || !w.scene)
        ICoreWebView2_add_WebResourceRequested(w.wv, &on_request, &tok);
    if (SUCCEEDED(ICoreWebView2_QueryInterface(w.wv, &kWv4, (void **)&wv4))) {
        ICoreWebView2_4_add_DownloadStarting(wv4, &on_download, &tok);
        RELEASE(wv4);
    }
    frame_cap();
    page_sound();
    page_properties();

    /* A scene's folders are read by the player's page, from another host: they
       allow that (ALLOW); a web page's folder is its own (DENY_CORS). */
    if (FAILED(ICoreWebView2_QueryInterface(w.wv, &kWv3, (void **)&wv3)) ||
        FAILED(ICoreWebView2_3_SetVirtualHostNameToFolderMapping(
            wv3, HOST, w.dir,
            w.scene ? COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW : COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS)) ||
        (w.scene && (FAILED(ICoreWebView2_3_SetVirtualHostNameToFolderMapping(
                         wv3, HOST_PLAYER, w.player, COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS)) ||
                     FAILED(ICoreWebView2_3_SetVirtualHostNameToFolderMapping(
                         wv3, HOST_FONTS, w.fonts, COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW))))) {
        log_line(L"web: this WebView2 is too old to show local pages");
        RELEASE(wv3);
        quit(WEB_EXIT_FAILED);
        return;
    }
    RELEASE(wv3);
    /* A scene asks the browser to keep its memory low: Windows takes back what
       the page isn't using, and the browser drops what it can rebuild. On three
       heavy scenes this halved the memory after two minutes (Angel 217 -> 134 MB,
       Momo Ayase 153 -> 61, Pixels 219 -> 132) for 0.5-2% more of one core, the
       same graphics work, no reads from disk and the same picture (FINDINGS.md,
       2026-12-16). Web pages weren't measured, so they are left as they are.
       An older runtime without the setting simply keeps its memory. */
    if (w.scene) {
        ICoreWebView2_19 *v19 = NULL;
        if (SUCCEEDED(ICoreWebView2_QueryInterface(w.wv, &IID_ICoreWebView2_19, (void **)&v19))) {
            ICoreWebView2_19_put_MemoryUsageTargetLevel(v19, COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
            RELEASE(v19);
        }
        wsprintfW(url,
                  L"https://" HOST_PLAYER L"/player.html?scene=https://" HOST L"/&fonts=https://" HOST_FONTS
                  L"/&ultra=%u",
                  w.ultra ? 1 : 0);
        if (w.cap_out) { /* play up to then and stop */
            UINT ms = (UINT)(w.cap_at * 1000.0 + 0.5);
            wsprintfW(url + str_len(url), L"&at=%u.%03u", ms / 1000, ms % 1000);
            if (w.cap_options && w.cap_options[0] && str_len(url) + str_len(w.cap_options) + 2 < (int)(sizeof url / sizeof url[0])) {
                str_cat(url, L"&", (int)(sizeof url / sizeof url[0]));
                str_cat(url, w.cap_options, (int)(sizeof url / sizeof url[0]));
            }
        }
    } else {
        url_path(path_file(w.file), rel, MAX_PATH * 3);
        wsprintfW(url, L"https://" HOST L"/%s", rel);
    }
    ICoreWebView2_Navigate(w.wv, url);
}

/* Pausing: the view is hidden (which stops drawing and timers) and its
   page process suspended; it uses less memory while suspended. */
static void set_paused(BOOL paused)
{
    ICoreWebView2_3 *wv3 = NULL;
    ICoreWebView2_19 *wv19 = NULL;
    if (paused == w.paused || !w.ctl || !w.wv)
        return;
    w.paused = paused;
    sound_update();
    media_update();
    mouse_update();
    if (SUCCEEDED(ICoreWebView2_QueryInterface(w.wv, &kWv19, (void **)&wv19))) {
        ICoreWebView2_19_put_MemoryUsageTargetLevel(wv19, paused ? COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW
                                                                 : COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL);
        RELEASE(wv19);
    }
    ICoreWebView2_QueryInterface(w.wv, &kWv3, (void **)&wv3);
    if (paused) {
        ICoreWebView2Controller_put_IsVisible(w.ctl, FALSE);
        if (wv3)
            ICoreWebView2_3_TrySuspend(wv3, &on_suspend);
    } else {
        if (wv3)
            ICoreWebView2_3_Resume(wv3);
        ICoreWebView2Controller_put_IsVisible(w.ctl, TRUE);
    }
    RELEASE(wv3);
}

/* A scene's own switches in config.ini ([scene]), read at the start and again
   when the engine says the settings changed (tell). */
static void scene_settings(BOOL tell)
{
    static Config c;
    BOOL ultra;
    config_load(&c);
    w.sound = c.scene_sound != 0; /* web pages hear sound under the same switch */
    if (!w.scene) {
        if (tell)
            sound_update();
        return;
    }
    ultra = c.scene_ultra != 0;
    w.media = c.scene_media != 0;
    if (tell) {
        sound_update();
        media_update();
    }
    if (tell && ultra != w.ultra && w.wv)
        ICoreWebView2_ExecuteScript(w.wv, ultra ? L"window.livewallUltra&&livewallUltra(true)"
                                                : L"window.livewallUltra&&livewallUltra(false)",
                                    NULL);
    w.ultra = ultra;
}

/* ---- the window --------------------------------------------------------- */

static BOOL attach(void)
{
    RECT rc;
    w.host = desktop_host(&w.icons);
    if (!w.host)
        return FALSE;
    desktop_area_in(w.host, w.has_area ? &w.area : NULL, &rc);
    w.wnd = CreateWindowExW(WS_EX_NOACTIVATE, WEB_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, rc.left, rc.top,
                            rc.right - rc.left, rc.bottom - rc.top, w.host, NULL, GetModuleHandleW(NULL), NULL);
    if (!w.wnd)
        return FALSE;
    desktop_keep_order(w.wnd, w.icons, w.one);
    return TRUE;
}

/* Once a second: Explorer restarted, the desktop changed size, or something
   moved above the icons. */
static void check(void)
{
    RECT rc, mine;
    if (!IsWindow(w.host)) {
        quit(WEB_EXIT_FAILED); /* the engine starts us again on the new desktop */
        return;
    }
    desktop_area_in(w.host, w.has_area ? &w.area : NULL, &rc);
    GetWindowRect(w.wnd, &mine);
    MapWindowPoints(NULL, w.host, (POINT *)&mine, 2);
    if (!EqualRect(&rc, &mine))
        SetWindowPos(w.wnd, NULL, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
    desktop_keep_order(w.wnd, w.icons, w.one);
    /* page_sound: has the page asked for the sound yet? (pages may ask late) */
    if (!w.scene && w.sound && !w.hears && w.loaded && !w.paused && w.wv && !w.cap_out)
        ICoreWebView2_ExecuteScript(w.wv, L"window.__livewall_hears===true", &on_hears);
}

static LRESULT CALLBACK web_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m && m == w.wm_pause) {
        set_paused(wp != 0);
        return 0;
    }
    if (m && m == w.wm_props) {
        send_props();
        scene_settings(TRUE);
        return 0;
    }
    if (m && m == w.wm_bright) {
        w.bright = (UINT)wp;
        apply_brightness();
        return 0;
    }
    switch (m) {
    case WM_MEDIA:
        np_handle(wp, lp);
        return 0;
    case WM_SIZE:
        fit_view();
        return 0;
    case WM_TIMER:
        if (wp == MOUSE_TIMER) {
            mouse_tick();
        } else if (wp == AUDIO_TIMER) {
            sound_tick();
        } else if (wp == REPORT_TIMER) {
            report_tick();
        } else if (wp == CAPTURE_TIMER) {
            log_line(L"web: no snapshot of %s after %u s", w.file, CAPTURE_GIVE_UP_MS / 1000);
            quit(WEB_EXIT_FAILED);
        } else {
            check();
        }
        return 0;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_CLOSE:
        quit(WEB_EXIT_OK);
        return 0;
    case WM_DESTROY:
        if (h == w.wnd) {
            w.wnd = NULL;
            quit(w.exit_code);
        }
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* WebRTC does not use the proxy: with it alone, a page still learned the
   PC's public address from a STUN server. Edge's switch for that
   (--force-webrtc-ip-handling-policy) is ignored; the browser takes the
   profile setting instead, the one Edge's WebRtcLocalhostIpHandling policy
   sets. "disable_non_proxied_udp" lets WebRTC use only the proxy, which
   isn't there. Written when missing; the browser keeps it (2026-11-30). */
static void offline_profile(const WCHAR *data)
{
    static const char want[] = "\"ip_handling_policy\":\"disable_non_proxied_udp\"";
    static const char fresh[] = "{\"webrtc\":{\"ip_handling_policy\":\"disable_non_proxied_udp\"}}";
    static WCHAR path[MAX_PATH];
    HANDLE f;
    DWORD size = 0, got = 0, k, i;
    char *buf = NULL;
    BOOL found = FALSE;

    str_copy(path, data, MAX_PATH);
    CreateDirectoryW(path, NULL);
    str_cat(path, L"\\EBWebView", MAX_PATH);
    CreateDirectoryW(path, NULL);
    str_cat(path, L"\\Default", MAX_PATH);
    CreateDirectoryW(path, NULL);
    str_cat(path, L"\\Preferences", MAX_PATH);

    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    0, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        size = GetFileSize(f, NULL);
        if (size != INVALID_FILE_SIZE && size < (8u << 20) && (buf = (char *)mem_alloc(size + 1)) != NULL)
            ReadFile(f, buf, size, &got, NULL);
        CloseHandle(f);
        for (i = 0; buf && i + sizeof want - 1 <= got && !found; i++) {
            for (k = 0; k < sizeof want - 1 && buf[i + k] == want[k]; k++)
                ;
            found = k == sizeof want - 1;
        }
        mem_free(buf);
    }
    if (found)
        return;
    /* The rest of the file is the browser's own small choices, nothing a
       wallpaper needs, so it is replaced rather than merged. */
    f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE || !WriteFile(f, fresh, sizeof fresh - 1, &got, NULL) || got != sizeof fresh - 1)
        log_line(L"web: the offline WebRTC setting could not be written (%u)", GetLastError());
    else
        log_line(L"web: offline WebRTC setting written");
    if (f != INVALID_HANDLE_VALUE)
        CloseHandle(f);
}

/* ---- entry ------------------------------------------------------------- */

static int run(void);
int web_run(const WCHAR *args)
{
    int i;

    /* args: <brightness> <area> <internet> <fps> "<file>" (the file may contain
       spaces). internet is 1 when the page may go online, 0 when not; fps is
       Settings' frame cap (frame_cap). area is
       "-" for the whole desktop, or "x,y,w,h" in screen coordinates, with
       ",1" added when it shows one screen of several. */
    while (*args == ' ')
        args++;
    for (w.bright = 0; *args >= '0' && *args <= '9'; args++)
        w.bright = w.bright * 10 + (*args - '0');
    if (!w.bright || w.bright > 100)
        w.bright = 100;
    while (*args == ' ')
        args++;
    if (*args == '-') {
        args++;
    } else {
        int v[4], k;
        for (k = 0; k < 4; k++) {
            BOOL neg = *args == '-';
            if (neg)
                args++;
            for (v[k] = 0; *args >= '0' && *args <= '9'; args++)
                v[k] = v[k] * 10 + (*args - '0');
            if (neg)
                v[k] = -v[k];
            if (*args == ',')
                args++;
        }
        SetRect(&w.area, v[0], v[1], v[0] + v[2], v[1] + v[3]);
        w.has_area = v[2] > 0 && v[3] > 0;
        w.one = *args == '1'; /* "x,y,w,h,1" */
        if (w.one)
            args++;
    }
    while (*args == ' ')
        args++;
    w.online = *args == '1';
    if (*args == '0' || *args == '1')
        args++;
    while (*args == ' ')
        args++;
    for (w.fps = 0; *args >= '0' && *args <= '9'; args++) /* the file is quoted, so it can't start here */
        w.fps = w.fps * 10 + (*args - '0');
    while (*args == ' ' || *args == '"')
        args++;
    str_copy(w.file, args, MAX_PATH);
    for (i = str_len(w.file); i > 0 && (w.file[i - 1] == '"' || w.file[i - 1] == ' '); i--)
        w.file[i - 1] = 0;
    return run();
}

/* -snapshot and -check for a scene or page: the same view in a window of
   its own off the screen, saved as a PNG once the scene is ready (the player
   has played up to at seconds), or at seconds after a page loaded. */
int web_snapshot_with(const WCHAR *file, const WCHAR *out, double at, UINT width, UINT height, const WCHAR *options)
{
    w.cap_options = options;
    return web_snapshot(file, out, at, width, height);
}

int web_snapshot(const WCHAR *file, const WCHAR *out, double at, UINT width, UINT height)
{
    str_copy(w.file, file, MAX_PATH);
    w.cap_out = out;
    w.cap_at = at;
    w.cap_w = width;
    w.cap_h = height;
    w.bright = 100;
    return run();
}

static int run(void)
{
    static WCHAR dll[MAX_PATH], data[MAX_PATH];
    WNDCLASSW wc;
    CreateEnvFn create;
    MSG msg;
    DWORD n;
    int i;

    str_copy(w.dir, w.file, MAX_PATH);
    w.dir[path_file(w.dir) - w.dir] = 0;
    w.scene = kind_of(w.file) == KIND_SCENE;
    scene_settings(FALSE);
    if (w.scene) {
        w.online = FALSE; /* a scene never needs the internet */
        n = GetWindowsDirectoryW(w.fonts, MAX_PATH);
        if (!n || n >= MAX_PATH - 8)
            str_copy(w.fonts, L"C:\\Windows", MAX_PATH);
        str_cat(w.fonts, L"\\Fonts", MAX_PATH);
    }
    if (!file_exists(w.file)) {
        log_line(L"web: %s can't be found", w.file);
        return WEB_EXIT_FAILED;
    }
    if (!runtime_dll(dll)) {
        log_line(L"web: Microsoft Edge WebView2 Runtime is not installed");
        return WEB_EXIT_NO_RUNTIME;
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    w.wm_pause = RegisterWindowMessageW(MSG_WEB_PAUSE);
    w.wm_bright = RegisterWindowMessageW(MSG_WEB_BRIGHT);
    w.wm_props = RegisterWindowMessageW(MSG_WEB_PROPS);
    memset(&wc, 0, sizeof wc);
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpfnWndProc = web_proc;
    wc.lpszClassName = WEB_CLASS;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&wc);
    wc.hbrBackground = NULL;
    wc.lpszClassName = WEB_MSG_CLASS;
    RegisterClassW(&wc);
    if (w.cap_out) { /* off the screen, to the right of every monitor */
        w.wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WEB_CLASS, L"", WS_POPUP | WS_VISIBLE,
                                GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64,
                                GetSystemMetrics(SM_YVIRTUALSCREEN), (int)w.cap_w, (int)w.cap_h, NULL, NULL,
                                wc.hInstance, NULL);
    } else {
        for (i = 0; i < 50 && !attach(); i++) /* the desktop may not be ready yet at sign-in */
            Sleep(200);
    }
    if (!w.wnd) {
        log_line(L"web: the desktop window was not found");
        CoUninitialize();
        return WEB_EXIT_FAILED;
    }
    SetTimer(w.wnd, w.cap_out ? CAPTURE_TIMER : 1, w.cap_out ? CAPTURE_GIVE_UP_MS : 1000, NULL);
    w.msg = CreateWindowExW(0, WEB_MSG_CLASS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);

    /* WebView2's own files (cache, cookies) go in %LOCALAPPDATA%\livewall\web. */
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", data, MAX_PATH);
    if (!n || n >= MAX_PATH - 32)
        app_dir(data);
    else {
        str_cat(data, L"\\livewall", MAX_PATH);
        CreateDirectoryW(data, NULL);
    }
    if (w.scene && !scene_player_unpack(data, w.player)) {
        CoUninitialize();
        return WEB_EXIT_FAILED;
    }
    /* Pages that may go online get their own folder, so the offline
       profile's WebRTC setting (offline_profile) never follows them. */
    str_cat(data, w.cap_out ? L"\\web-snapshot" : w.online ? L"\\web-online" : L"\\web", MAX_PATH);

    /* The browser's switches, through a variable WebView2 reads even without
       its loader DLL (checked 2026-11-30). A value already set on the PC is
       replaced, not kept: a later --proxy-server, or --no-proxy-server, would
       otherwise take an offline page back online, and some switches keep the
       page off the screen (--disable-direct-composition, see FINDINGS.md).
       Offline: every connection the browser makes goes to a proxy on a port
       nothing listens on, including the PC itself (<-loopback>). The page's
       own files don't use the network. */
    if (w.online) {
        SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", NULL);
    } else {
        /* A snapshot's window is off the screen: without the last switch the
           browser sees it as covered and stops drawing. */
        SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS",
                                w.cap_out ? L"--proxy-server=http://127.0.0.1:9 --proxy-bypass-list=<-loopback> "
                                            L"--disable-features=CalculateNativeWinOcclusion"
                                          : L"--proxy-server=http://127.0.0.1:9 --proxy-bypass-list=<-loopback>");
        offline_profile(data);
    }

    /* Its own folder first, for the runtime's other DLLs. */
    w.dll = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    create = w.dll ? (CreateEnvFn)(void *)GetProcAddress(w.dll, "CreateWebViewEnvironmentWithOptionsInternal") : NULL;
    if (!create || FAILED(create(TRUE, 0, data, NULL, &on_env))) {
        log_line(L"web: WebView2 could not be started from %s", dll);
        w.exit_code = WEB_EXIT_FAILED;
    } else {
        log_line(L"web: showing %s", w.file);
        while (GetMessageW(&msg, NULL, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    audiocap_stop();
    np_stop();
    if (w.ctl)
        ICoreWebView2Controller_Close(w.ctl);
    RELEASE(w.wv);
    RELEASE(w.ctl);
    RELEASE(w.env);
    if (w.msg)
        DestroyWindow(w.msg);
    if (w.wnd)
        DestroyWindow(w.wnd);
    CoUninitialize();
    return w.exit_code;
}
