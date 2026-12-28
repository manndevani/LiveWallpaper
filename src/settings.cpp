/* settings.cpp - the settings window (livewall.exe -settings).
 *
 * A separate, short-lived process, so the wallpaper engine never carries UI
 * code or memory. Custom-drawn with Direct2D + DirectWrite: a library grid
 * with real previews on the left, an inspector on the right, a status bar
 * at the bottom. Follows the Windows light/dark theme and accent color.
 *
 * C++ is used only for COM convenience: no exceptions, RTTI, STL, global
 * constructors or C runtime. All state is plain data. */
#include "common.h"
#include "config.h"
#include "autostart.h"
#include "ipc.h"
#include "preview.h"
#include "pose.h"
#include "rooms.h"
#include "settings.h"
#include "lock.h"
#include "gallery.h"
#include "import.h"
#include "memuse.h"
#include "web.h"
#include "update.h"
#include "props.h"
#include "crash.h"
#include "clock.h"
#include <dxgi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <commdlg.h> /* ChooseColorW, loaded only when used */
#ifdef LW_TEST_DROP
#include <shlobj.h> /* DROPFILES */
#endif
#include <wincodec.h>
#include <windowsx.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.storage.h>
#include <windows.system.userprofile.h>
#include <uiautomation.h> /* screen readers; uiautomationcore.dll is loaded only when one asks */
#include <windows.ui.viewmanagement.h> /* UISettings: Windows' text size */

/* Placement new for the few COM objects made here (there is no C runtime to
   bring <new>); a tag of our own so it can't clash with the standard one. */
struct Place {};
inline void *operator new(size_t, void *p, Place) { return p; }
inline void operator delete(void *, void *, Place) {}

namespace {

/* ---- layout (DIPs) ----------------------------------------------------- */

const float W = 780, H = 588;
const float TABS = 38;          /* Desktop / Lock screen switch above the inspector */
const float FOOT = 30;          /* status bar height */
const float SIDE = 252;         /* inspector width */
const float LEFT_W = W - SIDE;  /* library pane width */
const float BAR = 48;           /* filter bar height */
const float GAP = 10, PADG = 14;
const int COLS = 3;

const UINT THUMB_W = 320, THUMB_H = 200; /* thumbnail render size, pixels */

enum {
    ID_CARD = 1000,   /* + item index */
    ID_REMOVE = 2000, /* + library index */
    ID_ADD = 10, ID_ADD_DIR, /* the Add tile, and its "Choose a folder" link */
    ID_FILTER = 20,   /* + filter index */
    ID_PAUSE = 30, ID_ENGINE,
    ID_SPEED = 40, ID_BRIGHT,
    ID_COVERED = 50, ID_BATTERY, ID_AUTOSTART, ID_IGPU, ID_UPDATES, ID_WEB_NET,
    ID_FPS = 60,      /* + index */
    ID_QUALITY = 70,  /* + index */
    ID_FIT = 80,      /* + index */
    ID_FOLDER = 90, ID_GET_UPDATE, ID_UNDO, ID_VERSION, ID_CRASH_REPORT, ID_CRASH_DISMISS, ID_CHECK_UPDATE,
    ID_TAB = 100,     /* + 0 desktop, 1 lock screen */
    ID_LOCK_ON = 110, ID_LOCK_SAME, ID_LOCK_SECURE, ID_LOCK_PICTURE, ID_LOCK_PREVIEW, ID_LOCK_HOTKEY, ID_LOCK_GRACE,
    ID_LOCK_WAIT = 120, /* + index */
    ID_GSHARE = 130, ID_GRETRY,
    ID_SCREENS = 140,
    ID_CRESET = 150,  /* "Reset" for the wallpaper's settings from its author (props.h) */
    ID_APPS = 160, ID_ABACK, ID_AADD, /* the "Pause for apps" panel */
    ID_AREMOVE = 170, /* + index (PAUSE_APP_MAX) */
    ID_ROT = 190, ID_RBACK, ID_RON, ID_REVERY, ID_RCLEAR, /* the "Change wallpaper" panel */
    ID_RORDER = 196,  /* + 0 in order, 1 shuffle */
    ID_SCENES = 200, ID_SBACK, ID_SULTRA, ID_SSOUND, ID_SMEDIA, ID_SREPORT, /* the "Scenes" panel: switches for every scene */
    ID_RULES = 210, ID_RUBACK, ID_WEB_SOUND, ID_OWN_SOUND, /* the "Playback rules" panel: when and how the wallpaper plays */
    ID_APPSET = 220, ID_APBACK,              /* the "App settings" panel: livewall itself (the gear) */
    ID_BREATH = 240,  /* + Breath */
    ID_CLOCK = 250, ID_CLBACK, ID_CLSIZE, ID_CLMAP, ID_CLRESET, /* the "Clock" panel */
    ID_CLSTYLE = 260, /* + ClockStyle */
    ID_LOCK_FOLLOW = 226, /* the lock screen goes with the desktop's settings again */
    ID_LOOK = 270,    /* + Look */
    ID_POSE = 280,    /* + PoseKey: a 3D model's sliders */
    ID_MOVE = 290,    /* + Move */
    ID_VIEW = 300, ID_VIEW_MOVE /* while the right button drags it */, ID_VIEW_RESET, ID_VIEW_SPIN, ID_VIEW_BIG, /* its preview */
    ID_PLACE, ID_PLBACK, ID_LIGHT, /* the "Position & Rotation" panel, and the lighting's menu */
    ID_ROOMS = 308, ID_ROBACK,     /* the "Scene" panel: the room a 3D model stands in */
    ID_ROOM = 320,    /* + POSE_ROOM's value */
    ID_NOTE = 230,    /* + index: a paragraph, for screen readers only */
    ID_PROP = 4000,   /* + row */
    ID_GCARD = 3000,  /* + gallery index */
    ID_STEAM = 5000,  /* + index in s.steam (STEAM_MAX) */
};

const WCHAR *const kTabLabel[] = {L"Desktop", L"Lock screen"};
const UINT kWait[] = {1, 5, 10, 15, 30}; /* minutes */
const WCHAR *const kWaitLabel[] = {L"1", L"5", L"10", L"15", L"30"};

const UINT kFps[] = {15, 30, 60, FPS_SCREEN};
const WCHAR *const kFpsLabel[] = {L"15", L"30", L"60", L"Screen"};
#define FPS_N ((int)(sizeof kFps / sizeof kFps[0]))
/* The choice that is lit: a number typed into config.ini counts as the next one up. */
static int fps_choice(UINT fps)
{
    int i = 0;
    while (i < FPS_N - 1 && (fps == FPS_SCREEN || kFps[i] < fps))
        i++;
    return fps > 60 ? FPS_N - 2 : i;
}
const UINT kQuality[] = {1, 2}; /* config scale */
const WCHAR *const kQualityLabel[] = {L"Full", L"Half"};
const WCHAR *const kFitLabel[] = {L"Cover", L"Contain", L"Stretch"};
const WCHAR *const kBreathLabel[] = {L"Calm", L"Box", L"4-7-8"}; /* config.h, Breath */
const WCHAR *const kBreathSay[] = {L"In 5 s, out 5 s", L"In, hold, out, hold: 4 s each", L"In 4 s, hold 7 s, out 8 s"};
const WCHAR *const kLookLabel[] = {L"Studio", L"Dots", L"Letters", L"Pencil", L"Pixels"}; /* config.h, Look */
const WCHAR *const kMoveLabel[] = {L"Static", L"Spin", L"Mouse"};                         /* pose.h, Move */
/* pose.h, POSE_ROOM; the small pictures of them are in the same order (tools/stage/small.js) */
const WCHAR *const kRoomLabel[ROOMS + 1] = {L"Studio room", L"Window light", L"Dark corner", L"Shelf", L"Clay", L"Blinds", L"Leaves",
                                            L"Podium", L"Arch", L"Water", L"Sand", L"Gallery", L"Sunset lamp"};
const WCHAR *const kLightLabel[] = {L"Studio", L"Soft", L"Dramatic", L"Night"};           /* pose.h, Light */
const WCHAR *const kClockLabel[] = {L"Off", L"Bold", L"Thin", L"Hands", L"Small"}; /* clockface.h, ClockStyle */
const UINT kEvery[] = {5, 15, 30, 60, 180, 1440, 0}; /* minutes; 0 = at each sign-in */
const WCHAR *const kEveryLabel[] = {L"5 minutes", L"15 minutes", L"30 minutes", L"1 hour",
                                    L"3 hours",   L"1 day",      L"Each sign-in"};
const WCHAR *const kEveryShort[] = {L"Every 5 min", L"Every 15 min", L"Every 30 min", L"Every hour",
                                    L"Every 3 hours", L"Every day",  L"Each sign-in"};
const int EVERY = 7;
const WCHAR *const kOrderLabel[] = {L"In order", L"Shuffle"};
const WCHAR *const kFilters[] = {L"All", L"Animated", L"Videos", L"Pictures", L"Scenes", L"3D", L"Steam", L"Community"};
const int FILTERS = 8;
const int MODELS = 5;    /* 3D models, with an import tile of their own */
const int STEAM = 6;     /* Wallpaper Engine's wallpapers from Steam; hidden without its folder */
const int COMMUNITY = 7; /* the filter that shows the gallery */
const int STEAM_MAX = 2000;

#define WM_APP_ADD (WM_APP + 1)
#define WM_APP_THUMB (WM_APP + 2)
#define WM_APP_LOCKTAB (WM_APP + 3)
#define WM_APP_GINDEX (WM_APP + 4)   /* wParam: count or -1, lParam: GalleryItem array (copy it) */
#define WM_APP_GPREVIEW (WM_APP + 5) /* wParam: index, lParam: ok */
#define WM_APP_GINSTALL (WM_APP + 6) /* wParam: index, lParam: ok */
#define WM_APP_ENDEDIT (WM_APP + 7)  /* the text box of a page setting lost focus */
#define WM_APP_UIA_PRESS (WM_APP + 8) /* wParam: a control a screen reader pressed */
#define WM_APP_STEAM (WM_APP + 10)    /* the next bit of work on the Steam page (steam_step) */
#define WM_APP_VIEW (WM_APP + 11)     /* open the 3D model for its preview (view_make) */
#define WM_APP_UPDATE (WM_APP + 9)    /* wParam: what "Check now" found (UpdateResult) */

/* What a screen reader is told a control is (UI Automation, see "screen readers"). */
enum Role : BYTE { RB_BUTTON, RB_TOGGLE, RB_RADIO, RB_TAB, RB_SLIDER, RB_ITEM, RB_NOTE };

struct Hit {
    D2D1_RECT_F r;
    int id;
    bool sel;      /* the chosen one of its group (keyboard focus lands here first) */
    bool scrolls;  /* in the right panel's scrolling part (s.iview) */
    bool on;       /* a switch that is on, the chosen choice, the wallpaper showing */
    Role role;
    WCHAR name[96];  /* what a screen reader says */
    WCHAR value[48]; /* a slider's value as shown */
};

/* A paragraph of text. It isn't a control, so the mouse and the keyboard pass
   it by; a screen reader finds it between the controls it is drawn between. */
struct Note {
    D2D1_RECT_F r;
    int at;          /* how many controls are before it */
    WCHAR text[240];
};
const int NOTES = 8;

struct Thumb {
    WCHAR id[MAX_PATH];
    ID2D1Bitmap *bmp;
    ID2D1BitmapBrush *brush;
    bool tried;
};

struct SteamItem {
    UINT64 num;          /* its Workshop number, the name of its folder */
    int dir;             /* which of s.steam_dir */
    FILETIME made;       /* when it was downloaded */
    enum { NEW, OK, CANT } state; /* CANT: not of a kind livewall shows, or not whole */
    bool seen, want;     /* want: on screen without its picture */
    WCHAR file[MAX_PATH]; /* the wallpaper itself */
    Thumb pic;
};

struct Theme {
    bool dark;
    bool hc; /* Windows' high contrast: only its own colors are used */
    D2D1_COLOR_F bg, panel, card, hover, line, text, sub, faint, accent, on_accent;
    D2D1_COLOR_F link;                    /* accent-colored text on the background */
    D2D1_COLOR_F ok, warn, bad;           /* status: running, paused, failed */
    D2D1_COLOR_F knob, blank;             /* a slider's knob; a picture not loaded yet */
    D2D1_COLOR_F scrim, on_scrim;         /* a dark layer over a picture, and text on it */
    D2D1_COLOR_F danger, on_danger;       /* the remove button under the mouse */
};

Config cfg;

struct State {
    HWND hwnd;
    ID2D1Factory *d2d;
    ID2D1HwndRenderTarget *rt;
    ID2D1SolidColorBrush *brush;
    ID2D1StrokeStyle *dash;
    IDWriteFactory *dw;
    IDWriteTextFormat *f_title, *f_body, *f_small, *f_label, *f_icon, *f_icon_s;
    IDWriteInlineObject *ellipsis;
    Theme th;
    float zoom; /* Windows' text size, as far as the window still fits the screen */
    Hit hits[200 + PROP_MAX]; /* a page can have PROP_MAX settings of its own */
    int nhits, hover, pressed, drag;
    /* Keyboard: the control with focus (a hit id) and whether its ring shows
       (only once the keyboard is used; a click hides it). The grid's tiles in
       order, also the ones scrolled out of view, so arrows can reach them. */
    int focus, key_slider;
    bool focus_visible;
    int tile_id[STEAM_MAX + 8], tile_n, tile_cur;
    float tile_ch;
    /* Screen readers: the root of the window's UI Automation tree (made when
       one first asks), and what they were last told, to tell them changes. */
    IRawElementProviderSimple *uia_root;
    Note notes[NOTES], uia_notes[NOTES];
    int nnotes;
    bool note_say; /* a press changed what the note says: read it out */
    Hit uia_hits[200 + PROP_MAX + NOTES]; /* the controls and notes as last painted (uia_snapshot) */
    int uia_n;
    int uia_focus;
    UINT uia_state, uia_ids;
    int filter;
    float scroll, scroll_max;
    /* The right panel's settings scroll when they don't fit (draw_inspector). */
    float iscroll, iscroll_max, ibottom;
    D2D1_RECT_F iview; /* where they scroll; empty when nothing does */
    bool iclip;        /* drawing inside iview: hits made now scroll */
    D2D1_RECT_F grid;
    D2D1_RECT_F slider[3 + PROP_MAX + POSE_KEYS]; /* track rects for drag math: speed, brightness, page settings, the clock's size, a model's */
    EngineInfo engine;
    MemUse mem;          /* what the running wallpaper costs (memuse.h) */
    bool autostart;
    bool thumb_posted;
    bool trimmed;        /* memory handed back since the last input */
    DWORD last_input;    /* GetTickCount of the last mouse/keyboard input */
    Thumb thumbs[LIB_MAX + 16];
    int nthumbs;
    int tab;             /* 0 desktop, 1 lock screen */
    Screen screens[SCREEN_MAX];
    int nscreens;
    int screen;          /* the screen the desktop tab is about: 0 all, else 1-based */
    LockState lock;      /* Windows' screen saver settings */
    bool grace_zero;     /* Windows asks for the password with no 5 s grace period */
    WCHAR update[16];    /* a newer version seen by the last check, or "" (update.h) */
    int ucheck;          /* "Check now": 0 not asked, 1 checking, 2 up to date, 3 couldn't check */
    WCHAR crash[80];     /* livewall stopped unexpectedly: the report's name, or "" (crash.h) */

    /* Why the chosen custom shader can't be shown (see current_problem). */
    WCHAR err_for[MAX_PATH];
    WCHAR err_text[240];
    bool err_has;

    /* The Community gallery (gallery.c), filled by worker threads. */
    int gstate;          /* 0 not loaded, 1 loading, 2 ready, 3 couldn't reach it, 4 its list failed the check */
    GalleryItem gitems[GALLERY_MAX];
    int gcount;
    struct {
        ID2D1Bitmap *bmp;
        ID2D1BitmapBrush *brush;
        bool ready;      /* the preview is downloaded and checked */
        bool tried;      /* loaded into a bitmap (or failed to) */
        bool failed;     /* the last install of this one failed */
    } gview[GALLERY_MAX];
    int ginstalling;     /* index being downloaded, -1 if none */

    /* The Steam page: what the user subscribed to in Wallpaper Engine's
       Workshop. Read from Steam's folders; nothing of it is saved. */
    WCHAR steam_dir[8][MAX_PATH];
    FILETIME steam_time[8]; /* when each folder last changed, as last read */
    int steam_dirs;
    SteamItem *steam[STEAM_MAX]; /* newest first */
    int steam_n;
    int steam_again;     /* seconds until the folders are read once more: Steam may still be writing */
    bool steam_posted;

    bool apps;           /* the "Pause for apps" panel is open */
    bool rot;            /* the "Change wallpaper" panel is open: a card click adds or removes it */
    bool scenes;         /* the "Scenes" panel is open (from Playback rules) */
    bool rules;          /* the "Playback rules" panel is open */
    bool clock;          /* the "Clock" panel is open */
    ID2D1Bitmap *clock_bmp;   /* the clock on the panel's picture of the screens */
    struct { UINT style, size, x, y, sw, sh, time; } clock_key; /* what it was drawn for */
    ClockPic clock_pic;       /* its measures (the pixels are in clock_bmp) */
    D2D1_RECT_F clock_map[SCREEN_MAX]; /* the screens on that picture */
    D2D1_RECT_F clock_r;      /* the clock on it */
    float clock_dx, clock_dy; /* while dragging: from the pointer to the clock's middle */
    bool appset;         /* the "App settings" panel is open (the gear) */

    /* The wallpaper's settings from its author (props.h), shown in the
       Desktop view under "From the author". */
    Props *props;        /* loaded for props_for, on the heap (it is large) */
    WCHAR props_for[MAX_PATH];
    bool props_has;      /* that page has settings to show */
    WCHAR has_for[MAX_PATH]; /* the scene that `has` is about */
    int has;             /* SCENE_HAS_* */
    bool props_stale;    /* read them again (the window came back to the front) */
    Pose pose, pose_saved; /* the 3D model's (pose()): now, and as config.ini has it */
    bool pose_stale;
    bool pose_own;       /* the lock screen has something of its own for it */
    bool place;          /* the "Position & Rotation" panel is open */
    bool rooms;          /* the "Scene" panel */
    float rooms_from;    /* how far the settings were scrolled when it opened */
    ID2D1Bitmap *rooms_bmp; /* its small pictures, one below the other */

    /* The preview of a 3D model: it stays open (preview.h, view_open) while
       it is on screen and the window is the one in use. */
    bool active;         /* this window is the one in use */
    bool view_shown;     /* the last paint had it */
    bool view_want, view_posted, view_failed; /* it has to be opened; is about to be; can't be */
    bool view_dirty;     /* something about it changed */
    bool view_timer;     /* it moves: 30 pictures a second */
    bool view_spin;      /* it goes around once in the preview only, to look at it */
    double view_spun;    /* for so many seconds */
    bool view_big;       /* in the library's place */
    struct { WCHAR id[MAX_PATH]; UINT w, h, look; } view_key; /* what it was opened for */
    WCHAR moves_for[MAX_PATH]; /* the model that view_moves is about */
    BOOL view_moves;     /* it has an animation of its own */
    BYTE *view_px;
    ID2D1Bitmap *view_bmp;
    D2D1_RECT_F view_r;
    double view_time;
    LONGLONG view_last;
    float view_mouse[2]; /* the pointer, in the window */
    float view_x, view_y; /* where it was grabbed */
    Pose view_from;      /* and how it was then */
    HWND edit;           /* text box for a text setting, while typing */
    int edit_row;
    bool edit_cancel;
    HFONT edit_font;
    HBRUSH edit_brush;
} s;

/* The last wallpaper removed, while it can still be put back ("undo a removal"). */
struct Display { /* what the desktop shows: everywhere, and screens of their own */
    WCHAR current[MAX_PATH];
    UINT n;
    WCHAR id[SCREEN_MAX][SCREEN_ID_MAX];
    WCHAR wall[SCREEN_MAX][MAX_PATH];
};

struct Undo {
    bool on;
    WCHAR path[MAX_PATH];
    UINT index;          /* its place in the library */
    int rot;             /* its place in the Change wallpaper list, or -1 */
    bool lock;           /* it was the lock screen's */
    Display before, after;
} g_undo;

/* Like the engine: most of what Direct2D and the driver hold is needed only
   while building the window and its thumbnails. Hand it back to Windows once
   the window has been left alone; anything needed again pages back in
   cheaply on the next paint. */
void trim_memory()
{
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    s.trimmed = true;
}

void note_input()
{
    s.last_input = GetTickCount();
    s.trimmed = false;
}

void trim_if_quiet() /* from the 1 s timer */
{
    if (!s.trimmed && !s.thumb_posted && !s.view_timer && GetTickCount() - s.last_input > 3000)
        trim_memory();
}

/* ---- small helpers ----------------------------------------------------- */

D2D1_COLOR_F rgb(UINT v, float a = 1.0f)
{
    D2D1_COLOR_F c = {((v >> 16) & 255) / 255.0f, ((v >> 8) & 255) / 255.0f, (v & 255) / 255.0f, a};
    return c;
}

D2D1_COLOR_F alpha(D2D1_COLOR_F c, float a)
{
    c.a = a;
    return c;
}

D2D1_RECT_F R(float l, float t, float r, float b)
{
    D2D1_RECT_F x = {l, t, r, b};
    return x;
}

bool inside(D2D1_RECT_F r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

UINT item_count() { return g_builtin_count + cfg.lib_count; }
const WCHAR *item_id(UINT i) { return i < g_builtin_count ? g_builtins[i].id : cfg.lib[i - g_builtin_count]; }
bool item_interactive(UINT i) { return i < g_builtin_count && g_builtins[i].interactive; }

void refresh_lock()
{
    lock_query(&s.lock);
    s.grace_zero = lock_grace_ms() == 0;
}

/* ---- screens ----------------------------------------------------------- */

void refresh_screens()
{
    s.nscreens = screens_list(s.screens, SCREEN_MAX);
    if (s.screen > s.nscreens || s.nscreens < 2)
        s.screen = 0;
}

/* The chosen screen's id; null for all of them. */
const WCHAR *screen_sel() { return s.screen > 0 ? s.screens[s.screen - 1].id : nullptr; }

/* The desktop wallpaper of the chosen screen (of most screens for "all"). */
const WCHAR *desk_wall() { return config_wall_for(&cfg, screen_sel()); }

/* When every connected screen has its own wallpaper, one of them becomes
   the wallpaper of the rest: the engine then always has something to show,
   and "all screens" in the tray stays meaningful. */
void normalize_screens()
{
    static WCHAR w[MAX_PATH];
    if (!cfg.screen_count || s.nscreens < 2)
        return;
    for (int i = 0; i < s.nscreens; i++)
        if (str_ieq(config_wall_for(&cfg, s.screens[i].id), cfg.current))
            return;
    str_copy(w, config_wall_for(&cfg, s.screens[0].id), MAX_PATH);
    str_copy(cfg.current, w, MAX_PATH);
    for (UINT i = cfg.screen_count; i-- > 0;)
        if (str_ieq(cfg.screen_wall[i], cfg.current))
            config_set_wall(&cfg, cfg.screen_id[i], cfg.current); /* removes it */
}

/* Shows id on the chosen screen, or on all of them. */
void set_desk_wall(const WCHAR *id)
{
    config_set_wall(&cfg, screen_sel(), id);
    normalize_screens();
}

/* The wallpaper the open tab is about. */
/* The open tab's value of what the desktop and the lock screen each have their
   own of. The lock screen's is the desktop's until it is changed there. */
UINT show_get(ShowKey k)
{
    return s.tab == 1 && cfg.lock_show[k] != SHOW_SAME ? cfg.lock_show[k] : *config_show(&cfg, k);
}
void show_set(ShowKey k, UINT v) { *(s.tab == 1 ? &cfg.lock_show[k] : config_show(&cfg, k)) = v; }

const WCHAR *shown_id() { return s.tab == 1 && cfg.lock[0] ? cfg.lock : desk_wall(); }

/* How the 3D model on the open tab is set up (pose.h): read once, then changed
   here and saved with pose_changed. */
Pose *pose()
{
    static WCHAR of[MAX_PATH];
    static int tab = -1;
    if (s.pose_stale || tab != s.tab || !str_ieq(of, shown_id())) {
        s.pose_stale = false;
        tab = s.tab;
        str_copy(of, shown_id(), MAX_PATH);
        pose_load(of, tab == 1, &s.pose);
        s.pose_saved = s.pose;
        s.pose_own = pose_lock_own(of) != FALSE;
        s.view_dirty = true;
    }
    return &s.pose;
}

int current_index()
{
    for (UINT i = 0; i < item_count(); i++)
        if (str_ieq(item_id(i), shown_id()))
            return (int)i;
    return -1;
}

bool passes_filter(UINT i)
{
    Kind k = kind_of(item_id(i));
    switch (s.filter) {
    case 1: return k == KIND_SHADER || k == KIND_CUSTOM_SHADER; /* the interactive ones too */
    case 2: return k == KIND_VIDEO;
    case 3: return k == KIND_GIF || k == KIND_IMAGE;
    case 4: return k == KIND_SCENE;
    case MODELS: return k == KIND_MODEL;
    default: return true;
    }
}

const WCHAR *type_label(const WCHAR *id)
{
    switch (kind_of(id)) {
    case KIND_VIDEO: return L"Video";
    case KIND_GIF: return L"GIF";
    case KIND_IMAGE: return L"Picture";
    case KIND_WEB: return L"Web page";
    case KIND_SCENE: return L"Scene";
    case KIND_MODEL: return L"3D model";
    case KIND_CUSTOM_SHADER: return L"Yours";
    default: return L"Animated";
    }
}
const WCHAR *type_label(UINT i) { return item_interactive(i) ? L"Interactive" : type_label(item_id(i)); }

const WCHAR *kind_glyph(const WCHAR *id)
{
    switch (kind_of(id)) {
    case KIND_VIDEO: return L"\xE714";
    case KIND_GIF:
    case KIND_IMAGE: return L"\xEB9F";
    case KIND_WEB: return L"\xE774"; /* globe */
    case KIND_SCENE: return L"\xE81E"; /* layers */
    case KIND_MODEL: return L"\xF158"; /* cube */
    case KIND_CUSTOM_SHADER: return L"\xE943";
    default: return L"\xE790";
    }
}
const WCHAR *kind_glyph(UINT i) { return item_interactive(i) ? L"\xE7C9" : kind_glyph(item_id(i)); }

void invalidate() { InvalidateRect(s.hwnd, nullptr, FALSE); }

/* Pixels per inch of the drawing: the screen's, times Windows' text size
   (s.zoom, see "text size"), so everything grows with the text. */
UINT view_dpi() { return (UINT)(GetDpiForWindow(s.hwnd) * (s.zoom > 0 ? s.zoom : 1.0f) + 0.5f); }

/* ---- theme ------------------------------------------------------------- */

/* A test copy can fake a high contrast theme (LW_TEST_HC=1) with the colors
   of Windows 11's "Aquatic", so it is tested without changing the user's
   screen. */
#ifdef LW_TEST_SCREENS
bool fake_hc() { return GetEnvironmentVariableW(L"LW_TEST_HC", nullptr, 0) != 0; }
#else
bool fake_hc() { return false; }
#endif

bool high_contrast()
{
    HIGHCONTRASTW hc = {sizeof hc};
    return fake_hc() || (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) &&
                         (hc.dwFlags & HCF_HIGHCONTRASTON));
}

D2D1_COLOR_F sys_color(int i)
{
    COLORREF c = GetSysColor(i);
    if (fake_hc()) {
        switch (i) {
        case COLOR_WINDOW: c = RGB(0x20, 0x20, 0x20); break;
        case COLOR_WINDOWTEXT: c = RGB(0xFF, 0xFF, 0xFF); break;
        case COLOR_HIGHLIGHT: c = RGB(0x8E, 0xE3, 0xF0); break;
        case COLOR_HIGHLIGHTTEXT: c = RGB(0x26, 0x3B, 0x50); break;
        case COLOR_HOTLIGHT: c = RGB(0x75, 0xE9, 0xFC); break;
        case COLOR_GRAYTEXT: c = RGB(0xA6, 0xA6, 0xA6); break;
        }
    }
    return rgb((UINT)GetRValue(c) << 16 | (UINT)GetGValue(c) << 8 | GetBValue(c));
}

void load_theme()
{
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
#ifdef LW_TEST_LIGHT /* testing: light theme without changing the Windows setting */
    light = 1;
#endif
    Theme &t = s.th;
    t.dark = light == 0;
    if (t.dark) {
        t.bg = rgb(0x1C1C1C);
        t.panel = rgb(0x232323);
        t.card = rgb(0x2A2A2A);
        t.hover = rgb(0x323232);
        t.line = rgb(0x383838);
        t.text = rgb(0xF2F2F2);
        t.sub = rgb(0xA6A6A6);
        t.faint = rgb(0x9A9A9A); /* at least 4.5:1 on every surface (WCAG AA) */
    } else {
        t.bg = rgb(0xF7F7F7);
        t.panel = rgb(0xEFEFEF);
        t.card = rgb(0xFFFFFF);
        t.hover = rgb(0xF3F3F3);
        t.line = rgb(0xDDDDDD);
        t.text = rgb(0x1A1A1A);
        t.sub = rgb(0x5F5F5F);
        t.faint = rgb(0x6B6B6B); /* at least 4.5:1 on every surface (WCAG AA) */
    }
    /* Windows' own accent palette: lighter shade on dark, darker on light. */
    BYTE pal[32];
    size = sizeof pal;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, nullptr, pal, &size) == ERROR_SUCCESS && size >= 32) {
        const BYTE *p = pal + (t.dark ? 1 : 4) * 4;
        t.accent = rgb((UINT)(p[0] << 16) | (UINT)(p[1] << 8) | p[2]);
    } else {
        DWORD c = 0;
        BOOL opaque;
        DwmGetColorizationColor(&c, &opaque);
        t.accent = rgb(c & 0xFFFFFF);
    }
    t.on_accent = t.dark ? rgb(0x000000) : rgb(0xFFFFFF);
    t.link = t.accent;
    t.ok = rgb(0x3FB950);
    t.warn = rgb(0xD29922);
    t.bad = rgb(0xE5534B);
    t.knob = t.dark ? rgb(0xF2F2F2) : rgb(0xFFFFFF);
    t.blank = t.dark ? rgb(0x161616) : rgb(0xE9E9E9);
    t.scrim = rgb(0x000000, 0.55f);
    t.on_scrim = rgb(0xFFFFFF);
    t.danger = rgb(0xC42B1C);
    t.on_danger = rgb(0xFFFFFF);

    t.hc = high_contrast();
    if (t.hc) {
        /* Microsoft's rule for high contrast: the user's own colors and
           nothing else, in their pairs: text on the window, highlight text
           on the highlight, links in the link color. Borders and lines use
           the disabled-text color, which every high contrast theme keeps
           readable on the window, so each control's edge shows. */
        D2D1_COLOR_F win = sys_color(COLOR_WINDOW), txt = sys_color(COLOR_WINDOWTEXT);
        D2D1_COLOR_F hi = sys_color(COLOR_HIGHLIGHT), hitxt = sys_color(COLOR_HIGHLIGHTTEXT);
        t.dark = win.r * 0.2126f + win.g * 0.7152f + win.b * 0.0722f < 0.5f;
        t.bg = t.panel = t.card = t.hover = t.blank = t.scrim = win;
        t.line = sys_color(COLOR_GRAYTEXT);
        t.text = t.sub = t.faint = t.ok = t.warn = t.bad = t.knob = t.on_scrim = txt;
        t.accent = t.danger = hi;
        t.on_accent = t.on_danger = hitxt;
        t.link = sys_color(COLOR_HOTLIGHT);
    }

    BOOL dark = t.dark;
    DwmSetWindowAttribute(s.hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    COLORREF cap = t.hc ? 0xFFFFFFFF /* DWMWA_COLOR_DEFAULT: Windows' own */
                        : t.dark ? RGB(0x1C, 0x1C, 0x1C) : RGB(0xF7, 0xF7, 0xF7);
    DwmSetWindowAttribute(s.hwnd, 35 /* DWMWA_CAPTION_COLOR (Windows 11) */, &cap, sizeof cap);
}

/* ---- text size --------------------------------------------------------- */
/* Windows' "Text size" (Accessibility) reaches only apps that ask for it:
   DirectWrite doesn't apply it. Microsoft asks that controls grow with the
   text so nothing is cut off, so the whole window grows by it (UISettings'
   TextScaleFactor, 1 to 2.25), as far as it still fits the screen. Read
   again whenever the window comes back to the front or a setting changes. */

double text_scale()
{
#ifdef LW_TEST_SCREENS /* a test copy can fake it (LW_TEST_TEXT=150), leaving the user's setting alone */
    WCHAR t[8];
    if (GetEnvironmentVariableW(L"LW_TEST_TEXT", t, 8)) {
        int v = 0;
        for (WCHAR *p = t; *p >= '0' && *p <= '9'; p++)
            v = v * 10 + (*p - '0');
        return v / 100.0;
    }
#endif
    using namespace ABI::Windows::UI::ViewManagement;
    double f = 1;
    HSTRING_HEADER h;
    HSTRING name;
    IInspectable *obj = nullptr;
    IUISettings2 *ui = nullptr;
    const WCHAR *cls = RuntimeClass_Windows_UI_ViewManagement_UISettings;
    if (SUCCEEDED(WindowsCreateStringReference(cls, (UINT32)str_len(cls), &h, &name)) &&
        SUCCEEDED(RoActivateInstance(name, &obj)) &&
        SUCCEEDED(obj->QueryInterface(__uuidof(IUISettings2), (void **)&ui)))
        ui->get_TextScaleFactor(&f);
    RELEASE(ui);
    RELEASE(obj);
    return f < 1 ? 1 : f > 2.25 ? 2.25 : f;
}

/* The window's outer size for a zoom, in pixels. */
SIZE window_size(float zoom)
{
    UINT dpi = GetDpiForWindow(s.hwnd);
    RECT r = {0, 0, (LONG)(W * zoom * dpi / 96 + 0.5f), (LONG)(H * zoom * dpi / 96 + 0.5f)};
    AdjustWindowRectExForDpi(&r, (DWORD)GetWindowLongPtrW(s.hwnd, GWL_STYLE), FALSE, 0, dpi);
    SIZE z = {r.right - r.left, r.bottom - r.top};
    return z;
}

RECT work_area()
{
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(s.hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    return mi.rcWork;
}

/* Windows' text size, cut down until the window fits its screen. */
float fit_zoom()
{
    float z = (float)text_scale();
    RECT a = work_area();
    SIZE one = window_size(1);
    UINT dpi = GetDpiForWindow(s.hwnd);
    float fw = one.cx - W * dpi / 96.0f, fh = one.cy - H * dpi / 96.0f; /* the frame */
    float mw = (a.right - a.left - fw) / (W * dpi / 96.0f), mh = (a.bottom - a.top - fh) / (H * dpi / 96.0f);
    if (z > mw)
        z = mw;
    if (z > mh)
        z = mh;
    return z < 1 ? 1 : z;
}

/* Sizes the window for s.zoom: centered on the screen at first, else
   around its own center, kept on the screen. */
void place_window(bool first)
{
    SIZE z = window_size(s.zoom);
    RECT a = work_area(), now;
    GetWindowRect(s.hwnd, &now);
    int cx = first ? (a.left + a.right) / 2 : (now.left + now.right) / 2;
    int cy = first ? (a.top + a.bottom) / 2 : (now.top + now.bottom) / 2;
    int x = cx - z.cx / 2, y = cy - z.cy / 2;
    x = x + z.cx > a.right ? a.right - z.cx : x;
    y = y + z.cy > a.bottom ? a.bottom - z.cy : y;
    x = x < a.left ? (int)a.left : x;
    y = y < a.top ? (int)a.top : y;
    SetWindowPos(s.hwnd, nullptr, x, y, z.cx, z.cy, SWP_NOZORDER | SWP_NOACTIVATE);
}

void drop_target();

/* The text size may have changed: grow or shrink the window to it. */
void check_zoom()
{
    float z = fit_zoom();
    if (z > s.zoom - 0.01f && z < s.zoom + 0.01f)
        return;
    s.zoom = z;
    place_window(false);
    drop_target(); /* made again at the new size and pixels per inch */
    invalidate();
}

/* ---- text -------------------------------------------------------------- */

bool has_font(const WCHAR *name)
{
    IDWriteFontCollection *c = nullptr;
    UINT32 index;
    BOOL ok = FALSE;
    if (SUCCEEDED(s.dw->GetSystemFontCollection(&c, FALSE))) {
        c->FindFamilyName(name, &index, &ok);
        c->Release();
    }
    return ok != FALSE;
}

IDWriteTextFormat *make_format(const WCHAR *family, float size, DWRITE_FONT_WEIGHT weight)
{
    IDWriteTextFormat *f = nullptr;
    s.dw->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"",
                           &f);
    if (f) {
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (!s.ellipsis)
            s.dw->CreateEllipsisTrimmingSign(f, &s.ellipsis);
        DWRITE_TRIMMING trim = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        f->SetTrimming(&trim, s.ellipsis);
    }
    return f;
}

void make_fonts()
{
    const WCHAR *ui = has_font(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
    const WCHAR *disp = has_font(L"Segoe UI Variable Display") ? L"Segoe UI Variable Display" : L"Segoe UI";
    const WCHAR *icons = has_font(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    s.f_body = make_format(ui, 13, DWRITE_FONT_WEIGHT_NORMAL);
    s.f_title = make_format(disp, 15, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    s.f_small = make_format(ui, 12, DWRITE_FONT_WEIGHT_NORMAL);
    s.f_label = make_format(ui, 12, DWRITE_FONT_WEIGHT_NORMAL); /* one font everywhere, as Windows does */
    s.f_icon = make_format(icons, 16, DWRITE_FONT_WEIGHT_NORMAL);
    s.f_icon_s = make_format(icons, 11, DWRITE_FONT_WEIGHT_NORMAL);
}

float text_width(const WCHAR *t, IDWriteTextFormat *f)
{
    IDWriteTextLayout *l = nullptr;
    DWRITE_TEXT_METRICS m;
    m.widthIncludingTrailingWhitespace = 0;
    if (SUCCEEDED(s.dw->CreateTextLayout(t, (UINT32)str_len(t), f, 2000, 100, &l))) {
        l->GetMetrics(&m);
        l->Release();
    }
    return m.widthIncludingTrailingWhitespace;
}

/* ---- drawing primitives ------------------------------------------------ */

void color(D2D1_COLOR_F c) { s.brush->SetColor(c); }

void fill(D2D1_RECT_F r, D2D1_COLOR_F c, float rad = 5)
{
    color(c);
    D2D1_ROUNDED_RECT rr = {r, rad, rad};
    s.rt->FillRoundedRectangle(rr, s.brush);
}

void outline(D2D1_RECT_F r, D2D1_COLOR_F c, float rad = 5, float width = 1, ID2D1StrokeStyle *style = nullptr)
{
    color(c);
    float h = width / 2;
    D2D1_ROUNDED_RECT rr = {R(r.left + h, r.top + h, r.right - h, r.bottom - h), rad, rad};
    s.rt->DrawRoundedRectangle(rr, s.brush, width, style);
}

void line(float x0, float y0, float x1, float y1, D2D1_COLOR_F c)
{
    color(c);
    s.rt->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), s.brush, 1.0f);
}

void dot(float x, float y, float r, D2D1_COLOR_F c)
{
    color(c);
    D2D1_ELLIPSE e = {D2D1::Point2F(x, y), r, r};
    s.rt->FillEllipse(e, s.brush);
}

void text(const WCHAR *t, D2D1_RECT_F r, IDWriteTextFormat *f, D2D1_COLOR_F c,
          DWRITE_TEXT_ALIGNMENT a = DWRITE_TEXT_ALIGNMENT_LEADING)
{
    color(c);
    f->SetTextAlignment(a);
    s.rt->DrawText(t, (UINT32)str_len(t), f, r, s.brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void hit(D2D1_RECT_F r, int id)
{
    if (s.nhits < (int)(sizeof s.hits / sizeof s.hits[0])) {
        s.hits[s.nhits].r = r;
        s.hits[s.nhits].id = id;
        s.hits[s.nhits].sel = false;
        s.hits[s.nhits].scrolls = s.iclip;
        s.hits[s.nhits].on = false;
        s.hits[s.nhits].role = RB_BUTTON;
        s.hits[s.nhits].name[0] = 0;
        s.hits[s.nhits].value[0] = 0;
        s.nhits++;
        if (s.iclip && r.bottom > s.ibottom)
            s.ibottom = r.bottom;
    }
}

/* The hit just added is the chosen one of its group. */
void mark_sel()
{
    if (s.nhits)
        s.hits[s.nhits - 1].sel = true;
}

/* Copies a label for a screen reader, without the arrows drawn after it (› ▾). */
void label_copy(WCHAR *out, const WCHAR *t, int n)
{
    str_copy(out, t, n);
    int k = str_len(out);
    while (k && (out[k - 1] == 0x203A || out[k - 1] == 0x25BE || out[k - 1] == ' '))
        out[--k] = 0;
}

/* What the hit just added is, for a screen reader: its role and name; a
   second part of the name (a row's value) is joined with ", ". */
void hit_label(Role role, const WCHAR *name, const WCHAR *more = nullptr, bool on = false)
{
    if (!s.nhits)
        return;
    Hit &h = s.hits[s.nhits - 1];
    h.role = role;
    h.on = on;
    label_copy(h.name, name, 96);
    if (more && more[0]) {
        int k = str_len(h.name);
        if (k + 2 < 96) {
            h.name[k] = ',';
            h.name[k + 1] = ' ';
            label_copy(h.name + k + 2, more, 96 - k - 2);
        }
    }
}

int hit_at(float x, float y)
{
    for (int i = s.nhits - 1; i >= 0; i--) /* last drawn is on top */
        if (inside(s.hits[i].r, x, y) && (!s.hits[i].scrolls || inside(s.iview, x, y)))
            return s.hits[i].id;
    return 0;
}

/* ---- widgets ----------------------------------------------------------- */

void button(D2D1_RECT_F r, const WCHAR *glyph, const WCHAR *label, int id, bool primary, bool enabled = true)
{
    bool hov = enabled && s.hover == id;
    D2D1_COLOR_F bg = primary ? s.th.accent : (hov ? s.th.hover : s.th.card);
    D2D1_COLOR_F fg = primary ? s.th.on_accent : (enabled ? s.th.text : s.th.faint);
    fill(r, bg);
    if (!primary)
        outline(r, s.th.line);
    else if (hov)
        fill(r, s.th.hc ? s.th.accent : s.th.dark ? rgb(0xFFFFFF, 0.10f) : rgb(0x000000, 0.10f));
    float gw = glyph ? 18.0f : 0.0f;
    float tw = text_width(label, s.f_small);
    float x = (r.left + r.right - (gw + tw)) / 2;
    if (glyph)
        text(glyph, R(x, r.top, x + 14, r.bottom), s.f_icon_s, fg);
    text(label, R(x + gw, r.top, r.right, r.bottom), s.f_small, fg);
    if (enabled) {
        hit(r, id);
        hit_label(RB_BUTTON, label);
    }
}

/* A file's name without its extension, as File Explorer shows it.
   Built-in names have none and come back as they are. */
const WCHAR *bare_name(const WCHAR *id)
{
    static WCHAR ring[4][MAX_PATH];
    static int next;
    WCHAR *o = ring[next++ & 3];
    str_copy(o, display_name(id), MAX_PATH);
    WCHAR *dot = nullptr;
    for (WCHAR *p = *o ? o + 1 : o; *p; p++) /* a leading dot is part of the name */
        if (*p == L'.')
            dot = p;
    if (dot && !builtin_find(id))
        *dot = 0;
    return o;
}

/* A wallpaper's name: a built-in's own name, the title of the Wallpaper
   Engine / Lively package a file came from (import.h), or the file name.
   Package titles are read once per file and kept. */
const WCHAR *wall_name(const WCHAR *id)
{
    struct Name {
        WCHAR path[MAX_PATH];
        WCHAR title[64];
        bool has;
    };
    static Name names[LIB_MAX + 16];
    static int count, next;
    Kind k = kind_of(id);
    if (builtin_find(id) || k == KIND_CUSTOM_SHADER || k == KIND_MODEL || k == KIND_UNKNOWN)
        return bare_name(id);
    for (int i = 0; i < count; i++)
        if (str_ieq(names[i].path, id))
            return names[i].has ? names[i].title : bare_name(id);
    Name &n = names[count < (int)(sizeof names / sizeof names[0]) ? count++ : next++ % count];
    str_copy(n.path, id, MAX_PATH);
    n.has = import_title(id, n.title, 64) != FALSE;
    return n.has ? n.title : bare_name(id);
}

void toggle(float x, float y, float w, const WCHAR *label, bool on, int id)
{
    D2D1_RECT_F row = R(x, y, x + w, y + 26);
    text(label, R(x, y, x + w - 44, y + 26), s.f_small, s.th.text);
    D2D1_RECT_F sw = R(x + w - 34, y + 5, x + w, y + 21);
    if (on) {
        fill(sw, s.th.accent, 8);
    } else {
        fill(sw, s.th.card, 8);
        outline(sw, s.th.sub, 8);
    }
    float r = s.hover == id ? 5.0f : 4.0f;
    dot(on ? sw.right - 8 : sw.left + 8, y + 13, r, on ? s.th.on_accent : s.th.sub);
    hit(row, id);
    hit_label(RB_TOGGLE, label, nullptr, on);
}

/* A choice in a row, named with what the row is about ("Frame cap 30"),
   since the choice alone ("30") says little to someone who can't see the row. */
void seg_label(int base, const WCHAR *label, bool on)
{
    WCHAR t[64];
    if (base == ID_TAB) {
        hit_label(RB_TAB, label, nullptr, on);
        return;
    }
    if (base == ID_FPS)
        wsprintfW(t, L"Frame cap %s", label);
    else if (base == ID_QUALITY)
        wsprintfW(t, L"Shader resolution %s", label);
    else if (base == ID_FIT)
        wsprintfW(t, L"Fit to screen: %s", label);
    else if (base == ID_BREATH)
        wsprintfW(t, L"Breathing: %s", label);
    else if (base == ID_LOOK)
        wsprintfW(t, L"Look: %s", label);
    else if (base == ID_MOVE)
        wsprintfW(t, L"Movement: %s", label);
    else if (base == ID_ROOM)
        wsprintfW(t, L"Scene: %s", label);
    else if (base == ID_CLSTYLE)
        wsprintfW(t, L"Clock: %s", label);
    else if (base == ID_LOCK_WAIT)
        wsprintfW(t, L"Start after %s minute%s", label, label[0] == '1' && !label[1] ? L"" : L"s");
    else
        str_copy(t, label, 64);
    hit_label(RB_RADIO, t, nullptr, on);
}

void segmented(float x, float y, float w, const WCHAR *const *labels, int n, int sel, int base)
{
    D2D1_RECT_F box = R(x, y, x + w, y + 28);
    fill(box, s.th.card);
    outline(box, s.th.line);
    float cw = (w - 4) / n;
    for (int i = 0; i < n; i++) {
        D2D1_RECT_F c = R(x + 2 + i * cw, y + 2, x + 2 + (i + 1) * cw, y + 26);
        if (i == sel)
            fill(c, s.th.accent, 4);
        else if (s.hover == base + i)
            fill(c, s.th.hover, 4);
        text(labels[i], c, s.f_label, i == sel ? s.th.on_accent : s.th.sub, DWRITE_TEXT_ALIGNMENT_CENTER);
        hit(c, base + i);
        seg_label(base, labels[i], i == sel);
        if (i == sel)
            mark_sel();
    }
}

void slider(float x, float y, float w, const WCHAR *label, const WCHAR *value, float t, int id, int slot)
{
    text(label, R(x, y, x + w, y + 18), s.f_small, s.th.sub);
    text(value, R(x, y, x + w, y + 18), s.f_label, s.th.text, DWRITE_TEXT_ALIGNMENT_TRAILING);
    float ty = y + 28;
    D2D1_RECT_F track = R(x + 6, ty - 2, x + w - 6, ty + 2);
    s.slider[slot] = track;
    fill(track, s.th.line, 2);
    float kx = track.left + (track.right - track.left) * clampf(t, 0, 1);
    fill(R(track.left, ty - 2, kx, ty + 2), s.th.accent, 2);
    bool active = s.hover == id || s.drag == id;
    dot(kx, ty, active ? 7.0f : 6.0f, s.th.knob);
    color(s.th.line);
    D2D1_ELLIPSE e = {D2D1::Point2F(kx, ty), active ? 7.0f : 6.0f, active ? 7.0f : 6.0f};
    s.rt->DrawEllipse(e, s.brush, 1.0f);
    hit(R(x, y + 18, x + w, y + 38), id);
    hit_label(RB_SLIDER, label);
    label_copy(s.hits[s.nhits - 1].value, value, 48);
}

/* ---- thumbnails -------------------------------------------------------- */

void drop_thumb(Thumb &t)
{
    RELEASE(t.brush);
    RELEASE(t.bmp);
    t.tried = false;
}

void drop_thumbs()
{
    for (int i = 0; i < s.nthumbs; i++)
        drop_thumb(s.thumbs[i]);
    for (int i = 0; i < s.steam_n; i++)
        drop_thumb(s.steam[i]->pic);
    for (int i = 0; i < GALLERY_MAX; i++) {
        RELEASE(s.gview[i].brush);
        RELEASE(s.gview[i].bmp);
        s.gview[i].tried = false;
    }
}

Thumb *thumb_for(const WCHAR *id)
{
    for (int i = 0; i < s.nthumbs; i++)
        if (str_ieq(s.thumbs[i].id, id))
            return &s.thumbs[i];
    if (s.nthumbs >= (int)(sizeof s.thumbs / sizeof s.thumbs[0]))
        return nullptr;
    Thumb *t = &s.thumbs[s.nthumbs++];
    str_copy(t->id, id, MAX_PATH);
    return t;
}

/* Explorer's own thumbnail (cached by Windows) for videos and images. */
ID2D1Bitmap *shell_thumb(const WCHAR *path)
{
    IShellItemImageFactory *f = nullptr;
    HBITMAP hb = nullptr;
    ID2D1Bitmap *bmp = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&f)))) {
        SIZE size = {(LONG)THUMB_W, (LONG)THUMB_H};
        f->GetImage(size, SIIGBF_BIGGERSIZEOK, &hb);
        f->Release();
    }
    if (!hb)
        return nullptr;
    IWICImagingFactory *wic = nullptr;
    IWICBitmap *wb = nullptr;
    IWICFormatConverter *conv = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        SUCCEEDED(wic->CreateBitmapFromHBITMAP(hb, nullptr, WICBitmapIgnoreAlpha, &wb)) &&
        SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(wb, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom)))
        s.rt->CreateBitmapFromWicBitmap(conv, nullptr, &bmp);
    RELEASE(conv);
    RELEASE(wb);
    RELEASE(wic);
    DeleteObject(hb);
    return bmp;
}

/* Shaders are rendered by the real engine code, offscreen. */
ID2D1Bitmap *render_thumb(const WCHAR *id)
{
    ID2D1Bitmap *bmp = nullptr;
    BYTE *px = (BYTE *)mem_alloc((SIZE_T)THUMB_W * THUMB_H * 4);
    source_model(nullptr, FALSE, 0);
    if (px && preview_begin() && preview_render(id, THUMB_W, THUMB_H, preview_time(id, 9.0), px)) {
        D2D1_BITMAP_PROPERTIES p = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        s.rt->CreateBitmap(D2D1::SizeU(THUMB_W, THUMB_H), px, THUMB_W * 4, p, &bmp);
    }
    mem_free(px);
    return bmp;
}

/* Makes the picture of wallpaper id. */
void make_thumb(Thumb *t, const WCHAR *id)
{
    Kind k = kind_of(id);
    t->tried = true;
    if (KIND_IN_HELPER(k)) { /* the package's preview picture, if it has one */
        static WCHAR pic[MAX_PATH];
        t->bmp = shell_thumb(web_preview_image(id, pic) ? pic : id);
    } else {
        t->bmp = (k == KIND_SHADER || k == KIND_CUSTOM_SHADER || k == KIND_MODEL) ? render_thumb(id) : shell_thumb(id);
    }
    if (t->bmp)
        s.rt->CreateBitmapBrush(t->bmp,
                                D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                                &t->brush);
}

/* Builds one missing thumbnail per message so the window stays responsive. */
void build_next_thumb()
{
    s.thumb_posted = false;
    if (!s.rt)
        return;
    for (UINT i = 0; i < item_count(); i++) {
        Thumb *t = thumb_for(item_id(i));
        if (!t || t->tried)
            continue;
        make_thumb(t, t->id);
        invalidate();
        PostMessageW(s.hwnd, WM_APP_THUMB, 0, 0);
        s.thumb_posted = true;
        return;
    }
    if (s.view_shown)
        invalidate(); /* a model's preview waited for these */
    else
        preview_end(); /* all done: free the GPU device until needed again */
}

void draw_thumb(Thumb *t, D2D1_RECT_F r)
{
    D2D1_SIZE_F bs = t->bmp->GetSize();
    float rw = r.right - r.left, rh = r.bottom - r.top;
    float sc = rw / bs.width > rh / bs.height ? rw / bs.width : rh / bs.height; /* cover */
    float ox = r.left + (rw - bs.width * sc) / 2, oy = r.top + (rh - bs.height * sc) / 2;
    t->brush->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc) * D2D1::Matrix3x2F::Translation(ox, oy));
    D2D1_ROUNDED_RECT rr = {r, 4, 4};
    s.rt->FillRoundedRectangle(rr, t->brush);
}

/* ---- panes ------------------------------------------------------------- */

void draw_filters()
{
    float x = PADG, y = 12;
    bool steam = s.steam_dirs > 0;
    float pad = steam && s.tab == 0 && s.nscreens >= 2 ? 12.0f : 20.0f; /* room for the screen button too */
    for (int i = 0; i < FILTERS; i++) {
        if (i == STEAM && !steam)
            continue;
        float w = text_width(kFilters[i], s.f_small) + pad;
        D2D1_RECT_F r = R(x, y, x + w, y + 24);
        bool sel = s.filter == i;
        if (sel) {
            fill(r, s.th.card);
            outline(r, s.th.line);
        } else if (s.hover == ID_FILTER + i) {
            fill(r, s.th.hover);
        }
        text(kFilters[i], r, s.f_small, sel ? s.th.text : s.th.sub, DWRITE_TEXT_ALIGNMENT_CENTER);
        hit(r, ID_FILTER + i);
        hit_label(RB_TAB, kFilters[i], nullptr, sel);
        if (sel)
            mark_sel();
        x += w + 4;
    }
    /* With two or more screens: which one a card click is for. */
    if (s.tab == 0 && s.nscreens >= 2) {
        WCHAR label[16];
        if (s.screen)
            wsprintfW(label, L"%d", s.screen);
        else
            str_copy(label, L"All", 16);
        float w = 14 + 6 + text_width(label, s.f_small) + 6 + 12 + 16;
        D2D1_RECT_F r = R(LEFT_W - PADG - w, y, LEFT_W - PADG, y + 24);
        fill(r, s.screen ? s.th.card : (s.hover == ID_SCREENS ? s.th.hover : s.th.bg));
        outline(r, s.th.line);
        text(L"\xE7F4", R(r.left + 8, r.top, r.left + 22, r.bottom), s.f_icon_s, s.th.sub); /* monitor */
        text(label, R(r.left + 28, r.top, r.right - 20, r.bottom), s.f_small, s.screen ? s.th.text : s.th.sub);
        text(L"\xE70D", R(r.right - 20, r.top, r.right - 6, r.bottom), s.f_icon_s, s.th.faint); /* chevron */
        hit(r, ID_SCREENS);
        WCHAR say[32];
        wsprintfW(say, s.screen ? L"screen %d" : L"all screens", s.screen);
        hit_label(RB_BUTTON, L"Wallpaper for", say);
    }
    line(0, BAR - 0.5f, LEFT_W, BAR - 0.5f, s.th.line);
}

/* ---- community gallery ------------------------------------------------- */

void para(const WCHAR *t, D2D1_RECT_F r, D2D1_COLOR_F c);
void apply(bool start);

/* Worker: downloads the list, hands a copy to the window, then fetches the
   previews one by one. */
DWORD WINAPI gallery_thread(LPVOID param)
{
    HWND hwnd = (HWND)param;
    GalleryItem *items = (GalleryItem *)mem_alloc(sizeof(GalleryItem) * GALLERY_MAX);
    int n = items ? gallery_fetch(items, GALLERY_MAX) : -1;
    SendMessageW(hwnd, WM_APP_GINDEX, (WPARAM)n, (LPARAM)items); /* waits while the window copies it */
    for (int i = 0; i < n; i++)
        PostMessageW(hwnd, WM_APP_GPREVIEW, (WPARAM)i, gallery_preview(&items[i]));
    mem_free(items);
    return 0;
}

struct InstallJob {
    HWND hwnd;
    int index;
    GalleryItem item;
};

DWORD WINAPI install_thread(LPVOID param)
{
    InstallJob *job = (InstallJob *)param;
    BOOL ok = gallery_install(&job->item);
    PostMessageW(job->hwnd, WM_APP_GINSTALL, (WPARAM)job->index, ok);
    mem_free(job);
    return 0;
}

/* ---- "Check now" for a new version (update.h) ---- */

DWORD WINAPI update_thread(LPVOID param)
{
    PostMessageW((HWND)param, WM_APP_UPDATE, (WPARAM)update_check(), 0);
    return 0;
}

void check_update()
{
    if (s.ucheck == 1)
        return;
    HANDLE t = CreateThread(nullptr, 64 * 1024, update_thread, s.hwnd, 0, nullptr);
    if (!t)
        return;
    CloseHandle(t);
    s.ucheck = 1;
    invalidate();
}

void uia_say(const WCHAR *t);

void update_checked(UpdateResult r)
{
    WCHAR said[64];
    s.ucheck = r == UPDATE_FAILED ? 3 : 2;
    if (!update_available(s.update))
        s.update[0] = 0;
    if (s.update[0]) {
        update_told(); /* seen here: the tray needn't say it again */
        wsprintfW(said, L"Version %s is out", s.update);
    } else {
        str_copy(said, r == UPDATE_FAILED ? L"Couldn't reach GitHub to check" : L"You have the latest version", 64);
    }
    uia_say(said);
    invalidate();
}

void gallery_load()
{
    if (s.gstate == 1)
        return;
    s.gstate = 1;
    HANDLE t = CreateThread(nullptr, 64 * 1024, gallery_thread, s.hwnd, 0, nullptr);
    if (t)
        CloseHandle(t);
    else
        s.gstate = 3;
    invalidate();
}

/* Click on a gallery card: download it (unless it already is), then use it. */
void gallery_pick(int i)
{
    if (i < 0 || i >= s.gcount || s.ginstalling >= 0)
        return;
    InstallJob *job = (InstallJob *)mem_alloc(sizeof(InstallJob));
    if (!job)
        return;
    job->hwnd = s.hwnd;
    job->index = i;
    job->item = s.gitems[i];
    s.ginstalling = i;
    s.gview[i].failed = false;
    HANDLE t = CreateThread(nullptr, 64 * 1024, install_thread, job, 0, nullptr);
    if (t) {
        CloseHandle(t);
    } else {
        mem_free(job);
        s.ginstalling = -1;
    }
    invalidate();
}

void lock_changed();

void library_full()
{
    MessageBoxW(s.hwnd, L"Your library is full. Remove a wallpaper you don't use, then try again.", L"livewall",
                MB_ICONINFORMATION);
}

void gallery_installed(int i, bool ok)
{
    s.ginstalling = -1;
    if (i < 0 || i >= s.gcount)
        return;
    WCHAR path[MAX_PATH];
    gallery_local_path(&s.gitems[i], path);
    log_line(L"gallery: %s %s", s.gitems[i].id, ok ? L"installed" : L"could not be downloaded or did not match");
    if (!ok) {
        s.gview[i].failed = true;
        invalidate();
        return;
    }
    bool have = false;
    for (UINT k = 0; k < cfg.lib_count; k++)
        if (str_ieq(cfg.lib[k], path))
            have = true;
    if (!have && !lib_add(&cfg, path)) {
        library_full();
        return;
    }
    /* A thumbnail tried before the file was here (say, the config already
       named it) failed and would never be tried again: build it afresh. */
    for (int k = 0; k < s.nthumbs; k++)
        if (str_ieq(s.thumbs[k].id, path)) {
            RELEASE(s.thumbs[k].brush);
            RELEASE(s.thumbs[k].bmp);
            s.thumbs[k].tried = false;
        }
    if (s.tab == 1) {
        str_copy(cfg.lock, path, MAX_PATH);
        lock_changed();
    } else {
        set_desk_wall(path);
        apply(true);
    }
}

/* A file that is part of livewall.exe (livewall.rc). */
bool own_stream(IWICImagingFactory *wic, const WCHAR *name, IWICStream **st)
{
    HRSRC res = FindResourceW(nullptr, name, MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    return mem && SUCCEEDED(wic->CreateStream(st)) &&
           SUCCEEDED((*st)->InitializeFromMemory((BYTE *)LockResource(mem), SizeofResource(nullptr, res)));
}

/* A checked preview picture, or one that comes with livewall (path NULL, its name), as a Direct2D bitmap. */
ID2D1Bitmap *load_png(const WCHAR *path, const WCHAR *own = nullptr)
{
    IWICStream *st = nullptr;
    IWICImagingFactory *wic = nullptr;
    IWICBitmapDecoder *dec = nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICFormatConverter *conv = nullptr;
    ID2D1Bitmap *bmp = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        (path ? SUCCEEDED(wic->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))
              : own_stream(wic, own, &st) && SUCCEEDED(wic->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnDemand, &dec))) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom)))
        s.rt->CreateBitmapFromWicBitmap(conv, nullptr, &bmp);
    RELEASE(conv);
    RELEASE(frame);
    RELEASE(dec);
    RELEASE(st);
    RELEASE(wic);
    return bmp;
}

const WCHAR *gallery_kind(const GalleryItem &g)
{
    return str_ieq(g.ext, L".hlsl") ? L"Animated" : str_ieq(g.ext, L".mp4") ? L"Video" : str_ieq(g.ext, L".gif") ? L"GIF" : L"Picture";
}

void draw_scrollbar();

void draw_community()
{
    float cw = (LEFT_W - PADG * 2 - GAP * (COLS - 1)) / COLS;
    float thumb_h = (cw - 12) * 10 / 16;
    float ch = 6 + thumb_h + 42;
    D2D1_RECT_F g = s.grid;

    if (s.gstate == 0)
        gallery_load();
    if (s.gstate != 2) {
        float cy = (g.top + g.bottom) / 2;
        para(s.gstate == 3   ? L"Couldn't reach the gallery. Check your internet connection and try again."
             : s.gstate == 4 ? L"The gallery's list doesn't carry the right signature, so nothing from it is shown. "
                               L"Please try again later."
                             : L"Loading the gallery\x2026",
             R(g.left + 60, cy - 40, g.right - 60, cy), s.th.sub);
        if (s.gstate >= 3)
            button(R((g.left + g.right) / 2 - 60, cy + 4, (g.left + g.right) / 2 + 60, cy + 34), L"\xE72C", L"Try again",
                   ID_GRETRY, false);
        return;
    }

    UINT tiles = (UINT)s.gcount + 1; /* + "share your own" */
    s.tile_n = 0;
    s.tile_cur = -1;
    for (int k = 0; k < s.gcount; k++)
        s.tile_id[s.tile_n++] = ID_GCARD + k;
    s.tile_id[s.tile_n++] = ID_GSHARE;
    s.tile_ch = ch;
    UINT rows = (tiles + COLS - 1) / COLS;
    const float hint_h = 40; /* the line under the cards */
    float content = PADG + rows * ch + (rows - 1) * GAP + GAP + hint_h + PADG;
    s.scroll_max = content - (g.bottom - g.top);
    if (s.scroll_max < 0)
        s.scroll_max = 0;
    s.scroll = clampf(s.scroll, 0, s.scroll_max);

    /* Art taken from games can't be shared in the gallery (it belongs to the
       game makers; fan art people made themselves can), but anyone can use it
       on their own PC. */
    float hy = g.top + PADG + rows * (ch + GAP) - s.scroll;
    if (hy >= g.top && hy + hint_h <= g.bottom)
        para(L"Want a wallpaper from a game or film you love? Drop its video, GIF or picture onto this window "
             L"to use it on your own PC.",
             R(PADG, hy, g.right - PADG, hy + hint_h), s.th.faint);

    for (UINT k = 0; k < tiles; k++) {
        float x = PADG + (k % COLS) * (cw + GAP);
        float y = g.top + PADG + (k / COLS) * (ch + GAP) - s.scroll;
        if (y + ch < g.top || y > g.bottom)
            continue;
        D2D1_RECT_F card = R(x, y, x + cw, y + ch);
        D2D1_RECT_F clip = R(card.left, card.top > g.top ? card.top : g.top, card.right,
                             card.bottom < g.bottom ? card.bottom : g.bottom);

        if (k == (UINT)s.gcount) { /* share tile */
            bool hov = s.hover == ID_GSHARE;
            fill(card, hov ? s.th.hover : alpha(s.th.card, 0.5f), 7);
            outline(card, hov ? s.th.sub : s.th.line, 7, 1, s.dash);
            float cy = y + ch / 2;
            text(L"\xE72D", R(x, cy - 30, x + cw, cy - 8), s.f_icon, s.th.sub, DWRITE_TEXT_ALIGNMENT_CENTER);
            text(L"Share your own", R(x, cy - 6, x + cw, cy + 12), s.f_small, s.th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
            text(L"how to add yours", R(x + 4, cy + 12, x + cw - 4, cy + 28), s.f_small, s.th.faint,
                 DWRITE_TEXT_ALIGNMENT_CENTER);
            hit(clip, ID_GSHARE);
            hit_label(RB_BUTTON, L"Share your own", L"how to add yours");
            continue;
        }

        int i = (int)k;
        const GalleryItem &gi = s.gitems[i];
        WCHAR path[MAX_PATH];
        gallery_local_path(&gi, path);
        bool sel = str_ieq(path, shown_id());
        bool hov = s.hover == ID_GCARD + i;
        bool busy = s.ginstalling == i;

        fill(card, hov || sel ? s.th.card : alpha(s.th.card, 0.6f), 7);
        if (sel) {
            outline(R(card.left - 2, card.top - 2, card.right + 2, card.bottom + 2), alpha(s.th.accent, 0.35f), 9, 2);
            outline(card, s.th.accent, 7, 1.5f);
        } else {
            outline(card, hov ? s.th.sub : s.th.line, 7);
        }

        D2D1_RECT_F tr = R(x + 6, y + 6, x + cw - 6, y + 6 + thumb_h);
        auto &v = s.gview[i];
        if (v.ready && !v.tried) {
            v.tried = true;
            WCHAR png[MAX_PATH];
            gallery_preview_path(&gi, png);
            v.bmp = load_png(png);
            if (v.bmp)
                s.rt->CreateBitmapBrush(v.bmp,
                                        D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                                                    D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                                        &v.brush);
        }
        if (v.brush) {
            Thumb t;
            t.bmp = v.bmp;
            t.brush = v.brush;
            draw_thumb(&t, tr);
        } else {
            fill(tr, s.th.blank, 4);
        }
        if (busy) {
            fill(tr, s.th.scrim, 4);
            text(L"Downloading\x2026", tr, s.f_small, s.th.on_scrim, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        if (sel)
            dot(tr.right - 9, tr.top + 9, 4, s.th.ok);

        float ty = tr.bottom + 3;
        const WCHAR *kind = gallery_kind(gi);
        float tw = text_width(kind, s.f_label);
        text(kind, R(x + cw - 86, ty, x + cw - 8, ty + 20), s.f_label, s.th.faint, DWRITE_TEXT_ALIGNMENT_TRAILING);
        text(gi.name, R(x + 8, ty, x + cw - 14 - tw, ty + 20), s.f_small, sel || hov ? s.th.text : s.th.sub);
        WCHAR by[64];
        if (v.failed)
            str_copy(by, L"Download failed: click to try again", 64);
        else
            wsprintfW(by, L"by %s", gi.author);
        float lw = 0;
        if (gi.likes && !v.failed) { /* likes, right-aligned */
            WCHAR lk[24];
            wsprintfW(lk, L"\x2665 %u", gi.likes);
            lw = text_width(lk, s.f_small) + 6;
            text(lk, R(x + cw - 8 - lw, ty + 18, x + cw - 8, ty + 36), s.f_small, s.th.faint,
                 DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        text(by, R(x + 8, ty + 18, x + cw - 8 - lw, ty + 36), s.f_small, v.failed ? s.th.bad : s.th.faint);
        hit(clip, ID_GCARD + i);
        hit_label(RB_ITEM, gi.name, busy ? L"downloading" : by, sel);
    }

    draw_scrollbar();
}

/* The scrollbar of the grid, thin. */
void draw_scrollbar()
{
    if (s.scroll_max <= 0)
        return;
    float vh = s.grid.bottom - s.grid.top;
    float bar_h = vh * vh / (vh + s.scroll_max);
    if (bar_h < 24)
        bar_h = 24; /* a long list: still big enough to see */
    float by = s.grid.top + (vh - bar_h) * (s.scroll / s.scroll_max);
    fill(R(LEFT_W - 6, by + 2, LEFT_W - 3, by + bar_h - 2), s.th.line, 1.5f);
}

/* The card of a wallpaper: its picture, name and kind. Returns where the
   picture is. picking: the "Change wallpaper" panel is open, clicks add or
   remove it from its list. */
D2D1_RECT_F draw_card(D2D1_RECT_F card, D2D1_RECT_F clip, float thumb_h, int id, const WCHAR *wall, const WCHAR *label,
                      const WCHAR *glyph, Thumb *t, bool sel, bool hov, bool picking)
{
    float x = card.left, cw = card.right - card.left;
    fill(card, hov || sel ? s.th.card : alpha(s.th.card, 0.6f), 7);
    if (sel) {
        outline(R(card.left - 2, card.top - 2, card.right + 2, card.bottom + 2), alpha(s.th.accent, 0.35f), 9, 2);
        outline(card, s.th.accent, 7, 1.5f);
    } else {
        outline(card, hov ? s.th.sub : s.th.line, 7);
    }

    D2D1_RECT_F tr = R(x + 6, card.top + 6, x + cw - 6, card.top + 6 + thumb_h);
    if (t && t->brush) {
        draw_thumb(t, tr);
    } else {
        fill(tr, s.th.blank, 4);
        text(glyph, tr, s.f_icon, s.th.faint, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (sel)
        dot(tr.right - 9, tr.top + 9, 4, s.th.ok);
    bool listed = picking && rot_index(&cfg, wall) >= 0;
    if (listed) {
        D2D1_RECT_F cr = R(tr.left + 5, tr.top + 5, tr.left + 25, tr.top + 25);
        fill(cr, s.th.accent, 10);
        text(L"\xE73E", cr, s.f_icon_s, s.th.hc ? s.th.on_accent : rgb(0xFFFFFF), DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    float ty = tr.bottom + 4;
    text(label, R(x + cw - 86, ty, x + cw - 8, ty + 22), s.f_label, s.th.faint, DWRITE_TEXT_ALIGNMENT_TRAILING);
    float tw = text_width(label, s.f_label);
    text(wall_name(wall), R(x + 8, ty, x + cw - 14 - tw, ty + 22), s.f_small, sel || hov ? s.th.text : s.th.sub);
    hit(clip, id);
    /* "Dunes, shader", and in the Change wallpaper panel whether it is in the list */
    WCHAR kind[24], say[48];
    label_copy(kind, label, 24);
    CharLowerW(kind);
    if (picking)
        wsprintfW(say, listed ? L"%s, in the list" : L"%s, not in the list", kind);
    else
        str_copy(say, kind, 48);
    hit_label(RB_ITEM, wall_name(wall), say, sel);
    return tr;
}

/* ---- the Steam page ----------------------------------------------------- */

void steam_post()
{
    if (!s.steam_posted)
        s.steam_posted = PostMessageW(s.hwnd, WM_APP_STEAM, 0, 0) != FALSE;
}

/* Reads the names in Steam's folders: new ones are looked into later, a few
   at a time (steam_step), and those that are gone leave the page. */
void steam_scan()
{
    static WCHAR pat[MAX_PATH];
    UINT64 focus = s.focus >= ID_STEAM && s.focus < ID_STEAM + s.steam_n ? s.steam[s.focus - ID_STEAM]->num : 0;
    for (int i = 0; i < s.steam_n; i++)
        s.steam[i]->seen = false;
    for (int d = 0; d < s.steam_dirs; d++) {
        WIN32_FIND_DATAW fd;
        str_copy(pat, s.steam_dir[d], MAX_PATH);
        str_cat(pat, L"\\*", MAX_PATH);
        HANDLE f = FindFirstFileW(pat, &fd);
        if (f == INVALID_HANDLE_VALUE)
            continue;
        do {
            UINT64 num = 0;
            const WCHAR *c = fd.cFileName;
            for (; *c >= '0' && *c <= '9'; c++)
                num = num * 10 + (UINT)(*c - '0');
            if (*c || !num || !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                continue;
            int k = 0;
            while (k < s.steam_n && s.steam[k]->num != num)
                k++;
            if (k == s.steam_n) {
                SteamItem *it = s.steam_n < STEAM_MAX ? (SteamItem *)mem_alloc(sizeof(SteamItem)) : nullptr;
                if (!it)
                    break;
                it->num = num;
                it->made = fd.ftCreationTime;
                s.steam[s.steam_n++] = it;
            } else if (s.steam[k]->state == SteamItem::CANT) {
                s.steam[k]->state = SteamItem::NEW; /* perhaps it was still being downloaded */
            }
            SteamItem *at = s.steam[k];
            if (at->seen) /* on two drives: the first one counts */
                continue;
            if (at->dir != d) { /* Steam moved it to another drive */
                at->dir = d;
                at->state = SteamItem::NEW;
                drop_thumb(at->pic);
            }
            at->seen = true;
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    int n = 0;
    for (int i = 0; i < s.steam_n; i++) {
        if (s.steam[i]->seen) {
            s.steam[n++] = s.steam[i];
        } else {
            drop_thumb(s.steam[i]->pic);
            mem_free(s.steam[i]);
        }
    }
    s.steam_n = n;
    for (int gap = n / 2; gap > 0; gap /= 2) /* newest first */
        for (int i = gap; i < n; i++) {
            SteamItem *it = s.steam[i];
            int k = i;
            for (; k >= gap && CompareFileTime(&s.steam[k - gap]->made, &it->made) < 0; k -= gap)
                s.steam[k] = s.steam[k - gap];
            s.steam[k] = it;
        }
    for (int i = 0; focus && i < n; i++)
        if (s.steam[i]->num == focus)
            s.focus = ID_STEAM + i;
    steam_post();
    invalidate();
}

/* Reads the folders again if Steam has added or removed something. */
void steam_check()
{
    bool changed = false;
    for (int d = 0; d < s.steam_dirs; d++) {
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (GetFileAttributesExW(s.steam_dir[d], GetFileExInfoStandard, &a) &&
            CompareFileTime(&a.ftLastWriteTime, &s.steam_time[d]) != 0) {
            s.steam_time[d] = a.ftLastWriteTime;
            changed = true;
        }
    }
    if (changed)
        s.steam_again = 5;
    if (changed || (s.steam_again && !--s.steam_again))
        steam_scan();
}

/* Is Wallpaper Engine's folder there? Decides whether the page is offered. */
void steam_find()
{
    static WCHAR was[8][MAX_PATH];
    int n = s.steam_dirs;
    bool same;
    memcpy(was, s.steam_dir, sizeof was);
    s.steam_dirs = import_workshop_dirs(s.steam_dir, 8);
    same = n == s.steam_dirs;
    for (int d = 0; same && d < n; d++)
        same = str_ieq(was[d], s.steam_dir[d]) != FALSE;
    if (!same)
        memset(s.steam_time, 0, sizeof s.steam_time);
    if (!s.steam_dirs && s.filter == STEAM)
        s.filter = 0;
    if (s.filter == STEAM)
        steam_check();
}

/* A little of the page's work per message, so the window stays responsive:
   what the new folders hold, then the pictures of the cards in view. */
void steam_step()
{
    static WCHAR dir[MAX_PATH], num[24], why[200];
    DWORD t0 = GetTickCount();
    bool more = false, drawn = false;
    s.steam_posted = false;
    if (s.filter != STEAM)
        return;
    for (int i = 0; i < s.steam_n && !more; i++) {
        SteamItem *it = s.steam[i];
        if (it->state != SteamItem::NEW)
            continue;
        int k = 23;
        num[k] = 0;
        for (UINT64 v = it->num; v; v /= 10)
            num[--k] = (WCHAR)('0' + v % 10);
        str_copy(dir, s.steam_dir[it->dir], MAX_PATH);
        str_cat(dir, L"\\", MAX_PATH);
        str_cat(dir, num + k, MAX_PATH);
        it->state = import_resolve(dir, it->file, why, 200) == IMPORT_OK ? SteamItem::OK : SteamItem::CANT;
        drawn = true;
        more = GetTickCount() - t0 > 15;
    }
    for (int i = 0; i < s.steam_n && !more && s.rt; i++)
        if (s.steam[i]->want) {
            s.steam[i]->want = false;
            make_thumb(&s.steam[i]->pic, s.steam[i]->file);
            drawn = true;
            more = GetTickCount() - t0 > 15;
        }
    if (more)
        steam_post();
    if (drawn)
        invalidate();
}

void draw_steam()
{
    float cw = (LEFT_W - PADG * 2 - GAP * (COLS - 1)) / COLS;
    float thumb_h = (cw - 12) * 10 / 16;
    float ch = 6 + thumb_h + 30;
    D2D1_RECT_F g = s.grid;
    int cant = 0, looking = 0;

    s.tile_n = 0;
    s.tile_cur = -1;
    s.tile_ch = ch;
    for (int i = 0; i < s.steam_n; i++) {
        SteamItem *it = s.steam[i];
        cant += it->state == SteamItem::CANT;
        looking += it->state == SteamItem::NEW;
        if (it->state != SteamItem::OK)
            continue;
        if (str_ieq(it->file, shown_id()))
            s.tile_cur = s.tile_n;
        s.tile_id[s.tile_n++] = ID_STEAM + i;
    }
    int tiles = s.tile_n;
    if (!tiles) {
        s.scroll = s.scroll_max = 0;
        float cy = (g.top + g.bottom) / 2;
        para(looking ? L"Looking through your Steam wallpapers\x2026"
             : cant  ? L"None of your Steam wallpapers is of a kind livewall can show. It shows videos, pictures, web pages "
                       L"and scenes, not programs."
                     : L"Nothing here yet. Subscribe to a wallpaper in Wallpaper Engine's Workshop on Steam, and it shows "
                       L"up here once Steam has downloaded it.",
             R(g.left + 60, cy - 40, g.right - 60, cy + 20), s.th.sub);
        return;
    }

    int rows = (tiles + COLS - 1) / COLS;
    const float hint_h = 40; /* the line under the cards */
    float view = g.bottom - g.top;
    float content = PADG + rows * (ch + GAP) + hint_h + PADG;
    s.scroll_max = content > view ? content - view : 0;
    s.scroll = clampf(s.scroll, 0, s.scroll_max);

    float hy = g.top + PADG + rows * (ch + GAP) - s.scroll;
    if (hy >= g.top && hy + hint_h <= g.bottom) {
        WCHAR more[200];
        str_copy(more, L"From Wallpaper Engine's Workshop on Steam. New ones you subscribe to show up here by themselves.", 200);
        if (cant)
            wsprintfW(more + str_len(more), cant == 1 ? L" %d can't be shown here." : L" %d more can't be shown here.", cant);
        para(more, R(PADG, hy, g.right - PADG, hy + hint_h), s.th.faint);
    }

    bool picking = s.rot && s.tab == 0, missing = false;
    for (int k = 0; k < tiles; k++) {
        int id = s.tile_id[k];
        SteamItem *it = s.steam[id - ID_STEAM];
        float x = PADG + (k % COLS) * (cw + GAP);
        float y = g.top + PADG + (k / COLS) * (ch + GAP) - s.scroll;
        if (y + ch < g.top || y > g.bottom) {
            it->want = false;
            if (it->pic.tried && (y + ch < g.top - 2 * view || y > g.bottom + 2 * view))
                drop_thumb(it->pic); /* far away: hundreds of pictures would take a lot of memory */
            continue;
        }
        D2D1_RECT_F card = R(x, y, x + cw, y + ch);
        D2D1_RECT_F clip = R(card.left, card.top > g.top ? card.top : g.top, card.right,
                             card.bottom < g.bottom ? card.bottom : g.bottom);
        if (!it->pic.tried)
            it->want = missing = true;
        draw_card(card, clip, thumb_h, id, it->file, type_label(it->file), kind_glyph(it->file), &it->pic, k == s.tile_cur,
                  s.hover == id, picking);
    }
    if (missing)
        steam_post();
    draw_scrollbar();
}

void draw_grid()
{
    s.grid = R(0, BAR, LEFT_W, H - FOOT);
    if (s.filter == COMMUNITY || s.filter == STEAM) {
        s.rt->PushAxisAlignedClip(s.grid, D2D1_ANTIALIAS_MODE_ALIASED);
        if (s.filter == STEAM)
            draw_steam();
        else
            draw_community();
        s.rt->PopAxisAlignedClip();
        return;
    }
    float cw = (LEFT_W - PADG * 2 - GAP * (COLS - 1)) / COLS;
    float thumb_h = (cw - 12) * 10 / 16;
    float ch = 6 + thumb_h + 30;
    int cur = current_index();

    /* Visible items plus the "add" tile: the last one, but the first among the models. */
    UINT order[LIB_MAX + 16];
    UINT n = 0;
    for (UINT i = 0; i < item_count(); i++)
        if (passes_filter(i))
            order[n++] = i;
    UINT tiles = n + 1, before = s.filter == MODELS ? 1 : 0, add_at = before ? 0 : n;
    s.tile_n = 0;
    s.tile_cur = -1;
    if (before)
        s.tile_id[s.tile_n++] = ID_ADD;
    for (UINT k = 0; k < n && k + 2 < sizeof s.tile_id / sizeof s.tile_id[0]; k++) {
        if ((int)order[k] == cur)
            s.tile_cur = s.tile_n;
        s.tile_id[s.tile_n++] = ID_CARD + (int)order[k];
    }
    if (!before) {
        s.tile_id[s.tile_n++] = ID_ADD;
        s.tile_id[s.tile_n++] = ID_ADD_DIR; /* a model is one file */
    }
    s.tile_ch = ch;
    UINT rows = (tiles + COLS - 1) / COLS;
    float content = PADG + rows * ch + (rows - 1) * GAP + PADG;
    s.scroll_max = content - (s.grid.bottom - s.grid.top);
    if (s.scroll_max < 0)
        s.scroll_max = 0;
    s.scroll = clampf(s.scroll, 0, s.scroll_max);

    s.rt->PushAxisAlignedClip(s.grid, D2D1_ANTIALIAS_MODE_ALIASED);
    bool missing = false;
    for (UINT k = 0; k < tiles; k++) {
        float x = PADG + (k % COLS) * (cw + GAP);
        float y = s.grid.top + PADG + (k / COLS) * (ch + GAP) - s.scroll;
        if (y + ch < s.grid.top || y > s.grid.bottom)
            continue;
        D2D1_RECT_F card = R(x, y, x + cw, y + ch);
        D2D1_RECT_F clip = R(card.left, card.top > s.grid.top ? card.top : s.grid.top, card.right,
                             card.bottom < s.grid.bottom ? card.bottom : s.grid.bottom);

        if (k == add_at) { /* add tile */
            bool hov = s.hover == ID_ADD, model = s.filter == MODELS;
            const WCHAR *add = model ? L"Import 3D model" : L"Add wallpaper";
            fill(card, hov ? s.th.hover : alpha(s.th.card, 0.5f), 7);
            outline(card, hov ? s.th.sub : s.th.line, 7, 1, s.dash);
            float cy = y + ch / 2;
            text(L"\xE710", R(x, cy - 30, x + cw, cy - 8), s.f_icon, s.th.sub, DWRITE_TEXT_ALIGNMENT_CENTER);
            text(add, R(x, cy - 6, x + cw, cy + 12), s.f_small, s.th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
            text(model ? L"or drop .glb files here" : L"or drop files or folders here", R(x + 4, cy + 12, x + cw - 4, cy + 28), s.f_small, s.th.faint,
                 DWRITE_TEXT_ALIGNMENT_CENTER);
            hit(clip, ID_ADD);
            hit_label(RB_BUTTON, add);
            if (!model) { /* a wallpaper's folder (Wallpaper Engine, Lively): Windows' file dialog can't pick both */
                const WCHAR *label = L"Choose a folder\x2026";
                float lw = text_width(label, s.f_small);
                D2D1_RECT_F r = R(x + (cw - lw) / 2 - 6, cy + 32, x + (cw + lw) / 2 + 6, cy + 52);
                if (r.top >= clip.top && r.bottom <= clip.bottom) {
                    if (s.hover == ID_ADD_DIR)
                        fill(r, s.th.hover, 4);
                    text(label, r, s.f_small, s.th.link, DWRITE_TEXT_ALIGNMENT_CENTER);
                    hit(r, ID_ADD_DIR);
                    hit_label(RB_BUTTON, L"Add a wallpaper's folder");
                }
            }
            continue;
        }

        UINT i = order[k - before];
        bool sel = (int)i == cur;
        bool lib = i >= g_builtin_count;
        int rid = lib ? ID_REMOVE + (int)(i - g_builtin_count) : -1;
        bool hov = s.hover == ID_CARD + (int)i || (lib && s.hover == rid);

        Thumb *t = thumb_for(item_id(i));
        if (t && !t->tried)
            missing = true;
        bool picking = s.rot && s.tab == 0; /* the "Change wallpaper" panel: clicks add or remove */
        D2D1_RECT_F tr = draw_card(card, clip, thumb_h, ID_CARD + (int)i, item_id(i), type_label(i), kind_glyph(i), t, sel, hov,
                                   picking);

        if (lib && hov && !picking) { /* remove button on hover */
            D2D1_RECT_F xr = R(tr.left + 5, tr.top + 5, tr.left + 25, tr.top + 25);
            fill(xr, s.hover == rid ? s.th.danger : s.th.scrim, 10);
            text(L"\xE711", xr, s.f_icon_s, s.hover == rid ? s.th.on_danger : s.th.on_scrim, DWRITE_TEXT_ALIGNMENT_CENTER);
            hit(xr, rid);
            hit_label(RB_BUTTON, L"Remove", wall_name(item_id(i)));
        }
    }
    s.rt->PopAxisAlignedClip();
    draw_scrollbar();
    if (missing && !s.thumb_posted) {
        s.thumb_posted = true;
        PostMessageW(s.hwnd, WM_APP_THUMB, 0, 0);
    }
}

/* Wrapped text, top-aligned. */
void para(const WCHAR *t, D2D1_RECT_F r, D2D1_COLOR_F c)
{
    IDWriteTextFormat *f = s.f_small;
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    text(t, r, f, c);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (s.nnotes < NOTES) {
        Note &n = s.notes[s.nnotes++];
        n.r = r;
        n.at = s.nhits;
        str_copy(n.text, t, 240);
    }
    if (s.iclip && r.bottom > s.ibottom)
        s.ibottom = r.bottom;
}

/* How tall a paragraph of f_small is, w wide. */
float para_height(const WCHAR *t, float w)
{
    IDWriteTextLayout *l = nullptr;
    DWRITE_TEXT_METRICS m = {};
    if (SUCCEEDED(s.dw->CreateTextLayout(t, (UINT32)str_len(t), s.f_small, w, 1000, &l))) {
        l->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        l->GetMetrics(&m);
        l->Release();
    }
    return m.height;
}

float draw_show(float x, float y, float w, const WCHAR *id);
float draw_view_row(float x, float y, float w);

void draw_lock(float x, float y, float w)
{
    LockState &l = s.lock;
    text(wall_name(shown_id()), R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 26;
    if (!s.view_big) { /* the library is there to click on */
        text(L"Click a wallpaper to choose it", R(x, y, x + w, y + 18), s.f_small, s.th.sub);
        y += 26;
    }
    if (kind_of(shown_id()) == KIND_MODEL)
        y = draw_view_row(x, y, w);
    toggle(x, y, w, L"Same as desktop", cfg.lock[0] == 0, ID_LOCK_SAME);
    y += 32;
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 10;

    if (l.managed) {
        para(L"Your organization controls the screen saver on this PC, so livewall can't turn it on.",
             R(x, y, x + w, y + 60), s.th.sub);
        return;
    }

    /* How it looks there. */
    y = draw_show(x, y, w, shown_id());
    {
        bool own = kind_of(shown_id()) == KIND_MODEL && (pose(), s.pose_own);
        for (int k = 0; k < SHOW_KEYS; k++)
            own = own || cfg.lock_show[k] != SHOW_SAME;
        if (own) {
            const WCHAR *label = L"Use the desktop's settings";
            float lw = text_width(label, s.f_small);
            D2D1_RECT_F r = R(x - 6, y - 4, x + lw + 6, y + 18);
            if (s.hover == ID_LOCK_FOLLOW)
                fill(r, s.th.hover, 4);
            text(label, R(x, r.top, r.right, r.bottom), s.f_small, s.th.link);
            hit(r, ID_LOCK_FOLLOW);
            hit_label(RB_BUTTON, L"Use the desktop's speed, brightness and look here too");
            y += 24;
        }
    }
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 10;
    toggle(x, y, w, L"Show when idle", l.ours != 0, ID_LOCK_ON);
    y += 30;
    if (l.ours) {
        text(L"Start after", R(x, y, x + w, y + 18), s.f_label, s.th.sub);
        text(L"Minutes", R(x, y, x + w, y + 18), s.f_label, s.th.sub, DWRITE_TEXT_ALIGNMENT_TRAILING);
        y += 20;
        int sel = 4;
        for (int i = 0; i < 5; i++)
            if (l.minutes <= kWait[i]) {
                sel = i;
                break;
            }
        segmented(x, y, w, kWaitLabel, 5, sel, ID_LOCK_WAIT);
        y += 36;
        toggle(x, y, w, L"Ask for password", l.secure != 0, ID_LOCK_SECURE);
        y += 26;
        if (l.secure) {
            toggle(x, y, w, L"Ask for PIN right away", s.grace_zero, ID_LOCK_GRACE);
            y += 26;
        }
        toggle(x, y, w, L"Ctrl+Alt+L shows it and locks", cfg.lock_hotkey != 0, ID_LOCK_HOTKEY);
        y += 26;
    }
    toggle(x, y, w, L"Same picture on lock screen", cfg.lock_picture != 0, ID_LOCK_PICTURE);
    y += 34;
    button(R(x, y, x + w, y + 30), L"\xE768", L"Preview", ID_LOCK_PREVIEW, false);
    y += 42;
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 10;
    const WCHAR *note = !l.ours && l.other ? L"Turning this on replaces your current screen saver."
                        : !l.ours && cfg.lock_hotkey
                            /* word joiners keep "Ctrl+Alt+L" on one line */
                            ? L"Turn on \"Show when idle\" to use Ctrl\x2060+\x2060" L"Alt\x2060+\x2060L with your "
                              L"wallpaper. Until then, it just locks the PC."
                        : l.ours && !l.secure
                            ? L"Anyone can use the PC when it ends. Turn on \"Ask for password\" to lock it."
                        : l.ours && !s.grace_zero ? nullptr /* the warning below */
                        : s.grace_zero && cfg.grace_before[0]
                            ? L"Windows checks your password, not livewall. Exiting livewall from the tray puts "
                              L"Windows' usual wait back."
                            : L"Windows checks your password, not livewall. When you come back, the normal Windows "
                              L"sign-in screen asks for it.";
    if (note) {
        para(note, R(x, y, x + w, y + para_height(note, w)), s.th.sub);
        return;
    }
    static WCHAR warn[200];
    DWORD secs = lock_grace_ms() / 1000;
    wsprintfW(warn, L"For the first %u second%s, a click or key press goes back to the desktop with no PIN. "
                    L"Turn on \"Ask for PIN right away\" to stop that.", secs, secs == 1 ? L"" : L"s");
    para(warn, R(x, y, x + w, y + para_height(warn, w)), s.th.link);
}

/* ---- the Customise panel: a web page's own settings (props.h) ------------ */

bool props_ready(const WCHAR *page)
{
    if (!str_ieq(s.props_for, page) || (s.props_stale && !s.edit)) {
        s.props_stale = false;
        if (!s.props)
            s.props = (Props *)mem_alloc(sizeof(Props));
        s.props_has = s.props && props_load(page, s.props);
        str_copy(s.props_for, page, MAX_PATH);
    }
    return s.props_has;
}

/* Whether this scene can show the song that is playing (SCENE_HAS_SONG), or has sounds of its own. */
bool scene_has(const WCHAR *scene, int what)
{
    if (!str_ieq(s.has_for, scene)) {
        s.has = import_scene_has(scene);
        str_copy(s.has_for, scene, MAX_PATH);
    }
    return (s.has & what) != 0;
}

float prop_height(const Prop &p) { return p.type == PROP_SLIDER ? 44.0f : p.type == PROP_LABEL ? 26.0f : 32.0f; }

/* A color setting as 0xRRGGBB: Wallpaper Engine writes "r g b" (0 to 1
   each), Lively "#RRGGBB". */
UINT prop_rgb(const Prop &p)
{
    WCHAR t[64];
    UINT v = 0;
    prop_text(p.lit, t, 64);
    if (t[0] == '#') {
        for (int i = 1; i < 7 && t[i]; i++) {
            WCHAR c = t[i];
            v = v * 16 + (c >= '0' && c <= '9'   ? c - '0'
                          : c >= 'a' && c <= 'f' ? c - 'a' + 10
                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                 : 0);
        }
        return v & 0xFFFFFF;
    }
    const WCHAR *q = t;
    for (int i = 0; i < 3; i++) {
        while (*q == ' ')
            q++;
        float c = clampf((float)prop_num(q), 0, 1);
        while (*q && *q != ' ')
            q++;
        v = v << 8 | (UINT)(c * 255 + 0.5f);
    }
    return v;
}

void set_prop_rgb(Prop &p, UINT v)
{
    WCHAR t[64], c[3][16];
    if (s.props->lively) {
        wsprintfW(t, L"#%02X%02X%02X", v >> 16 & 255, v >> 8 & 255, v & 255);
    } else {
        for (int i = 0; i < 3; i++)
            prop_num_lit(((v >> (16 - 8 * i)) & 255) / 255.0, 0.0001, c[i]);
        wsprintfW(t, L"%s %s %s", c[0], c[1], c[2]);
    }
    prop_quote(t, p.lit, PROP_LIT);
}

/* Two values the same once read as text (a choice may be 1 or "1"). */
bool same_value(const WCHAR *a, const WCHAR *b)
{
    WCHAR x[PROP_LIT], y[PROP_LIT];
    prop_text(a, x, PROP_LIT);
    prop_text(b, y, PROP_LIT);
    return !lstrcmpW(x, y);
}

const WCHAR *choice_label(const Prop &p)
{
    static WCHAR t[PROP_LIT];
    for (int i = 0; i < p.nopt; i++)
        if (same_value(p.opt[i].lit, p.lit))
            return p.opt[i].label[0] ? p.opt[i].label : p.opt[i].lit;
    prop_text(p.lit, t, PROP_LIT);
    return t;
}

void draw_prop(int i, float x, float y, float w)
{
    Prop &p = s.props->p[i];
    int id = ID_PROP + i;
    WCHAR v[PROP_LIT];
    if (p.type == PROP_LABEL) {
        text(p.label, R(x, y + 6, x + w, y + 24), s.f_label, s.th.faint);
        return;
    }
    if (p.type == PROP_SLIDER) {
        double n = prop_num(p.lit);
        prop_num_lit(n, p.step, v);
        slider(x, y, w, p.label, v, (float)((n - p.min) / (p.max - p.min)), id, 2 + i);
        return;
    }
    if (p.type == PROP_BOOL) {
        toggle(x, y + 3, w, p.label, !lstrcmpW(p.lit, L"true"), id);
        return;
    }
    D2D1_RECT_F box = R(x + w - 112, y + 3, x + w, y + 29);
    text(p.label, R(x, y + 3, box.left - 8, y + 29), s.f_small, s.th.text);
    fill(box, s.hover == id ? s.th.hover : s.th.card, 4);
    outline(box, s.th.line, 4);
    D2D1_RECT_F in = R(box.left + 8, box.top, box.right - 6, box.bottom);
    if (p.type == PROP_COLOR) {
        UINT c = prop_rgb(p);
        D2D1_RECT_F sw = R(in.left, box.top + 5, in.left + 16, box.bottom - 5);
        fill(sw, rgb(c), 3);
        outline(sw, s.th.line, 3);
        wsprintfW(v, L"#%06X", c);
        text(v, R(sw.right + 8, box.top, in.right, box.bottom), s.f_label, s.th.text);
    } else {
        bool picks = PROP_PICKS_FILE(s.props, p);
        bool menu = p.type == PROP_CHOICE || (p.type == PROP_FILE && !picks);
        if (p.type == PROP_CHOICE)
            str_copy(v, choice_label(p), PROP_LIT);
        else
            prop_text(p.lit, v, PROP_LIT);
        if (picks) /* the file's name, or how to choose one */
            str_copy(v, v[0] ? path_file(v) : L"Choose\x2026", PROP_LIT);
        text(v, R(in.left, box.top, in.right - (menu ? 16 : 0), box.bottom), s.f_small, s.th.text);
        if (menu)
            text(L"\xE70D", R(in.right - 12, box.top, in.right, box.bottom), s.f_icon_s, s.th.sub);
    }
    hit(box, id);
    hit_label(RB_BUTTON, p.label, v);
}

/* Keeps the value (or forgets it, if it is the page's default) and has the
   engine hand it to the page, which changes without starting again. */
void prop_commit(int i)
{
    Prop &p = s.props->p[i];
    props_set(s.props_for, p.key, lstrcmpW(p.lit, p.def) ? p.lit : nullptr);
    if (engine_window())
        engine_reload();
    invalidate();
}

/* Shows menu m under the control with this id; returns the picked command. */
UINT popup_at(int id, HMENU m)
{
    D2D1_RECT_F r = {};
    for (int i = 0; i < s.nhits; i++)
        if (s.hits[i].id == id)
            r = s.hits[i].r;
    UINT dpi = view_dpi();
    POINT p = {(LONG)(r.left * dpi / 96), (LONG)(r.bottom * dpi / 96 + 2)};
    ClientToScreen(s.hwnd, &p);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, p.x, p.y, 0, s.hwnd,
                              nullptr);
    DestroyMenu(m);
    return cmd;
}

void pick_choice(int i)
{
    Prop &p = s.props->p[i];
    HMENU m = CreatePopupMenu();
    for (int k = 0; k < p.nopt; k++)
        AppendMenuW(m, MF_STRING | (same_value(p.opt[k].lit, p.lit) ? MF_CHECKED : 0), 1 + k,
                    p.opt[k].label[0] ? p.opt[k].label : p.opt[k].lit);
    UINT c = popup_at(ID_PROP + i, m);
    if (c) {
        str_copy(p.lit, p.opt[c - 1].lit, PROP_LIT);
        prop_commit(i);
    }
}

/* Lively's folderDropdown: a file from a folder beside the page. */
void pick_file(int i)
{
    static WCHAR dir[MAX_PATH], pat[MAX_PATH], names[40][64];
    Prop &p = s.props->p[i];
    WCHAR cur[PROP_LIT];
    int n = 0;
    str_copy(dir, s.props_for, (int)(path_file(s.props_for) - s.props_for) + 1);
    if (p.folder[0]) {
        str_cat(dir, p.folder, MAX_PATH);
        str_cat(dir, L"\\", MAX_PATH);
    }
    for (const WCHAR *f = p.filter[0] ? p.filter : L"*.*"; *f && n < 40;) {
        WCHAR one[64];
        int k = 0;
        while (*f && *f != '|' && *f != ';' && k < 63)
            one[k++] = *f++;
        one[k] = 0;
        if (*f)
            f++;
        str_copy(pat, dir, MAX_PATH);
        str_cat(pat, one, MAX_PATH);
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && str_len(fd.cFileName) < 64 && n < 40)
                str_copy(names[n++], fd.cFileName, 64);
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    prop_text(p.lit, cur, PROP_LIT);
    HMENU m = CreatePopupMenu();
    for (int k = 0; k < n; k++)
        AppendMenuW(m, MF_STRING | (!lstrcmpiW(names[k], cur) ? MF_CHECKED : 0), 1 + k, names[k]);
    if (!n)
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"No files in its folder");
    UINT c = popup_at(ID_PROP + i, m);
    if (c && prop_quote(names[c - 1], p.lit, PROP_LIT))
        prop_commit(i);
}

/* A Wallpaper Engine file setting: Windows' file dialog, for the kind of
   file the page asks for ("fileType": image or video). The page gets the
   file through the web helper (web.c serve_picked), never its path. */
void pick_we_file(int i)
{
    Prop &p = s.props->p[i];
    IFileOpenDialog *dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    static const COMDLG_FILTERSPEC images[] = {{L"Pictures", L"*.jpg;*.jpeg;*.png;*.gif;*.webp;*.bmp"}};
    static const COMDLG_FILTERSPEC videos[] = {{L"Videos", L"*.mp4;*.webm;*.mov"}};
    static const COMDLG_FILTERSPEC any[] = {{L"All files", L"*.*"}};
    bool video = str_ieq(p.filter, L"video");
    FILEOPENDIALOGOPTIONS o = 0;
    dlg->SetFileTypes(1, str_ieq(p.filter, L"image") ? images : video ? videos : any);
    dlg->GetOptions(&o);
    dlg->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(p.label);
    if (SUCCEEDED(dlg->Show(s.hwnd))) {
        IShellItem *it = nullptr;
        PWSTR path = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            if (str_len(path) < MAX_PATH && prop_quote(path, p.lit, PROP_LIT))
                prop_commit(i);
            else
                MessageBoxW(s.hwnd, L"That file's location is too long. Move it to a shorter folder and choose it again.",
                            L"livewall", MB_OK | MB_ICONINFORMATION);
            CoTaskMemFree(path);
        }
        RELEASE(it);
    }
    RELEASE(dlg);
}

/* Windows' own color dialog, loaded only when asked for. */
void pick_color(int i)
{
    typedef BOOL(WINAPI * ChooseColorFn)(LPCHOOSECOLORW);
    static COLORREF custom[16];
    Prop &p = s.props->p[i];
    HMODULE dll = LoadLibraryExW(L"comdlg32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ChooseColorFn fn = dll ? (ChooseColorFn)(void *)GetProcAddress(dll, "ChooseColorW") : nullptr;
    if (!fn)
        return;
    UINT v = prop_rgb(p);
    CHOOSECOLORW cc;
    memset(&cc, 0, sizeof cc);
    cc.lStructSize = sizeof cc;
    cc.hwndOwner = s.hwnd;
    cc.rgbResult = RGB(v >> 16 & 255, v >> 8 & 255, v & 255);
    cc.lpCustColors = custom;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (fn(&cc)) {
        set_prop_rgb(p, (UINT)GetRValue(cc.rgbResult) << 16 | (UINT)GetGValue(cc.rgbResult) << 8 |
                            GetBValue(cc.rgbResult));
        prop_commit(i);
    }
    FreeLibrary(dll);
}

COLORREF gdi_color(D2D1_COLOR_F c)
{
    return RGB((BYTE)(c.r * 255 + 0.5f), (BYTE)(c.g * 255 + 0.5f), (BYTE)(c.b * 255 + 0.5f));
}

/* A text setting is typed into a Windows text box over its row; Enter or a
   click elsewhere keeps it, Esc doesn't. */
void end_edit()
{
    if (!s.edit)
        return;
    HWND e = s.edit;
    s.edit = nullptr;
    if (!s.edit_cancel && s.props && s.edit_row < s.props->count) {
        WCHAR t[PROP_LIT], q[PROP_LIT];
        GetWindowTextW(e, t, PROP_LIT);
        if (prop_quote(t, q, PROP_LIT)) {
            str_copy(s.props->p[s.edit_row].lit, q, PROP_LIT);
            prop_commit(s.edit_row);
        }
    }
    DestroyWindow(e);
    invalidate();
}

extern WNDPROC g_edit_proc;
LRESULT CALLBACK edit_proc(HWND h, UINT m, WPARAM w, LPARAM l);

void start_edit(int i)
{
    end_edit();
    D2D1_RECT_F r = {};
    for (int k = 0; k < s.nhits; k++)
        if (s.hits[k].id == ID_PROP + i)
            r = s.hits[k].r;
    int dpi = (int)view_dpi();
    WCHAR t[PROP_LIT];
    prop_text(s.props->p[i].lit, t, PROP_LIT);
    if (s.edit_font)
        DeleteObject(s.edit_font);
    s.edit_font = CreateFontW(-MulDiv(12, dpi, 96), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                              CLEARTYPE_QUALITY, 0, L"Segoe UI");
    if (s.edit_brush)
        DeleteObject(s.edit_brush);
    s.edit_brush = CreateSolidBrush(gdi_color(s.th.card));
    SetWindowLongPtrW(s.hwnd, GWL_STYLE, GetWindowLongPtrW(s.hwnd, GWL_STYLE) | WS_CLIPCHILDREN);
    int h = MulDiv(16, dpi, 96);
    s.edit = CreateWindowExW(0, L"EDIT", t, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, MulDiv((int)r.left + 8, dpi, 96),
                             MulDiv((int)((r.top + r.bottom) / 2), dpi, 96) - h / 2,
                             MulDiv((int)(r.right - r.left) - 14, dpi, 96), h, s.hwnd, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!s.edit)
        return;
    g_edit_proc = (WNDPROC)SetWindowLongPtrW(s.edit, GWLP_WNDPROC, (LONG_PTR)edit_proc);
    SendMessageW(s.edit, WM_SETFONT, (WPARAM)s.edit_font, TRUE);
    SendMessageW(s.edit, EM_SETSEL, 0, -1);
    s.edit_row = i;
    s.edit_cancel = false;
    SetFocus(s.edit);
}

void activate_prop(int i)
{
    if (!s.props || i >= s.props->count)
        return;
    Prop &p = s.props->p[i];
    if (p.type == PROP_BOOL) {
        str_copy(p.lit, lstrcmpW(p.lit, L"true") ? L"true" : L"false", PROP_LIT);
        prop_commit(i);
    } else if (p.type == PROP_CHOICE) {
        pick_choice(i);
    } else if (p.type == PROP_COLOR) {
        pick_color(i);
    } else if (p.type == PROP_TEXT) {
        start_edit(i);
    } else if (PROP_PICKS_FILE(s.props, p)) {
        pick_we_file(i);
    } else if (p.type == PROP_FILE) {
        pick_file(i);
    }
}

/* ---- the "Pause for apps" panel (config.h pause_app) --------------------- */

/* What to call a program: its own description ("Blender"), or its file name
   without ".exe". version.dll is loaded only here, never in the engine. */
void app_label(const WCHAR *path, WCHAR *out)
{
    typedef DWORD(WINAPI * SizeFn)(LPCWSTR, LPDWORD);
    typedef BOOL(WINAPI * InfoFn)(LPCWSTR, DWORD, DWORD, LPVOID);
    typedef BOOL(WINAPI * QueryFn)(LPCVOID, LPCWSTR, LPVOID *, PUINT);
    struct LangCp {
        WORD lang, cp;
    };
    out[0] = 0;
    HMODULE dll = LoadLibraryExW(L"version.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dll) {
        SizeFn size = (SizeFn)(void *)GetProcAddress(dll, "GetFileVersionInfoSizeW");
        InfoFn info = (InfoFn)(void *)GetProcAddress(dll, "GetFileVersionInfoW");
        QueryFn query = (QueryFn)(void *)GetProcAddress(dll, "VerQueryValueW");
        DWORD z = 0, n = size && info && query ? size(path, &z) : 0;
        void *buf = n && n < (1u << 22) ? mem_alloc(n) : nullptr;
        LangCp *tr = nullptr;
        WCHAR *v = nullptr, key[64];
        UINT len = 0;
        if (buf && info(path, 0, n, buf) && query(buf, L"\\VarFileInfo\\Translation", (void **)&tr, &len) &&
            len >= sizeof(LangCp)) {
            wsprintfW(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", tr->lang, tr->cp);
            if (query(buf, key, (void **)&v, &len) && len > 1)
                str_copy(out, v, PAUSE_APP_NAME);
        }
        mem_free(buf);
        FreeLibrary(dll);
    }
    int k = str_len(out);
    while (k > 0 && out[k - 1] == ' ')
        out[--k] = 0;
    if (!out[0]) {
        str_copy(out, path_file(path), PAUSE_APP_NAME);
        if (str_ieq(path_ext(out), L".exe"))
            out[str_len(out) - 4] = 0;
    }
}

int pause_app_index(const WCHAR *name)
{
    for (UINT i = 0; i < cfg.pause_app_count; i++)
        if (str_ieq(cfg.pause_app[i], name))
            return (int)i;
    return -1;
}

void add_pause_app(const WCHAR *path)
{
    const WCHAR *name = path_file(path);
    if (!name[0] || str_len(name) >= PAUSE_APP_NAME || pause_app_index(name) >= 0 ||
        cfg.pause_app_count >= PAUSE_APP_MAX)
        return;
    UINT i = cfg.pause_app_count++;
    str_copy(cfg.pause_app[i], name, PAUSE_APP_NAME);
    app_label(path, cfg.pause_app_label[i]);
    apply(false);
}

void remove_pause_app(UINT i)
{
    if (i >= cfg.pause_app_count)
        return;
    for (UINT k = i + 1; k < cfg.pause_app_count; k++) {
        str_copy(cfg.pause_app[k - 1], cfg.pause_app[k], PAUSE_APP_NAME);
        str_copy(cfg.pause_app_label[k - 1], cfg.pause_app_label[k], PAUSE_APP_NAME);
    }
    cfg.pause_app_count--;
    apply(false);
}

/* The apps with a window open now, one entry per program. */
struct OpenApp {
    WCHAR path[MAX_PATH];
    WCHAR label[PAUSE_APP_NAME];
};
struct OpenApps {
    OpenApp app[24];
    int count;
};

BOOL CALLBACK open_app_cb(HWND h, LPARAM l)
{
    OpenApps &a = *(OpenApps *)l;
    WCHAR cls[64], path[MAX_PATH];
    DWORD pid = 0, n = MAX_PATH;
    BOOL cloaked = FALSE;
    if (a.count >= 24)
        return FALSE;
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ||
        !GetWindowTextLengthW(h))
        return TRUE;
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked)
        return TRUE; /* on another virtual desktop, or a suspended store app */
    GetClassNameW(h, cls, 64);
    if (str_ieq(cls, L"Progman") || str_ieq(cls, L"WorkerW"))
        return TRUE; /* the desktop itself */
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId())
        return TRUE;
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p)
        return TRUE;
    BOOL ok = QueryFullProcessImageNameW(p, 0, path, &n);
    CloseHandle(p);
    WCHAR self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    /* Store apps' windows belong to ApplicationFrameHost, which hosts all of
       them; and livewall pausing for itself makes no sense. */
    if (!ok || str_ieq(path_file(path), L"ApplicationFrameHost.exe") || str_ieq(path_file(path), path_file(self)) ||
        str_len(path_file(path)) >= PAUSE_APP_NAME)
        return TRUE;
    for (int i = 0; i < a.count; i++)
        if (str_ieq(path_file(a.app[i].path), path_file(path)))
            return TRUE;
    str_copy(a.app[a.count].path, path, MAX_PATH);
    app_label(path, a.app[a.count].label);
    a.count++;
    return TRUE;
}

void browse_pause_app()
{
    IFileOpenDialog *dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    static const COMDLG_FILTERSPEC types[] = {{L"Programs", L"*.exe"}};
    FILEOPENDIALOGOPTIONS o = 0;
    dlg->SetFileTypes(1, types);
    dlg->GetOptions(&o);
    dlg->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(L"Pause the wallpaper for this app");
    if (SUCCEEDED(dlg->Show(s.hwnd))) {
        IShellItem *it = nullptr;
        PWSTR path = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            add_pause_app(path);
            CoTaskMemFree(path);
        }
        RELEASE(it);
    }
    RELEASE(dlg);
}

/* "Add app": the apps open now, then "Browse…" for any other. */
void pick_pause_app()
{
    OpenApps *a = (OpenApps *)mem_alloc(sizeof(OpenApps));
    if (!a)
        return;
    HCURSOR old = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514) /* IDC_WAIT */));
    EnumWindows(open_app_cb, (LPARAM)a);
    SetCursor(old);
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < a->count; i++) {
        WCHAR t[PAUSE_APP_NAME * 2 + 4];
        wsprintfW(t, L"%s\t%s", a->app[i].label, path_file(a->app[i].path));
        bool have = pause_app_index(path_file(a->app[i].path)) >= 0;
        AppendMenuW(m, MF_STRING | (have ? MF_CHECKED | MF_GRAYED : 0), 1 + i, t);
    }
    if (!a->count)
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"No other apps are open");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 100, L"Browse for a program\x2026");
    UINT c = popup_at(ID_AADD, m);
    if (c >= 1 && (int)c <= a->count)
        add_pause_app(a->app[c - 1].path);
    mem_free(a);
    if (c == 100)
        browse_pause_app();
}

void draw_apps(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_ABACK, false);
    y += 38;
    text(L"Pause for apps", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 28;
    para(L"The wallpaper pauses while you use one of these apps, even when its window doesn't fill the screen.",
         R(x, y, x + w, y + 52), s.th.sub);
    y += 58;
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 6;
    if (!cfg.pause_app_count) {
        text(L"No apps yet", R(x, y, x + w, y + 28), s.f_small, s.th.faint);
        y += 28;
    }
    for (UINT i = 0; i < cfg.pause_app_count; i++) {
        int id = ID_AREMOVE + (int)i;
        const WCHAR *label = cfg.pause_app_label[i][0] ? cfg.pause_app_label[i] : cfg.pause_app[i];
        text(label, R(x, y, x + w - 34, y + 28), s.f_small, s.th.text);
        D2D1_RECT_F xr = R(x + w - 26, y + 2, x + w, y + 26);
        if (s.hover == id)
            fill(xr, s.th.hover, 4);
        text(L"\xE711", R(xr.left + 7, xr.top, xr.right, xr.bottom), s.f_icon_s, s.th.sub);
        hit(xr, id);
        hit_label(RB_BUTTON, L"Remove", label);
        y += 28;
    }
    y += 8;
    bool room = cfg.pause_app_count < PAUSE_APP_MAX;
    button(R(x, y, x + w, y + 30), L"\xE710", room ? L"Add app" : L"The list is full", ID_AADD, room, room);
}

/* A row that opens a panel or a menu: the label, and its value in the accent color. */
void link_row(float x, float y, float w, const WCHAR *label, const WCHAR *value, int id)
{
    D2D1_RECT_F row = R(x, y, x + w, y + 26);
    if (s.hover == id)
        fill(R(x - 6, y, x + w + 6, y + 26), s.th.hover, 4);
    text(label, R(x, y, x + w - 110, y + 26), s.f_small, s.th.text);
    text(value, R(x + w - 110, y, x + w, y + 26), s.f_small, s.th.link, DWRITE_TEXT_ALIGNMENT_TRAILING);
    hit(row, id);
    hit_label(RB_BUTTON, label, value);
}

/* ---- rotation: "Change wallpaper" (config.h: rot_*) ---- */

int every_index(UINT minutes)
{
    for (int i = 0; i < EVERY; i++)
        if (kEvery[i] == minutes)
            return i;
    return -1;
}

void rot_remove(const WCHAR *id)
{
    int i = rot_index(&cfg, id);
    if (i < 0)
        return;
    for (UINT k = (UINT)i; k + 1 < cfg.rot_count; k++)
        str_copy(cfg.rot[k], cfg.rot[k + 1], MAX_PATH);
    cfg.rot[--cfg.rot_count][0] = 0;
}

void rot_add(const WCHAR *id)
{
    if (rot_index(&cfg, id) < 0 && cfg.rot_count < ROT_MAX)
        str_copy(cfg.rot[cfg.rot_count++], id, MAX_PATH);
}

/* A card click while the panel is open. */
void rot_toggle(const WCHAR *id)
{
    if (rot_index(&cfg, id) >= 0)
        rot_remove(id);
    else
        rot_add(id);
    apply(false);
}

void pick_every()
{
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < EVERY; i++) {
        if (i == EVERY - 1)
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (kEvery[i] == cfg.rot_every ? MF_CHECKED : 0), 1 + i, kEveryLabel[i]);
    }
    UINT c = popup_at(ID_REVERY, m);
    if (c >= 1 && (int)c <= EVERY) {
        cfg.rot_every = kEvery[c - 1];
        apply(false);
    }
}

/* What the inspector's row says. */
const WCHAR *rot_summary()
{
    static WCHAR b[32];
    if (!cfg.rot_on)
        return L"Off \x203A";
    int i = every_index(cfg.rot_every);
    if (i >= 0)
        wsprintfW(b, L"%s \x203A", kEveryShort[i]);
    else
        wsprintfW(b, L"Every %u min \x203A", cfg.rot_every);
    return b;
}

/* ---- the clock (clock.h) ---- */

const int CLOCK_SLOT = 2 + PROP_MAX; /* its size slider in s.slider */

/* The screen the clock is on: the chosen one, or the main one. */
int clock_screen_index()
{
    int main = 0;
    for (int i = 0; i < s.nscreens; i++) {
        if (cfg.clock_screen[0] && str_ieq(s.screens[i].id, cfg.clock_screen))
            return i;
        if (s.screens[i].primary)
            main = i;
    }
    return main;
}

void clock_where(int *x, int *y)
{
    ClockLook l = {};
    l.style = (int)cfg.clock;
    l.x = (int)cfg.clock_x;
    l.y = (int)cfg.clock_y;
    clock_place(&l, x, y);
}

/* The clock as it is on the desktop, drawn at the picture's own size, so it is
   as sharp there. Kept until something it shows changes. */
void clock_draw(D2D1_RECT_F scr)
{
    float dpi, dpiy;
    s.rt->GetDpi(&dpi, &dpiy);
    float px = dpi / 96;
    SYSTEMTIME t;
    GetLocalTime(&t);
    decltype(s.clock_key) k = {cfg.clock, cfg.clock_size, cfg.clock_x, cfg.clock_y,
                               (UINT)((scr.right - scr.left) * px + 0.5f), (UINT)((scr.bottom - scr.top) * px + 0.5f),
                               t.wDay * 86400u + t.wHour * 3600u + t.wMinute * 60u + (cfg.clock == CLOCK_HANDS ? t.wSecond : 0u) + 1};
    if (!s.clock_bmp || memcmp(&k, &s.clock_key, sizeof k)) {
        RELEASE(s.clock_bmp);
        s.clock_key = k;
        if (clock_picture(&cfg, (int)k.sw, (int)k.sh, &s.clock_pic)) {
            D2D1_BITMAP_PROPERTIES p = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
            s.rt->CreateBitmap(D2D1::SizeU((UINT32)s.clock_pic.w, (UINT32)s.clock_pic.h), s.clock_pic.px,
                               (UINT32)s.clock_pic.w * 4, p, &s.clock_bmp);
            clock_free(s.clock_pic.px);
            s.clock_pic.px = nullptr;
        }
    }
    if (!s.clock_bmp)
        return;
    const ClockPic &c = s.clock_pic;
    float x = scr.left + c.x / px, y = scr.top + c.y / px;
    s.rt->PushAxisAlignedClip(scr, D2D1_ANTIALIAS_MODE_ALIASED);
    s.rt->DrawBitmap(s.clock_bmp, R(x, y, x + c.w / px, y + c.h / px));
    s.rt->PopAxisAlignedClip();
    s.clock_r = R(x + c.cx / px, y + c.cy / px, x + (c.cx + c.cw) / px, y + (c.cy + c.ch) / px);
}

void clock_place_text(WCHAR *out)
{
    int cx, cy;
    clock_where(&cx, &cy);
    wsprintfW(out, L"%d%% across, %d%% down", (cx + 5) / 10, (cy + 5) / 10);
}

/* A small picture of the screens, with the wallpaper on each and the clock on
   its own: the clock is dragged on it. Returns its height. */
float draw_clock_map(float x, float y, float w)
{
    RECT all = {};
    for (int i = 0; i < s.nscreens; i++)
        UnionRect(&all, &all, &s.screens[i].rc);
    if (IsRectEmpty(&all))
        return 0;
    float dpi, dpiy;
    s.rt->GetDpi(&dpi, &dpiy);
    float px = dpi / 96, aw = (float)(all.right - all.left), ah = (float)(all.bottom - all.top);
    float sc = w / aw < 150 / ah ? w / aw : 150 / ah, x0 = x + (w - aw * sc) / 2;
    int on = clock_screen_index();
    for (int i = 0; i < s.nscreens; i++) {
        const RECT &rc = s.screens[i].rc;
        /* on whole pixels, so the clock's stay whole too */
        D2D1_RECT_F m = R((int)((x0 + (rc.left - all.left) * sc) * px + 0.5f) / px, (int)((y + (rc.top - all.top) * sc) * px + 0.5f) / px,
                          (int)((x0 + (rc.right - all.left) * sc) * px + 0.5f) / px, (int)((y + (rc.bottom - all.top) * sc) * px + 0.5f) / px);
        if (s.nscreens > 1) { /* a gap between them */
            m.right -= 2 / px;
            m.bottom -= 2 / px;
        }
        s.clock_map[i] = m;
        Thumb *t = thumb_for(config_wall_for(&cfg, s.screens[i].id));
        if (t && t->brush)
            draw_thumb(t, m);
        else
            fill(m, s.th.blank, 4);
    }
    s.clock_r = s.clock_map[on];
    clock_draw(s.clock_map[on]);
    if (s.drag == ID_CLMAP && cfg.clock_x == 500) { /* it is held in the middle */
        const D2D1_RECT_F &m = s.clock_map[on];
        float mx = (int)((m.left + m.right) / 2 * px) / px + 0.5f / px;
        line(mx, m.top, mx, m.bottom, s.th.accent);
    }
    if (s.nscreens > 1)
        outline(s.clock_map[on], s.th.accent, 4, 1.5f);
    else
        outline(s.clock_map[on], s.th.line, 4);
    D2D1_RECT_F box = R(x0, y, x0 + aw * sc, y + ah * sc);
    hit(box, ID_CLMAP);
    WCHAR at[64];
    clock_place_text(at);
    hit_label(RB_BUTTON, L"Where the clock is. The arrow keys move it", at);
    return ah * sc;
}

/* The pointer is at x, y on the picture: the clock's middle follows it, onto
   another screen too. */
void clock_drag(float x, float y)
{
    int on = clock_screen_index();
    for (int i = 0; i < s.nscreens; i++)
        if (inside(s.clock_map[i], x, y))
            on = i;
    const D2D1_RECT_F &m = s.clock_map[on];
    if (m.right <= m.left || m.bottom <= m.top)
        return;
    float fx = (x + s.clock_dx - m.left) / (m.right - m.left), fy = (y + s.clock_dy - m.top) / (m.bottom - m.top);
    int px = (int)(clampf(fx, 0, 1) * 1000 + 0.5f);
    if (px > 485 && px < 515) /* the middle is easy to find */
        px = 500;
    cfg.clock_x = (UINT)px;
    cfg.clock_y = (UINT)(clampf(fy, 0, 1) * 1000 + 0.5f);
    str_copy(cfg.clock_screen, s.screens[on].primary ? L"" : s.screens[on].id, SCREEN_ID_MAX);
    invalidate();
}

/* Grabbed: it keeps its place under the pointer. A press beside it brings it there. */
void clock_grab(float x, float y)
{
    D2D1_RECT_F r = R(s.clock_r.left - 4, s.clock_r.top - 4, s.clock_r.right + 4, s.clock_r.bottom + 4);
    s.clock_dx = s.clock_dy = 0;
    if (inside(r, x, y)) {
        s.clock_dx = (s.clock_r.left + s.clock_r.right) / 2 - x;
        s.clock_dy = (s.clock_r.top + s.clock_r.bottom) / 2 - y;
        return; /* it moves when the pointer does */
    }
    clock_drag(x, y);
}

/* The arrow keys on the picture: 1 % of the screen; Page Up/Down 10 %; Home and End to the sides. */
void clock_key(UINT vk)
{
    int x, y;
    clock_where(&x, &y);
    const D2D1_RECT_F &m = s.clock_map[clock_screen_index()];
    if (m.right > m.left && m.bottom > m.top) { /* from where it is seen: the screen's edge can hold it back */
        int sx = (int)(((s.clock_r.left + s.clock_r.right) / 2 - m.left) / (m.right - m.left) * 1000 + 0.5f);
        int sy = (int)(((s.clock_r.top + s.clock_r.bottom) / 2 - m.top) / (m.bottom - m.top) * 1000 + 0.5f);
        if (sx < x - 9 || sx > x + 9)
            x = sx;
        if (sy < y - 9 || sy > y + 9)
            y = sy;
    }
    x += vk == VK_LEFT ? -10 : vk == VK_RIGHT ? 10 : vk == VK_HOME ? -1000 : vk == VK_END ? 1000 : 0;
    y += vk == VK_UP ? -10 : vk == VK_DOWN ? 10 : vk == VK_PRIOR ? -100 : vk == VK_NEXT ? 100 : 0;
    cfg.clock_x = (UINT)(x < 0 ? 0 : x > 1000 ? 1000 : x);
    cfg.clock_y = (UINT)(y < 0 ? 0 : y > 1000 ? 1000 : y);
    s.key_slider = ID_CLMAP; /* saved when the key is let go */
    invalidate();
}

void draw_clock(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_CLBACK, false);
    y += 38;
    text(L"Clock", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 28;
    para(L"Shows the time on top of any wallpaper, behind your icons.", R(x, y, x + w, y + 36), s.th.sub);
    y += 44;
    segmented(x, y, w, kClockLabel, CLOCK_STYLES, (int)cfg.clock, ID_CLSTYLE);
    y += 44;
    if (cfg.clock == CLOCK_OFF)
        return;
    y += draw_clock_map(x, y, w) + 8;
    text(L"Drag the clock to move it", R(x, y, x + w - 70, y + 22), s.f_small, s.th.sub);
    if (cfg.clock_x != CLOCK_AUTO || cfg.clock_y != CLOCK_AUTO || cfg.clock_screen[0]) {
        const WCHAR *label = L"Reset";
        float lw = text_width(label, s.f_small);
        D2D1_RECT_F r = R(x + w - lw - 12, y, x + w, y + 22);
        if (s.hover == ID_CLRESET)
            fill(r, s.th.hover, 4);
        text(label, R(r.left + 6, r.top, r.right, r.bottom), s.f_small, s.th.link);
        hit(r, ID_CLRESET);
        hit_label(RB_BUTTON, L"Put the clock back where it was at first");
    }
    y += 34;
    WCHAR v[16];
    wsprintfW(v, L"%u%%", cfg.clock_size);
    slider(x, y, w, L"Size", v, (cfg.clock_size - CLOCK_SIZE_MIN) / (float)(CLOCK_SIZE_MAX - CLOCK_SIZE_MIN), ID_CLSIZE, CLOCK_SLOT);
}

/* ---- a 3D model: its preview, and how it is set up (pose.h) ---- */

const int POSE_SLOT = CLOCK_SLOT + 1; /* its sliders in s.slider: + PoseKey */

/* The sliders, and how fine they go: with the mouse, an arrow key, Page Up/Down. */
const struct {
    PoseKey k;
    const WCHAR *label;
    int drag, step, big;
} kPoseSlider[] = {{POSE_SPEED, L"Spin speed", 10, 10, 50},    {POSE_SCALE, L"Scale", 5, 5, 25},
                   {POSE_TURN, L"Turn", 1, 1, 15},             {POSE_TILT, L"Tilt", 1, 1, 15},
                   {POSE_LEAN, L"Lean", 1, 1, 15},             {POSE_X, L"Left or right", 1, 1, 10},
                   {POSE_Y, L"Up or down", 1, 1, 10}};
const int POSE_SLIDERS = sizeof kPoseSlider / sizeof kPoseSlider[0];

/* The row in kPoseSlider for a control, or -1. */
int pose_row(int id)
{
    for (int i = 0; i < POSE_SLIDERS; i++)
        if (id == ID_POSE + kPoseSlider[i].k)
            return i;
    return -1;
}

void pose_text(PoseKey k, WCHAR *out)
{
    int v = pose()->v[k], a = v < 0 ? -v : v;
    const WCHAR *sign = v < 0 ? L"\x2212" : v > 0 && k != POSE_SCALE ? L"+" : L"";
    if (k == POSE_SPEED)
        wsprintfW(out, L"%s%d.%d\x00D7", sign, a / 100, a / 10 % 10);
    else if (k == POSE_TURN || k == POSE_TILT || k == POSE_LEAN)
        wsprintfW(out, L"%s%d\x00B0", sign, a);
    else
        wsprintfW(out, L"%s%d%%", sign, a);
}

void pose_slider(float x, float y, float w, PoseKey k)
{
    WCHAR v[16];
    int lo, hi;
    pose_range(k, &lo, &hi);
    pose_text(k, v);
    slider(x, y, w, kPoseSlider[pose_row(ID_POSE + k)].label, v, (pose()->v[k] - lo) / (float)(hi - lo), ID_POSE + k, POSE_SLOT + k);
}

void pose_set(PoseKey k, int v)
{
    int lo, hi;
    pose_range(k, &lo, &hi);
    pose()->v[k] = v < lo ? lo : v > hi ? hi : v;
    s.view_dirty = true;
    invalidate();
}

void update_lock_picture();

/* Turned or moved by the user. */
bool pose_placed()
{
    for (int k = POSE_TURN; k <= POSE_Y; k++)
        if (pose()->v[k])
            return true;
    return false;
}

/* What was changed is saved, and the desktop shows it. */
void pose_changed()
{
    Pose &p = *pose();
    invalidate();
    if (!memcmp(&p, &s.pose_saved, sizeof p))
        return;
    pose_save(shown_id(), s.tab == 1, &p, &s.pose_saved);
    s.pose_saved = p;
    s.pose_own = s.pose_own || s.tab == 1;
    apply(false);
    const WCHAR *lock = cfg.lock[0] ? cfg.lock : cfg.current;
    if (cfg.lock_picture && kind_of(lock) == KIND_MODEL && str_ieq(lock, shown_id()))
        update_lock_picture();
}

void pose_reset()
{
    for (int k = POSE_TURN; k <= POSE_Y; k++)
        pose_set((PoseKey)k, 0);
    pose_changed();
}

void pick_light()
{
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < LIGHTS; i++)
        AppendMenuW(m, MF_STRING | (i == pose()->v[POSE_LIGHT] ? MF_CHECKED : 0), 1 + i, kLightLabel[i]);
    UINT c = popup_at(ID_LIGHT, m);
    if (c >= 1 && c <= LIGHTS) {
        pose_set(POSE_LIGHT, (int)c - 1);
        pose_changed();
    }
}

/* It goes on moving by itself. */
bool view_live()
{
    const Pose &p = *pose();
    return s.view_moves || s.view_spin || (p.v[POSE_MOVE] == MOVE_SPIN && p.v[POSE_SPEED]);
}

const double VIEW_ROUND_S = 12;

void view_spin(bool on)
{
    s.view_spin = on;
    s.view_spun = 0;
    s.view_dirty = true;
    invalidate();
}

/* The next picture of it, if there is a new one. */
bool view_step(bool force)
{
    if (!view_is_open() || !s.rt || !s.view_px)
        return false;
    LARGE_INTEGER now, f;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&f);
    double dt = (double)(now.QuadPart - s.view_last) / (double)f.QuadPart;
    s.view_last = now.QuadPart;
    source_speed = show_get(SHOW_SPEED) / 100.0f;
    s.view_time += (dt > 0.25 ? 0.25 : dt) * source_speed;
    source_pose = *pose();
    if (s.view_spin && (s.view_spun += dt > 0.25 ? 0.25 : dt) >= VIEW_ROUND_S)
        view_spin(false);
    if (s.view_spin) {
        source_pose.v[POSE_MOVE] = MOVE_SPIN;
        source_pose.v[POSE_SPEED] = (LONG)(6000 / VIEW_ROUND_S); /* 100: a minute */
    }
    float dpi, dpiy;
    s.rt->GetDpi(&dpi, &dpiy);
    float at[2] = {(s.view_mouse[0] - s.view_r.left) * dpi / 96, (s.view_mouse[1] - s.view_r.top) * dpi / 96};
    bool held = s.drag == ID_VIEW || s.drag == ID_VIEW_MOVE; /* it doesn't follow the hand that turns it */
    force = force || s.view_dirty;
    s.view_dirty = false;
    if (!view_draw(s.view_time, held || (s.view_mouse[0] == 0 && s.view_mouse[1] == 0) ? nullptr : at, force, s.view_px))
        return false;
    D2D1_SIZE_U sz = s.view_bmp ? s.view_bmp->GetPixelSize() : D2D1_SIZE_U{};
    if (sz.width != s.view_key.w || sz.height != s.view_key.h) {
        RELEASE(s.view_bmp);
        s.rt->CreateBitmap(D2D1::SizeU(s.view_key.w, s.view_key.h),
                           D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), &s.view_bmp);
    }
    if (s.view_bmp)
        s.view_bmp->CopyFromMemory(nullptr, s.view_px, s.view_key.w * 4);
    return true;
}

const UINT_PTR VIEW_TIMER = 2;

void view_run()
{
    if (!s.view_timer && s.active && view_is_open())
        s.view_timer = SetTimer(s.hwnd, VIEW_TIMER, 30, nullptr) != 0;
}

void view_face();

/* The panel's part that scrolls has it. */
bool view_scrolls() { return !s.view_big && s.iview.bottom > s.iview.top; }

/* Only it is painted, not the whole window: 30 times a second. */
void view_paint()
{
    if (s.focus_visible && s.focus >= ID_VIEW && s.focus <= ID_VIEW_BIG) { /* the ring goes on top of it */
        invalidate();
        return;
    }
    int hits = s.nhits; /* they are there already */
    s.rt->BeginDraw();
    if (view_scrolls())
        s.rt->PushAxisAlignedClip(s.iview, D2D1_ANTIALIAS_MODE_ALIASED);
    view_face();
    if (view_scrolls())
        s.rt->PopAxisAlignedClip();
    if (s.rt->EndDraw() == D2DERR_RECREATE_TARGET) {
        drop_target();
        invalidate();
    }
    s.nhits = hits;
}

void view_tick()
{
    bool seen = s.view_shown && s.active && !IsIconic(s.hwnd) && !(view_scrolls() && s.view_r.bottom <= s.iview.top);
    if (seen && s.rt) {
        if (view_step(false)) {
            view_paint();
            return;
        }
        if (view_is_open() && view_live())
            return;
    }
    KillTimer(s.hwnd, VIEW_TIMER); /* it stands still */
    s.view_timer = false;
}

/* Opens the model for the preview that is on screen (a large file takes a moment). */
void view_make()
{
    s.view_posted = false;
    if (!s.view_shown || s.thumb_posted || !s.rt) /* the pictures of the library come first: one at a time */
        return;
    s.view_want = false;
    mem_free(s.view_px);
    s.view_px = (BYTE *)mem_alloc((SIZE_T)s.view_key.w * s.view_key.h * 4);
    source_model(s.view_key.id, s.tab == 1, s.view_key.look);
    BOOL moves = FALSE;
    LARGE_INTEGER now;
    s.view_failed = !(s.view_px && preview_begin() && view_open(s.view_key.id, s.view_key.w, s.view_key.h, &moves));
    str_copy(s.moves_for, s.view_key.id, MAX_PATH);
    s.view_moves = moves;
    QueryPerformanceCounter(&now);
    s.view_last = now.QuadPart;
    view_step(true);
    view_run();
    invalidate();
}

/* It is no longer on screen, or the window isn't in use: its memory goes back. */
void view_drop(bool picture)
{
    if (s.view_timer)
        KillTimer(s.hwnd, VIEW_TIMER);
    s.view_timer = false;
    if (view_is_open() && !s.thumb_posted)
        preview_end();
    if (picture) {
        view_close();
        RELEASE(s.view_bmp);
        mem_free(s.view_px);
        s.view_px = nullptr;
        s.view_key.id[0] = 0;
        s.view_spin = false;
    }
}

void view_button(D2D1_RECT_F r, const WCHAR *glyph, int id, const WCHAR *say, Role role, bool on)
{
    fill(r, on ? s.th.accent : s.th.scrim, 4);
    if (s.hover == id)
        outline(r, on ? s.th.on_accent : s.th.on_scrim, 4);
    text(glyph, r, s.f_icon_s, on ? s.th.on_accent : s.th.on_scrim, DWRITE_TEXT_ALIGNMENT_CENTER);
    hit(r, id);
    hit_label(role, say, nullptr, on);
}

void view_say(WCHAR *out)
{
    WCHAR a[16], b[16];
    pose_text(POSE_TURN, a);
    pose_text(POSE_TILT, b);
    wsprintfW(out, L"turned %s, tilted %s", a, b);
}

void draw_view(D2D1_RECT_F r)
{
    float dpi, dpiy;
    s.rt->GetDpi(&dpi, &dpiy);
    float px = dpi / 96;
    r = R((int)(r.left * px + 0.5f) / px, (int)(r.top * px + 0.5f) / px, (int)(r.right * px + 0.5f) / px, (int)(r.bottom * px + 0.5f) / px);
    UINT w = (UINT)((r.right - r.left) * px + 0.5f), h = (UINT)((r.bottom - r.top) * px + 0.5f), look = show_get(SHOW_LOOK);
    auto &k = s.view_key;
    pose(); /* may see that another model is showing */
    s.view_r = r;
    s.view_shown = true;
    if (!str_ieq(k.id, shown_id()) || k.w != w || k.h != h || k.look != look) {
        if (!str_ieq(k.id, shown_id()))
            RELEASE(s.view_bmp);
        str_copy(k.id, shown_id(), MAX_PATH);
        k.w = w;
        k.h = h;
        k.look = look;
        s.view_want = true;
        s.view_failed = false;
    }
    bool open = view_is_open() && !s.view_want;
    if (!open && !s.view_failed && !s.view_posted && !s.thumb_posted &&
        (s.view_want || s.view_dirty || (s.active && (view_live() || pose()->v[POSE_MOVE] == MOVE_MOUSE)))) {
        s.view_posted = true;
        PostMessageW(s.hwnd, WM_APP_VIEW, 0, 0);
    }
    if (open) {
        if (s.view_dirty)
            view_step(true);
        view_run();
    }
    hit(r, ID_VIEW);
    WCHAR say[64];
    view_say(say);
    hit_label(RB_BUTTON, L"The model. The arrow keys turn it, with Shift they move it", say);
    view_face();
}

/* The picture and its buttons. */
void view_face()
{
    D2D1_RECT_F r = s.view_r;
    if (s.view_bmp) {
        s.rt->DrawBitmap(s.view_bmp, r);
    } else {
        fill(r, s.th.blank, 0);
        text(kind_glyph(shown_id()), r, s.f_icon, s.th.faint, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    outline(r, s.th.line, 0);
    if (pose_placed())
        view_button(R(r.right - 28, r.top + 4, r.right - 4, r.top + 28), L"\xE7A7", ID_VIEW_RESET, L"Put the model back as it was at first", RB_BUTTON, false);
    view_button(R(r.right - 56, r.bottom - 28, r.right - 32, r.bottom - 4), L"\xE7AD", ID_VIEW_SPIN, L"Turn it around once, to look at it", RB_TOGGLE,
                s.view_spin);
    view_button(R(r.right - 28, r.bottom - 28, r.right - 4, r.bottom - 4), s.view_big ? L"\xE73F" : L"\xE740", ID_VIEW_BIG,
                s.view_big ? L"Make the preview smaller" : L"Make the preview larger", RB_BUTTON, false);
}

const WCHAR *const kViewHint = L"Drag to rotate \x00B7 Right-drag to move";

/* As the screen is shaped, so that it shows the same there. */
float view_height(float w)
{
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    return sw > 0 ? w * sh / sw : w * 0.6f;
}

/* In the panel. Returns where it ends. */
float draw_view_row(float x, float y, float w)
{
    if (s.view_big)
        return y;
    float h = clampf(view_height(w), 110, 150);
    draw_view(R(x, y, x + w, y + h));
    text(kViewHint, R(x, y + h + 3, x + w, y + h + 21), s.f_label, s.th.faint, DWRITE_TEXT_ALIGNMENT_CENTER);
    return y + h + 28;
}

/* The settings of the model that shows are open: what the large preview belongs to. */
bool view_here()
{
    return kind_of(shown_id()) == KIND_MODEL && !s.appset && (s.tab == 1 || !(s.apps || s.rot || s.scenes || s.clock || s.rules));
}

/* In the library's place. */
void draw_view_big()
{
    s.grid = R(0, BAR, LEFT_W, H - FOOT);
    s.scroll_max = 0;
    float w = LEFT_W - 2 * PADG, room = H - FOOT - BAR - 2 * PADG - 24, h = view_height(w);
    h = h > room ? room : h;
    float y = BAR + PADG + (room - h) / 2;
    draw_view(R(PADG, y, PADG + w, y + h));
    text(kViewHint, R(PADG, y + h + 4, PADG + w, y + h + 24), s.f_small, s.th.sub, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void view_grab(int how, float x, float y)
{
    if (!view_is_open())
        view_make();
    if (s.view_spin)
        view_spin(false);
    s.drag = how;
    s.view_from = *pose();
    s.view_x = x;
    s.view_y = y;
}

int round_to(float v) { return (int)(v < 0 ? v - 0.5f : v + 0.5f); }

/* An angle all the way around. */
int around(int d) { return d > 180 ? d - 360 : d < -180 ? d + 360 : d; }

/* The left button turns it, half around from side to side; the right one moves it with the pointer. */
void view_drag(float x, float y)
{
    float w = s.view_r.right - s.view_r.left, h = s.view_r.bottom - s.view_r.top;
    float dx = (x - s.view_x) / w, dy = (y - s.view_y) / h;
    if (s.drag == ID_VIEW) {
        int d = round_to(dx * 180) % 360;
        pose_set(POSE_TURN, around(s.view_from.v[POSE_TURN] + d));
        pose_set(POSE_TILT, s.view_from.v[POSE_TILT] + round_to(dy * 120));
    } else {
        pose_set(POSE_X, s.view_from.v[POSE_X] + round_to(dx * 200));
        pose_set(POSE_Y, s.view_from.v[POSE_Y] - round_to(dy * 200));
    }
}

/* The arrow keys on it: 5 degrees, or with Shift 2 % of the way to the edge. */
void view_key(UINT vk, bool move)
{
    int dx = vk == VK_LEFT ? -1 : vk == VK_RIGHT ? 1 : 0, dy = vk == VK_UP ? -1 : vk == VK_DOWN ? 1 : 0;
    const Pose p = *pose();
    if (move) {
        pose_set(POSE_X, p.v[POSE_X] + dx * 2);
        pose_set(POSE_Y, p.v[POSE_Y] - dy * 2);
    } else {
        pose_set(POSE_TURN, around(p.v[POSE_TURN] + dx * 5));
        pose_set(POSE_TILT, p.v[POSE_TILT] + dy * 5);
    }
    s.key_slider = ID_VIEW; /* saved when the key is let go */
}

/* "Position & Rotation": the same as numbers. */
void draw_place(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_PLBACK, false);
    y += 38;
    text(L"Position & Rotation", R(x, y, x + w - 50, y + 24), s.f_title, s.th.text);
    if (pose_placed()) {
        const WCHAR *label = L"Reset";
        float lw = text_width(label, s.f_small);
        D2D1_RECT_F r = R(x + w - lw - 12, y + 1, x + w, y + 23);
        if (s.hover == ID_VIEW_RESET)
            fill(r, s.th.hover, 4);
        text(label, R(r.left + 6, r.top, r.right, r.bottom), s.f_small, s.th.link);
        hit(r, ID_VIEW_RESET);
        hit_label(RB_BUTTON, L"Put the model back as it was at first");
    }
    y += 32;
    y = draw_view_row(x, y, w);
    for (int k = POSE_TURN; k <= POSE_Y; k++) {
        pose_slider(x, y, w, (PoseKey)k);
        y += 42;
    }
}

/* The "Scene" panel is open. The other looks have a background of their own. */
bool rooms_here()
{
    return s.rooms && kind_of(shown_id()) == KIND_MODEL && show_get(SHOW_LOOK) == LOOK_STUDIO;
}

/* Its top, with the preview, stays while the pictures scroll. Returns where it ends. */
float draw_rooms_top(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_ROBACK, false);
    y += 38;
    text(L"Scene", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 32;
    return draw_view_row(x, y, w);
}

/* The rooms a model can stand in, as pictures. */
void draw_rooms(float x, float y, float w)
{
    const float gap = 8, tw = (w - gap) / 2, th = tw * 9 / 16;
    int now = pose()->v[POSE_ROOM];
    y += 4;
    if (!s.rooms_bmp)
        s.rooms_bmp = load_png(nullptr, L"ROOMS");
    for (int i = 0; i <= ROOMS; i++) {
        D2D1_RECT_F r = R(x + i % 2 * (tw + gap), y, x + i % 2 * (tw + gap) + tw, y + th);
        if (s.hover == ID_ROOM + i)
            fill(R(r.left - 3, r.top - 3, r.right + 3, r.bottom + 21), s.th.hover, 4);
        if (s.rooms_bmp) {
            D2D1_SIZE_F all = s.rooms_bmp->GetSize();
            float h = all.height / (ROOMS + 1);
            s.rt->DrawBitmap(s.rooms_bmp, r, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, R(0, h * i, all.width, h * (i + 1)));
        } else {
            fill(r, s.th.blank, 0);
        }
        outline(r, s.th.line, 0);
        if (i == now)
            outline(r, s.th.accent, 0, 2);
        text(kRoomLabel[i], R(r.left, r.bottom + 1, r.right, r.bottom + 19), s.f_label, i == now ? s.th.text : s.th.sub);
        hit(R(r.left, r.top, r.right, r.bottom + 19), ID_ROOM + i);
        seg_label(ID_ROOM, kRoomLabel[i], i == now);
        if (i == now)
            mark_sel();
        if (i % 2 || i == ROOMS)
            y += th + 28;
    }
}

/* Switches that apply to every scene (config.ini [scene]); the engine
   hands them to its helper (src_scene.c). Each says what it costs, so neither needs a question. */
void draw_scenes(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_SBACK, false);
    y += 38;
    text(L"Scenes", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 28;
    para(L"For every Wallpaper Engine scene.", R(x, y, x + w, y + 20), s.th.sub);
    y += 30;
    toggle(x, y, w, L"Ultra glow for scenes made for it", cfg.scene_ultra != 0, ID_SULTRA);
    y += 28;
    para(L"Uses noticeably more graphics power and battery. Only changes scenes their authors made for Ultra.",
         R(x, y, x + w, y + 52), s.th.sub);
    y += 58;
    toggle(x, y, w, L"React to sound on this PC", cfg.scene_sound != 0, ID_SSOUND);
    y += 28;
    para(L"For scenes that move with music. livewall listens only while such a scene is on screen, and the "
         L"sound never leaves this PC.",
         R(x, y, x + w, y + 72), s.th.sub);
    y += 78;
    toggle(x, y, w, L"Show what's playing", cfg.scene_media != 0, ID_SMEDIA);
    y += 28;
    para(L"For scenes that show the song another app plays. livewall asks Windows only while such a scene "
         L"is on screen, and nothing leaves this PC.",
         R(x, y, x + w, y + 72), s.th.sub);
    y += 78;
    /* The inspector has no room below a scene's rows, so the report lives here, where scene options
       are opened from; it reports the scene on screen. */
    link_row(x, y, w, L"Looks different?", L"Report it \x203A", ID_SREPORT);
}

/* The switches that are on, in panel order: "Ultra, sound, playing", or "Off". */
const WCHAR *scenes_summary()
{
    static WCHAR b[64];
    const struct { BOOL on; const WCHAR *name; } v[] = {
        {cfg.scene_ultra, L"Ultra"}, {cfg.scene_sound, L"sound"}, {cfg.scene_media, L"playing"}};
    b[0] = 0;
    for (const auto &e : v)
        if (e.on) {
            str_cat(b, b[0] ? L", " : L"", 64);
            str_cat(b, e.name, 64);
        }
    if (!b[0])
        str_copy(b, L"Off", 64);
    if (b[0] >= L'a' && b[0] <= L'z')
        b[0] = (WCHAR)(b[0] - L'a' + L'A');
    str_cat(b, L" \x203A", 64);
    return b;
}

void draw_rot(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_RBACK, false);
    y += 38;
    text(L"Change wallpaper", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 28;
    para(L"Moves on to the next wallpaper in your list. It waits while the wallpaper is paused, so you see "
         L"the change.",
         R(x, y, x + w, y + 52), s.th.sub);
    y += 58;
    toggle(x, y, w, L"Change automatically", cfg.rot_on != 0, ID_RON);
    y += 28;
    int ei = every_index(cfg.rot_every);
    WCHAR v[32];
    if (ei >= 0)
        wsprintfW(v, L"%s \x25BE", kEveryLabel[ei]);
    else
        wsprintfW(v, L"%u minutes \x25BE", cfg.rot_every);
    link_row(x, y, w, cfg.rot_every ? L"Every" : L"When", v, ID_REVERY);
    y += 34;
    segmented(x, y, w, kOrderLabel, 2, cfg.rot_shuffle ? 1 : 0, ID_RORDER);
    y += 42;
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 10;

    WCHAR n[48];
    if (cfg.rot_count)
        wsprintfW(n, L"%u wallpaper%s in the list", cfg.rot_count, cfg.rot_count == 1 ? L"" : L"s");
    else
        str_copy(n, L"No wallpapers in the list", 48);
    text(n, R(x, y, x + w - 50, y + 24), s.f_small, s.th.text);
    if (cfg.rot_count) {
        const WCHAR *c = L"Clear";
        float cw = text_width(c, s.f_small);
        D2D1_RECT_F r = R(x + w - cw - 12, y + 1, x + w, y + 23);
        if (s.hover == ID_RCLEAR)
            fill(r, s.th.hover, 4);
        text(c, R(r.left + 6, r.top, r.right, r.bottom), s.f_small, s.th.link);
        hit(r, ID_RCLEAR);
        hit_label(RB_BUTTON, L"Clear the list");
    }
    y += 28;
    para(cfg.rot_count < 2 ? L"Click wallpapers on the left to add them. It needs at least two."
                           : L"Click wallpapers on the left to add or remove them. The ones in the list have a "
                             L"check mark.",
         R(x, y, x + w, y + 52), cfg.rot_count < 2 && cfg.rot_on ? s.th.link : s.th.faint);
}

bool is_prop_slider(int id)
{
    int i = id - ID_PROP;
    return s.props && i >= 0 && i < s.props->count && s.props->p[i].type == PROP_SLIDER;
}

void draw_desktop(float x, float y, float w);
void draw_rules(float x, float y, float w);
void draw_appset(float x, float y, float w);

void draw_inspector()
{
    float x0 = LEFT_W, x = LEFT_W + 16, w = SIDE - 32;
    fill(R(x0, 0, W, H - FOOT), s.th.panel, 0);
    line(x0 + 0.5f, 0, x0 + 0.5f, H - FOOT, s.th.line);

    /* The tabs, and the gear for livewall's own settings beside them (Windows
       apps keep app settings apart from what they show). */
    segmented(x, 14, w - 38, kTabLabel, 2, s.tab, ID_TAB);
    {
        D2D1_RECT_F g = R(x + w - 30, 14, x + w, 42);
        fill(g, s.appset ? s.th.accent : s.hover == ID_APPSET ? s.th.hover : s.th.card, 4);
        if (!s.appset)
            outline(g, s.th.line, 4);
        text(L"\xE713", g, s.f_icon_s, s.appset ? s.th.on_accent : s.th.sub, DWRITE_TEXT_ALIGNMENT_CENTER);
        hit(g, ID_APPSET);
        hit_label(RB_BUTTON, L"App settings", nullptr, s.appset);
    }
    if (s.appset) {
        draw_appset(x, 14 + TABS, w);
        return;
    }
    bool lock = s.tab == 1;
    if (!lock && s.apps) {
        draw_apps(x, 14 + TABS, w);
        return;
    }
    if (!lock && s.rot) {
        draw_rot(x, 14 + TABS, w);
        return;
    }
    if (!lock && s.scenes) {
        draw_scenes(x, 14 + TABS, w);
        return;
    }
    if (!lock && s.clock) {
        draw_clock(x, 14 + TABS, w);
        return;
    }
    if (!lock && s.rules) {
        draw_rules(x, 14 + TABS, w);
        return;
    }
    if (s.place && kind_of(shown_id()) == KIND_MODEL) {
        draw_place(x, 14 + TABS, w);
        return;
    }

    /* The wallpaper's settings, under the tabs: they scroll when they don't
       fit, as the library does. */
    D2D1_RECT_F view = R(x0, rooms_here() ? draw_rooms_top(x, 14 + TABS, w) : 14 + TABS, W, H - FOOT);
    s.iview = view;
    s.iclip = true;
    s.ibottom = view.top;
    s.rt->PushAxisAlignedClip(view, D2D1_ANTIALIAS_MODE_ALIASED);
    if (rooms_here())
        draw_rooms(x, view.top - s.iscroll, w);
    else if (lock)
        draw_lock(x, view.top - s.iscroll, w);
    else
        draw_desktop(x, view.top - s.iscroll, w);
    s.rt->PopAxisAlignedClip();
    s.iclip = false;
    float max = s.ibottom + s.iscroll + 12 - view.bottom; /* the last control, and a margin */
    s.iscroll_max = max > 0 ? max : 0;
    if (s.iscroll > s.iscroll_max) { /* fewer settings than before (another kind of wallpaper) */
        s.iscroll = s.iscroll_max;
        invalidate();
    }
    if (s.iscroll_max > 0) { /* thin scrollbar, as the library's */
        float vh = view.bottom - view.top;
        float bar_h = vh * vh / (vh + s.iscroll_max);
        float by = view.top + (vh - bar_h) * (s.iscroll / s.iscroll_max);
        fill(R(W - 6, by + 2, W - 3, by + bar_h - 2), s.th.line, 1.5f);
    }
}

/* What the desktop and the lock screen each have their own of, for the
   wallpaper `id` there: how a 3D model moves and looks, speed, brightness.
   Returns where it ends. */
float draw_show(float x, float y, float w, const WCHAR *id)
{
    bool model = kind_of(id) == KIND_MODEL, still = model && !(str_ieq(s.moves_for, id) && s.view_moves);
    if (model) {
        int move = pose()->v[POSE_MOVE];
        segmented(x, y, w, kMoveLabel, MOVES, move, ID_MOVE);
        y += 38;
        if (move == MOVE_SPIN) {
            pose_slider(x, y, w, POSE_SPEED);
            y += 42;
        }
        pose_slider(x, y, w, POSE_SCALE);
        y += 42;
    }

    WCHAR v[32];
    const Builtin *b = builtin_find(id);
    if (b && b->breathes) { /* its rhythm stands in for the speed */
        UINT breath = show_get(SHOW_BREATH);
        text(L"Breathing", R(x, y, x + w, y + 18), s.f_small, s.th.sub);
        text(kBreathSay[breath], R(x + 70, y, x + w, y + 18), s.f_label, s.th.text, DWRITE_TEXT_ALIGNMENT_TRAILING);
        segmented(x, y + 22, w, kBreathLabel, BREATHS, (int)breath, ID_BREATH);
        y += 60;
    } else if (!still) {
        UINT speed = show_get(SHOW_SPEED);
        wsprintfW(v, L"%u.%02u\x00D7", speed / 100, speed % 100);
        slider(x, y, w, L"Speed", v, (speed - 25.0f) / 175.0f, ID_SPEED, 0);
        y += 42;
    }
    UINT bright = show_get(SHOW_BRIGHTNESS);
    wsprintfW(v, L"%u%%", bright);
    slider(x, y, w, L"Brightness", v, (bright - 20.0f) / 80.0f, ID_BRIGHT, 1);
    y += 44;
    if (model) {
        line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
        y += 10;
        text(L"Look", R(x, y, x + w, y + 18), s.f_small, s.th.sub);
        segmented(x, y + 20, w, kLookLabel, LOOKS, (int)show_get(SHOW_LOOK), ID_LOOK);
        y += 56;
        link_row(x, y, w, L"Position & Rotation", pose_placed() ? L"Custom \x203A" : L"Default \x203A", ID_PLACE);
        y += 26;
        int room = show_get(SHOW_LOOK) == LOOK_STUDIO ? pose()->v[POSE_ROOM] : 0; /* the other looks have their own background */
        if (show_get(SHOW_LOOK) == LOOK_STUDIO) {
            wsprintfW(v, L"%s \x203A", kRoomLabel[room]);
            link_row(x, y, w, L"Scene", v, ID_ROOMS);
            y += 26;
        }
        if (!room) { /* a scene has its own light */
            wsprintfW(v, L"%s \x203A", kLightLabel[pose()->v[POSE_LIGHT]]);
            link_row(x, y, w, L"Lighting", v, ID_LIGHT);
            y += 26;
        }
        y += 6;
    }
    return y;
}

/* The Desktop tab's own view: the wallpaper showing and its settings, from y down. */
void draw_desktop(float x, float y, float w)
{
    int cur = current_index();
    EngineStatus st = s.engine.status;
    bool running = st != ST_NOT_RUNNING;

    /* Status badge + type tag. */
    D2D1_COLOR_F dc = st == ST_RUNNING || st == ST_STILL || st == ST_DRAWN ? s.th.ok
                      : st == ST_ERROR                    ? s.th.bad
                      : running                           ? s.th.warn
                                                          : s.th.faint;
    const WCHAR *stext = status_text(st);
    float bw = text_width(stext, s.f_small) + 26;
    D2D1_RECT_F badge = R(x, y, x + bw, y + 22);
    fill(badge, s.th.card, 4);
    outline(badge, s.th.line, 4);
    dot(x + 10, y + 11, 3.5f, dc);
    text(stext, R(x + 18, y, badge.right, y + 22), s.f_small, s.th.text);
    if (cur >= 0)
        text(type_label((UINT)cur), R(x + w - 80, y, x + w, y + 22), s.f_label, s.th.faint,
             DWRITE_TEXT_ALIGNMENT_TRAILING);
    y += 32;
    bool model = kind_of(desk_wall()) == KIND_MODEL;

    /* Title (the frame rate is in the status bar). */
    text(cur >= 0 ? wall_name(desk_wall()) : L"Nothing selected", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 32;
    if (model)
        y = draw_view_row(x, y, w);

    /* Actions. */
    float half = (w - 8) / 2;
    bool paused = st == ST_PAUSED;
    button(R(x, y, x + half, y + 30), paused ? L"\xE768" : L"\xE769", paused ? L"Resume" : L"Pause", ID_PAUSE, false,
           running && st != ST_STILL && st != ST_DRAWN);
    button(R(x + half + 8, y, x + w, y + 30), running ? L"\xE71A" : L"\xE768", running ? L"Stop" : L"Start",
           ID_ENGINE, !running);
    y += 40;
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 12;

    y = draw_show(x, y, w, desk_wall());
    { /* only where there may be a sound to hear */
        Kind k = kind_of(desk_wall());
        if (k == KIND_VIDEO || k == KIND_WEB || (k == KIND_SCENE && scene_has(desk_wall(), SCENE_HAS_SOUND))) {
            toggle(x, y, w, L"Play its sound", cfg.own_sound != 0, ID_OWN_SOUND);
            y += 32;
        }
    }
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 10;

    /* Before the author's settings, which can be many: showing the song and reacting to sound start here.
       The song's switch is here itself for a scene that has a place for it, as without it the place is empty. */
    if (kind_of(desk_wall()) == KIND_SCENE) {
        if (scene_has(desk_wall(), SCENE_HAS_SONG)) {
            toggle(x, y, w, L"Show what's playing", cfg.scene_media != 0, ID_SMEDIA);
            y += 32;
        }
        link_row(x, y, w, L"Scene options", scenes_summary(), ID_SCENES);
        y += 30;
        line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
        y += 10;
    }

    /* The wallpaper's settings from its author, those that apply now (a
       setting can depend on another: props_shown). */
    if (KIND_IN_HELPER(kind_of(desk_wall())) && props_ready(desk_wall())) {
        bool changed = false;
        for (int i = 0; i < s.props->count; i++)
            if (lstrcmpW(s.props->p[i].lit, s.props->p[i].def))
                changed = true;
        text(L"From the author", R(x, y, x + w, y + 20), s.f_label, s.th.sub);
        if (changed) {
            const WCHAR *label = L"Reset";
            float lw = text_width(label, s.f_small);
            D2D1_RECT_F r = R(x + w - lw - 12, y - 2, x + w, y + 20);
            if (s.hover == ID_CRESET)
                fill(r, s.th.hover, 4);
            text(label, R(r.left + 6, r.top, r.right, r.bottom), s.f_small, s.th.link);
            hit(r, ID_CRESET);
            hit_label(RB_BUTTON, L"Reset the settings from its author");
        }
        y += 26;
        for (int i = 0; i < s.props->count; i++) {
            if (!props_shown(s.props, i))
                continue;
            draw_prop(i, x, y, w);
            y += prop_height(s.props->p[i]);
        }
        y += 4;
        line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
        y += 10;
    }

    { /* on top of the wallpaper: its own panel */
        WCHAR cv[24];
        wsprintfW(cv, L"%s \x203A", kClockLabel[cfg.clock]);
        link_row(x, y, w, L"Clock", cv, ID_CLOCK);
    }
    y += 26;

    /* When and how it plays: its own panel. */
    {
        WCHAR fv[24];
        if (cfg.fps == FPS_SCREEN)
            str_copy(fv, L"Screen's rate \x203A", 24);
        else
            wsprintfW(fv, L"%u fps \x203A", kFps[fps_choice(cfg.fps)]);
        link_row(x, y, w, L"Playback rules", fv, ID_RULES);
    }
    y += 26;
}

/* "Playback rules": when the wallpaper pauses, changes, and how it is drawn. */
void draw_rules(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_RUBACK, false);
    y += 38;
    text(L"Playback rules", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 32;
    toggle(x, y, w, L"Pause when covered", cfg.pause_covered != 0, ID_COVERED);
    y += 24;
    toggle(x, y, w, L"Pause on battery", cfg.pause_battery != 0, ID_BATTERY);
    y += 24;
    { /* opens the "Pause for apps" panel */
        WCHAR n[32];
        if (cfg.pause_app_count)
            wsprintfW(n, L"%u app%s \x203A", cfg.pause_app_count, cfg.pause_app_count == 1 ? L"" : L"s");
        else
            str_copy(n, L"None \x203A", 32);
        link_row(x, y, w, L"Pause for apps", n, ID_APPS);
    }
    y += 24;
    link_row(x, y, w, L"Change wallpaper", rot_summary(), ID_ROT);
    y += 30;
    line(x, y + 0.5f, x + w, y + 0.5f, s.th.line);
    y += 10;

    text(L"Frames per second, at most", R(x, y, x + w, y + 18), s.f_label, s.th.sub);
    y += 22;
    segmented(x, y, w, kFpsLabel, FPS_N, fps_choice(cfg.fps), ID_FPS);
    y += 36;
    Kind k = kind_of(desk_wall());
    if (k == KIND_VIDEO || k == KIND_GIF || k == KIND_IMAGE) {
        text(L"Fit to screen", R(x, y, x + w, y + 18), s.f_label, s.th.sub);
        y += 20;
        segmented(x, y, w, kFitLabel, 3, (int)cfg.fit, ID_FIT);
    } else if (k == KIND_MODEL) {
        if (s.engine.status != ST_DRAWN) { /* drawn once it is as sharp as the screen: nothing to choose */
            text(L"Resolution", R(x, y, x + w, y + 18), s.f_label, s.th.sub);
            y += 20;
            segmented(x, y, w, kQualityLabel, 2, cfg.scale > 1, ID_QUALITY);
        }
    } else if (!KIND_IN_HELPER(k)) { /* a web page or scene draws itself at the screen's size */
        text(L"Resolution", R(x, y, x + w, y + 18), s.f_label, s.th.sub);
        y += 20;
        segmented(x, y, w, kQualityLabel, 2, cfg.scale > 1, ID_QUALITY);
    } else if (k != KIND_SCENE) { /* a scene never goes online (web.c); its options are on the main panel */
        toggle(x, y, w, L"Let it use the internet", cfg.web_internet != 0, ID_WEB_NET);
        y += 24;
        /* the same switch as the scenes' (config.ini [scene] sound): web.c reads it for both */
        toggle(x, y, w, L"React to sound on this PC", cfg.scene_sound != 0, ID_WEB_SOUND);
        y += 24;
        toggle(x, y, w, L"Show what's playing", cfg.scene_media != 0, ID_SMEDIA);
        y += 28;
        para(L"For pages that move with music or show the song. A page that you let use the "
             L"internet never gets the song.",
             R(x, y, x + w, y + 72), s.th.sub);
    }
}

/* "App settings" (the gear): livewall itself, whatever wallpaper shows. */
void draw_appset(float x, float y, float w)
{
    button(R(x, y, x + 84, y + 28), L"\xE72B", L"Back", ID_APBACK, false);
    y += 38;
    text(L"App settings", R(x, y, x + w, y + 24), s.f_title, s.th.text);
    y += 32;
    toggle(x, y, w, L"Start with Windows", s.autostart, ID_AUTOSTART);
    y += 24;
    toggle(x, y, w, L"Use power-saving graphics", cfg.low_power != 0, ID_IGPU);
    y += 24;
    toggle(x, y, w, L"Tell me about new versions", cfg.update_check != 0, ID_UPDATES);
    y += 24;
    { /* asks GitHub now (update_check), and says what it found */
        WCHAR uv[32];
        if (s.ucheck == 1)
            str_copy(uv, L"Checking\x2026", 32);
        else if (s.update[0])
            wsprintfW(uv, L"Get %s \x203A", s.update);
        else if (s.ucheck == 2)
            str_copy(uv, L"Up to date", 32);
        else if (s.ucheck == 3)
            str_copy(uv, L"Couldn't check \x203A", 32);
        else
            str_copy(uv, L"Check now \x203A", 32);
        link_row(x, y, w, L"Updates", uv, ID_CHECK_UPDATE);
    }
}

/* Why the chosen custom shader (or 3D model) can't be shown, or null. Settings
   compiles it itself, once per file and again when the window is activated, so the
   reason shows even while the engine is paused (it only reports a failure
   while drawing). A model is only read again when the engine couldn't show
   it: that can take a second. */
const WCHAR *current_problem()
{
    const WCHAR *id = desk_wall();
    Kind k = kind_of(id);
    if (k != KIND_CUSTOM_SHADER && (k != KIND_MODEL || s.engine.status != ST_ERROR))
        return nullptr;
    if (!str_ieq(s.err_for, id)) {
        bool was = s.err_has;
        str_copy(s.err_for, id, MAX_PATH);
        s.err_has = (k == KIND_MODEL ? model_problem : shader_problem)(id, s.err_text, 240) != FALSE;
        if (!s.err_has && (was || s.engine.status == ST_ERROR))
            engine_reload(); /* the file was repaired: show it */
    }
    return s.err_has ? s.err_text : nullptr;
}

/* "0.3 MB" below 10 MB, "147 MB" above. */
void mb_text(UINT kb, WCHAR *out)
{
    UINT tenths = (kb * 10 + 512) / 1024;
    if (tenths < 100)
        wsprintfW(out, L"%u.%u MB", tenths / 10, tenths % 10);
    else
        wsprintfW(out, L"%u MB", (tenths + 5) / 10);
}

void draw_footer()
{
    fill(R(0, H - FOOT, W, H), s.th.panel, 0);
    line(0, H - FOOT + 0.5f, W, H - FOOT + 0.5f, s.th.line);
    WCHAR t[400];
    EngineInfo &e = s.engine;
    const WCHAR *why = current_problem();
    D2D1_COLOR_F tc = s.th.sub;
    if (why || e.status == ST_ERROR) {
        wsprintfW(t, L"%s can't be shown: %s", wall_name(why ? desk_wall() : cfg.current),
                  why ? why : L"see livewall.log (Open folder)");
        tc = s.th.bad;
    } else if (e.status == ST_NOT_RUNNING)
        str_copy(t, L"The wallpaper is not running", 128);
    else {
        /* What the wallpaper costs right now: livewall and the helpers it
           started, as Task Manager counts them. */
        WCHAR mem[80], ram[24], gpu[24];
        if (s.mem.procs) {
            mb_text(s.mem.ram_kb, ram);
            mb_text(s.mem.gpu_kb, gpu);
            wsprintfW(mem, L"Memory %s \x00B7 graphics memory %s", ram, gpu);
        } else
            str_copy(mem, L"Runs in the tray", 80);
        if (e.status == ST_RUNNING && e.fps)
            wsprintfW(t, L"%u frames a second at %u\x00D7%u \x00B7 %s", e.fps, e.w, e.h, mem);
        else
            wsprintfW(t, L"%s \x00B7 %s", status_text(e.status), mem);
    }
    const WCHAR *label = L"Open folder";
    float lw = text_width(label, s.f_small);
    D2D1_RECT_F r = R(W - 14 - lw - 20, H - FOOT + 4, W - 10, H - 4);
    if (s.hover == ID_FOLDER)
        fill(r, s.th.hover, 4);
    text(L"\xE838", R(r.left + 4, r.top, r.left + 18, r.bottom), s.f_icon_s, s.th.sub);
    text(label, R(r.left + 20, r.top, r.right, r.bottom), s.f_small, s.th.sub);
    hit(r, ID_FOLDER);
    hit_label(RB_BUTTON, label, t); /* the status line is read with it */

    /* Which version this is, quietly; a click shows what it brought. */
    const WCHAR *ver = L"v" LW_VERSION_STR;
    float vw = text_width(ver, s.f_label);
    D2D1_RECT_F vr = R(r.left - 6 - vw - 12, H - FOOT + 4, r.left - 6, H - 4);
    if (s.hover == ID_VERSION)
        fill(vr, s.th.hover, 4);
    text(ver, vr, s.f_label, s.hover == ID_VERSION ? s.th.text : s.th.faint, DWRITE_TEXT_ALIGNMENT_CENTER);
    hit(vr, ID_VERSION);
    hit_label(RB_BUTTON, L"livewall version " LW_VERSION_STR, L"what's new");

    /* A newer version is out (update.h): a link to its page. */
    float right = vr.left - 6;
    if (s.update[0] && cfg.update_check) {
        WCHAR news[48];
        wsprintfW(news, L"Get version %s", s.update);
        float nw = text_width(news, s.f_small);
        D2D1_RECT_F u = R(right - nw - 28, H - FOOT + 4, right, H - 4);
        fill(u, s.hover == ID_GET_UPDATE ? s.th.accent : s.th.card, 4);
        text(L"\xE896", R(u.left + 6, u.top, u.left + 20, u.bottom), s.f_icon_s,
             s.hover == ID_GET_UPDATE ? s.th.on_accent : s.th.link);
        text(news, R(u.left + 22, u.top, u.right, u.bottom), s.f_small,
             s.hover == ID_GET_UPDATE ? s.th.on_accent : s.th.text);
        hit(u, ID_GET_UPDATE);
        hit_label(RB_BUTTON, news);
        right = u.left - 6;
    }
    if (s.crash[0]) { /* livewall stopped unexpectedly (crash.h): say so, with Report it and Dismiss */
        const WCHAR *no = L"Dismiss", *yes = L"Report it";
        float dw = text_width(no, s.f_small), rw = text_width(yes, s.f_small);
        D2D1_RECT_F d = R(right - dw - 16, H - FOOT + 4, right, H - 4);
        if (s.hover == ID_CRASH_DISMISS)
            fill(d, s.th.hover, 4);
        text(no, d, s.f_small, s.th.sub, DWRITE_TEXT_ALIGNMENT_CENTER);
        hit(d, ID_CRASH_DISMISS);
        hit_label(RB_BUTTON, L"Dismiss the crash notice");
        D2D1_RECT_F u = R(d.left - 6 - rw - 28, H - FOOT + 4, d.left - 6, H - 4);
        fill(u, s.hover == ID_CRASH_REPORT ? s.th.accent : s.th.card, 4);
        outline(u, s.th.line, 4);
        D2D1_COLOR_F fg = s.hover == ID_CRASH_REPORT ? s.th.on_accent : s.th.text;
        text(L"\xE8BD", R(u.left + 6, u.top, u.left + 20, u.bottom), s.f_icon_s, fg); /* a speech bubble */
        text(yes, R(u.left + 22, u.top, u.right, u.bottom), s.f_small, fg);
        hit(u, ID_CRASH_REPORT);
        right = u.left - 6;
        const WCHAR *n = s.crash + 6; /* crash-YYYYMMDD-HHMMSS-... */
        wsprintfW(t, L"livewall stopped unexpectedly on %.4s-%.2s-%.2s at %.2s:%.2s",
                  n, n + 4, n + 6, n + 9, n + 11);
        hit_label(RB_BUTTON, yes, t);
        tc = s.th.warn;
    }
    if (g_undo.on) { /* a wallpaper was just removed: say so, with Undo */
        const WCHAR *undo = L"Undo";
        float uw = text_width(undo, s.f_small);
        D2D1_RECT_F u = R(right - uw - 30, H - FOOT + 4, right, H - 4);
        fill(u, s.hover == ID_UNDO ? s.th.accent : s.th.card, 4);
        outline(u, s.th.line, 4);
        D2D1_COLOR_F fg = s.hover == ID_UNDO ? s.th.on_accent : s.th.text;
        text(L"\xE7A7", R(u.left + 6, u.top, u.left + 20, u.bottom), s.f_icon_s, fg); /* undo arrow */
        text(undo, R(u.left + 22, u.top, u.right, u.bottom), s.f_small, fg);
        hit(u, ID_UNDO);
        WCHAR say[120];
        wsprintfW(say, L"Undo removing %s", wall_name(g_undo.path));
        hit_label(RB_BUTTON, say);
        right = u.left - 6;
        wsprintfW(t, L"%s removed from your library \x00B7 Ctrl+Z", wall_name(g_undo.path));
        tc = s.th.text;
    }
    text(t, R(14, H - FOOT, right, H), s.f_label, tc);
}

/* ---- crash reports (crash.h) -------------------------------------------- */

/* Adds text to a web address, with everything but letters, digits and -_.~
   written as %XX (UTF-8). */
static void url_add(WCHAR *url, int cap, const WCHAR *text)
{
    static char u8[4096];
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, u8, sizeof u8, nullptr, nullptr) - 1;
    int at = str_len(url);
    for (int i = 0; i < n && at < cap - 4; i++) {
        unsigned char c = (unsigned char)u8[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~')
            url[at++] = c;
        else {
            static const char hex[] = "0123456789ABCDEF";
            url[at++] = '%';
            url[at++] = hex[c >> 4];
            url[at++] = hex[c & 15];
        }
    }
    url[at] = 0;
}

/* "Report it": opens a new GitHub issue with the report filled in. Nothing
   is sent until the user reads it and presses Submit there; the dump file
   stays on this PC. */
void crash_report()
{
    static WCHAR rep[2048], title[160], url[8192];
    crash_read_report(s.crash, rep, 2048);
    str_copy(title, L"livewall stopped unexpectedly", 160);
    for (const WCHAR *p = rep; *p; p++)
        if (str_starts(p, L"Where: ")) {
            int n = 0;
            WCHAR at[100];
            for (p += 7; *p && *p != '\r' && *p != '\n' && n < 99; p++)
                at[n++] = *p;
            at[n] = 0;
            str_cat(title, L" at ", 160);
            str_cat(title, at, 160);
            break;
        }
    str_copy(url, L"https://github.com/manndevani/LiveWallpaper/issues/new?title=", 8192);
    url_add(url, 8192, title);
    str_cat(url, L"&body=", 8192);
    url_add(url, 8192, L"```\n");
    url_add(url, 8192, rep);
    url_add(url, 8192, L"```\n\nWhat were you doing when it stopped? (you can leave this out)\n\n");
#ifdef LW_TEST_SCREENS /* tests read the address from the log instead of opening a browser */
    static char u8[8192];
    log_text(u8, WideCharToMultiByte(CP_UTF8, 0, url, -1, u8, sizeof u8, nullptr, nullptr) - 1);
    log_text("\r\n", 2);
#else
    ShellExecuteW(s.hwnd, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
#endif
    crash_forget();
    s.crash[0] = 0;
    invalidate();
}

/* ---- "Report it" for a scene that looks different from Wallpaper Engine -- */

/* Where key is in the n bytes at b, or null. */
static const char *bytes_find(const char *b, int n, const char *key, int kn)
{
    for (int k = 0; k + kn <= n; k++)
        if (memcmp(b + k, key, kn) == 0)
            return b + k;
    return nullptr;
}

/* What the log says about this scene since it was last opened: "scene:
   opening <project.json>" and the lines about scenes that the same process
   wrote after it (src_scene.c). The scene's place on this PC is cut out
   (replaced by "…"). FALSE if it hasn't been shown yet. */
static BOOL scene_log_report(const WCHAR *wall, WCHAR *out, int cap)
{
    static WCHAR path[MAX_PATH], want[MAX_PATH + 32], line[1200];
    static char key[(MAX_PATH + 32) * 3];
    static const char mark[] = "scene: ";
    char pid[16], *text;
    int len, wn = str_len(wall);
    out[0] = 0;
    app_dir(path);
    str_cat(path, L"\\livewall.log", MAX_PATH);
    if (!file_read(path, 1024 * 1024, &text, &len))
        return FALSE;
    str_copy(want, L"scene: opening ", MAX_PATH + 32);
    str_cat(want, wall, MAX_PATH + 32);
    int kn = WideCharToMultiByte(CP_UTF8, 0, want, -1, key, sizeof key, nullptr, nullptr) - 1, mn = sizeof mark - 1;
    pid[0] = 0;
    for (int i = 0; i < len;) {
        int e = i, pn = 0;
        while (e < len && text[e] != '\n' && text[e] != '\r')
            e++;
        const char *b = text + i, *br = b, *found;
        int n = e - i;
        char lp[16];
        while (br < b + n && *br != '[')
            br++;
        for (const char *q = br; q < b + n && *q != ']' && pn < 15; q++)
            lp[pn++] = *q;
        lp[pn] = 0;
        if (bytes_find(b, n, key, kn)) { /* the newest showing counts */
            memcpy(pid, lp, sizeof pid);
            out[0] = 0;
        } else if (pid[0] && !memcmp(lp, pid, pn + 1) && (found = bytes_find(b, n, mark, mn)) != nullptr) {
            found += mn;
            int c = MultiByteToWideChar(CP_UTF8, 0, found, (int)(b + n - found), line, 1199);
            line[c] = 0;
            for (WCHAR *w = line; wn && w + wn <= line + c; w++)
                if (CompareStringOrdinal(w, wn, wall, wn, TRUE) == CSTR_EQUAL) {
                    WCHAR *t = w, *from = w + wn;
                    *t++ = 0x2026;
                    while ((*t++ = *from++) != 0) /* moves left: a forward copy is safe */
                        ;
                    c -= wn - 1;
                }
            str_cat(out, line, cap);
            str_cat(out, L"\n", cap);
        }
        i = e + 1;
    }
    mem_free(text);
    return out[0] != 0;
}

/* "Report it" beside a scene: opens a new GitHub issue filled in with what
   helps to find the difference (the scene, livewall's and Windows' versions,
   the graphics cards, the screen size and what the scene player said about it).
   Like the crash report, nothing is sent until the user reads it and presses
   Submit there. */
void scene_report()
{
    static WCHAR title[128], id[24], rep[1024], body[4096], line[512], gpus[256], url[8192];
    const WCHAR *wall = desk_wall();
    if (!import_title(wall, title, 128) || !title[0])
        str_copy(title, L"(no title)", 128);
    BOOL ws = import_workshop_id(wall, id, 24);

    typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOW *);
    OSVERSIONINFOW ov;
    memset(&ov, 0, sizeof ov);
    ov.dwOSVersionInfoSize = sizeof ov;
    RtlGetVersionFn rtl = (RtlGetVersionFn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (rtl)
        rtl(&ov);

    gpus[0] = 0;
    IDXGIFactory1 *f = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void **)&f))) {
        IDXGIAdapter1 *a;
        static WCHAR seen[8][128]; /* a card can be listed once per output: name each card once */
        UINT nseen = 0;
        for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; i++) {
            DXGI_ADAPTER_DESC1 d;
            if (SUCCEEDED(a->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                BOOL dup = FALSE;
                for (UINT k = 0; k < nseen && !dup; k++)
                    dup = str_ieq(seen[k], d.Description);
                if (!dup) {
                    if (nseen < 8)
                        str_copy(seen[nseen++], d.Description, 128);
                    str_cat(gpus, gpus[0] ? L", " : L"", 256);
                    str_cat(gpus, d.Description, 256);
                }
            }
            RELEASE(a);
        }
        RELEASE(f);
    }
    if (!gpus[0])
        str_copy(gpus, L"none found", 256);

    wsprintfW(body,
              L"**What looks different from Wallpaper Engine?**\n\n"
              L"(A screenshot from each helps the most: paste them here.)\n\n---\n**Wallpaper:** %s\n",
              title);
    if (ws) {
        wsprintfW(line, L"**Workshop:** https://steamcommunity.com/sharedfiles/filedetails/?id=%s\n", id);
        str_cat(body, line, 4096);
    }
    wsprintfW(line, L"**livewall:** %s \x00B7 **Windows:** %lu.%lu.%lu \x00B7 **Screen:** %d\x00D7%d \x00B7 **Ultra:** %s\n"
                    L"**Graphics:** %s\n\n**What livewall's scene player found:**\n```\n",
              L"" LW_VERSION_STR, ov.dwMajorVersion, ov.dwMinorVersion, ov.dwBuildNumber, GetSystemMetrics(SM_CXSCREEN),
              GetSystemMetrics(SM_CYSCREEN), cfg.scene_ultra ? L"on" : L"off", gpus);
    str_cat(body, line, 4096);
    str_cat(body, scene_log_report(wall, rep, 1024) ? rep : L"(no report yet: show the scene for a few seconds first)", 4096);
    str_cat(body, L"\n```\n", 4096);

    str_copy(line, L"Scene looks different: ", 512);
    str_cat(line, title, 512);
    if (ws) {
        str_cat(line, L" (", 512);
        str_cat(line, id, 512);
        str_cat(line, L")", 512);
    }
    str_copy(url, L"https://github.com/manndevani/LiveWallpaper/issues/new?title=", 8192);
    url_add(url, 8192, line);
    str_cat(url, L"&body=", 8192);
    url_add(url, 8192, body);
#ifdef LW_TEST_SCREENS /* tests read the address from the log instead of opening a browser */
    static char u8[8192];
    log_text(u8, WideCharToMultiByte(CP_UTF8, 0, url, -1, u8, sizeof u8, nullptr, nullptr) - 1);
    log_text("\r\n", 2);
#else
    ShellExecuteW(s.hwnd, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
#endif
}

/* ---- render target ----------------------------------------------------- */

void drop_target()
{
    drop_thumbs();
    RELEASE(s.clock_bmp);
    RELEASE(s.brush);
    RELEASE(s.view_bmp); /* made for this target */
    RELEASE(s.rooms_bmp);
    s.view_dirty = true;
    RELEASE(s.rt);
}

bool create_target()
{
    RECT rc;
    GetClientRect(s.hwnd, &rc);
    float dpi = (float)view_dpi();
    D2D1_RENDER_TARGET_PROPERTIES p =
        D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                     D2D1::PixelFormat(), dpi, dpi);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hp =
        D2D1::HwndRenderTargetProperties(s.hwnd, D2D1::SizeU((UINT32)rc.right, (UINT32)rc.bottom),
                                               D2D1_PRESENT_OPTIONS_RETAIN_CONTENTS); /* view_paint paints only a part */
    if (FAILED(s.d2d->CreateHwndRenderTarget(p, hp, &s.rt)))
        return false;
    s.rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    s.rt->CreateSolidColorBrush(s.th.text, &s.brush);
    return true;
}

void uia_after_paint();

void paint()
{
    if (!s.rt && !create_target())
        return;
    s.rt->BeginDraw();
    s.rt->Clear(s.th.bg);
    s.nhits = 0;
    s.nnotes = 0;
    s.tile_n = 0;
    s.iview = D2D1_RECT_F{};
    bool shown = s.view_shown;
    s.view_shown = false;
    draw_filters();
    s.view_big = s.view_big && view_here();
    if (s.view_big)
        draw_view_big();
    else
        draw_grid();
    draw_inspector();
    if (shown && !s.view_shown)
        view_drop(true);
    draw_footer();
    if (s.focus_visible && s.focus) /* the keyboard focus ring, on top of everything */
        for (int i = 0; i < s.nhits; i++)
            if (s.hits[i].id == s.focus) {
                D2D1_RECT_F r = s.hits[i].r;
                if (s.hits[i].scrolls)
                    s.rt->PushAxisAlignedClip(s.iview, D2D1_ANTIALIAS_MODE_ALIASED);
                outline(R(r.left - 2, r.top - 2, r.right + 2, r.bottom + 2), s.th.text, 6, 2);
                if (s.hits[i].scrolls)
                    s.rt->PopAxisAlignedClip();
                break;
            }
    if (s.rt->EndDraw() == D2DERR_RECREATE_TARGET)
        drop_target();
    uia_after_paint();
}

/* ---- actions ----------------------------------------------------------- */

void refresh_engine()
{
    EngineInfo e = engine_query();
    MemUse m = {};
    DWORD pid = 0;
    HWND h = engine_window();
    if (h && e.status == ST_NOT_RUNNING && s.engine.status != ST_NOT_RUNNING)
        e = s.engine; /* it is there, but busy opening a wallpaper: it answers at the next look */
    if (h)
        GetWindowThreadProcessId(h, &pid);
    if (!pid || !memuse_measure(pid, &m))
        m = MemUse{};
    if (e.status != s.engine.status || e.fps != s.engine.fps || e.w != s.engine.w ||
        m.procs != s.mem.procs || m.ram_kb / 100 != s.mem.ram_kb / 100 || m.gpu_kb / 100 != s.mem.gpu_kb / 100) {
        s.engine = e;
        s.mem = m;
        invalidate();
    }
}

void undo_end();

void apply(bool start)
{
    undo_end(); /* any change ends the Undo of a removal */
    config_save(&cfg);
    if (engine_window())
        engine_reload();
    else if (start)
        engine_start();
    invalidate();
}

/* What add_paths found that it couldn't add, for one message at the end. */
struct AddReport {
    UINT added, skipped;
    WCHAR why[200];  /* the first reason */
    WCHAR what[MAX_PATH]; /* the package it was about */
    bool web_asked, web_ok; /* asked once per batch: add web pages? */
};

/* Measured on a 1080p desktop (docs/FINDINGS.md, 2026-11-23): what a web
   page wallpaper costs next to livewall's own kinds. */
#define WEB_MEMORY_TEXT L"about 100 MB of memory, and more for a busy page,"
#define NATIVE_MEMORY_TEXT L"about 3 MB (a video, about 14 MB)"
/* Web pages aren't made for livewall: they run in Microsoft Edge's
   built-in browser, which costs far more. Say so first, once per batch. */
bool web_allowed(const WCHAR *path, AddReport &r)
{
    if (!web_runtime_present()) {
        if (!r.skipped++) {
            str_copy(r.why, L"it is a web page, and Microsoft Edge WebView2 Runtime (which shows web pages) "
                            L"isn't installed on this PC",
                     200);
            str_copy(r.what, path, MAX_PATH);
        }
        return false;
    }
    if (!r.web_asked) {
        static WCHAR msg[1024];
        r.web_asked = true;
        wsprintfW(msg,
                  L"%s is a web page wallpaper, made for another app.\n\n"
                  L"livewall shows it with Microsoft Edge's built-in browser, which uses " WEB_MEMORY_TEXT
                  L" while it is on screen. livewall's own wallpapers use " NATIVE_MEMORY_TEXT L".\n\n"
                  L"A web page also runs its own code, inside the browser's safety limits. It stays offline "
                  L"unless you turn on \"Let it use the internet\".\n\n"
                  L"You can see what the wallpaper uses at the bottom of this window. Add it anyway?",
                  wall_name(path));
        r.web_ok = MessageBoxW(s.hwnd, msg, L"livewall", MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2) == IDYES;
    }
    return r.web_ok;
}

/* Adds one path: a file, or a Wallpaper Engine / Lively package (import.h).
   A folder that is not a package itself is searched one level down, so
   Steam's whole Workshop folder can be dropped at once. */
void add_one(const WCHAR *path, AddReport &r, bool search)
{
    static WCHAR file[MAX_PATH], why[200];
    ImportResult ir = import_resolve(path, file, why, 200);
    if (ir == IMPORT_OK) {
        path = file;
    } else if (ir != IMPORT_NONE) {
        if (!r.skipped++) {
            str_copy(r.why, why, 200);
            str_copy(r.what, path, MAX_PATH);
        }
        return;
    } else if (GetFileAttributesW(path) & FILE_ATTRIBUTE_DIRECTORY) {
        if (!search || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
            return;
        WCHAR *pat = (WCHAR *)mem_alloc(MAX_PATH * sizeof(WCHAR) * 2), *sub = pat + MAX_PATH;
        WIN32_FIND_DATAW fd;
        if (!pat)
            return;
        str_copy(pat, path, MAX_PATH);
        str_cat(pat, L"\\*", MAX_PATH);
        HANDLE f = FindFirstFileW(pat, &fd);
        if (f != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
                    continue;
                str_copy(sub, path, MAX_PATH);
                str_cat(sub, L"\\", MAX_PATH);
                str_cat(sub, fd.cFileName, MAX_PATH);
                add_one(sub, r, false);
            } while (FindNextFileW(f, &fd));
            FindClose(f);
        }
        mem_free(pat);
        return;
    }
    if (kind_of(path) == KIND_WEB && !web_allowed(path, r))
        return;
    if (kind_of(path) == KIND_MODEL && model_problem(path, why, 200)) { /* say it now, not after it was chosen */
        if (!r.skipped++) {
            str_copy(r.why, why, 200);
            str_copy(r.what, path, MAX_PATH);
        }
        return;
    }
    if (lib_add(&cfg, path) && !r.added++)
        set_desk_wall(path); /* show the first one right away */
}

/* Adds files to the library and shows the first one. Returns false when none
   of them is a kind livewall can show. */
bool add_paths(const WCHAR *const *paths, UINT n)
{
    static AddReport r;
    memset(&r, 0, sizeof r);
    for (UINT i = 0; i < n; i++)
        add_one(paths[i], r, true);
    if (r.added) {
        if (s.filter != MODELS || kind_of(cfg.lib[cfg.lib_count - 1]) != KIND_MODEL)
            s.filter = 0;
        s.scroll = 1e6f; /* scroll to the end, where new items are */
        apply(true);
    }
    if (r.skipped) {
        static WCHAR msg[MAX_PATH + 600];
        if (r.skipped == 1)
            wsprintfW(msg, L"livewall can't show %s:\n%s.", path_file(r.what), r.why);
        else
            wsprintfW(msg, L"%u of these can't be shown. The first, %s:\n%s.", r.skipped, path_file(r.what), r.why);
        if (r.added)
            str_cat(msg, L"\n\nThe others were added.", MAX_PATH + 600);
        if (kind_of(r.what) != KIND_MODEL) /* a package from another app */
            str_cat(msg,
                    L"\n\nlivewall shows video, GIF, picture, web page and scene wallpapers from Wallpaper Engine and "
                    L"Lively.",
                    MAX_PATH + 600);
        MessageBoxW(s.hwnd, msg, L"livewall", MB_ICONINFORMATION);
        return true; /* already explained */
    }
    return r.added > 0;
}

void use_wall(const WCHAR *id);

/* Click on a card of the Steam page: into the library, as wallpapers in use
   are, and used for what the open tab is about. Steam's file stays where it is. */
void steam_pick(int i)
{
    static WCHAR path[MAX_PATH];
    static AddReport r;
    bool have = false;
    str_copy(path, s.steam[i]->file, MAX_PATH); /* the list may be read again while a question is open */
    for (UINT k = 0; k < cfg.lib_count; k++)
        have = have || str_ieq(cfg.lib[k], path);
    if (!have) {
        memset(&r, 0, sizeof r);
        if (kind_of(path) == KIND_WEB && !web_allowed(path, r)) {
            if (r.skipped) {
                static WCHAR msg[MAX_PATH + 300];
                wsprintfW(msg, L"livewall can't show %s:\n%s.", wall_name(path), r.why);
                MessageBoxW(s.hwnd, msg, L"livewall", MB_ICONINFORMATION);
            }
            return;
        }
        if (!lib_add(&cfg, path)) {
            library_full();
            return;
        }
    }
    use_wall(path);
}

/* Files and folders dragged onto the window from File Explorer. */
void drop_files(HDROP drop)
{
    static WCHAR names[16][MAX_PATH];
    const WCHAR *list[16];
    UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0), k = 0;
    for (UINT i = 0; i < n && k < 16; i++)
        if (DragQueryFileW(drop, i, names[k], MAX_PATH)) {
            list[k] = names[k];
            k++;
        }
    DragFinish(drop);
    SetForegroundWindow(s.hwnd);
    if (!add_paths(list, k))
        MessageBeep(MB_ICONWARNING); /* not a video, picture, GIF or shader */
}

/* Steam's Wallpaper Engine folder, if there is one, in a file dialog's side list. */
void add_workshop_place(IFileOpenDialog *dlg)
{
    static WCHAR ws[MAX_PATH];
    IShellItem *place = nullptr;
    if (import_workshop_dir(ws) && SUCCEEDED(SHCreateItemFromParsingName(ws, nullptr, IID_PPV_ARGS(&place)))) {
        dlg->AddPlace(place, FDAP_TOP);
        RELEASE(place);
    }
}

/* The paths picked in a dialog, added (add_paths). */
void add_picked(IFileOpenDialog *dlg)
{
    IShellItemArray *items = nullptr;
    if (FAILED(dlg->GetResults(&items)))
        return;
    DWORD n = 0;
    static PWSTR picked[64];
    UINT k = 0;
    items->GetCount(&n);
    for (DWORD i = 0; i < n && k < 64; i++) {
        IShellItem *it = nullptr;
        if (SUCCEEDED(items->GetItemAt(i, &it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &picked[k])))
            k++;
        RELEASE(it);
    }
    RELEASE(items);
    add_paths(picked, k);
    for (UINT i = 0; i < k; i++)
        CoTaskMemFree(picked[i]);
}

/* "Choose a folder": a Wallpaper Engine or Lively wallpaper's folder, or a
   folder of them such as Steam's Workshop folder (add_one looks one level
   down), so nobody has to find the .json inside. */
void add_folders()
{
    IFileOpenDialog *dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    FILEOPENDIALOGOPTIONS o = 0;
    add_workshop_place(dlg);
    dlg->GetOptions(&o);
    dlg->SetOptions(o | FOS_PICKFOLDERS | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Add a wallpaper's folder");
    if (SUCCEEDED(dlg->Show(s.hwnd)))
        add_picked(dlg);
    RELEASE(dlg);
}

void add_files()
{
    IFileOpenDialog *dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    static const COMDLG_FILTERSPEC types[] = {
        {L"Wallpapers", L"*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.wmv;*.avi;*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.tif;"
                        L"*.tiff;*.jxr;*.hlsl;*.fx;*.glsl;*.frag;*.html;*.htm;*.glb;project.json;LivelyInfo.json;*.zip;*.rar;*.7z"},
        {L"Videos", L"*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.wmv;*.avi"},
        {L"Images and GIFs", L"*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.tif;*.tiff;*.jxr"},
        {L"Shaders (HLSL, GLSL)", L"*.hlsl;*.fx;*.glsl;*.frag"},
        {L"Wallpaper Engine and Lively", L"project.json;LivelyInfo.json;*.zip;*.rar;*.7z"},
        {L"Web pages", L"*.html;*.htm"},
        {L"3D models (GLB)", L"*.glb"},
    };
    FILEOPENDIALOGOPTIONS o = 0;
    const UINT count = sizeof types / sizeof types[0];
    bool model = s.filter == MODELS;
    dlg->SetFileTypes(count, types);
    if (model)
        dlg->SetFileTypeIndex(count); /* the last one: 3D models */
    else
        add_workshop_place(dlg);
    dlg->GetOptions(&o);
    dlg->SetOptions(o | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(model ? L"Import 3D models" : L"Add wallpapers");
    if (SUCCEEDED(dlg->Show(s.hwnd)))
        add_picked(dlg);
    RELEASE(dlg);
}

/* ---- lock screen ------------------------------------------------------- */

/* Waits for a WinRT async call, keeping the window painted. */
bool wait_async(IUnknown *op)
{
    ABI::Windows::Foundation::IAsyncInfo *info = nullptr;
    ABI::Windows::Foundation::AsyncStatus st = ABI::Windows::Foundation::AsyncStatus::Started;
    if (FAILED(op->QueryInterface(IID_PPV_ARGS(&info))))
        return false;
    DWORD t0 = GetTickCount();
    while (SUCCEEDED(info->get_Status(&st)) && st == ABI::Windows::Foundation::AsyncStatus::Started &&
           GetTickCount() - t0 < 15000) {
        MSG m;
        while (PeekMessageW(&m, nullptr, WM_PAINT, WM_PAINT, PM_REMOVE))
            DispatchMessageW(&m);
        Sleep(15);
    }
    info->Release();
    return st == ABI::Windows::Foundation::AsyncStatus::Completed;
}

template <typename T> HRESULT factory(const WCHAR *cls, T **out)
{
    HSTRING_HEADER h;
    HSTRING name;
    HRESULT hr = WindowsCreateStringReference(cls, (UINT32)str_len(cls), &h, &name);
    return SUCCEEDED(hr) ? RoGetActivationFactory(name, __uuidof(T), (void **)out) : hr;
}

/* Hands a PNG to Windows as the lock screen picture. */
bool set_lock_image(const WCHAR *png)
{
#ifdef LW_TEST_SCREENS /* a test copy leaves the user's lock screen alone; the picture it made can be looked at */
    log_line(L"lock screen picture made, not handed to Windows: %s", png);
    return true;
#endif
    using namespace ABI::Windows::Storage;
    using namespace ABI::Windows::System::UserProfile;
    IStorageFileStatics *files = nullptr;
    ILockScreenStatics *lock = nullptr;
    ABI::Windows::Foundation::IAsyncOperation<StorageFile *> *get = nullptr;
    ABI::Windows::Foundation::IAsyncAction *set = nullptr;
    IStorageFile *file = nullptr;
    HSTRING_HEADER h;
    HSTRING path;
    bool ok = false;
    if (SUCCEEDED(factory(RuntimeClass_Windows_Storage_StorageFile, &files)) &&
        SUCCEEDED(factory(RuntimeClass_Windows_System_UserProfile_LockScreen, &lock)) &&
        SUCCEEDED(WindowsCreateStringReference(png, (UINT32)str_len(png), &h, &path)) &&
        SUCCEEDED(files->GetFileFromPathAsync(path, &get)) && wait_async(get) &&
        SUCCEEDED(get->GetResults(&file)) && SUCCEEDED(lock->SetImageFileAsync(file, &set)))
        ok = wait_async(set);
    RELEASE(set);
    RELEASE(file);
    RELEASE(get);
    RELEASE(lock);
    RELEASE(files);
    return ok;
}

/* Renders the lock screen wallpaper at the screen's size and makes it the
   Windows lock screen picture, so the screen saver and the sign-in screen
   look alike. */
void update_lock_picture()
{
    UINT w = (UINT)GetSystemMetrics(SM_CXSCREEN), h = (UINT)GetSystemMetrics(SM_CYSCREEN);
    if (w > 3840 || h > 2160) { /* plenty for a still picture */
        h = h * 3840 / w;
        w = 3840;
    }
    if (!w || !h)
        return;
    HCURSOR old = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514) /* IDC_WAIT */));
    WCHAR png[MAX_PATH];
    app_dir(png);
    str_cat(png, L"\\lockscreen.png", MAX_PATH);
    BYTE *px = (BYTE *)mem_alloc((SIZE_T)w * h * 4);
    const WCHAR *id = cfg.lock[0] ? cfg.lock : cfg.current;
    source_model(id, TRUE, cfg.lock_show[SHOW_LOOK] != SHOW_SAME ? cfg.lock_show[SHOW_LOOK] : cfg.model_look);
    bool ok = px && preview_begin() && preview_render(id, w, h, preview_time(id, 8.0), px) &&
              preview_save_png(png, w, h, px);
    mem_free(px);
    if (!s.thumb_posted)
        preview_end();
    if (ok)
        ok = set_lock_image(png);
    log_line(L"lock screen picture %s", ok ? L"set" : L"could not be set");
    SetCursor(old);
}

void lock_changed()
{
    apply(false); /* the engine doesn't show these, but it saves the file too: it has to know them */
    if (cfg.lock_picture)
        update_lock_picture();
}

/* show_get's k was changed, on the open tab. The still picture on Windows' lock
   screen only shows a model's look, so it is made again for that alone. */
void show_changed(ShowKey k)
{
    apply(false);
    if (k == SHOW_LOOK && cfg.lock_picture && (s.tab == 1 || cfg.lock_show[k] == SHOW_SAME) &&
        kind_of(cfg.lock[0] ? cfg.lock : cfg.current) == KIND_MODEL)
        update_lock_picture();
}

void grace_put_back();

void set_lock(BOOL on, UINT minutes, BOOL secure)
{
    if (!lock_apply(on, minutes, secure))
        MessageBoxW(s.hwnd, L"Windows did not accept the screen saver setting.", L"livewall", MB_ICONWARNING);
    if (!on || !secure)
        grace_put_back(); /* "Ask for PIN right away" only matters with both on */
    refresh_lock();
    s.note_say = true;
    invalidate();
}

/* "Ask for PIN right away": Windows' screen saver grace period, 0 or back to
   Windows' default (the value removed). It is a machine-wide setting, so
   Windows asks for admin rights (UAC) and reg.exe makes the change; livewall
   itself never runs elevated. Cancelling the prompt changes nothing. */
/* Sets the grace period to `secs` (digits), or removes it ("-" or empty:
   Windows' default). Returns true if the value is now as asked. */
bool grace_write(HWND owner, const WCHAR *secs)
{
    static WCHAR args[300];
    bool remove = !secs[0] || secs[0] == '-';
    if (remove)
        wsprintfW(args, L"delete \"HKLM\\%s\" /v %s /f", GRACE_KEY, GRACE_VALUE);
    else
        wsprintfW(args, L"add \"HKLM\\%s\" /v %s /t REG_SZ /d %s /f", GRACE_KEY, GRACE_VALUE, secs);
    SHELLEXECUTEINFOW ex;
    memset(&ex, 0, sizeof ex);
    ex.cbSize = sizeof ex;
    ex.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    ex.hwnd = owner;
    ex.lpVerb = L"runas";
    /* Full path: a bare "reg.exe" is looked up in the current folder first,
       and this one runs with admin rights. */
    WCHAR reg[MAX_PATH + 16];
    GetSystemDirectoryW(reg, MAX_PATH);
    str_cat(reg, L"\\reg.exe", MAX_PATH + 16);
    ex.lpFile = reg;
    ex.lpParameters = args;
    ex.nShow = SW_HIDE;
    if (ShellExecuteExW(&ex) && ex.hProcess) {
        WaitForSingleObject(ex.hProcess, 10000);
        CloseHandle(ex.hProcess);
    }
    int want = 0, now = lock_grace_raw();
    for (const WCHAR *p = secs; *p >= '0' && *p <= '9'; p++)
        want = want * 10 + (*p - '0');
    bool ok = remove ? now < 0 : now == want;
    log_line(L"grace period %s %s: now %d s", remove ? L"removed" : L"set to", remove ? L"" : secs, now);
    return ok;
}

/* The switch. Turning it on remembers what Windows had, so turning it off
   (or exiting livewall, see grace_restore_run) puts that back. */
void set_grace(bool zero)
{
    if (zero) {
        if (!cfg.grace_before[0]) {
            int was = lock_grace_raw();
            if (was < 0)
                str_copy(cfg.grace_before, L"-", 16);
            else
                wsprintfW(cfg.grace_before, L"%d", was);
        }
        if (grace_write(s.hwnd, L"0"))
            config_save(&cfg);
        else
            cfg.grace_before[0] = 0;
    } else if (grace_write(s.hwnd, cfg.grace_before[0] ? cfg.grace_before : L"-")) {
        cfg.grace_before[0] = 0;
        config_save(&cfg);
    }
    refresh_lock();
    invalidate();
}

/* Puts Windows' grace period back if livewall changed it: when the screen
   saver or its password is turned off here. */
void grace_put_back()
{
    if (cfg.grace_before[0] && grace_write(s.hwnd, cfg.grace_before)) {
        cfg.grace_before[0] = 0;
        config_save(&cfg);
    }
}

void set_slider(int id, float px)
{
    if (is_prop_slider(id)) { /* a page's own setting, in its own steps */
        Prop &p = s.props->p[id - ID_PROP];
        D2D1_RECT_F t = s.slider[2 + id - ID_PROP];
        double v = p.min + clampf((px - t.left) / (t.right - t.left), 0, 1) * (p.max - p.min);
        v = p.min + (double)(__int64)((v - p.min) / p.step + 0.5) * p.step;
        prop_num_lit(v > p.max ? p.max : v, p.step, p.lit);
        invalidate();
        return;
    }
    int row = pose_row(id);
    D2D1_RECT_F t = s.slider[id == ID_SPEED ? 0 : id == ID_CLSIZE ? CLOCK_SLOT : row >= 0 ? POSE_SLOT + id - ID_POSE : 1];
    float v = clampf((px - t.left) / (t.right - t.left), 0, 1);
    if (row >= 0) {
        int lo, hi, step = kPoseSlider[row].drag;
        pose_range(kPoseSlider[row].k, &lo, &hi);
        pose_set(kPoseSlider[row].k, round_to((lo + v * (hi - lo)) / step) * step);
    } else if (id == ID_SPEED)
        show_set(SHOW_SPEED, (UINT)(25 + v * 175 + 0.5f) / 5 * 5); /* 0.25x .. 2.00x in 0.05 steps */
    else if (id == ID_CLSIZE)
        cfg.clock_size = (UINT)(CLOCK_SIZE_MIN + v * (CLOCK_SIZE_MAX - CLOCK_SIZE_MIN) + 2.5f) / 5 * 5;
    else
        show_set(SHOW_BRIGHTNESS, (UINT)(20 + v * 80 + 0.5f));
    invalidate();
}

/* The screen picker's menu: all screens, or one of them. */
void pick_screen()
{
    WCHAR label[64];
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (s.screen == 0 ? MF_CHECKED : 0), 1, L"All screens");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    for (int i = 0; i < s.nscreens; i++) {
        const WCHAR *own = config_wall_for(&cfg, s.screens[i].id);
        wsprintfW(label, L"Screen %d%s%s", i + 1, s.screens[i].primary ? L" (main)" : L"",
                  own != cfg.current ? L"  \x00B7  its own wallpaper" : L"");
        AppendMenuW(m, MF_STRING | (s.screen == i + 1 ? MF_CHECKED : 0), 2 + i, label);
    }
    D2D1_RECT_F r = {};
    for (int i = 0; i < s.nhits; i++)
        if (s.hits[i].id == ID_SCREENS)
            r = s.hits[i].r;
    UINT dpi = view_dpi();
    POINT p = {(LONG)(r.left * dpi / 96), (LONG)(r.bottom * dpi / 96 + 2)};
    ClientToScreen(s.hwnd, &p);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, p.x, p.y, 0, s.hwnd,
                              nullptr);
    DestroyMenu(m);
    if (cmd) {
        s.screen = (int)cmd - 1;
        s.scroll = 0;
        invalidate();
    }
}

/* ---- undo a removal ---------------------------------------------------- */
/* Removing a wallpaper happens at once, with Undo offered in the status bar
   (and Ctrl+Z) until the next change, instead of a "Are you sure?" box:
   the advice of Material, elementary and others for anything that can be
   taken back. Removing deletes no file, only the entry and the settings that
   pointed at it, so Undo puts back exactly those. What the desktop showed is
   put back only if nothing has changed it since (Display, Undo above). */

void display_get(Display *d)
{
    str_copy(d->current, cfg.current, MAX_PATH);
    d->n = cfg.screen_count;
    for (UINT k = 0; k < cfg.screen_count && k < SCREEN_MAX; k++) {
        str_copy(d->id[k], cfg.screen_id[k], SCREEN_ID_MAX);
        str_copy(d->wall[k], cfg.screen_wall[k], MAX_PATH);
    }
}

bool display_same(const Display *a, const Display *b)
{
    if (!str_ieq(a->current, b->current) || a->n != b->n)
        return false;
    for (UINT k = 0; k < a->n && k < SCREEN_MAX; k++)
        if (!str_ieq(a->id[k], b->id[k]) || !str_ieq(a->wall[k], b->wall[k]))
            return false;
    return true;
}

void display_set(const Display *d)
{
    str_copy(cfg.current, d->current, MAX_PATH);
    cfg.screen_count = d->n;
    for (UINT k = 0; k < d->n && k < SCREEN_MAX; k++) {
        str_copy(cfg.screen_id[k], d->id[k], SCREEN_ID_MAX);
        str_copy(cfg.screen_wall[k], d->wall[k], MAX_PATH);
    }
}

void uia_say(const WCHAR *t);

void undo_end() { g_undo.on = false; }

void undo_remove()
{
    if (!g_undo.on)
        return;
    g_undo.on = false;
    const WCHAR *p = g_undo.path;
    if (!lib_add(&cfg, p)) { /* the library filled up meanwhile */
        invalidate();
        return;
    }
    UINT at = g_undo.index < cfg.lib_count ? g_undo.index : cfg.lib_count - 1;
    for (UINT k = cfg.lib_count - 1; k > at; k--) /* lib_add put it last: back to its place */
        str_copy(cfg.lib[k], cfg.lib[k - 1], MAX_PATH);
    str_copy(cfg.lib[at], p, MAX_PATH);
    static Display now; /* (too big for the stack) */
    display_get(&now);
    if (display_same(&now, &g_undo.after))
        display_set(&g_undo.before);
    if (g_undo.rot >= 0 && rot_index(&cfg, p) < 0 && cfg.rot_count < ROT_MAX) {
        UINT r = (UINT)g_undo.rot < cfg.rot_count ? (UINT)g_undo.rot : cfg.rot_count;
        for (UINT k = cfg.rot_count; k > r; k--)
            str_copy(cfg.rot[k], cfg.rot[k - 1], MAX_PATH);
        str_copy(cfg.rot[r], p, MAX_PATH);
        cfg.rot_count++;
    }
    bool lock = g_undo.lock && !cfg.lock[0];
    if (lock)
        str_copy(cfg.lock, p, MAX_PATH);
    apply(false);
    if (lock && cfg.lock_picture)
        update_lock_picture();
    WCHAR say[160];
    wsprintfW(say, L"%s is back", wall_name(p));
    uia_say(say);
}

/* A click on a wallpaper: for the lock screen, the "Change wallpaper" list or
   the desktop, whichever is open. */
void use_wall(const WCHAR *id)
{
    if (s.tab == 1) {
        str_copy(cfg.lock, id, MAX_PATH);
        lock_changed();
    } else if (s.rot) {
        rot_toggle(id);
    } else {
        s.apps = s.scenes = s.rules = s.clock = s.appset = s.place = s.rooms = false;
        set_desk_wall(id);
        apply(true);
        if (!cfg.lock[0] && cfg.lock_picture)
            update_lock_picture();
    }
}

void activate(int id)
{
    if (id == ID_UNDO) {
        undo_remove();
        return;
    }
    if (id >= ID_REMOVE && id < ID_REMOVE + LIB_MAX) {
        UINT i = (UINT)(id - ID_REMOVE);
        Undo &u = g_undo;
        str_copy(u.path, cfg.lib[i], MAX_PATH);
        u.index = i;
        u.rot = rot_index(&cfg, cfg.lib[i]);
        u.lock = str_ieq(cfg.lib[i], cfg.lock) != FALSE;
        display_get(&u.before);
        for (UINT k = cfg.screen_count; k-- > 0;) /* screens showing it show the rest again */
            if (str_ieq(cfg.screen_wall[k], cfg.lib[i]))
                config_set_wall(&cfg, cfg.screen_id[k], cfg.current);
        if (str_ieq(cfg.lib[i], cfg.current))
            str_copy(cfg.current, g_builtins[0].id, MAX_PATH);
        for (UINT k = cfg.screen_count; k-- > 0;)
            if (str_ieq(cfg.screen_wall[k], cfg.current))
                config_set_wall(&cfg, cfg.screen_id[k], cfg.current);
        normalize_screens();
        if (str_ieq(cfg.lib[i], cfg.lock))
            cfg.lock[0] = 0;
        rot_remove(cfg.lib[i]);
        lib_remove(&cfg, i);
        apply(false); /* (which ends the undo of anything removed before) */
        display_get(&u.after);
        u.on = true;
        WCHAR say[200];
        wsprintfW(say, L"%s removed. Press Ctrl+Z to undo.", wall_name(u.path));
        uia_say(say);
    } else if (id >= ID_CARD && id < ID_CARD + (int)item_count()) {
        use_wall(item_id((UINT)(id - ID_CARD)));
    } else if (id >= ID_STEAM && id < ID_STEAM + s.steam_n) {
        steam_pick(id - ID_STEAM);
    } else if (id >= ID_TAB && id < ID_TAB + 2) {
        s.tab = id - ID_TAB;
        s.iscroll = 0;
        refresh_lock();
        invalidate();
    } else if (id == ID_LOCK_SAME) {
        if (cfg.lock[0])
            cfg.lock[0] = 0;
        else
            str_copy(cfg.lock, cfg.current, MAX_PATH);
        lock_changed();
    } else if (id == ID_LOCK_ON) {
        /* Ask for the password by default: a screen saver that unlocks the PC
           for anyone would be a step back from the normal lock. */
        set_lock(!s.lock.ours, s.lock.minutes, s.lock.ours ? s.lock.secure : TRUE);
    } else if (id >= ID_LOCK_WAIT && id < ID_LOCK_WAIT + 5) {
        set_lock(TRUE, kWait[id - ID_LOCK_WAIT], s.lock.secure);
    } else if (id == ID_LOCK_SECURE) {
        set_lock(TRUE, s.lock.minutes, !s.lock.secure);
    } else if (id == ID_LOCK_GRACE) {
        set_grace(!s.grace_zero);
    } else if (id == ID_LOCK_HOTKEY) {
        cfg.lock_hotkey = !cfg.lock_hotkey;
        apply(false); /* the engine owns the shortcut */
    } else if (id == ID_LOCK_PICTURE) {
        cfg.lock_picture = !cfg.lock_picture;
        config_save(&cfg);
        if (cfg.lock_picture)
            update_lock_picture();
        invalidate();
    } else if (id == ID_LOCK_PREVIEW) {
        WCHAR exe[MAX_PATH];
        if (GetModuleFileNameW(nullptr, exe, MAX_PATH))
            ShellExecuteW(s.hwnd, L"open", exe, L"/s", nullptr, SW_SHOWNORMAL);
    } else if (id >= ID_GCARD && id < ID_GCARD + s.gcount) {
        gallery_pick(id - ID_GCARD);
    } else if (id == ID_GRETRY) {
        gallery_load();
    } else if (id == ID_GSHARE) {
        ShellExecuteW(s.hwnd, L"open", GALLERY_SHARE_URL, nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == ID_ADD) {
        add_files();
    } else if (id == ID_ADD_DIR) {
        add_folders();
    } else if (id == ID_SCREENS) {
        pick_screen();
    } else if (id >= ID_FILTER && id < ID_FILTER + FILTERS) {
        s.filter = id - ID_FILTER;
        s.view_big = false;
        s.scroll = 0;
        if (s.filter == STEAM) {
            steam_find();
            steam_post();
        }
        invalidate();
    } else if (id == ID_PAUSE) {
        engine_pause(s.engine.status == ST_PAUSED ? 0 : 1);
        Sleep(60);
        refresh_engine();
    } else if (id == ID_ENGINE) {
        if (engine_window())
            engine_stop(TRUE);
        else
            engine_start();
        Sleep(250);
        refresh_engine();
    } else if (id == ID_COVERED) {
        cfg.pause_covered = !cfg.pause_covered;
        apply(false);
    } else if (id == ID_BATTERY) {
        cfg.pause_battery = !cfg.pause_battery;
        apply(false);
    } else if (id == ID_IGPU) {
        cfg.low_power = !cfg.low_power;
        apply(false);
    } else if (id == ID_AUTOSTART) {
        bool on = !s.autostart;
        HCURSOR old = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514) /* IDC_WAIT */));
        if (autostart_apply(on)) {
            s.autostart = on;
            cfg.autostart = on;
            if (on)
                autostart_command(cfg.autostart_exe);
        }
        SetCursor(old);
        apply(false);
    } else if (id >= ID_FPS && id < ID_FPS + FPS_N) {
        cfg.fps = kFps[id - ID_FPS];
        apply(false);
    } else if (id >= ID_QUALITY && id < ID_QUALITY + 2) {
        cfg.scale = kQuality[id - ID_QUALITY];
        apply(false);
    } else if (id >= ID_BREATH && id < ID_BREATH + BREATHS) {
        show_set(SHOW_BREATH, (UINT)(id - ID_BREATH));
        show_changed(SHOW_BREATH);
    } else if (id >= ID_LOOK && id < ID_LOOK + LOOKS) {
        show_set(SHOW_LOOK, (UINT)(id - ID_LOOK));
        show_changed(SHOW_LOOK);
    } else if (id >= ID_FIT && id < ID_FIT + 3) {
        cfg.fit = (Fit)(id - ID_FIT);
        apply(false);
    } else if (id == ID_FOLDER) {
        WCHAR dir[MAX_PATH];
        app_dir(dir);
        ShellExecuteW(s.hwnd, L"open", dir, nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == ID_VERSION) { /* this version's release notes: a fixed address */
        ShellExecuteW(s.hwnd, L"open", L"https://github.com/manndevani/LiveWallpaper/releases/tag/v" LW_VERSION_STR, nullptr,
                      nullptr, SW_SHOWNORMAL);
    } else if (id == ID_CRASH_REPORT) {
        crash_report();
    } else if (id == ID_CRASH_DISMISS) {
        crash_forget();
        s.crash[0] = 0;
        invalidate();
    } else if (id == ID_GET_UPDATE || (id == ID_CHECK_UPDATE && s.update[0] && s.ucheck != 1)) {
        ShellExecuteW(s.hwnd, L"open", UPDATE_PAGE, nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == ID_CHECK_UPDATE) {
        check_update();
    } else if (id == ID_UPDATES) {
        cfg.update_check = !cfg.update_check;
        apply(false);
    } else if (id == ID_CLOCK) {
        s.clock = true;
        invalidate();
    } else if (id == ID_CLBACK) {
        s.clock = false;
        RELEASE(s.clock_bmp);
        invalidate();
    } else if (id >= ID_CLSTYLE && id < ID_CLSTYLE + CLOCK_STYLES) {
        cfg.clock = (UINT)(id - ID_CLSTYLE);
        apply(false);
    } else if (id == ID_CLRESET) {
        cfg.clock_x = cfg.clock_y = CLOCK_AUTO;
        cfg.clock_screen[0] = 0;
        apply(false);
    } else if (id == ID_RULES) {
        s.rules = true;
        invalidate();
    } else if (id == ID_RUBACK) {
        s.rules = false;
        invalidate();
    } else if (id == ID_APPSET) {
        s.appset = !s.appset;
        invalidate();
    } else if (id == ID_APBACK) {
        s.appset = false;
        invalidate();
    } else if (id == ID_OWN_SOUND) {
        cfg.own_sound = !cfg.own_sound;
        apply(false);
    } else if (id >= ID_MOVE && id < ID_MOVE + MOVES) {
        pose_set(POSE_MOVE, id - ID_MOVE);
        s.view_spin = false;
        pose_changed();
    } else if (id == ID_VIEW_RESET) {
        pose_reset();
    } else if (id == ID_VIEW_SPIN) {
        view_spin(!s.view_spin);
    } else if (id == ID_VIEW_BIG) {
        s.view_big = !s.view_big;
        invalidate();
    } else if (id == ID_PLACE || id == ID_PLBACK) {
        s.place = id == ID_PLACE;
        invalidate();
    } else if (id == ID_ROOMS || id == ID_ROBACK) {
        s.rooms = id == ID_ROOMS;
        if (s.rooms)
            s.rooms_from = s.iscroll;
        s.iscroll = s.rooms ? 0 : s.rooms_from;
        invalidate();
    } else if (id >= ID_ROOM && id <= ID_ROOM + ROOMS) {
        pose_set(POSE_ROOM, id - ID_ROOM);
        pose_changed();
    } else if (id == ID_LIGHT) {
        pick_light();
    } else if (id == ID_LOCK_FOLLOW) {
        for (int k = 0; k < SHOW_KEYS; k++)
            cfg.lock_show[k] = SHOW_SAME;
        if (kind_of(shown_id()) == KIND_MODEL)
            pose_lock_follow(shown_id());
        s.pose_stale = true;
        show_changed(SHOW_LOOK);
    } else if (id == ID_WEB_SOUND) {
        cfg.scene_sound = !cfg.scene_sound;
        apply(false);
    } else if (id == ID_APPS) {
        s.apps = true;
        invalidate();
    } else if (id == ID_ABACK) {
        s.apps = false;
        invalidate();
    } else if (id == ID_SCENES) {
        s.scenes = true;
        invalidate();
    } else if (id == ID_SBACK) {
        s.scenes = false;
        invalidate();
    } else if (id == ID_SULTRA) {
        cfg.scene_ultra = !cfg.scene_ultra;
        apply(false); /* the scene picks it up without starting again (src_scene.c) */
    } else if (id == ID_SSOUND) {
        cfg.scene_sound = !cfg.scene_sound;
        apply(false);
    } else if (id == ID_SMEDIA) {
        cfg.scene_media = !cfg.scene_media;
        apply(false);
    } else if (id == ID_SREPORT) {
        scene_report();
    } else if (id == ID_ROT) {
        s.rot = true;
        invalidate();
    } else if (id == ID_RBACK) {
        s.rot = false;
        invalidate();
    } else if (id == ID_RON) {
        cfg.rot_on = !cfg.rot_on;
        if (cfg.rot_on && !cfg.rot_count)
            rot_add(cfg.current); /* a start: the one showing now */
        apply(false);
    } else if (id == ID_REVERY) {
        pick_every();
    } else if (id >= ID_RORDER && id < ID_RORDER + 2) {
        cfg.rot_shuffle = id - ID_RORDER;
        apply(false);
    } else if (id == ID_RCLEAR) {
        cfg.rot_count = 0;
        apply(false);
    } else if (id == ID_AADD) {
        pick_pause_app();
    } else if (id >= ID_AREMOVE && id < ID_AREMOVE + PAUSE_APP_MAX) {
        remove_pause_app((UINT)(id - ID_AREMOVE));
    } else if (id == ID_CRESET) {
        props_reset(s.props_for);
        s.props_for[0] = 0; /* read the defaults again */
        if (engine_window())
            engine_reload();
        invalidate();
    } else if (id >= ID_PROP && id < ID_PROP + PROP_MAX) {
        activate_prop(id - ID_PROP);
    } else if (id == ID_WEB_NET) {
        cfg.web_internet = !cfg.web_internet;
        apply(false); /* the engine starts the page again */
    }
}

/* ---- keyboard ---------------------------------------------------------- */
/* Focus is a hit id, so the Tab order is the drawing order and Enter does
   what a click does (Windows' and W3C's conventions): Tab and Shift+Tab move
   between groups, the arrow keys move inside one (the grid of wallpapers, a
   row of choices, a slider), Space or Enter presses, Escape goes back. */

/* A row of choices (filters, frame cap, ...): the id of its first, else 0. */
int row_of(int id)
{
    static const int range[][2] = {{ID_FILTER, FILTERS}, {ID_FPS, FPS_N},       {ID_QUALITY, 2}, {ID_FIT, 3},
                                   {ID_TAB, 2},          {ID_LOCK_WAIT, 5}, {ID_RORDER, 2},
                                   {ID_BREATH, BREATHS}, {ID_LOOK, LOOKS}, {ID_CLSTYLE, CLOCK_STYLES},
                                   {ID_MOVE, MOVES}, {ID_ROOM, ROOMS + 1}};
    for (UINT i = 0; i < sizeof range / sizeof range[0]; i++)
        if (id >= range[i][0] && id < range[i][0] + range[i][1])
            return range[i][0];
    return 0;
}

/* Controls that form one Tab stop: the id of the group. */
int group_of(int id)
{
    if ((id >= ID_CARD && id < ID_REMOVE) || id == ID_ADD || id == ID_ADD_DIR || (id >= ID_GCARD && id < ID_GCARD + GALLERY_MAX) ||
        id == ID_GSHARE || (id >= ID_STEAM && id < ID_STEAM + STEAM_MAX))
        return ID_CARD;
    int row = row_of(id);
    return row ? row : id;
}

bool is_slider(int id) { return id == ID_SPEED || id == ID_BRIGHT || id == ID_CLSIZE || pose_row(id) >= 0 || is_prop_slider(id); }

int tile_index(int id)
{
    for (int k = 0; k < s.tile_n; k++)
        if (s.tile_id[k] == id)
            return k;
    return -1;
}

/* Scrolls the grid so tile k is whole. */
void tile_show(int k)
{
    float view = s.grid.bottom - s.grid.top;
    float top = PADG + (k / COLS) * (s.tile_ch + GAP), bottom = top + s.tile_ch;
    if (top - s.scroll < PADG)
        s.scroll = top - PADG;
    else if (bottom - s.scroll > view - PADG)
        s.scroll = bottom - view + PADG;
    s.scroll = clampf(s.scroll, 0, s.scroll_max);
}

void focus_set(int id)
{
    s.focus = id;
    s.focus_visible = true;
    int k = tile_index(id);
    if (k >= 0)
        tile_show(k);
    for (int i = 0; i < s.nhits; i++) /* a setting scrolled out of sight: bring it in */
        if (s.hits[i].id == id && s.hits[i].scrolls) {
            D2D1_RECT_F r = s.hits[i].r;
            if (r.top < s.iview.top + 6)
                s.iscroll -= s.iview.top + 6 - r.top;
            else if (r.bottom > s.iview.bottom - 6)
                s.iscroll += r.bottom - (s.iview.bottom - 6);
            s.iscroll = clampf(s.iscroll, 0, s.iscroll_max);
            break;
        }
    invalidate();
}

/* Into a group: its chosen member (the wallpaper showing, the selected
   choice), else its first. */
void focus_group(int g)
{
    if (g == ID_CARD && s.tile_n) {
        focus_set(s.tile_id[s.tile_cur >= 0 ? s.tile_cur : 0]);
        return;
    }
    int first = 0;
    for (int i = 0; i < s.nhits; i++)
        if (group_of(s.hits[i].id) == g) {
            if (s.hits[i].sel) {
                focus_set(s.hits[i].id);
                return;
            }
            if (!first)
                first = s.hits[i].id;
        }
    if (first)
        focus_set(first);
}

void tab_move(int dir)
{
    int groups[200], ng = 0, cur = -1;
    for (int i = 0; i < s.nhits; i++) {
        int g = group_of(s.hits[i].id), k = 0;
        while (k < ng && groups[k] != g)
            k++;
        if (k == ng)
            groups[ng++] = g;
    }
    if (!ng)
        return;
    if (s.focus)
        for (int k = 0; k < ng; k++)
            if (groups[k] == group_of(s.focus))
                cur = k;
    if (cur < 0) /* nothing yet, or it went away: from the start (or the end) */
        cur = dir > 0 ? ng - 1 : 0;
    focus_group(groups[(cur + dir + ng) % ng]);
}

/* Arrow keys in a slider: a step; Page Up/Down: a big step; Home/End: the ends. */
void slider_key(int id, UINT vk)
{
    int dir = vk == VK_LEFT || vk == VK_DOWN || vk == VK_NEXT || vk == VK_HOME ? -1 : 1;
    bool big = vk == VK_PRIOR || vk == VK_NEXT, end = vk == VK_HOME || vk == VK_END;
    if (is_prop_slider(id)) {
        Prop &p = s.props->p[id - ID_PROP];
        double v = prop_num(p.lit) + dir * p.step * (big ? 10 : 1);
        if (end)
            v = dir < 0 ? p.min : p.max;
        prop_num_lit(v < p.min ? p.min : v > p.max ? p.max : v, p.step, p.lit);
    } else if (pose_row(id) >= 0) {
        const auto &p = kPoseSlider[pose_row(id)];
        int lo, hi;
        pose_range(p.k, &lo, &hi);
        pose_set(p.k, end ? (dir < 0 ? lo : hi) : pose()->v[p.k] + dir * (big ? p.big : p.step));
    } else if (id == ID_SPEED) {
        int v = (int)show_get(SHOW_SPEED) + dir * (big ? 25 : 5);
        show_set(SHOW_SPEED, end ? (dir < 0 ? 25 : 200) : (UINT)(v < 25 ? 25 : v > 200 ? 200 : v));
    } else if (id == ID_CLSIZE) {
        int v = (int)cfg.clock_size + dir * (big ? 25 : 5), lo = CLOCK_SIZE_MIN, hi = CLOCK_SIZE_MAX;
        cfg.clock_size = end ? (UINT)(dir < 0 ? lo : hi) : (UINT)(v < lo ? lo : v > hi ? hi : v);
    } else {
        int v = (int)show_get(SHOW_BRIGHTNESS) + dir * (big ? 20 : 5);
        show_set(SHOW_BRIGHTNESS, end ? (dir < 0 ? 20 : 100) : (UINT)(v < 20 ? 20 : v > 100 ? 100 : v));
    }
    s.key_slider = id; /* saved when the key is let go: one reload, not one per repeat */
    invalidate();
}

/* Opening a panel moves focus into it; Back returns it to the row that opened it. */
void press(int id)
{
    static const int pair[][2] = {{ID_APPS, ID_ABACK}, {ID_ROT, ID_RBACK}, {ID_SCENES, ID_SBACK},
                                   {ID_RULES, ID_RUBACK}, {ID_APPSET, ID_APBACK}, {ID_CLOCK, ID_CLBACK}, {ID_PLACE, ID_PLBACK},
                                   {ID_ROOMS, ID_ROBACK}};
    activate(id);
    for (UINT i = 0; i < sizeof pair / sizeof pair[0]; i++) {
        if (id == pair[i][0])
            focus_set(pair[i][1]);
        else if (id == pair[i][1])
            focus_set(pair[i][0]);
    }
}

bool on_key(UINT vk)
{
    bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    if (vk == 'Z' && ctrl) { /* Ctrl+Z: put back the wallpaper just removed */
        undo_remove();
        return true;
    }
    if (vk == VK_TAB && ctrl) { /* Ctrl+Tab: the Desktop / Lock screen switch */
        activate(ID_TAB + (s.tab ? 0 : 1));
        focus_group(ID_TAB);
        return true;
    }
    if (vk == VK_TAB) {
        tab_move(shift ? -1 : 1);
        return true;
    }
    if (vk == VK_ESCAPE) {
        if (s.appset)
            press(ID_APBACK);
        else if (s.tab == 0 && s.apps)
            press(ID_ABACK);
        else if (s.tab == 0 && s.rot)
            press(ID_RBACK);
        else if (s.tab == 0 && s.scenes)
            press(ID_SBACK);
        else if (s.tab == 0 && s.clock)
            press(ID_CLBACK);
        else if (s.tab == 0 && s.rules)
            press(ID_RUBACK);
        else if (s.view_big)
            press(ID_VIEW_BIG);
        else if (s.place && view_here())
            press(ID_PLBACK);
        else if (rooms_here() && view_here())
            press(ID_ROBACK);
        else
            DestroyWindow(s.hwnd);
        return true;
    }
    if (!s.focus)
        return false;
    int id = s.focus, g = group_of(id);
    bool arrow = vk >= VK_PRIOR && vk <= VK_DOWN; /* Page Up/Down, End, Home, the four arrows */
    if (arrow || vk == VK_SPACE || vk == VK_RETURN || vk == VK_DELETE) { /* from here on, show where focus is */
        s.focus_visible = true;
        invalidate();
    }
    if (arrow && is_slider(id)) {
        slider_key(id, vk);
        return true;
    }
    if (arrow && id == ID_CLMAP) {
        clock_key(vk);
        return true;
    }
    if (id == ID_VIEW && vk >= VK_LEFT && vk <= VK_DOWN) {
        view_key(vk, shift);
        return true;
    }
    if (arrow && g == ID_CARD && s.tile_n) {
        int k = tile_index(id), n = s.tile_n;
        if (k < 0)
            k = 0;
        else if (vk == VK_LEFT) k--;
        else if (vk == VK_RIGHT) k++;
        else if (vk == VK_UP) k -= COLS;
        else if (vk == VK_DOWN) k += COLS;
        else if (vk == VK_PRIOR) k -= COLS * 2;
        else if (vk == VK_NEXT) k += COLS * 2;
        else if (vk == VK_HOME) k = 0;
        else if (vk == VK_END) k = n - 1;
        focus_set(s.tile_id[k < 0 ? 0 : k >= n ? n - 1 : k]);
        return true;
    }
    if (arrow && row_of(id)) { /* a row of choices: the arrows choose, as in a radio group */
        int members[16], m = 0, at = 0;
        for (int i = 0; i < s.nhits && m < 16; i++)
            if (group_of(s.hits[i].id) == g) {
                if (s.hits[i].id == id)
                    at = m;
                members[m++] = s.hits[i].id;
            }
        int to = vk == VK_HOME ? 0 : vk == VK_END ? m - 1 : vk == VK_LEFT || vk == VK_UP ? at - 1 : at + 1;
        if (m && to >= 0 && to < m && to != at) {
            activate(members[to]);
            focus_set(members[to]);
        }
        return true;
    }
    if (vk == VK_SPACE || vk == VK_RETURN) {
        if (!is_slider(id))
            press(id);
        return true;
    }
    if (vk == VK_DELETE && id >= ID_CARD && id < ID_CARD + (int)item_count() && !s.rot && s.tab == 0) {
        UINT i = (UINT)(id - ID_CARD);
        if (i >= g_builtin_count) { /* a wallpaper the user added: as its ✕ does */
            int k = tile_index(id);
            activate(ID_REMOVE + (int)(i - g_builtin_count));
            paint(); /* the grid's new order */
            if (s.tile_n)
                focus_set(s.tile_id[k < s.tile_n ? k : s.tile_n - 1]);
        }
        return true;
    }
    return false;
}

/* The text box of a page setting: Enter keeps what was typed, Escape drops it,
   Tab keeps it and moves on. */
WNDPROC g_edit_proc;
LRESULT CALLBACK edit_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_CHAR && (w == '\r' || w == 27 || w == '\t'))
        return 0; /* no beep */
    if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE || w == VK_TAB)) {
        int row = s.edit_row;
        if (w == VK_ESCAPE)
            s.edit_cancel = true;
        SetFocus(s.hwnd); /* EN_KILLFOCUS ends the edit */
        s.focus = ID_PROP + row;
        if (w == VK_TAB)
            tab_move(GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
        else
            focus_set(s.focus);
        return 0;
    }
    return CallWindowProcW(g_edit_proc, h, m, w, l);
}

/* ---- screen readers ---------------------------------------------------- */
/* Windows can't see controls that are only drawn, so the window describes
   them itself through UI Automation (Microsoft's "server-side provider"):
   a root for the window and one element per control, made from the same
   list of hits that the mouse and keyboard use, so it is never out of date.
   An element is only a hit id; it looks itself up on every question and
   says "not available" once its control is gone. uiautomationcore.dll is
   loaded only when a screen reader (or another UI Automation client) asks. */

/* Questions are answered on the window's own thread (UseComThreading). On any
   other, GetFocus() is empty and no control ever says it has the focus. */
const ProviderOptions kUiaOptions = (ProviderOptions)(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);

struct UiaApi {
    HMODULE dll;
    LRESULT(WINAPI *ret)(HWND, WPARAM, LPARAM, IRawElementProviderSimple *);
    HRESULT(WINAPI *host)(HWND, IRawElementProviderSimple **);
    HRESULT(WINAPI *event)(IRawElementProviderSimple *, EVENTID);
    HRESULT(WINAPI *prop)(IRawElementProviderSimple *, PROPERTYID, VARIANT, VARIANT);
    HRESULT(WINAPI *structure)(IRawElementProviderSimple *, StructureChangeType, int *, int);
    BOOL(WINAPI *listening)();
    HRESULT(WINAPI *disconnect)(IRawElementProviderSimple *);
    HRESULT(WINAPI *notify)(IRawElementProviderSimple *, NotificationKind, NotificationProcessing, BSTR, BSTR); /* may be missing (Windows 10 before 1709) */
} uia;

bool uia_load()
{
    if (uia.dll)
        return uia.ret != nullptr;
    uia.dll = LoadLibraryExW(L"uiautomationcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!uia.dll)
        return false;
    *(FARPROC *)&uia.host = GetProcAddress(uia.dll, "UiaHostProviderFromHwnd");
    *(FARPROC *)&uia.event = GetProcAddress(uia.dll, "UiaRaiseAutomationEvent");
    *(FARPROC *)&uia.prop = GetProcAddress(uia.dll, "UiaRaiseAutomationPropertyChangedEvent");
    *(FARPROC *)&uia.structure = GetProcAddress(uia.dll, "UiaRaiseStructureChangedEvent");
    *(FARPROC *)&uia.listening = GetProcAddress(uia.dll, "UiaClientsAreListening");
    *(FARPROC *)&uia.disconnect = GetProcAddress(uia.dll, "UiaDisconnectProvider");
    *(FARPROC *)&uia.notify = GetProcAddress(uia.dll, "UiaRaiseNotificationEvent");
    if (uia.host && uia.event && uia.prop && uia.structure && uia.listening && uia.disconnect)
        *(FARPROC *)&uia.ret = GetProcAddress(uia.dll, "UiaReturnRawElementProvider");
    return uia.ret != nullptr;
}

/* Screen readers read a copy of the controls taken after each paint: their
   questions can arrive in the middle of one (while the window waits on the
   engine), when the list is only half drawn. */
void uia_snapshot()
{
    int k = 0;
    s.uia_n = 0;
    for (int i = 0; i <= s.nhits; i++) {
        for (; k < s.nnotes && s.notes[k].at == i; k++) {
            Hit &h = s.uia_hits[s.uia_n++];
            memset(&h, 0, sizeof h);
            h.r = s.notes[k].r;
            h.id = ID_NOTE + k;
            h.role = RB_NOTE;
        }
        if (i < s.nhits)
            s.uia_hits[s.uia_n++] = s.hits[i];
    }
    memcpy(s.uia_notes, s.notes, sizeof s.notes);
}

const Hit *uia_find(int id)
{
    for (int i = 0; i < s.uia_n; i++)
        if (s.uia_hits[i].id == id)
            return &s.uia_hits[i];
    return nullptr;
}

int uia_at(float x, float y)
{
    for (int i = s.uia_n - 1; i >= 0; i--) /* last drawn is on top */
        if (inside(s.uia_hits[i].r, x, y))
            return s.uia_hits[i].id;
    return 0;
}

const Hit *hit_find(int id)
{
    for (int i = 0; i < s.nhits; i++)
        if (s.hits[i].id == id)
            return &s.hits[i];
    return nullptr;
}

void *uia_alloc(SIZE_T n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n); }

/* A slider's range, in the units it shows: speed 0.25–2.00, brightness
   20–100 %, a page setting its own. */
bool slider_range(int id, double *v, double *lo, double *hi, double *step, double *big)
{
    if (id == ID_SPEED) {
        *v = show_get(SHOW_SPEED) / 100.0, *lo = 0.25, *hi = 2, *step = 0.05, *big = 0.25;
    } else if (id == ID_BRIGHT) {
        *v = show_get(SHOW_BRIGHTNESS), *lo = 20, *hi = 100, *step = 5, *big = 20;
    } else if (id == ID_CLSIZE) {
        *v = cfg.clock_size, *lo = CLOCK_SIZE_MIN, *hi = CLOCK_SIZE_MAX, *step = 5, *big = 25;
    } else if (pose_row(id) >= 0) {
        const auto &p = kPoseSlider[pose_row(id)];
        int a, b;
        pose_range(p.k, &a, &b);
        *v = pose()->v[p.k], *lo = a, *hi = b, *step = p.step, *big = p.big;
    } else if (is_prop_slider(id)) {
        Prop &p = s.props->p[id - ID_PROP];
        *v = prop_num(p.lit), *lo = p.min, *hi = p.max, *step = p.step, *big = p.step * 10;
    } else {
        return false;
    }
    return true;
}

/* A screen reader setting a slider: as dragging it does. */
void slider_set(int id, double v)
{
    double cur, lo, hi, step, big;
    if (!slider_range(id, &cur, &lo, &hi, &step, &big))
        return;
    v = v < lo ? lo : v > hi ? hi : v;
    if (id == ID_SPEED) {
        show_set(SHOW_SPEED, (UINT)(v * 100 + 0.5));
        apply(false);
    } else if (id == ID_BRIGHT) {
        show_set(SHOW_BRIGHTNESS, (UINT)(v + 0.5));
        apply(false);
    } else if (id == ID_CLSIZE) {
        cfg.clock_size = (UINT)(v + 0.5);
        apply(false);
    } else if (pose_row(id) >= 0) {
        pose_set(kPoseSlider[pose_row(id)].k, round_to((float)v));
        pose_changed();
    } else {
        Prop &p = s.props->p[id - ID_PROP];
        prop_num_lit(v, p.step, p.lit);
        prop_commit(id - ID_PROP);
    }
    invalidate();
}

VARIANT var_bool(bool b)
{
    VARIANT v;
    v.vt = VT_BOOL;
    v.boolVal = b ? VARIANT_TRUE : VARIANT_FALSE;
    return v;
}

VARIANT var_int(int i)
{
    VARIANT v;
    v.vt = VT_I4;
    v.lVal = i;
    return v;
}

VARIANT var_str(const WCHAR *t)
{
    VARIANT v;
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(t);
    return v;
}

struct UiaRoot;
IRawElementProviderSimple *uia_elem(int id);
float dip(int px);

/* One control. */
struct UiaElem : IRawElementProviderSimple, IRawElementProviderFragment, IInvokeProvider, IToggleProvider,
                 ISelectionItemProvider, IRangeValueProvider, IValueProvider {
    LONG refs;
    int id;

    const Hit *h() { return IsWindow(s.hwnd) ? uia_find(id) : nullptr; }

    /* IUnknown, shared by every interface */
    STDMETHODIMP QueryInterface(REFIID r, void **o) override
    {
        *o = nullptr;
        if (r == __uuidof(IUnknown) || r == __uuidof(IRawElementProviderSimple))
            *o = static_cast<IRawElementProviderSimple *>(this);
        else if (r == __uuidof(IRawElementProviderFragment))
            *o = static_cast<IRawElementProviderFragment *>(this);
        else if (r == __uuidof(IInvokeProvider))
            *o = static_cast<IInvokeProvider *>(this);
        else if (r == __uuidof(IToggleProvider))
            *o = static_cast<IToggleProvider *>(this);
        else if (r == __uuidof(ISelectionItemProvider))
            *o = static_cast<ISelectionItemProvider *>(this);
        else if (r == __uuidof(IRangeValueProvider))
            *o = static_cast<IRangeValueProvider *>(this);
        else if (r == __uuidof(IValueProvider))
            *o = static_cast<IValueProvider *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG n = InterlockedDecrement(&refs);
        if (!n)
            HeapFree(GetProcessHeap(), 0, this);
        return (ULONG)n;
    }

    /* IRawElementProviderSimple */
    STDMETHODIMP get_ProviderOptions(ProviderOptions *o) override
    {
        *o = kUiaOptions;
        return S_OK;
    }
    STDMETHODIMP GetPatternProvider(PATTERNID p, IUnknown **o) override
    {
        *o = nullptr;
        const Hit *x = h();
        if (!x)
            return UIA_E_ELEMENTNOTAVAILABLE;
        Role r = x->role;
        if (p == UIA_InvokePatternId && (r == RB_BUTTON || r == RB_ITEM))
            *o = static_cast<IInvokeProvider *>(this);
        else if (p == UIA_TogglePatternId && r == RB_TOGGLE)
            *o = static_cast<IToggleProvider *>(this);
        else if (p == UIA_SelectionItemPatternId && (r == RB_RADIO || r == RB_TAB || r == RB_ITEM))
            *o = static_cast<ISelectionItemProvider *>(this);
        else if ((p == UIA_RangeValuePatternId || p == UIA_ValuePatternId) && r == RB_SLIDER) {
            if (p == UIA_RangeValuePatternId)
                *o = static_cast<IRangeValueProvider *>(this);
            else
                *o = static_cast<IValueProvider *>(this);
        }
        if (*o)
            AddRef();
        return S_OK;
    }
    STDMETHODIMP GetPropertyValue(PROPERTYID p, VARIANT *v) override
    {
        v->vt = VT_EMPTY;
        const Hit *x = h();
        if (!x)
            return UIA_E_ELEMENTNOTAVAILABLE;
        static const int type[] = {UIA_ButtonControlTypeId, UIA_ButtonControlTypeId,  UIA_RadioButtonControlTypeId,
                                   UIA_TabItemControlTypeId, UIA_SliderControlTypeId, UIA_ListItemControlTypeId,
                                   UIA_TextControlTypeId};
        switch (p) {
        case UIA_NamePropertyId: *v = var_str(x->role == RB_NOTE ? s.uia_notes[id - ID_NOTE].text : x->name); break;
        case UIA_ControlTypePropertyId: *v = var_int(type[x->role]); break;
        case UIA_AutomationIdPropertyId: {
            WCHAR t[16];
            wsprintfW(t, L"%d", id);
            *v = var_str(t);
            break;
        }
        case UIA_IsKeyboardFocusablePropertyId: *v = var_bool(x->role != RB_NOTE); break;
        case UIA_IsEnabledPropertyId: *v = var_bool(true); break;
        case UIA_HasKeyboardFocusPropertyId: *v = var_bool(s.focus == id && GetFocus() == s.hwnd); break;
        case UIA_PositionInSetPropertyId:
        case UIA_SizeOfSetPropertyId: { /* "2 of 6" in a row of choices or the grid */
            int g = group_of(id), at = 0, n = 0;
            if (!row_of(id) && g != ID_CARD)
                break;
            for (int i = 0; i < s.uia_n; i++)
                if (group_of(s.uia_hits[i].id) == g) {
                    n++;
                    if (s.uia_hits[i].id == id)
                        at = n;
                }
            *v = var_int(p == UIA_PositionInSetPropertyId ? at : n);
            break;
        }
        }
        return S_OK;
    }
    STDMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple **o) override
    {
        *o = nullptr;
        return S_OK;
    }

    /* IRawElementProviderFragment */
    STDMETHODIMP Navigate(NavigateDirection d, IRawElementProviderFragment **o) override;
    STDMETHODIMP GetRuntimeId(SAFEARRAY **o) override
    {
        int ids[2] = {UiaAppendRuntimeId, id};
        *o = SafeArrayCreateVector(VT_I4, 0, 2);
        if (!*o)
            return E_OUTOFMEMORY;
        for (LONG i = 0; i < 2; i++)
            SafeArrayPutElement(*o, &i, &ids[i]);
        return S_OK;
    }
    STDMETHODIMP get_BoundingRectangle(UiaRect *r) override
    {
        r->left = r->top = r->width = r->height = 0;
        const Hit *x = h();
        if (!x)
            return UIA_E_ELEMENTNOTAVAILABLE;
        double k = view_dpi() / 96.0;
        POINT o = {0, 0};
        ClientToScreen(s.hwnd, &o);
        r->left = o.x + x->r.left * k;
        r->top = o.y + x->r.top * k;
        r->width = (x->r.right - x->r.left) * k;
        r->height = (x->r.bottom - x->r.top) * k;
        return S_OK;
    }
    STDMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY **o) override
    {
        *o = nullptr;
        return S_OK;
    }
    STDMETHODIMP SetFocus() override
    {
        const Hit *x = h();
        if (!x)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (x->role == RB_NOTE)
            return UIA_E_INVALIDOPERATION;
        focus_set(id);
        return S_OK;
    }
    STDMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot **o) override;

    /* Patterns. A press goes through the window's messages, so a screen
       reader isn't kept waiting while it opens a menu or a file picker. */
    HRESULT post()
    {
        if (!h())
            return UIA_E_ELEMENTNOTAVAILABLE;
        PostMessageW(s.hwnd, WM_APP_UIA_PRESS, (WPARAM)id, 0);
        return S_OK;
    }
    STDMETHODIMP Invoke() override { return post(); }
    STDMETHODIMP Toggle() override { return post(); }
    STDMETHODIMP get_ToggleState(ToggleState *t) override
    {
        const Hit *x = h();
        *t = x && x->on ? ToggleState_On : ToggleState_Off;
        return x ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
    STDMETHODIMP Select() override
    {
        const Hit *x = h();
        return x && x->on ? S_OK : post();
    }
    STDMETHODIMP AddToSelection() override { return Select(); }
    STDMETHODIMP RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    STDMETHODIMP get_IsSelected(BOOL *b) override
    {
        const Hit *x = h();
        *b = x && x->on;
        return x ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
    STDMETHODIMP get_SelectionContainer(IRawElementProviderSimple **o) override
    {
        *o = nullptr;
        return S_OK;
    }
    HRESULT range(int which, double *out)
    {
        double r[5];
        *out = 0;
        if (!h() || !slider_range(id, &r[0], &r[1], &r[2], &r[3], &r[4]))
            return UIA_E_ELEMENTNOTAVAILABLE;
        *out = r[which];
        return S_OK;
    }
    STDMETHODIMP SetValue(double v) override
    {
        if (!h())
            return UIA_E_ELEMENTNOTAVAILABLE;
        slider_set(id, v);
        return S_OK;
    }
    STDMETHODIMP get_Value(double *v) override { return range(0, v); }
    STDMETHODIMP get_Minimum(double *v) override { return range(1, v); }
    STDMETHODIMP get_Maximum(double *v) override { return range(2, v); }
    STDMETHODIMP get_SmallChange(double *v) override { return range(3, v); }
    STDMETHODIMP get_LargeChange(double *v) override { return range(4, v); }
    STDMETHODIMP get_IsReadOnly(BOOL *b) override
    {
        *b = FALSE;
        return S_OK;
    }
    /* IValueProvider: the value as shown ("1.25×", "80%"); set through RangeValue */
    STDMETHODIMP SetValue(LPCWSTR) override { return UIA_E_INVALIDOPERATION; }
    STDMETHODIMP get_Value(BSTR *b) override
    {
        const Hit *x = h();
        *b = x ? SysAllocString(x->value) : nullptr;
        return x ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
};

/* The window itself: Windows describes it (its title, its place); this adds
   the controls inside. */
struct UiaRoot : IRawElementProviderSimple, IRawElementProviderFragment, IRawElementProviderFragmentRoot {
    LONG refs;

    STDMETHODIMP QueryInterface(REFIID r, void **o) override
    {
        *o = nullptr;
        if (r == __uuidof(IUnknown) || r == __uuidof(IRawElementProviderSimple))
            *o = static_cast<IRawElementProviderSimple *>(this);
        else if (r == __uuidof(IRawElementProviderFragment))
            *o = static_cast<IRawElementProviderFragment *>(this);
        else if (r == __uuidof(IRawElementProviderFragmentRoot))
            *o = static_cast<IRawElementProviderFragmentRoot *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG n = InterlockedDecrement(&refs);
        if (!n)
            HeapFree(GetProcessHeap(), 0, this);
        return (ULONG)n;
    }

    STDMETHODIMP get_ProviderOptions(ProviderOptions *o) override
    {
        *o = kUiaOptions;
        return S_OK;
    }
    STDMETHODIMP GetPatternProvider(PATTERNID, IUnknown **o) override
    {
        *o = nullptr;
        return S_OK;
    }
    STDMETHODIMP GetPropertyValue(PROPERTYID, VARIANT *v) override
    {
        v->vt = VT_EMPTY;
        return S_OK;
    }
    STDMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple **o) override
    {
        *o = nullptr;
        return IsWindow(s.hwnd) ? uia.host(s.hwnd, o) : UIA_E_ELEMENTNOTAVAILABLE;
    }

    STDMETHODIMP Navigate(NavigateDirection d, IRawElementProviderFragment **o) override
    {
        *o = nullptr;
        if (!IsWindow(s.hwnd))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (s.uia_n && (d == NavigateDirection_FirstChild || d == NavigateDirection_LastChild))
            *o = static_cast<UiaElem *>(uia_elem(s.uia_hits[d == NavigateDirection_FirstChild ? 0 : s.uia_n - 1].id));
        return S_OK; /* its parent and siblings are Windows' to tell */
    }
    STDMETHODIMP GetRuntimeId(SAFEARRAY **o) override
    {
        *o = nullptr;
        return S_OK;
    }
    STDMETHODIMP get_BoundingRectangle(UiaRect *r) override
    {
        r->left = r->top = r->width = r->height = 0;
        return S_OK;
    }
    STDMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY **o) override
    {
        *o = nullptr;
        return S_OK;
    }
    STDMETHODIMP SetFocus() override { return S_OK; }
    STDMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot **o) override
    {
        *o = this;
        AddRef();
        return S_OK;
    }

    STDMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment **o) override
    {
        *o = nullptr;
        if (!IsWindow(s.hwnd))
            return UIA_E_ELEMENTNOTAVAILABLE;
        POINT p = {(LONG)x, (LONG)y};
        ScreenToClient(s.hwnd, &p);
        int id = uia_at(dip(p.x), dip(p.y));
        if (id)
            *o = static_cast<UiaElem *>(uia_elem(id));
        return S_OK;
    }
    STDMETHODIMP GetFocus(IRawElementProviderFragment **o) override
    {
        *o = nullptr;
        if (s.focus && IsWindow(s.hwnd) && uia_find(s.focus))
            *o = static_cast<UiaElem *>(uia_elem(s.focus));
        return S_OK;
    }
};

IRawElementProviderSimple *uia_elem(int id)
{
    void *m = uia_alloc(sizeof(UiaElem));
    if (!m)
        return nullptr;
    UiaElem *e = new (m, Place()) UiaElem;
    e->refs = 1;
    e->id = id;
    return static_cast<IRawElementProviderSimple *>(e);
}

STDMETHODIMP UiaElem::Navigate(NavigateDirection d, IRawElementProviderFragment **o)
{
    *o = nullptr;
    const Hit *x = h();
    if (!x)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (d == NavigateDirection_Parent)
        return !s.uia_root ? UIA_E_ELEMENTNOTAVAILABLE
                           : s.uia_root->QueryInterface(__uuidof(IRawElementProviderFragment), (void **)o);
    int i = (int)(x - s.uia_hits);
    if (d == NavigateDirection_NextSibling && i + 1 < s.uia_n)
        *o = static_cast<UiaElem *>(uia_elem(s.uia_hits[i + 1].id));
    else if (d == NavigateDirection_PreviousSibling && i > 0)
        *o = static_cast<UiaElem *>(uia_elem(s.uia_hits[i - 1].id));
    return S_OK;
}

STDMETHODIMP UiaElem::get_FragmentRoot(IRawElementProviderFragmentRoot **o)
{
    *o = nullptr;
    return s.uia_root ? s.uia_root->QueryInterface(__uuidof(IRawElementProviderFragmentRoot), (void **)o)
                      : UIA_E_ELEMENTNOTAVAILABLE;
}

/* WM_GETOBJECT: the one answer Microsoft asks for, both for UI Automation
   and for older (MSAA) screen readers, which Windows then bridges. */
LRESULT uia_get_object(HWND h, WPARAM w, LPARAM l)
{
    LONG which = (LONG)l;
    if ((which != UiaRootObjectId && which != OBJID_CLIENT) || !uia_load())
        return DefWindowProcW(h, WM_GETOBJECT, w, l);
    if (!s.uia_root) {
        void *m = uia_alloc(sizeof(UiaRoot));
        if (!m)
            return DefWindowProcW(h, WM_GETOBJECT, w, l);
        UiaRoot *r = new (m, Place()) UiaRoot;
        r->refs = 1;
        s.uia_root = static_cast<IRawElementProviderSimple *>(r);
        uia_snapshot();
    }
    return uia.ret(h, w, l, s.uia_root);
}

/* After each paint, tell a listening screen reader what changed: the focus
   moved, the control with focus changed (a switch turned, a slider moved, a
   choice made), or the controls themselves changed (a panel opened). */
void uia_after_paint()
{
    if (!s.uia_root)
        return;
    uia_snapshot();
    bool say = s.note_say;
    s.note_say = false;
    if (!uia.listening())
        return;
    if (say && s.nnotes)
        uia_say(s.notes[s.nnotes - 1].text);
    UINT ids = 2166136261u;
    for (int i = 0; i < s.uia_n; i++)
        ids = (ids ^ (UINT)s.uia_hits[i].id) * 16777619u;
    if (ids != s.uia_ids) {
        s.uia_ids = ids;
        uia.structure(s.uia_root, StructureChangeType_ChildrenInvalidated, nullptr, 0);
    }
    const Hit *f = s.focus && GetFocus() == s.hwnd ? uia_find(s.focus) : nullptr;
    UINT state = 0;
    if (f) {
        state = 2166136261u ^ (UINT)f->on;
        for (const WCHAR *t = f->name; *t; t++)
            state = (state ^ *t) * 16777619u;
        for (const WCHAR *t = f->value; *t; t++)
            state = (state ^ *t) * 16777619u;
    }
    int fid = f ? s.focus : 0;
    if (fid != s.uia_focus) {
        s.uia_focus = fid;
        s.uia_state = state;
        if (f) {
            IRawElementProviderSimple *e = uia_elem(fid);
            if (e) {
                uia.event(e, UIA_AutomationFocusChangedEventId);
                e->Release();
            }
        }
        return;
    }
    if (f && state != s.uia_state) {
        s.uia_state = state;
        IRawElementProviderSimple *e = uia_elem(fid);
        if (!e)
            return;
        VARIANT none;
        none.vt = VT_EMPTY;
        if (f->role == RB_TOGGLE)
            uia.prop(e, UIA_ToggleToggleStatePropertyId, none, var_int(f->on ? ToggleState_On : ToggleState_Off));
        else if (f->role == RB_SLIDER) {
            double v, lo, hi, st, big;
            if (slider_range(fid, &v, &lo, &hi, &st, &big)) {
                VARIANT d;
                d.vt = VT_R8;
                d.dblVal = v;
                uia.prop(e, UIA_RangeValueValuePropertyId, none, d);
            }
            VARIANT t = var_str(f->value);
            uia.prop(e, UIA_ValueValuePropertyId, none, t);
            VariantClear(&t);
        } else if (f->on && (f->role == RB_RADIO || f->role == RB_TAB || f->role == RB_ITEM))
            uia.event(e, UIA_SelectionItem_ElementSelectedEventId);
        else {
            VARIANT t = var_str(f->name);
            uia.prop(e, UIA_NamePropertyId, none, t);
            VariantClear(&t);
        }
        e->Release();
    }
}

/* Something a screen reader should say that no control shows by focus
   (a removal and its Undo). */
void uia_say(const WCHAR *t)
{
    if (!s.uia_root || !uia.notify || !uia.listening())
        return;
    BSTR text = SysAllocString(t), act = SysAllocString(L"livewall.library");
    if (text && act)
        uia.notify(s.uia_root, NotificationKind_ActionCompleted, NotificationProcessing_ImportantMostRecent, text,
                   act);
    SysFreeString(text);
    SysFreeString(act);
}

/* The window is closing: screen readers let go of the controls. */
void uia_close()
{
    if (!s.uia_root)
        return;
    uia.ret(s.hwnd, 0, 0, nullptr);
    uia.disconnect(s.uia_root);
    s.uia_root->Release();
    s.uia_root = nullptr;
}

/* ---- window ------------------------------------------------------------ */

float dip(int px) { return px * 96.0f / (float)view_dpi(); }

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        paint();
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (s.rt)
            s.rt->Resize(D2D1::SizeU(LOWORD(l), HIWORD(l)));
        return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (s.rt)
            s.rt->SetDpi((float)view_dpi(), (float)view_dpi());
        invalidate();
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (w == SPI_SETHIGHCONTRAST || (l && !lstrcmpW((LPCWSTR)l, L"ImmersiveColorSet"))) {
            load_theme();
            invalidate();
        }
        check_zoom();
        return 0;
    case WM_SYSCOLORCHANGE: /* a high contrast theme was turned on, off or changed */
        load_theme();
        invalidate();
        return 0;
    case WM_DWMCOLORIZATIONCOLORCHANGED:
        load_theme();
        invalidate();
        return 0;
    case WM_DISPLAYCHANGE:
        refresh_screens();
        invalidate();
        break;
    case WM_ACTIVATE:
        s.active = LOWORD(w) != WA_INACTIVE;
        if (!s.active)
            view_drop(false);
        if (LOWORD(w) != WA_INACTIVE && !s.drag) { /* pick up changes made from the tray */
            note_input();
            config_load(&cfg);
            refresh_engine();
            refresh_lock();
            refresh_screens();
            steam_find();
            if (!update_available(s.update))
                s.update[0] = 0;
            if (!crash_pending(s.crash, 80, nullptr))
                s.crash[0] = 0;
            s.err_for[0] = 0; /* the shader file may have been edited meanwhile */
            s.props_stale = true; /* and the page's settings */
            s.pose_stale = true;
            check_zoom();         /* and Windows' text size */
            invalidate();
        } else if (LOWORD(w) == WA_INACTIVE && !s.thumb_posted) {
            trim_memory(); /* in the background: give it back right away */
        }
        break;
    case WM_TIMER:
        if (w == VIEW_TIMER) {
            view_tick();
            return 0;
        }
        if (cfg.rot_on) { /* the engine moved on: show it, and don't save the old one back */
            WCHAR now[MAX_PATH];
            config_current_on_disk(now);
            if (!str_ieq(now, cfg.current)) {
                str_copy(cfg.current, now, MAX_PATH);
                invalidate();
            }
        }
        if (s.clock && s.tab == 0 && !s.appset && cfg.clock != CLOCK_OFF) { /* its picture tells the time too */
            static WORD shown;
            SYSTEMTIME t;
            GetLocalTime(&t);
            if (cfg.clock == CLOCK_HANDS || t.wMinute != shown)
                invalidate();
            shown = t.wMinute;
        }
        if (s.filter == STEAM && !IsIconic(h))
            steam_check();
        refresh_engine();
        trim_if_quiet();
        return 0;
    case WM_MOUSEMOVE: {
        note_input();
        float x = dip(GET_X_LPARAM(l)), y = dip(GET_Y_LPARAM(l));
        s.view_mouse[0] = x;
        s.view_mouse[1] = y;
        if (s.view_shown && pose()->v[POSE_MOVE] == MOVE_MOUSE)
            view_run(); /* it looks at the pointer */
        if (s.drag) {
            if (s.drag == ID_CLMAP)
                clock_drag(x, y);
            else if (s.drag == ID_VIEW || s.drag == ID_VIEW_MOVE)
                view_drag(x, y);
            else
                set_slider(s.drag, x);
            return 0;
        }
        int id = hit_at(x, y);
        if (id != s.hover) {
            s.hover = id;
            invalidate();
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (s.hover) {
            s.hover = 0;
            invalidate();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        note_input();
        float x = dip(GET_X_LPARAM(l)), y = dip(GET_Y_LPARAM(l));
        if (s.edit)
            SetFocus(h); /* keeps what was typed (end_edit) */
        s.pressed = hit_at(x, y);
        if (s.pressed) /* Tab carries on from what was clicked; the ring stays hidden */
            s.focus = s.pressed;
        if (s.focus_visible) {
            s.focus_visible = false;
            invalidate();
        }
        SetCapture(h);
        if (s.pressed == ID_CLMAP) {
            s.drag = s.pressed;
            clock_grab(x, y);
        } else if (s.pressed == ID_VIEW) {
            view_grab(ID_VIEW, x, y);
        } else if (is_slider(s.pressed)) {
            s.drag = s.pressed;
            set_slider(s.drag, x);
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        note_input();
        float x = dip(GET_X_LPARAM(l)), y = dip(GET_Y_LPARAM(l));
        if (!s.drag && hit_at(x, y) == ID_VIEW) {
            SetCapture(h);
            view_grab(ID_VIEW_MOVE, x, y);
        }
        return 0;
    }
    case WM_RBUTTONUP:
        if (s.drag == ID_VIEW_MOVE) {
            s.drag = 0;
            ReleaseCapture();
            pose_changed();
        }
        return 0;
    case WM_CAPTURECHANGED: /* Windows took the mouse away in the middle of it */
        if (s.drag == ID_VIEW || s.drag == ID_VIEW_MOVE) {
            s.drag = 0;
            pose_changed();
        }
        return 0;
    case WM_LBUTTONUP: {
        float x = dip(GET_X_LPARAM(l)), y = dip(GET_Y_LPARAM(l));
        if (s.drag == ID_VIEW_MOVE)
            return 0;
        ReleaseCapture();
        if (s.drag) {
            int d = s.drag;
            s.drag = 0;
            if (pose_row(d) >= 0)
                pose_changed();
            else if (d >= ID_PROP)
                prop_commit(d - ID_PROP);
            else
                apply(false); /* one reload per drag, not per pixel */
        } else {
            int id = hit_at(x, y);
            if (id && id == s.pressed)
                activate(id);
        }
        s.pressed = 0;
        return 0;
    }
    case WM_MOUSEWHEEL: {
        note_input();
        POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(h, &p);
        if (inside(s.grid, dip(p.x), dip(p.y))) {
            s.scroll = clampf(s.scroll - GET_WHEEL_DELTA_WPARAM(w) / 120.0f * 60.0f, 0, s.scroll_max);
            invalidate();
        } else if (inside(s.iview, dip(p.x), dip(p.y)) && s.iscroll_max > 0) {
            if (s.edit) /* a text box over a setting doesn't scroll with it: keep what was typed */
                SetFocus(h);
            s.iscroll = clampf(s.iscroll - GET_WHEEL_DELTA_WPARAM(w) / 120.0f * 48.0f, 0, s.iscroll_max);
            invalidate();
        }
        return 0;
    }
    case WM_KEYDOWN:
        note_input();
        if (!s.drag && on_key((UINT)w))
            return 0;
        break;
    case WM_KEYUP:
        if (s.key_slider && w != VK_SHIFT && w != VK_CONTROL) { /* save the slider moved with the keys */
            int d = s.key_slider;
            s.key_slider = 0;
            if (d == ID_CLMAP) {
                WCHAR at[64];
                clock_place_text(at);
                uia_say(at);
            }
            if (d == ID_VIEW) {
                WCHAR now[64];
                view_say(now);
                uia_say(now);
            }
            if (d == ID_VIEW || pose_row(d) >= 0)
                pose_changed();
            else if (d >= ID_PROP)
                prop_commit(d - ID_PROP);
            else
                apply(false);
        }
        return 0;
    case WM_COMMAND:
        if (s.edit && (HWND)l == s.edit && HIWORD(w) == EN_KILLFOCUS)
            PostMessageW(h, WM_APP_ENDEDIT, 0, 0);
        return 0;
    case WM_APP_ENDEDIT:
        end_edit();
        return 0;
    case WM_GETOBJECT:
        return uia_get_object(h, w, l);
    case WM_APP_UIA_PRESS:
        if (hit_find((int)w))
            press((int)w);
        return 0;
    case WM_CTLCOLOREDIT:
        if ((HWND)l == s.edit && s.edit_brush) {
            SetTextColor((HDC)w, gdi_color(s.th.text));
            SetBkColor((HDC)w, gdi_color(s.th.card));
            return (LRESULT)s.edit_brush;
        }
        break;
    case WM_APP_ADD:
        add_files();
        return 0;
    case WM_DROPFILES:
        drop_files((HDROP)w);
        return 0;
    case WM_APP_THUMB:
        build_next_thumb();
        return 0;
    case WM_APP_STEAM:
        steam_step();
        return 0;
    case WM_APP_VIEW:
        view_make();
        return 0;
    case WM_APP_LOCKTAB:
        activate(ID_TAB + 1);
        return 0;
    case WM_APP_GINDEX: {
        int n = (int)w;
        if (n >= 0 && l) {
            memcpy(s.gitems, (const void *)l, sizeof(GalleryItem) * (SIZE_T)n);
            s.gcount = n;
            s.gstate = 2;
        } else {
            s.gstate = n == -2 ? 4 : 3;
        }
        log_line(L"gallery: %d wallpapers listed%s", n < 0 ? 0 : n,
                 n == -2  ? L" (the signed list is missing, wrong or older than before)"
                 : n < 0 ? L" (couldn't reach the gallery)"
                         : L"");
        invalidate();
        return 0;
    }
    case WM_APP_GPREVIEW:
        if ((int)w < s.gcount && l) {
            s.gview[w].ready = true;
            invalidate();
        }
        return 0;
    case WM_APP_GINSTALL:
        gallery_installed((int)w, l != 0);
        return 0;
    case WM_APP_UPDATE:
        update_checked((UpdateResult)w);
        return 0;
    case WM_DESTROY:
        uia_close();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace

/* livewall.exe -put-back-grace: started by the engine on Exit from the tray.
   If livewall set Windows' grace period to 0, puts the old value back
   (Windows asks for admin rights). If that is cancelled, config.ini keeps
   the old value, so the next Exit or the switch can still put it back. */
extern "C" void grace_restore_run(void)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    config_load(&cfg);
    if (cfg.grace_before[0] && grace_write(nullptr, cfg.grace_before)) {
        cfg.grace_before[0] = 0;
        config_save(&cfg);
    }
    CoUninitialize();
}

extern "C" void settings_run(int page)
{
    HWND existing = FindWindowW(SETTINGS_CLASS, nullptr);
    if (existing) {
        if (IsIconic(existing))
            ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
        if (page == SETTINGS_ADD)
            PostMessageW(existing, WM_APP_ADD, 0, 0);
        else if (page == SETTINGS_LOCK)
            PostMessageW(existing, WM_APP_LOCKTAB, 0, 0);
        return;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    allow_dark_menus();
    config_load(&cfg);
    s.autostart = autostart_query() != FALSE;
    refresh_screens();
    if (!update_available(s.update))
        s.update[0] = 0;
    if (!crash_pending(s.crash, 80, nullptr))
        s.crash[0] = 0;
    s.engine = engine_query();
    refresh_lock();
    s.tab = page == SETTINGS_LOCK ? 1 : 0;
    s.ginstalling = -1;

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &s.d2d)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown **>(&s.dw)))) {
        CoUninitialize();
        return;
    }
    float dashes[] = {4.0f, 3.0f};
    s.d2d->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                                         D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10.0f,
                                                         D2D1_DASH_STYLE_CUSTOM, 0.0f),
                             dashes, 2, &s.dash);
    make_fonts();

    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512) /* IDC_ARROW */);
    wc.lpszClassName = SETTINGS_CLASS;
    wc.hIcon = make_app_icon(GetSystemMetrics(SM_CXICON));
    wc.hIconSm = make_app_icon(GetSystemMetrics(SM_CXSMICON));
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    s.hwnd = CreateWindowExW(0, SETTINGS_CLASS, L"livewall", style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr,
                             nullptr, inst, nullptr);
    if (!s.hwnd) {
        CoUninitialize();
        return;
    }
    DragAcceptFiles(s.hwnd, TRUE);
#ifdef LW_TEST_DROP
    { /* fake a drop of the files in LW_DROP (separated by |), as File Explorer would */
        static WCHAR list[2048];
        DWORD n = GetEnvironmentVariableW(L"LW_DROP", list, 2046);
        HGLOBAL g = n ? GlobalAlloc(GMEM_ZEROINIT, sizeof(DROPFILES) + (n + 2) * sizeof(WCHAR)) : nullptr;
        if (g) {
            DROPFILES *d = (DROPFILES *)GlobalLock(g);
            WCHAR *p = (WCHAR *)(d + 1);
            d->pFiles = sizeof(DROPFILES);
            d->fWide = TRUE;
            for (DWORD i = 0; i < n; i++)
                p[i] = list[i] == '|' ? 0 : list[i];
            GlobalUnlock(g);
            PostMessageW(s.hwnd, WM_DROPFILES, (WPARAM)g, 0);
        }
    }
#endif
    s.zoom = fit_zoom();
    place_window(true);
    load_theme();
    SetTimer(s.hwnd, 1, 1000, nullptr);
    ShowWindow(s.hwnd, SW_SHOW);
    if (page == SETTINGS_ADD)
        PostMessageW(s.hwnd, WM_APP_ADD, 0, 0);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (s.edit && msg.hwnd == s.edit && msg.message == WM_KEYDOWN &&
            (msg.wParam == VK_RETURN || msg.wParam == VK_ESCAPE)) {
            s.edit_cancel = msg.wParam == VK_ESCAPE;
            SetFocus(s.hwnd); /* end_edit keeps it, or not */
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    drop_target();
    preview_end();
    mem_free(s.props);
    if (s.edit_font)
        DeleteObject(s.edit_font);
    if (s.edit_brush)
        DeleteObject(s.edit_brush);
    RELEASE(s.f_title);
    RELEASE(s.f_body);
    RELEASE(s.f_small);
    RELEASE(s.f_label);
    RELEASE(s.f_icon);
    RELEASE(s.f_icon_s);
    RELEASE(s.ellipsis);
    RELEASE(s.dash);
    RELEASE(s.dw);
    RELEASE(s.d2d);
    memuse_close();
    CoUninitialize();
}
