/* nowplaying.c - what another app is playing, from Windows' media session
 * (Windows.Media.Control), for scenes with media callbacks (scene/scripts.js).
 *
 * Windows tells us of every change (a new session, playing/paused, the
 * title, the position) through event handlers on threads of its own; each
 * handler only posts a message, and np_handle reads the new values on the
 * helper's window thread. Nothing is polled. The cover's image bytes go to
 * the page as they are: the player decodes them and works out its colours
 * the way Wallpaper Engine does (FINDINGS.md "Media integration").
 *
 * The parameterized interface IDs (completion and event handlers) are not in
 * any library for C; their values were printed from the SDK's own C++ types
 * (__uuidof) on 2026-12-13. */
#include "nowplaying.h"
#include <roapi.h>
#include <winstring.h>
#include <windows.media.control.h>
#include <windows.storage.streams.h>

typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionManagerStatics Statics;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionManager Manager;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSession Session;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionMediaProperties Props;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionPlaybackInfo Playback;
typedef __x_ABI_CWindows_CMedia_CControl_CIGlobalSystemMediaTransportControlsSessionTimelineProperties Timeline;
typedef __FIAsyncOperation_1_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSessionManager OpManager;
typedef __FIAsyncOperation_1_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSessionMediaProperties OpProps;
typedef __FIAsyncOperation_1_Windows__CStorage__CStreams__CIRandomAccessStreamWithContentType OpStream;
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStreamReference StreamRef;
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStreamWithContentType Stream;

static const IID kStatics = {0x2050c4ee, 0x11a0, 0x57de, {0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45}};
static const IID kDoneManager = {0x10f0074e, 0x923d, 0x5510, {0x8f, 0x4a, 0xdd, 0xe3, 0x77, 0x54, 0xca, 0x0e}};
static const IID kDoneProps = {0x84593a3d, 0x951a, 0x55b6, {0x83, 0x53, 0x52, 0x05, 0xe5, 0x77, 0x79, 0x7b}};
static const IID kDoneStream = {0x3dddecf4, 0x1d39, 0x58e8, {0x83, 0xb1, 0xdb, 0xed, 0x54, 0x1c, 0x7f, 0x35}};
static const IID kOnSession = {0x228bd0ed, 0x1fa2, 0x5e9b, {0xa6, 0xec, 0x42, 0x56, 0x61, 0x73, 0x10, 0x3b}};
static const IID kOnPlayback = {0x2bdf1426, 0xd41f, 0x5896, {0x89, 0x7f, 0xef, 0xc0, 0xb0, 0xfa, 0x73, 0x92}};
static const IID kOnProps = {0x0f2ce2b7, 0xafa7, 0x5ed0, {0x8c, 0xb6, 0x8c, 0x40, 0xcf, 0x9b, 0x3a, 0x5f}};
static const IID kOnTimeline = {0xe8bf62af, 0xfac1, 0x5fff, {0x90, 0x53, 0x0b, 0xf1, 0x91, 0xae, 0x77, 0x7e}};
static const IID kAgile = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
static const IID kStream = {0x0000000c, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

enum { NP_MANAGER = 1, NP_SESSION, NP_PLAYBACK, NP_PROPS, NP_PROPS_DONE, NP_TIMELINE, NP_COVER_DONE };

#define COVER_MAX (8u << 20) /* larger covers are not read */

/* ---- one handler type for every completion and event: it posts a message */

typedef struct Poster Poster;
typedef struct {
    HRESULT(STDMETHODCALLTYPE *QueryInterface)(Poster *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *AddRef)(Poster *);
    ULONG(STDMETHODCALLTYPE *Release)(Poster *);
    HRESULT(STDMETHODCALLTYPE *Invoke)(Poster *, void *, UINT_PTR);
} PosterVtbl;
struct Poster {
    const PosterVtbl *lpVtbl;
    LONG refs;
    const IID *iid;
    HWND wnd;
    UINT msg;
    WPARAM kind;
    LPARAM gen;
};

static HRESULT STDMETHODCALLTYPE poster_qi(Poster *p, REFIID r, void **out)
{
    if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &kAgile) || IsEqualIID(r, p->iid)) {
        InterlockedIncrement(&p->refs);
        *out = p;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE poster_addref(Poster *p)
{
    return (ULONG)InterlockedIncrement(&p->refs);
}
static ULONG STDMETHODCALLTYPE poster_release(Poster *p)
{
    LONG n = InterlockedDecrement(&p->refs);
    if (!n)
        mem_free(p);
    return (ULONG)n;
}
static HRESULT STDMETHODCALLTYPE poster_invoke(Poster *p, void *a, UINT_PTR b)
{
    (void)a;
    (void)b;
    PostMessageW(p->wnd, p->msg, p->kind, p->gen);
    return S_OK;
}
static const PosterVtbl kPoster = {poster_qi, poster_addref, poster_release, poster_invoke};

/* ---- state, all on the window's thread --------------------------------- */

static struct {
    BOOL on;
    HWND wnd;
    UINT msg;
    LONG gen; /* bumped by np_stop and on each new session: older messages are ignored */
    void (*send)(const WCHAR *js);
    Statics *statics;
    OpManager *op_manager;
    Manager *manager;
    EventRegistrationToken on_session;
    Session *session;
    EventRegistrationToken on_playback, on_props, on_timeline;
    OpProps *op_props;
    OpStream *op_cover;
} np;

static Poster *poster(const IID *iid, WPARAM kind)
{
    Poster *p = (Poster *)mem_alloc(sizeof *p);
    if (!p)
        return NULL;
    p->lpVtbl = &kPoster;
    p->refs = 1;
    p->iid = iid;
    p->wnd = np.wnd;
    p->msg = np.msg;
    p->kind = kind;
    p->gen = np.gen;
    return p;
}

/* ---- writing the script ------------------------------------------------- */

typedef struct {
    WCHAR *s;
    int n, cap;
} Out;

static void put(Out *o, const WCHAR *t)
{
    while (*t && o->n < o->cap - 1)
        o->s[o->n++] = *t++;
    o->s[o->n] = 0;
}
/* A JSON string: quotes, backslashes, control characters and the two line
   separators JavaScript treats as line ends are escaped. */
static void put_str(Out *o, const WCHAR *t, UINT32 len)
{
    UINT32 i;
    WCHAR e[8];
    put(o, L"\"");
    for (i = 0; i < len; i++) {
        WCHAR c = t[i];
        if (c == L'"' || c == L'\\') {
            e[0] = L'\\', e[1] = c, e[2] = 0;
            put(o, e);
        } else if (c < 0x20 || c == 0x2028 || c == 0x2029) {
            wsprintfW(e, L"\\u%04x", c);
            put(o, e);
        } else {
            e[0] = c, e[1] = 0;
            put(o, e);
        }
    }
    put(o, L"\"");
}
static void put_hstr(Out *o, const WCHAR *key, HSTRING h)
{
    UINT32 len = 0;
    const WCHAR *t = h ? WindowsGetStringRawBuffer(h, &len) : L"";
    put(o, L",");
    put(o, key);
    put(o, L":");
    put_str(o, t, len);
}
static void send(Out *o)
{
    put(o, L"})");
    if (np.send)
        np.send(o->s);
}
static void begin(Out *o, WCHAR *buf, int cap, const WCHAR *kind)
{
    o->s = buf;
    o->n = 0;
    o->cap = cap;
    buf[0] = 0;
    put(o, L"window.livewallMedia&&livewallMedia({kind:'");
    put(o, kind);
    put(o, L"'");
}

/* ---- reading Windows' values -------------------------------------------- */

static void send_playback(void)
{
    static WCHAR buf[96];
    Out o;
    Playback *p = NULL;
    __x_ABI_CWindows_CMedia_CControl_CGlobalSystemMediaTransportControlsSessionPlaybackStatus st =
        GlobalSystemMediaTransportControlsSessionPlaybackStatus_Closed;
    WCHAR num[16];
    if (np.session && SUCCEEDED(np.session->lpVtbl->GetPlaybackInfo(np.session, &p)) && p)
        p->lpVtbl->get_PlaybackStatus(p, &st);
    RELEASE(p);
    /* Wallpaper Engine's states: 0 stopped (or no session), 1 playing, 2 paused. */
    wsprintfW(num, L",state:%d", st == GlobalSystemMediaTransportControlsSessionPlaybackStatus_Playing  ? 1
                                 : st == GlobalSystemMediaTransportControlsSessionPlaybackStatus_Paused ? 2
                                                                                                         : 0);
    begin(&o, buf, 96, L"playback");
    put(&o, num);
    send(&o);
}

/* Whole seconds from the start of the media, as Wallpaper Engine gives them. */
static void send_timeline(void)
{
    static WCHAR buf[96];
    Out o;
    Timeline *t = NULL;
    __x_ABI_CWindows_CFoundation_CTimeSpan start = {0}, pos = {0}, end = {0};
    WCHAR num[48];
    if (np.session && SUCCEEDED(np.session->lpVtbl->GetTimelineProperties(np.session, &t)) && t) {
        t->lpVtbl->get_StartTime(t, &start);
        t->lpVtbl->get_Position(t, &pos);
        t->lpVtbl->get_EndTime(t, &end);
    }
    RELEASE(t);
    wsprintfW(num, L",position:%d,duration:%d", (int)((pos.Duration - start.Duration) / 10000000),
              (int)((end.Duration - start.Duration) / 10000000));
    begin(&o, buf, 96, L"timeline");
    put(&o, num);
    send(&o);
}

static void send_no_cover(void)
{
    static WCHAR buf[96];
    Out o;
    begin(&o, buf, 96, L"thumbnail");
    put(&o, L",hasThumbnail:false");
    send(&o);
}

static void ask_props(void)
{
    Poster *p;
    RELEASE(np.op_props);
    if (!np.session || FAILED(np.session->lpVtbl->TryGetMediaPropertiesAsync(np.session, &np.op_props)) ||
        !np.op_props)
        return;
    if ((p = poster(&kDoneProps, NP_PROPS_DONE)) != NULL) {
        np.op_props->lpVtbl->put_Completed(
            np.op_props,
            (__FIAsyncOperationCompletedHandler_1_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSessionMediaProperties *)p);
        poster_release(p);
    }
}

static void send_props(Props *pr)
{
    static WCHAR buf[8192];
    Out o;
    HSTRING h = NULL;
    __FIVectorView_1_HSTRING *genres = NULL;
    __FIReference_1_Windows__CMedia__CMediaPlaybackType *type = NULL;
    __x_ABI_CWindows_CMedia_CMediaPlaybackType t = MediaPlaybackType_Unknown;
    static WCHAR joined[512];
    UINT32 n = 0, i;
    begin(&o, buf, 8192, L"properties");
#define FIELD(getter, key)                                     \
    h = NULL;                                                  \
    if (pr && SUCCEEDED(pr->lpVtbl->getter(pr, &h)))           \
        put_hstr(&o, key, h);                                  \
    else                                                       \
        put_hstr(&o, key, NULL);                               \
    if (h)                                                     \
        WindowsDeleteString(h);
    FIELD(get_Title, L"title")
    FIELD(get_Artist, L"artist")
    FIELD(get_Subtitle, L"subTitle")
    FIELD(get_AlbumTitle, L"albumTitle")
    FIELD(get_AlbumArtist, L"albumArtist")
#undef FIELD
    /* Genres joined with a comma and no space, as Wallpaper Engine joins them. */
    joined[0] = 0;
    if (pr && SUCCEEDED(pr->lpVtbl->get_Genres(pr, &genres)) && genres &&
        SUCCEEDED(genres->lpVtbl->get_Size(genres, &n)))
        for (i = 0; i < n; i++) {
            UINT32 len = 0;
            h = NULL;
            if (SUCCEEDED(genres->lpVtbl->GetAt(genres, i, &h)) && h) {
                if (joined[0])
                    str_cat(joined, L",", 512);
                str_cat(joined, WindowsGetStringRawBuffer(h, &len), 512);
                WindowsDeleteString(h);
            }
        }
    RELEASE(genres);
    put(&o, L",genres:");
    put_str(&o, joined, (UINT32)str_len(joined));
    if (pr && SUCCEEDED(pr->lpVtbl->get_PlaybackType(pr, &type)) && type)
        type->lpVtbl->get_Value(type, &t);
    RELEASE(type);
    put(&o, t == MediaPlaybackType_Music   ? L",contentType:'music'"
            : t == MediaPlaybackType_Video ? L",contentType:'video'"
            : t == MediaPlaybackType_Image ? L",contentType:'image'"
                                           : L",contentType:''");
    send(&o);
}

static void ask_cover(Props *pr)
{
    StreamRef *ref = NULL;
    Poster *p;
    RELEASE(np.op_cover);
    if (!pr || FAILED(pr->lpVtbl->get_Thumbnail(pr, &ref)) || !ref) {
        send_no_cover();
        return;
    }
    if (SUCCEEDED(ref->lpVtbl->OpenReadAsync(ref, &np.op_cover)) && np.op_cover &&
        (p = poster(&kDoneStream, NP_COVER_DONE)) != NULL) {
        np.op_cover->lpVtbl->put_Completed(
            np.op_cover, (__FIAsyncOperationCompletedHandler_1_Windows__CStorage__CStreams__CIRandomAccessStreamWithContentType *)p);
        poster_release(p);
    } else
        send_no_cover();
    RELEASE(ref);
}

/* The cover's bytes, as base64, for the page to decode. The stream is read
   through an IStream (shcore, loaded only here). */
static void send_cover(Stream *s)
{
    typedef HRESULT(WINAPI * OverFn)(IUnknown *, REFIID, void **);
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static HMODULE shcore;
    OverFn over;
    IStream *is = NULL;
    BYTE *data = NULL;
    ULONG got = 0, size = 0, cap = 1u << 16;
    WCHAR *js = NULL;
    Out o;
    ULONG i;
    if (!shcore)
        shcore = LoadLibraryExW(L"shcore.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    over = shcore ? (OverFn)(void *)GetProcAddress(shcore, "CreateStreamOverRandomAccessStream") : NULL;
    if (!over || FAILED(over((IUnknown *)s, &kStream, (void **)&is)) || !is || (data = (BYTE *)mem_alloc(cap)) == NULL)
        goto none;
    for (;;) {
        if (size == cap) {
            BYTE *more;
            if (cap >= COVER_MAX || (more = (BYTE *)mem_alloc(cap * 2)) == NULL)
                goto none;
            memcpy(more, data, size);
            mem_free(data);
            data = more;
            cap *= 2;
        }
        if (FAILED(IStream_Read(is, data + size, cap - size, &got)) || !got)
            break;
        size += got;
    }
    if (!size || (js = (WCHAR *)mem_alloc(((size + 2) / 3 * 4 + 128) * sizeof(WCHAR))) == NULL)
        goto none;
    begin(&o, js, (int)((size + 2) / 3 * 4 + 128), L"thumbnail");
    put(&o, L",hasThumbnail:true,data:'");
    for (i = 0; i < size; i += 3) {
        UINT v = (UINT)data[i] << 16 | (i + 1 < size ? (UINT)data[i + 1] << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
        o.s[o.n++] = (WCHAR)b64[v >> 18 & 63];
        o.s[o.n++] = (WCHAR)b64[v >> 12 & 63];
        o.s[o.n++] = i + 1 < size ? (WCHAR)b64[v >> 6 & 63] : L'=';
        o.s[o.n++] = i + 2 < size ? (WCHAR)b64[v & 63] : L'=';
    }
    o.s[o.n] = 0;
    put(&o, L"'");
    send(&o);
    mem_free(js);
    mem_free(data);
    RELEASE(is);
    return;
none:
    mem_free(data);
    RELEASE(is);
    send_no_cover();
}

/* ---- the current session ------------------------------------------------ */

static void unhook_session(void)
{
    if (!np.session)
        return;
    np.session->lpVtbl->remove_PlaybackInfoChanged(np.session, np.on_playback);
    np.session->lpVtbl->remove_MediaPropertiesChanged(np.session, np.on_props);
    np.session->lpVtbl->remove_TimelinePropertiesChanged(np.session, np.on_timeline);
    RELEASE(np.session);
    RELEASE(np.op_props);
    RELEASE(np.op_cover);
}

static void new_session(void)
{
    Poster *p;
    unhook_session();
    np.gen++;
    if (np.manager)
        np.manager->lpVtbl->GetCurrentSession(np.manager, &np.session);
    if (np.session) {
        if ((p = poster(&kOnPlayback, NP_PLAYBACK)) != NULL) {
            np.session->lpVtbl->add_PlaybackInfoChanged(
                np.session,
                (__FITypedEventHandler_2_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSession_Windows__CMedia__CControl__CPlaybackInfoChangedEventArgs *)p,
                &np.on_playback);
            poster_release(p);
        }
        if ((p = poster(&kOnProps, NP_PROPS)) != NULL) {
            np.session->lpVtbl->add_MediaPropertiesChanged(
                np.session,
                (__FITypedEventHandler_2_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSession_Windows__CMedia__CControl__CMediaPropertiesChangedEventArgs *)p,
                &np.on_props);
            poster_release(p);
        }
        if ((p = poster(&kOnTimeline, NP_TIMELINE)) != NULL) {
            np.session->lpVtbl->add_TimelinePropertiesChanged(
                np.session,
                (__FITypedEventHandler_2_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSession_Windows__CMedia__CControl__CTimelinePropertiesChangedEventArgs *)p,
                &np.on_timeline);
            poster_release(p);
        }
    }
    send_playback();
    send_timeline();
    if (np.session)
        ask_props();
    else {
        send_props(NULL);
        send_no_cover();
    }
}

/* ---- starting and stopping ---------------------------------------------- */

BOOL np_start(HWND wnd, UINT msg, void (*send_fn)(const WCHAR *js))
{
    static const WCHAR cls[] = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
    HSTRING_HEADER hh;
    HSTRING name;
    Poster *p;
    if (np.on)
        return TRUE;
    np.wnd = wnd;
    np.msg = msg;
    np.send = send_fn;
    np.gen++;
    if (FAILED(WindowsCreateStringReference(cls, (UINT32)str_len(cls), &hh, &name)) ||
        FAILED(RoGetActivationFactory(name, &kStatics, (void **)&np.statics)) || !np.statics ||
        FAILED(np.statics->lpVtbl->RequestAsync(np.statics, &np.op_manager)) || !np.op_manager ||
        (p = poster(&kDoneManager, NP_MANAGER)) == NULL) {
        RELEASE(np.op_manager);
        RELEASE(np.statics);
        log_line(L"web: Windows' media session could not be read");
        return FALSE;
    }
    np.op_manager->lpVtbl->put_Completed(
        np.op_manager, (__FIAsyncOperationCompletedHandler_1_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSessionManager *)p);
    poster_release(p);
    np.on = TRUE;
    {
        static WCHAR buf[96];
        Out o;
        begin(&o, buf, 96, L"status");
        put(&o, L",enabled:true");
        send(&o);
    }
    return TRUE;
}

void np_stop(void)
{
    if (!np.on)
        return;
    np.gen++;
    unhook_session();
    if (np.manager)
        np.manager->lpVtbl->remove_CurrentSessionChanged(np.manager, np.on_session);
    RELEASE(np.manager);
    RELEASE(np.op_manager);
    RELEASE(np.statics);
    np.on = FALSE;
}

void np_handle(WPARAM wp, LPARAM lp)
{
    Props *pr = NULL;
    Stream *s = NULL;
    Poster *p;
    if (!np.on)
        return;
    if (wp == NP_MANAGER) { /* the manager is ready: watch for sessions */
        if (np.manager || !np.op_manager || FAILED(np.op_manager->lpVtbl->GetResults(np.op_manager, &np.manager)) ||
            !np.manager)
            return;
        RELEASE(np.op_manager);
        if ((p = poster(&kOnSession, NP_SESSION)) != NULL) {
            np.manager->lpVtbl->add_CurrentSessionChanged(
                np.manager,
                (__FITypedEventHandler_2_Windows__CMedia__CControl__CGlobalSystemMediaTransportControlsSessionManager_Windows__CMedia__CControl__CCurrentSessionChangedEventArgs *)p,
                &np.on_session);
            poster_release(p);
        }
        new_session();
        return;
    }
    if (wp == NP_SESSION) {
        new_session();
        return;
    }
    if (lp != np.gen) /* from a session that is gone */
        return;
    switch (wp) {
    case NP_PLAYBACK:
        send_playback();
        break;
    case NP_TIMELINE:
        send_timeline();
        break;
    case NP_PROPS:
        ask_props();
        break;
    /* A completion may belong to an earlier request that a newer one replaced: GetResults then
       fails on the newer, unfinished one, which is kept for its own completion. */
    case NP_PROPS_DONE:
        if (!np.op_props || FAILED(np.op_props->lpVtbl->GetResults(np.op_props, &pr)))
            break;
        RELEASE(np.op_props);
        send_props(pr);
        ask_cover(pr);
        RELEASE(pr);
        break;
    case NP_COVER_DONE:
        if (!np.op_cover || FAILED(np.op_cover->lpVtbl->GetResults(np.op_cover, &s)))
            break;
        RELEASE(np.op_cover);
        if (s)
            send_cover(s);
        else
            send_no_cover();
        RELEASE(s);
        break;
    }
}
