/* web.c - livewall-web: shows web pages and Wallpaper Engine scenes behind the
 * windows with WebKitGTK. The Linux twin of Windows' src/web.c, with the same
 * rules and the same page scripts (src/page_js.h). A program of its own, so
 * livewall stays small and doesn't need WebKitGTK; started by page.c.
 *
 *   livewall-web -show <page>      the wallpaper; the engine is on fd 3 (page.c has the messages)
 *   livewall-web -check            does it start here? (page_usable)
 *   livewall-web -snapshot <page> <out.png> <seconds> <WxH>
 *
 * What a page can and can't do:
 *   - It sees the files in its own folder, served as lwpage://wallpaper/, and
 *     the files picked for its settings (lwfile://). Nothing else on the PC.
 *   - No internet unless [web] internet is on (never for a scene): every
 *     request is refused by a content filter, and the browser is given a proxy
 *     nothing listens on, so what the filter doesn't see has nowhere to go.
 *   - No sound, windows, dialogs, downloads, permissions, or leaving its page.
 *   - Its processes run in WebKit's sandbox where the system allows it.
 *
 * Pausing stops the page's processes (SIGSTOP): the last picture stays and
 * nothing runs. WebKit has no call for that, and hiding the page would show
 * the bare desktop where the wallpaper is still in sight. */
#include "lw.h"
#include "playing.h"
#include "sound.h"
#include "../src/page_js.h"
#include <dirent.h>
#include <fontconfig/fontconfig.h>
#include <gdk/gdkwayland.h>
#include <gdk/gdkx.h>
#include <glib-unix.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <webkit2/webkit2.h>

#define ENGINE_FD 3
#define PAGE "lwpage://wallpaper/"
#define PLAYER "lwplayer://player/"
#define FONTS "lwfonts://fonts/"
#define FILES "lwfile://picked/"

#define TICK_MS 1000
#define REPORT_MS 250
#define READY_WAIT_S 20       /* a page that hasn't loaded by then is shown as it is */
#define FADE_S 0.5            /* as every change of wallpaper (main.c) */
#define PING_EVERY_S 10       /* is the page still answering? */
#ifndef PING_WAIT_S
#define PING_WAIT_S 30        /* a scene can be busy for a while */
#endif
#define AUDIO_MS 15           /* how often it looks: there is new sound some 30 times a second (spectrum.c) */
#define SNAPSHOT_WAIT_S 150
#define SHOT_SETTLE_MS 500    /* for the last frame to reach the window */
#define PART (4 << 20)        /* the most sent for one "Range" request, as on Windows */

typedef struct {
    char id[SCREEN_ID];       /* "" when the desktop doesn't name its screens */
    GdkMonitor *monitor;      /* NULL: this place is free */
    GtkWidget *win;
    WebKitWebView *view;
    struct wl_callback *frame; /* asked of the compositor; answered only while the window can be seen */
    double asked, loaded, fade_at;
    bool ready, shown, hears;
    bool asks;                /* the scene has media callbacks (its report says so) */
    double pinged;            /* when it was asked something it hasn't answered yet; 0: answered */
} View;

static struct {
    char file[PATH_LEN], dir[PATH_LEN]; /* the page, and its folder */
    char root[PATH_LEN];      /* the folder with links followed: files must stay inside it */
    bool scene, online;
    Config cfg;
    WebKitWebContext *ctx;
    WebKitUserContentManager *scripts;
    WebKitSettings *settings;
    View views[SCREEN_MAX];
    char wanted[SCREEN_MAX * (SCREEN_ID + 1) + 16]; /* " DP-1 HDMI-A-1 ", or " * " */
    bool started;             /* the filter is in place: pages may load */
    bool paused, covered, stopped;
    guint sound_timer;
    bool watching;            /* playing.c is telling the scene what is playing */
    int exit_code;
    /* -snapshot */
    const char *shot;
    double shot_at;
    int shot_w, shot_h;
} W;

static double now_s(void) { return g_get_monotonic_time() / 1e6; }

static void quit(int code)
{
    W.exit_code = code;
    if (gtk_main_level()) gtk_main_quit();
    else exit(code);
}

static void run_js(WebKitWebView *v, const char *js) { webkit_web_view_evaluate_javascript(v, js, -1, NULL, NULL, NULL, NULL, NULL); }

/* The text a script gave, or NULL; to g_free(). */
static char *js_result(GObject *view, GAsyncResult *r)
{
    JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(view), r, NULL);
    char *s = v ? jsc_value_to_string(v) : NULL;
    if (v) g_object_unref(v);
    return s;
}

/* The view a result belongs to; NULL if it went away meanwhile. */
static View *view_of(gpointer web_view)
{
    for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor && (gpointer)W.views[i].view == web_view) return &W.views[i];
    return NULL;
}

/* ---- the files a page sees -------------------------------------------------- */

static const char *mime_of(const char *path)
{
    static const char *const t[][2] = {
        {".html", "text/html"}, {".htm", "text/html"}, {".js", "text/javascript"}, {".mjs", "text/javascript"},
        {".css", "text/css"}, {".json", "application/json"}, {".txt", "text/plain"}, {".xml", "text/xml"},
        {".wasm", "application/wasm"}, {".svg", "image/svg+xml"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"},
        {".png", "image/png"}, {".gif", "image/gif"}, {".webp", "image/webp"}, {".bmp", "image/bmp"}, {".avif", "image/avif"},
        {".ico", "image/x-icon"}, {".mp4", "video/mp4"}, {".m4v", "video/mp4"}, {".webm", "video/webm"},
        {".mov", "video/quicktime"}, {".mp3", "audio/mpeg"}, {".ogg", "audio/ogg"}, {".wav", "audio/wav"},
        {".flac", "audio/flac"}, {".m4a", "audio/mp4"}, {".woff", "font/woff"}, {".woff2", "font/woff2"},
        {".ttf", "font/ttf"}, {".otf", "font/otf"}, {".ttc", "font/collection"},
    };
    const char *e = strrchr(path, '.');
    for (size_t i = 0; e && i < G_N_ELEMENTS(t); i++) if (!g_ascii_strcasecmp(e, t[i][0])) return t[i][1];
    return "application/octet-stream";
}

static void answer(WebKitURISchemeRequest *req, GInputStream *body, gint64 len, int status, const char *type, const char *range, bool any_origin)
{
    WebKitURISchemeResponse *r = webkit_uri_scheme_response_new(body, len);
    SoupMessageHeaders *h = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
    webkit_uri_scheme_response_set_status(r, (guint)status, NULL);
    webkit_uri_scheme_response_set_content_type(r, type);
    if (any_origin) soup_message_headers_append(h, "Access-Control-Allow-Origin", "*");
    soup_message_headers_append(h, "Accept-Ranges", "bytes");
    if (range) soup_message_headers_append(h, "Content-Range", range);
    webkit_uri_scheme_response_set_http_headers(r, h); /* takes h */
    webkit_uri_scheme_request_finish_with_response(req, r);
    g_object_unref(r);
    g_object_unref(body);
}

static void answer_none(WebKitURISchemeRequest *req) { answer(req, g_memory_input_stream_new(), 0, 404, "text/plain", NULL, true); }

/* A file, or the part of it asked for. */
static void answer_file(WebKitURISchemeRequest *req, const char *path, bool any_origin)
{
    struct stat st;
    GFile *f = g_file_new_for_path(path);
    GFileInputStream *in = stat(path, &st) || !S_ISREG(st.st_mode) ? NULL : g_file_read(f, NULL, NULL);
    g_object_unref(f);
    if (!in) { answer_none(req); return; }
    SoupMessageHeaders *h = webkit_uri_scheme_request_get_http_headers(req);
    const char *want = h ? soup_message_headers_get_one(h, "Range") : NULL;
    gint64 from = 0, to = st.st_size - 1;
    if (want && !strncmp(want, "bytes=", 6) && g_ascii_isdigit(want[6])) {
        char *end;
        from = g_ascii_strtoll(want + 6, &end, 10);
        if (*end == '-' && g_ascii_isdigit(end[1])) to = MIN(to, g_ascii_strtoll(end + 1, NULL, 10));
        to = MIN(to, from + PART - 1);
        gsize n = 0;
        char *buf = from <= to ? g_malloc((gsize)(to - from + 1)) : NULL;
        if (buf && g_seekable_seek(G_SEEKABLE(in), from, G_SEEK_SET, NULL, NULL) &&
            g_input_stream_read_all(G_INPUT_STREAM(in), buf, (gsize)(to - from + 1), &n, NULL, NULL) && n) {
            char range[96];
            snprintf(range, sizeof range, "bytes %lld-%lld/%lld", (long long)from, (long long)(from + (gint64)n - 1), (long long)st.st_size);
            answer(req, g_memory_input_stream_new_from_data(buf, (gssize)n, g_free), (gint64)n, 206, mime_of(path), range, any_origin);
        } else {
            g_free(buf);
            answer_none(req);
        }
        g_object_unref(in);
        return;
    }
    answer(req, G_INPUT_STREAM(in), st.st_size, 200, mime_of(path), NULL, any_origin);
}

/* lwpage://wallpaper/<path>: the page's own folder, links out of it refused.
   A scene's files are read by the player, from another address. */
static void serve_page(WebKitURISchemeRequest *req, gpointer u)
{
    (void)u;
    char *rel = g_uri_unescape_string(webkit_uri_scheme_request_get_path(req), "/"), path[PATH_LEN], *real = NULL;
    size_t n = strlen(W.root);
    if (rel && path_any_case(W.root, rel + (*rel == '/'), path, sizeof path)) real = realpath(path, NULL);
    if (real && !strncmp(real, W.root, n) && real[n] == '/') answer_file(req, real, W.scene);
    else answer_none(req);
    free(real);
    g_free(rel);
}

/* lwfile://picked/<key>/<hash>.<ext>: the file picked for the page's setting
   <key>, and nothing else. */
static void serve_picked(WebKitURISchemeRequest *req, gpointer u)
{
    (void)u;
    char *key = g_uri_unescape_string(webkit_uri_scheme_request_get_path(req), NULL), path[PATH_LEN];
    char *slash = key && *key ? strchr(key + 1, '/') : NULL;
    if (slash) *slash = 0;
    if (slash && props_picked_file(&W.cfg, W.file, key + 1, path, sizeof path)) answer_file(req, path, true);
    else answer_none(req);
    g_free(key);
}

/* lwplayer://player/<file>: the scene player, inside this program (player.S). */
typedef struct { const char *name; const char *from, *to; } PlayerFile;
extern const PlayerFile player_files[];
static void serve_player(WebKitURISchemeRequest *req, gpointer u)
{
    (void)u;
    const char *name = webkit_uri_scheme_request_get_path(req);
    for (const PlayerFile *f = player_files; W.scene && f->name; f++)
        if (!strcmp(name + (*name == '/'), f->name)) {
            answer(req, g_memory_input_stream_new_from_data(f->from, f->to - f->from, NULL), f->to - f->from, 200, mime_of(f->name), NULL, false);
            return;
        }
    answer_none(req);
}

/* lwfonts://fonts/arial.ttf: scenes name Windows' fonts by their files. The
   font installed here that is closest to it (or it, where it is installed). */
static void serve_font(WebKitURISchemeRequest *req, gpointer u)
{
    static const char *const t[][2] = {
        {"arial.ttf", "Arial"}, {"calibri.ttf", "Calibri"}, {"cambria.ttc", "Cambria"}, {"comic.ttf", "Comic Sans MS"},
        {"consola.ttf", "Consolas"}, {"cour.ttf", "Courier New"}, {"framd.ttf", "Franklin Gothic Medium"},
        {"micross.ttf", "Microsoft Sans Serif"}, {"segoeui.ttf", "Segoe UI"}, {"verdana.ttf", "Verdana"},
    };
    const char *name = webkit_uri_scheme_request_get_path(req), *family = "sans-serif";
    (void)u;
    name += *name == '/';
    for (size_t i = 0; i < G_N_ELEMENTS(t); i++) if (!strcasecmp(name, t[i][0])) family = t[i][1];
    FcPattern *want = FcPatternCreate(), *got;
    FcResult r;
    FcChar8 *file = NULL;
    FcPatternAddString(want, FC_FAMILY, (const FcChar8 *)family);
    FcPatternAddBool(want, FC_SCALABLE, FcTrue);
    FcConfigSubstitute(NULL, want, FcMatchPattern);
    FcDefaultSubstitute(want);
    got = W.scene ? FcFontMatch(NULL, want, &r) : NULL;
    if (got && FcPatternGetString(got, FC_FILE, 0, &file) == FcResultMatch) answer_file(req, (const char *)file, true);
    else answer_none(req);
    if (got) FcPatternDestroy(got);
    FcPatternDestroy(want);
}

/* ---- the scripts pages are given (page_js.h) --------------------------------- */

static int screen_hz(void)
{
    int hz = 0;
    for (int i = 0; i < SCREEN_MAX; i++)
        if (W.views[i].monitor) hz = MAX(hz, gdk_monitor_get_refresh_rate(W.views[i].monitor) / 1000);
    return hz > 1 ? hz : 60;
}

/* Text as the inside of a JavaScript string. */
static void add_escaped(GString *o, const char *text, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\\' || c == '"') g_string_append_printf(o, "\\%c", c);
        else if (c < 0x20) g_string_append_printf(o, "\\u%04x", c);
        else g_string_append_c(o, (char)c);
    }
}

static void add_script(const char *js)
{
    WebKitUserScript *s = webkit_user_script_new(js, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
                                                 WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(W.scripts, s);
    webkit_user_script_unref(s);
}

/* The settings the page comes with, and the values picked for them. */
static void add_properties(int hz)
{
    char file[PATH_LEN];
    bool lively;
    size_t n = 0;
    if (!props_file(W.file, file, sizeof file, &lively)) return;
    gsize len = 0;
    char *text = NULL, *user = props_page_json(&W.cfg, W.file, FILES);
    if (user && g_file_get_contents(file, &text, &len, NULL) && g_utf8_validate(text, (gssize)len, NULL)) {
        if (len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) n = 3; /* JSON.parse takes no byte order mark */
        GString *js = g_string_new(lively ? PAGE_JS_LIVELY_HEAD : PAGE_JS_WE_HEAD);
        add_escaped(js, text + n, len - n);
        g_string_append(js, lively ? PAGE_JS_LIVELY_MID : PAGE_JS_WE_MID);
        g_string_append(js, PAGE_JS_PROPS_COMMON);
        g_string_append(js, lively ? PAGE_JS_LIVELY_SET : PAGE_JS_WE_SET);
        add_escaped(js, user, strlen(user));
        if (lively) g_string_append(js, PAGE_JS_LIVELY_TAIL);
        else g_string_append_printf(js, PAGE_JS_WE_TAIL, (unsigned)MIN(W.cfg.fps, hz));
        add_script(js->str);
        g_string_free(js, TRUE);
        if (!lively) add_script(PAGE_JS_FILES("lwfile:\\/\\/picked\\/", FILES));
        lw_log("web: the page's own settings: %s", file);
    }
    g_free(text);
    free(user);
}

static void add_scripts(void)
{
    int hz = screen_hz();
    if (W.cfg.fps < hz) {
        char *js = g_strdup_printf(PAGE_JS_CAP, (unsigned)W.cfg.fps);
        add_script(js);
        g_free(js);
    }
    if (!W.scene) {
        add_script(PAGE_JS_SOUND);
        add_script(PAGE_JS_SONG);
        add_script(PAGE_JS_MEDIA); /* before the file script, which goes on top of it */
    }
    add_properties(hz);
}

static void send_props(void)
{
    char *user = props_page_json(&W.cfg, W.file, FILES);
    if (!user) return;
    GString *js = g_string_new(PAGE_JS_PROPS_AGAIN);
    add_escaped(js, user, strlen(user));
    g_string_append(js, "\")");
    for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor) run_js(W.views[i].view, js->str);
    g_string_free(js, TRUE);
    free(user);
}

static void apply_brightness(View *v)
{
    char js[640];
    unsigned dim = 100 - (unsigned)W.cfg.brightness;
    snprintf(js, sizeof js, PAGE_JS_DIM, dim / 100, dim % 100);
    if (v->loaded > 0) run_js(v->view, js);
}

/* ---- sound -------------------------------------------------------------------- */

static bool playing(void) { return !W.paused && !W.covered && !W.shot; }

static gboolean sound_tick(gpointer u)
{
    float v[SPECTRUM_VALUES];
    (void)u;
    if (!sound_read(v)) return TRUE;
    GString *js = g_string_new(W.scene ? "window.livewallAudio&&livewallAudio([" : "window.__livewall_audio&&__livewall_audio([");
    for (int i = 0; i < SPECTRUM_VALUES; i++) g_string_append_printf(js, "%s%d", i ? "," : "", (int)(CLAMP(v[i], 0.0f, 1000.0f) * 1e6f));
    g_string_append(js, "].map(function(x){return x/1e6;}))"); /* whole numbers: the same in every language */
    for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor && W.views[i].hears) run_js(W.views[i].view, js->str);
    g_string_free(js, TRUE);
    return TRUE;
}

/* Listens only while it can make a difference: allowed, asked for, on screen. */
static void sound_update(void)
{
    static bool said;
    bool hears = false;
    for (int i = 0; i < SCREEN_MAX; i++) hears |= W.views[i].monitor && W.views[i].hears;
    bool want = W.cfg.scene_sound && hears && playing();
    if (want == (W.sound_timer != 0)) return;
    if (want) {
        if (!sound_start()) {
            if (!said) lw_log("web: can't listen to the sound this PC plays: libpulse isn't installed");
            said = true;
            return;
        }
        W.sound_timer = g_timeout_add(AUDIO_MS, sound_tick, NULL);
        lw_log("web: listening to the sound this PC plays");
    } else {
        sound_stop();
        g_source_remove(W.sound_timer);
        W.sound_timer = 0;
        for (int i = 0; i < SCREEN_MAX; i++) /* silence, so nothing stays raised */
            if (W.views[i].monitor)
                run_js(W.views[i].view, W.scene ? "window.livewallAudio&&livewallAudio([])"
                                                : "window.__livewall_audio&&__livewall_audio(new Array(128).fill(0))");
    }
}

static void page_asks(View *v);

/* A page's answer to "what have you asked for?" (PAGE_JS_ASKED). */
static void on_hears(GObject *o, GAsyncResult *r, gpointer u)
{
    char *s = js_result(o, r);
    View *v = view_of(o);
    (void)u;
    int asked = v && s ? atoi(s) : 0;
    if ((asked & 1) && !v->hears) { v->hears = true; sound_update(); }
    if ((asked & 2) && !v->asks) page_asks(v);
    g_free(s);
}

/* What another app is playing (playing.c), for a scene or page that shows it, while the
   user allows it and it is on screen, never for a page that may go online
   (the Windows version's media_update). */
static void tell_scenes(const char *js)
{
    for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor && W.views[i].asks) run_js(W.views[i].view, js);
}

static void tell_song(int kind, const char *json)
{
    char *js = g_strdup_printf("window.livewallMedia&&livewallMedia(%s)", json);
    (void)kind;
    tell_scenes(js);
    g_free(js);
}

/* The cover goes to the page as text (base64), and the page decodes it. */
static void tell_cover(const unsigned char *file, size_t n)
{
    char *t = n ? g_base64_encode(file, n) : NULL;
    char *js = t ? g_strdup_printf("window.livewallMedia&&livewallMedia({kind:'thumbnail',hasThumbnail:true,data:'%s'})", t)
                 : g_strdup("window.livewallMedia&&livewallMedia({kind:'thumbnail',hasThumbnail:false})");
    tell_scenes(js);
    g_free(js);
    g_free(t);
}

static void media_update(void)
{
    bool asks = false;
    for (int i = 0; i < SCREEN_MAX; i++) asks |= W.views[i].monitor && W.views[i].asks;
    bool want = !W.online && W.cfg.scene_media && asks && playing();
    if (want == W.watching) return;
    W.watching = want;
    if (want) {
        lw_log("web: showing what is playing on this PC");
        playing_start(tell_song, tell_cover);
    } else {
        playing_stop();
        if (!W.cfg.scene_media) tell_scenes("window.livewallMedia&&livewallMedia({kind:'status',enabled:false})");
    }
}

/* The page has just asked for what is playing. */
static void page_asks(View *v)
{
    v->asks = true;
    if (W.watching) playing_tell(); /* another screen's page was there first */
    media_update();
}

/* ---- pausing ------------------------------------------------------------------ */

/* Sends sig to the page's processes: the WebKitWebProcess ones below us (the
   sandbox puts others in between). Only when a pause begins or ends. */
static void signal_pages(int sig)
{
    static struct { int pid, parent; bool page; } p[4096];
    int n = 0;
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d)) && n < (int)G_N_ELEMENTS(p)) {
        char path[300], buf[256], *name, *end;
        if (!g_ascii_isdigit(e->d_name[0])) continue;
        snprintf(path, sizeof path, "/proc/%s/stat", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        size_t got = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[got] = 0;
        name = strchr(buf, '(');
        end = strrchr(buf, ')');
        if (!name || !end || sscanf(end + 1, " %*c %d", &p[n].parent) != 1) continue;
        p[n].pid = atoi(e->d_name);
        p[n++].page = !strncmp(name + 1, "WebKitWebProces", 15); /* names are cut at 15 */
    }
    if (d) closedir(d);
    for (int i = 0; i < n; i++) {
        if (!p[i].page) continue;
        int up = p[i].parent;
        for (int hop = 0; up > 1 && up != getpid() && hop < 16; hop++) {
            int k = 0;
            while (k < n && p[k].pid != up) k++;
            up = k < n ? p[k].parent : 0;
        }
        if (up == getpid()) kill(p[i].pid, sig);
    }
}

/* Stops or starts the page to match what is wanted. One that isn't on the
   screens yet goes on until it is, so there is a picture to stop at. */
/* Silent unless the user wants to hear it, and then on one screen only: the same page twice sounds twice. */
static void mute_update(void)
{
    bool aloud = W.cfg.own_sound && playing();
    for (int i = 0; i < SCREEN_MAX; i++) {
        if (!W.views[i].monitor || !W.views[i].view) continue;
        webkit_web_view_set_is_muted(W.views[i].view, !aloud);
        aloud = false;
    }
}

static void pause_update(void)
{
    bool all_shown = true;
    for (int i = 0; i < SCREEN_MAX; i++) all_shown &= !W.views[i].monitor || W.views[i].shown;
    bool stop = !playing() && !W.shot && all_shown;
    if (stop != W.stopped) {
        W.stopped = stop;
        for (int i = 0; i < SCREEN_MAX; i++) W.views[i].pinged = 0; /* a stopped page can't answer */
        signal_pages(stop ? SIGSTOP : SIGCONT);
    }
    mute_update();
    sound_update();
    media_update();
}

/* Wayland tells a window it can't be seen by leaving its "frame" request
   unanswered: behind a fullscreen window, on another workspace, or with the
   screen off. (On X11 the engine works it out and says "pause".) */
static void frame_done(void *data, struct wl_callback *cb, uint32_t t)
{
    View *v = data;
    (void)t;
    wl_callback_destroy(cb);
    v->frame = NULL;
    if (W.covered) { W.covered = false; pause_update(); }
}
static const struct wl_callback_listener frame_listener = {frame_done};

static void covered_tick(double now)
{
    bool any = false, covered = true;
    for (int i = 0; i < SCREEN_MAX; i++) {
        View *v = &W.views[i];
        if (!v->monitor || !v->shown || !gtk_widget_get_mapped(v->win)) continue;
        any = true;
        if (v->frame) { covered &= now - v->asked > TICK_MS * 0.9e-3; continue; }
        covered = false;
        struct wl_surface *s = gdk_wayland_window_get_wl_surface(gtk_widget_get_window(v->win));
        v->frame = wl_surface_frame(s);
        wl_callback_add_listener(v->frame, &frame_listener, v);
        wl_surface_commit(s);
        v->asked = now;
    }
    if (any && covered && !W.covered) { W.covered = true; pause_update(); }
}

/* ---- loading, showing, and watching a page ------------------------------------ */

static void tell_engine(const char *line)
{
    if (!W.shot && send(ENGINE_FD, line, strlen(line), MSG_NOSIGNAL | MSG_DONTWAIT) < 0) quit(0);
}

static void view_shown(View *v)
{
    cairo_region_t *all;
    GtkAllocation a;
    v->shown = true;
    gtk_widget_get_allocation(v->win, &a);
    all = cairo_region_create_rectangle(&(cairo_rectangle_int_t){0, 0, a.width, a.height});
    gdk_window_set_opaque_region(gtk_widget_get_window(v->win), all); /* nothing below it needs drawing */
    cairo_region_destroy(all);
    for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor && !W.views[i].shown) return;
    tell_engine("shown"); /* on every screen: the old wallpaper can go */
    pause_update();
}

/* The page comes in over the old wallpaper, as every change does. */
static gboolean fade_tick(GtkWidget *w, GdkFrameClock *clock, gpointer u)
{
    View *v = view_of(w);
    (void)u;
    if (!v) return G_SOURCE_REMOVE;
    double now = gdk_frame_clock_get_frame_time(clock) / 1e6;
    if (!v->fade_at) v->fade_at = now;
    double x = (now - v->fade_at) / FADE_S;
    if (x >= 1.0) {
        gtk_widget_set_opacity(w, 1.0);
        view_shown(v);
        return G_SOURCE_REMOVE;
    }
    gtk_widget_set_opacity(w, x * x * (3.0 - 2.0 * x));
    return G_SOURCE_CONTINUE;
}

/* The window as it was drawn. (WebKit's own snapshot call leaves WebGL
   black, and with it every scene.) */
static gboolean save_shot(gpointer u)
{
    View *v = u;
    cairo_surface_t *s = gtk_offscreen_window_get_surface(GTK_OFFSCREEN_WINDOW(v->win));
    bool ok = s && cairo_surface_write_to_png(s, W.shot) == CAIRO_STATUS_SUCCESS;
    if (!ok) lw_log("web: the snapshot could not be saved");
    quit(ok ? 0 : PAGE_EXIT_FAILED);
    return G_SOURCE_REMOVE;
}

static void view_ready(View *v)
{
    if (v->ready) return;
    v->ready = true;
    if (W.shot) g_timeout_add(SHOT_SETTLE_MS, save_shot, v);
    else gtk_widget_add_tick_callback(GTK_WIDGET(v->view), fade_tick, NULL, NULL);
}

static void on_report(GObject *o, GAsyncResult *r, gpointer u)
{
    char *s = js_result(o, r);
    View *v = view_of(o);
    (void)u;
    if (v && !v->ready && s && *s == '{') {
        lw_log("web: the scene player's report: %.900s", s);
        v->hears = strstr(s, "\"audio\":true") != NULL;
        v->asks = strstr(s, "\"media\":true") != NULL;
        view_ready(v);
        sound_update();
        if (v->asks && !W.cfg.scene_media) run_js(v->view, "window.livewallMedia&&livewallMedia({kind:'status',enabled:false})");
        else if (v->asks && W.watching) playing_tell(); /* another screen's scene was there first */
        media_update();
    }
    g_free(s);
}

static gboolean report_tick(gpointer u)
{
    View *v = view_of(u);
    if (!v || v->ready) return FALSE;
    double since = now_s() - v->loaded;
    if (W.scene) webkit_web_view_evaluate_javascript(v->view, PAGE_JS_SCENE_REPORT, -1, NULL, NULL, NULL, on_report, NULL);
    if (W.shot ? !W.scene && since >= W.shot_at : !W.scene || since > READY_WAIT_S) view_ready(v);
    return TRUE;
}

static bool ours(const char *uri) { return uri && g_str_has_prefix(uri, W.scene ? PLAYER : PAGE); }

static void on_load(WebKitWebView *wv, WebKitLoadEvent ev, gpointer u)
{
    View *v = view_of(wv);
    (void)u;
    if (!v) return;
    /* The wallpaper stays its own page: it may not take itself to a website. */
    if (ev != WEBKIT_LOAD_FINISHED && !ours(webkit_web_view_get_uri(wv))) {
        static bool said;
        if (!said) lw_log("web: the page tried to leave for another address; stopped");
        said = true;
        webkit_web_view_stop_loading(wv);
        return;
    }
    if (ev != WEBKIT_LOAD_FINISHED) return;
    bool first = v->loaded == 0;
    v->loaded = now_s();
    if (!W.scene) v->hears = false; /* a new page has to ask again */
    apply_brightness(v);
    if (first) g_timeout_add(REPORT_MS, report_tick, wv);
}

static gboolean on_load_failed(WebKitWebView *wv, WebKitLoadEvent ev, char *uri, GError *e, gpointer u)
{
    (void)ev; (void)u; (void)wv;
    if (ours(uri) && !g_error_matches(e, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED)) lw_log("web: %s did not load: %s", W.file, e->message);
    return TRUE; /* no error page */
}

static gboolean on_policy(WebKitWebView *wv, WebKitPolicyDecision *d, WebKitPolicyDecisionType type, gpointer u)
{
    (void)wv; (void)u;
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION ||
        (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE && !webkit_response_policy_decision_is_mime_type_supported(WEBKIT_RESPONSE_POLICY_DECISION(d)))) {
        webkit_policy_decision_ignore(d); /* no windows, no downloads */
        return TRUE;
    }
    return FALSE;
}

static void on_download(WebKitWebContext *c, WebKitDownload *d, gpointer u)
{
    static bool said;
    (void)c; (void)u;
    webkit_download_cancel(d);
    if (!said) lw_log("web: the page tried to download a file; stopped");
    said = true;
}

static gboolean refuse_permission(WebKitWebView *v, WebKitPermissionRequest *r, gpointer u)
{ (void)v; (void)u; webkit_permission_request_deny(r); return TRUE; }
static gboolean refuse_sign_in(WebKitWebView *v, WebKitAuthenticationRequest *r, gpointer u)
{ (void)v; (void)u; webkit_authentication_request_cancel(r); return TRUE; }
static gboolean refuse(void) { return TRUE; } /* menus, dialogs, fullscreen, printing…: handled, by doing nothing */

static void on_ended(WebKitWebView *v, WebKitWebProcessTerminationReason why, gpointer u)
{
    (void)v; (void)u;
    lw_log("web: the page's process %s", why == WEBKIT_WEB_PROCESS_EXCEEDED_MEMORY_LIMIT ? "used too much memory" : "stopped");
    quit(PAGE_EXIT_FAILED); /* the engine starts us again */
}

static void on_pong(GObject *o, GAsyncResult *r, gpointer u)
{
    View *v = view_of(o);
    (void)u;
    g_free(js_result(o, r));
    if (v) v->pinged = 0;
}

/* Once a second, while the page is on. */
static gboolean tick(gpointer u)
{
    static int count;
    double now = now_s();
    (void)u;
    if (GDK_IS_WAYLAND_DISPLAY(gdk_display_get_default())) covered_tick(now);
    if (!playing()) return TRUE;
    bool ask = ++count % PING_EVERY_S == 0;
    for (int i = 0; i < SCREEN_MAX; i++) {
        View *v = &W.views[i];
        if (!v->monitor || !v->shown) continue;
        if (v->pinged && now - v->pinged > PING_WAIT_S) {
            lw_log("web: the page hasn't answered for %d s", PING_WAIT_S);
            signal_pages(SIGKILL);
            quit(PAGE_EXIT_FAILED);
            return TRUE;
        }
        if (ask && !v->pinged) {
            v->pinged = now;
            webkit_web_view_evaluate_javascript(v->view, "1", -1, NULL, NULL, NULL, on_pong, NULL);
        }
        if (!W.scene && ((W.cfg.scene_sound && !v->hears) || (W.cfg.scene_media && !W.online && !v->asks))) /* the sound or the song: asked for yet? */
            webkit_web_view_evaluate_javascript(v->view, PAGE_JS_ASKED, -1, NULL, NULL, NULL, on_hears, NULL);
    }
    return TRUE;
}

/* ---- the windows ------------------------------------------------------------- */

static void load(View *v)
{
    char *uri;
    if (W.scene) {
        uri = g_strdup_printf(PLAYER "player.html?scene=" PAGE "&fonts=" FONTS "&ultra=%d", W.cfg.scene_ultra);
        if (W.shot) { /* play up to then and stop */
            int ms = (int)(W.shot_at * 1000 + 0.5);
            char *at = g_strdup_printf("%s&at=%d.%03d", uri, ms / 1000, ms % 1000);
            g_free(uri);
            uri = at;
        }
    } else {
        char *name = g_uri_escape_string(strrchr(W.file, '/') + 1, NULL, FALSE);
        uri = g_strconcat(PAGE, name, NULL);
        g_free(name);
    }
    webkit_web_view_load_uri(v->view, uri);
    g_free(uri);
}

static WebKitWebView *new_view(void)
{
    static const char *const refused[] = {"context-menu", "script-dialog", "run-file-chooser", "enter-fullscreen",
                                          "show-notification", "print", "run-color-chooser"};
    WebKitWebsitePolicies *pol = webkit_website_policies_new_with_policies("autoplay", WEBKIT_AUTOPLAY_ALLOW, NULL);
    WebKitWebView *v = g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", W.ctx, "user-content-manager", W.scripts,
                                    "settings", W.settings, "website-policies", pol, NULL);
    g_object_unref(pol);
    webkit_web_view_set_is_muted(v, TRUE); /* until mute_update() */
    webkit_web_view_set_background_color(v, &(GdkRGBA){0, 0, 0, 1}); /* no white flash */
    g_signal_connect(v, "load-changed", G_CALLBACK(on_load), NULL);
    g_signal_connect(v, "load-failed", G_CALLBACK(on_load_failed), NULL);
    g_signal_connect(v, "decide-policy", G_CALLBACK(on_policy), NULL);
    g_signal_connect(v, "permission-request", G_CALLBACK(refuse_permission), NULL);
    g_signal_connect(v, "authenticate", G_CALLBACK(refuse_sign_in), NULL);
    g_signal_connect(v, "web-process-terminated", G_CALLBACK(on_ended), NULL);
    for (size_t i = 0; i < G_N_ELEMENTS(refused); i++) g_signal_connect(v, refused[i], G_CALLBACK(refuse), NULL);
    gtk_drag_dest_unset(GTK_WIDGET(v)); /* a file dropped on the wallpaper isn't the page's */
    return v;
}

static void place(View *v)
{
    GdkRectangle r;
    gdk_monitor_get_geometry(v->monitor, &r);
    gtk_window_move(GTK_WINDOW(v->win), r.x, r.y);
    gtk_window_resize(GTK_WINDOW(v->win), r.width, r.height);
}

static void open_view(View *v, GdkMonitor *m, const char *id)
{
    memset(v, 0, sizeof *v);
    snprintf(v->id, sizeof v->id, "%s", id);
    v->monitor = m;
    GtkWindow *win = GTK_WINDOW(v->win = gtk_window_new(GTK_WINDOW_TOPLEVEL));
    GdkScreen *scr = gtk_widget_get_screen(v->win);
    GdkVisual *clear = gdk_screen_get_rgba_visual(scr);
    if (clear && gdk_screen_is_composited(scr)) gtk_widget_set_visual(v->win, clear); /* for the fade */
    gtk_widget_set_app_paintable(v->win, TRUE);
    gtk_window_set_title(win, "livewall");
    gtk_window_set_accept_focus(win, FALSE);
    gtk_window_set_decorated(win, FALSE);
    if (gtk_layer_is_supported()) {
        gtk_layer_init_for_window(win);
        gtk_layer_set_namespace(win, "livewall");
        gtk_layer_set_layer(win, GTK_LAYER_SHELL_LAYER_BACKGROUND);
        gtk_layer_set_monitor(win, m);
        for (int e = 0; e < GTK_LAYER_SHELL_EDGE_ENTRY_NUMBER; e++) gtk_layer_set_anchor(win, (GtkLayerShellEdge)e, TRUE);
        gtk_layer_set_exclusive_zone(win, -1);
        gtk_layer_set_keyboard_mode(win, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    } else {
        gtk_window_set_type_hint(win, GDK_WINDOW_TYPE_HINT_DESKTOP);
        gtk_window_set_keep_below(win, TRUE);
        gtk_window_stick(win);
        gtk_window_set_skip_taskbar_hint(win, TRUE);
        gtk_window_set_skip_pager_hint(win, TRUE);
        place(v);
    }
    v->view = new_view();
    gtk_container_add(GTK_CONTAINER(v->win), GTK_WIDGET(v->view));
    gtk_widget_set_opacity(GTK_WIDGET(v->view), 0.0); /* until it is ready (fade_tick) */
    gtk_widget_show_all(v->win);
    if (!gtk_layer_is_supported()) gdk_window_lower(gtk_widget_get_window(v->win));
    if (W.started) load(v);
}

static void close_view(View *v)
{
    if (v->frame) wl_callback_destroy(v->frame);
    GtkWidget *win = v->win;
    memset(v, 0, sizeof *v); /* first: view_of must not find it any more */
    gtk_widget_destroy(win);
}

/* ---- which screens -------------------------------------------------------------- */

/* The screens' names on Wayland ("DP-1"): GTK 3 doesn't pass them on. It
   lists the screens in the order the compositor announces them, and so do we,
   on the same connection. */
static struct { struct wl_output *o; uint32_t global; char id[SCREEN_ID]; } outs[SCREEN_MAX];
static int n_outs;

static void o_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t w, int32_t h, int32_t s, const char *m, const char *n, int32_t t)
{ (void)d; (void)o; (void)x; (void)y; (void)w; (void)h; (void)s; (void)m; (void)n; (void)t; }
static void o_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) { (void)d; (void)o; (void)f; (void)w; (void)h; (void)r; }
static void o_done(void *d, struct wl_output *o) { (void)d; (void)o; }
static void o_scale(void *d, struct wl_output *o, int32_t s) { (void)d; (void)o; (void)s; }
static void o_name(void *d, struct wl_output *o, const char *name)
{
    (void)d;
    for (int i = 0; i < n_outs; i++) if (outs[i].o == o) snprintf(outs[i].id, SCREEN_ID, "%s", name);
}
static void o_description(void *d, struct wl_output *o, const char *t) { (void)d; (void)o; (void)t; }
static const struct wl_output_listener out_listener = {o_geometry, o_mode, o_done, o_scale, o_name, o_description};

static void reg_add(void *d, struct wl_registry *r, uint32_t global, const char *iface, uint32_t ver)
{
    (void)d;
    if (strcmp(iface, "wl_output") || n_outs >= SCREEN_MAX) return;
    outs[n_outs].global = global;
    outs[n_outs].id[0] = 0;
    outs[n_outs].o = wl_registry_bind(r, global, &wl_output_interface, MIN(ver, 4));
    wl_output_add_listener(outs[n_outs++].o, &out_listener, NULL);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t global)
{
    (void)d; (void)r;
    for (int i = 0; i < n_outs; i++)
        if (outs[i].global == global) {
            wl_output_destroy(outs[i].o);
            n_outs--;
            memmove(&outs[i], &outs[i + 1], (size_t)(n_outs - i) * sizeof outs[0]);
            return;
        }
}
static const struct wl_registry_listener reg_listener = {reg_add, reg_remove};

static void watch_outputs(GdkDisplay *d)
{
    if (!GDK_IS_WAYLAND_DISPLAY(d)) return;
    struct wl_display *dpy = gdk_wayland_display_get_wl_display(d);
    wl_registry_add_listener(wl_display_get_registry(dpy), &reg_listener, NULL);
    wl_display_roundtrip(dpy); /* the screens */
    wl_display_roundtrip(dpy); /* their names */
}

/* Opens and closes windows so that there is one on every wanted screen. */
static gboolean sync_views(gpointer u)
{
    GdkDisplay *d = gdk_display_get_default();
    bool wayland = GDK_IS_WAYLAND_DISPLAY(d), changed = false, kept[SCREEN_MAX] = {false};
    int n = gdk_display_get_n_monitors(d);
    (void)u;
    for (int i = 0; i < n && i < SCREEN_MAX; i++) {
        GdkMonitor *m = gdk_display_get_monitor(d, i);
        const char *id = wayland ? (i < n_outs ? outs[i].id : "") : gdk_monitor_get_model(m);
        char word[SCREEN_ID + 2];
        int at = -1, room = -1;
        snprintf(word, sizeof word, " %s ", id ? id : "");
        if (!strstr(W.wanted, " * ") && !strstr(W.wanted, word)) continue;
        for (int k = 0; k < SCREEN_MAX; k++) {
            if (W.views[k].monitor == m) at = k;
            else if (!W.views[k].monitor && room < 0) room = k;
        }
        if (at >= 0) { kept[at] = true; if (!wayland) place(&W.views[at]); continue; }
        if (room < 0) continue;
        kept[room] = changed = true;
        open_view(&W.views[room], m, id ? id : "");
    }
    for (int k = 0; k < SCREEN_MAX; k++)
        if (W.views[k].monitor && !kept[k]) { close_view(&W.views[k]); changed = true; }
    if (changed) pause_update();
    return G_SOURCE_REMOVE;
}

static void monitors_changed(void) { g_idle_add(sync_views, NULL); }

/* ---- the engine's messages ------------------------------------------------------ */

static gboolean on_engine(gint fd, GIOCondition c, gpointer u)
{
    char buf[sizeof W.wanted + 16];
    ssize_t n = recv(fd, buf, sizeof buf - 1, MSG_DONTWAIT);
    (void)c; (void)u;
    if (n < 0) return TRUE;
    if (n == 0) { quit(0); return FALSE; } /* the engine is done with us, or gone */
    buf[n] = 0;
    if (!strncmp(buf, "pause ", 6)) {
        W.paused = buf[6] == '1';
        pause_update();
    } else if (!strncmp(buf, "screens", 7)) {
        snprintf(W.wanted, sizeof W.wanted, "%.*s ", (int)sizeof W.wanted - 2, buf + 7);
        sync_views(NULL);
    } else if (!strcmp(buf, "reload")) {
        bool ultra = W.cfg.scene_ultra;
        config_load(&W.cfg);
        for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor) apply_brightness(&W.views[i]);
        send_props();
        mute_update();
        sound_update();
        media_update();
        if (W.scene && ultra != W.cfg.scene_ultra)
            for (int i = 0; i < SCREEN_MAX; i++)
                if (W.views[i].monitor) run_js(W.views[i].view, W.cfg.scene_ultra ? "window.livewallUltra&&livewallUltra(true)" : "window.livewallUltra&&livewallUltra(false)");
    }
    return TRUE;
}

static gboolean on_term(gpointer u) { (void)u; quit(0); return TRUE; }

/* ---- start ------------------------------------------------------------------------ */

/* WebKit's sandbox needs bubblewrap and leave to use it, and WebKit ends the
   program if it can't start; some systems (Ubuntu 24.04) don't allow it by default. */
static bool sandbox_works(void)
{
    char *argv[] = {"bwrap", "--unshare-user", "--unshare-pid", "--unshare-net", "--ro-bind", "/", "/", "true", NULL};
    int st = 1;
    return on_path("xdg-dbus-proxy") && g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                                                     NULL, NULL, NULL, NULL, &st, NULL) && st == 0;
}

static void begin(void)
{
    W.started = true;
    for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor) load(&W.views[i]);
}

static void got_filter(GObject *store, GAsyncResult *r, gpointer u)
{
    GError *e = NULL;
    WebKitUserContentFilter *f = webkit_user_content_filter_store_save_finish(WEBKIT_USER_CONTENT_FILTER_STORE(store), r, &e);
    (void)u;
    if (!f) { /* never show a page that should be offline without it */
        lw_log("web: the filter that keeps pages offline couldn't be made: %s", e->message);
        quit(PAGE_EXIT_FAILED);
        return;
    }
    webkit_user_content_manager_add_filter(W.scripts, f);
    webkit_user_content_filter_unref(f);
    begin();
}

static void setup(void)
{
    static const struct { const char *scheme; WebKitURISchemeRequestCallback serve; } kSchemes[] = {
        {"lwpage", serve_page}, {"lwfile", serve_picked}, {"lwplayer", serve_player}, {"lwfonts", serve_font}};
    /* Pages that may go online keep their own cookies and storage apart, as on Windows. */
    const char *name = W.online ? "web-online" : "web";
    char *data = g_build_filename(g_get_user_data_dir(), "livewall", name, NULL);
    char *cache = g_build_filename(g_get_user_cache_dir(), "livewall", name, NULL);
    WebKitWebsiteDataManager *dm = W.shot ? webkit_website_data_manager_new_ephemeral()
                                          : webkit_website_data_manager_new("base-data-directory", data, "base-cache-directory", cache, NULL);
    if (!W.online) {
        WebKitNetworkProxySettings *none = webkit_network_proxy_settings_new("http://127.0.0.1:9", NULL);
        webkit_website_data_manager_set_network_proxy_settings(dm, WEBKIT_NETWORK_PROXY_MODE_CUSTOM, none);
        webkit_network_proxy_settings_free(none);
    }
    W.ctx = webkit_web_context_new_with_website_data_manager(dm);
    g_object_unref(dm);
    webkit_web_context_set_cache_model(W.ctx, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER); /* one page, never left */
    bool sandbox = sandbox_works();
    webkit_web_context_set_sandbox_enabled(W.ctx, sandbox);
    if (!sandbox) lw_log("web: this system doesn't let WebKit's sandbox start (bubblewrap), so the page runs without it");
    g_signal_connect(W.ctx, "download-started", G_CALLBACK(on_download), NULL);
    WebKitSecurityManager *sm = webkit_web_context_get_security_manager(W.ctx);
    for (size_t i = 0; i < G_N_ELEMENTS(kSchemes); i++) {
        webkit_web_context_register_uri_scheme(W.ctx, kSchemes[i].scheme, kSchemes[i].serve, NULL, NULL);
        webkit_security_manager_register_uri_scheme_as_secure(sm, kSchemes[i].scheme);
        webkit_security_manager_register_uri_scheme_as_cors_enabled(sm, kSchemes[i].scheme);
    }
    W.settings = webkit_settings_new_with_settings(
        "hardware-acceleration-policy", WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS, "enable-webgl", TRUE,
        "javascript-can-open-windows-automatically", FALSE, "media-playback-requires-user-gesture", FALSE,
        "enable-page-cache", FALSE, "enable-developer-extras", FALSE, "enable-back-forward-navigation-gestures", FALSE,
        "enable-write-console-messages-to-stdout", getenv("LIVEWALL_DEBUG") != NULL, NULL);
    W.scripts = webkit_user_content_manager_new();
    if (W.online) begin();
    else {
        static const char rules[] =
            "[{\"trigger\":{\"url-filter\":\"^http\"},\"action\":{\"type\":\"block\"}},"
            "{\"trigger\":{\"url-filter\":\"^ws\"},\"action\":{\"type\":\"block\"}},"
            "{\"trigger\":{\"url-filter\":\"^ftp\"},\"action\":{\"type\":\"block\"}}]";
        char *dir = g_build_filename(cache, "filters", NULL);
        GBytes *b = g_bytes_new_static(rules, sizeof rules - 1);
        WebKitUserContentFilterStore *store = webkit_user_content_filter_store_new(dir);
        webkit_user_content_filter_store_save(store, "offline", b, NULL, got_filter, NULL);
        g_bytes_unref(b);
        g_free(dir);
    }
    g_free(data);
    g_free(cache);
}

static gboolean snapshot_late(gpointer u)
{
    (void)u;
    lw_log("web: no snapshot of %s after %d s", W.file, SNAPSHOT_WAIT_S);
    quit(PAGE_EXIT_FAILED);
    return FALSE;
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "";
    if (!strcmp(cmd, "-check")) { /* the system has already found every library */
        if (!sandbox_works())
            fprintf(stderr, "Note: this system doesn't let WebKit's sandbox start, so web pages and scenes run with less protection\n"
                            "(docs/LINUX.md, \"Web pages and scenes\"). Only use ones you trust.\n");
        return 0;
    }
    bool shot = !strcmp(cmd, "-snapshot") && argc > 5;
    if (!shot && (strcmp(cmd, "-show") || argc < 3)) {
        fprintf(stderr, "livewall-web shows web pages and scenes for livewall, which starts it: livewall -set <page>\n");
        return 1;
    }
    if (!shot) prctl(PR_SET_PDEATHSIG, SIGTERM); /* ends with the engine, even if it crashes */
    snprintf(W.file, sizeof W.file, "%s", argv[2]);
    snprintf(W.dir, sizeof W.dir, "%s", argv[2]);
    char *slash = strrchr(W.dir, '/'), *root;
    if (slash) *slash = 0;
    if (!slash || access(W.file, R_OK) || !(root = realpath(*W.dir ? W.dir : "/", NULL))) {
        lw_log("web: %s can't be opened", W.file);
        return PAGE_EXIT_FAILED;
    }
    snprintf(W.root, sizeof W.root, "%s", root);
    free(root);
    playing_keep_bus();
    config_load(&W.cfg);
    W.scene = kind_of(W.file) == KIND_SCENE;
    W.online = W.cfg.web_internet && !W.scene; /* a scene never needs the internet */
    if (shot) {
        W.shot = argv[3];
        W.shot_at = g_ascii_strtod(argv[4], NULL);
        sscanf(argv[5], "%dx%d", &W.shot_w, &W.shot_h);
        W.online = false;
        W.cfg.brightness = 100;
        W.cfg.fps = 240;
    }
    gdk_set_allowed_backends("wayland,x11");
    if (!gtk_init_check(&argc, &argv)) {
        fprintf(stderr, "livewall: a web page or scene needs a desktop to draw it (run this in your desktop session)\n");
        lw_log("web: no desktop to show the page on");
        return PAGE_EXIT_FAILED;
    }
    setup();
    if (shot) {
        View *v = &W.views[0];
        v->monitor = gdk_display_get_monitor(gdk_display_get_default(), 0);
        v->win = gtk_offscreen_window_new();
        gtk_window_set_default_size(GTK_WINDOW(v->win), W.shot_w, W.shot_h);
        add_scripts();
        v->view = new_view();
        gtk_container_add(GTK_CONTAINER(v->win), GTK_WIDGET(v->view));
        gtk_widget_set_size_request(GTK_WIDGET(v->view), W.shot_w, W.shot_h);
        gtk_widget_show_all(v->win);
        g_timeout_add_seconds(SNAPSHOT_WAIT_S, snapshot_late, NULL);
    } else {
        GdkDisplay *d = gdk_display_get_default();
        if (GDK_IS_WAYLAND_DISPLAY(d) && !gtk_layer_is_supported()) {
            lw_log("web: this Wayland desktop doesn't support the layer-shell protocol");
            return PAGE_EXIT_FAILED;
        }
        watch_outputs(d);
        add_scripts();
        g_signal_connect(d, "monitor-added", G_CALLBACK(monitors_changed), NULL);
        g_signal_connect(d, "monitor-removed", G_CALLBACK(monitors_changed), NULL);
        g_signal_connect(gdk_display_get_default_screen(d), "monitors-changed", G_CALLBACK(monitors_changed), NULL);
        g_unix_fd_add(ENGINE_FD, G_IO_IN | G_IO_HUP, on_engine, NULL);
        g_unix_signal_add(SIGTERM, on_term, NULL);
        g_unix_signal_add(SIGINT, on_term, NULL);
        g_timeout_add(TICK_MS, tick, NULL);
        lw_log("web: showing %s", W.file);
    }
    gtk_main();
    if (W.stopped) signal_pages(SIGCONT); /* a stopped process can't end by itself */
    for (int i = 0; i < SCREEN_MAX; i++) if (W.views[i].monitor) close_view(&W.views[i]);
    return W.exit_code;
}
