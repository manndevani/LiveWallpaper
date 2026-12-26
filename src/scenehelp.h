/* scenehelp.h - the scene helper process ("livewall.exe -scene"): a Steam
 * scene played by the scene player in C (src\native, docs/NATIVE_SCENES.md).
 *
 * A scene's files come from strangers, so they are read and drawn in a
 * separate process with almost no rights (sandbox.c), as videos are
 * (decoder.h). It gets the scene's two files and the few fonts of Windows that
 * scenes use as open handles, and draws into one texture both processes share
 * on the graphics card. What the scene's scripts keep for the next time it
 * hands to the engine, which writes the file.
 *
 * It draws a frame only when asked (want goes up, then kick), so the engine's
 * clock, frame cap and pauses are the scene's too, and a paused scene costs
 * nothing. The texture has a keyed mutex: key 1 means "a new frame is in it",
 * key 0 "the engine has taken it".
 *
 * What of a scene it can't show it leaves out and says (`cannot`), for the log. */
#pragma once
#include "common.h"

#define SCENE_FLAG L"scene"
#define SCENE_SETTINGS (3 * 65536) /* bytes: as many letters as props.h gives, in UTF-8 */
#define SCENE_SOUND 128            /* AUDIOCAP_VALUES */
#define SCENE_STORED (32 << 10)    /* bytes: the most a scene's scripts can keep; more is not kept */
#define SCENE_SONG (28 << 10)      /* bytes: what changed about the playing song, in words */
#define SCENE_SAID 1024            /* bytes: what the helper says in words */

/* The fonts a scene can ask for. First Windows' own: those font_named (src\native\text.c) knows and the stand-ins in
   BASE_FONTS (src\scene\base.js); one missing here is shown as Arial. The last five of them are for letters a text's
   font hasn't: emoji, signs, Chinese, Korean. Then those that come with Wallpaper Engine: they
   have licences of their own, so livewall doesn't bring them, but takes them from its folder if it is installed. Three of these are free and come
   with livewall too, as do the last four, which stand in for others (src\scene\fonts). */
#define SCENE_WINDOWS_FONTS 15
static const WCHAR kSceneFonts[][32] = {L"arial.ttf",   L"calibri.ttf", L"cambria.ttc", L"comic.ttf",   L"consola.ttf",
                                        L"micross.ttf", L"segoeui.ttf", L"verdana.ttf", L"framd.ttf",   L"cour.ttf",
                                        L"seguiemj.ttf", L"arialuni.ttf", L"seguisym.ttf", L"msyh.ttc", L"malgun.ttf",
                                        L"8bitOperatorPlus8-Regular.ttf", L"Alcubierre.otf", L"Atami-Regular.otf",
                                        L"Blackout 2 AM.ttf", L"CursedTimerUlil-Aznm.ttf", L"Lazer84.ttf",
                                        L"Monofur-PK7og.ttf", L"NotoSans-Regular.ttf", L"RobotoMono-Regular.ttf",
                                        L"Segment7Standard.otf", L"kust.ttf", L"opensticks.ttf",
                                        L"spincycle_3d_ot.otf", L"summer85.ttf",
                                        L"PermanentMarker-Regular.ttf", L"PoiretOne-Regular.ttf", L"livewall-round.ttf", L"livewall-segment.ttf"};
#define SCENE_FONTS (sizeof kSceneFonts / sizeof kSceneFonts[0])

enum { SCENE_UP, SCENE_CARD, SCENE_LOADED, SCENE_DREW, SCENE_WHENS }; /* running, graphics card ready, scene loaded, first frame drawn */

typedef struct {
    /* written by the engine (the helper only reads these) */
    LUID adapter;          /* the graphics card to draw on: the engine's */
    UINT64 project, package; /* the scene's files, open for reading (handles in the helper) */
    UINT64 loose;          /* `package` is memory made from the scene's folder (scenefold.c), so many bytes; 0: a file */
    UINT64 kept;           /* compiled shaders from the last time, or 0 */
    UINT64 font[SCENE_FONTS]; /* kSceneFonts, open for reading; 0: not there */
    UINT w, h;             /* the size the first frame will have */
    LONG media;            /* [scene] media */
    volatile LONG tex_gen; /* goes up when tex changes */
    UINT64 tex;            /* the shared texture (NT handle in the helper) */
    LONG ultra;            /* [scene] ultra */
    LONG aloud;            /* the user wants to hear its sound layers */
    volatile LONG playing; /* 0: a pause; its sounds stop too */
    double run_to;         /* previews: the first frame is the one at this many seconds */
    double time;           /* the engine's clock, seconds */
    float mouse[2];        /* where the mouse was last on the desktop, 0..1 */
    volatile LONG button;  /* the left mouse button, pressed on the desktop */
    float sound[SCENE_SOUND];
    volatile LONG want;    /* frames asked for */
    volatile LONG settings_gen; /* goes up when settings change; only once settings_seen has caught up */
    UINT64 fresh;          /* memory for fresh_size bytes (a handle in the helper) */
    volatile LONG stored_seen; /* = stored_gen once the engine has taken `stored` */
    volatile LONG song_gen; /* goes up when song and cover change; only once song_seen has caught up */
    LONG cover_n;          /* the cover's bytes; 0: the song has none; -1: no news of it */
    UINT64 cover;          /* its file, in memory (a handle in the helper) */
    volatile LONG quit;

    /* written by the helper */
    DWORD when[SCENE_WHENS]; /* GetTickCount at each step of its start, for the log */
    volatile LONG state;   /* SCENE_* */
    HRESULT error;
    LONG error_at;         /* SCENE_AT_* */
    volatile LONG drawn;   /* = want once that frame is in the texture */
    volatile LONG settings_seen;
    LONG hears;            /* the scene moves with sound */
    LONG asks;             /* the scene shows the playing song */
    volatile LONG song_seen;
    volatile LONG fresh_size; /* shaders were compiled: so many bytes to keep for the next time */
    volatile LONG fresh_done; /* they are in `fresh` */
    volatile LONG stored_gen;  /* goes up when `stored` changes; only once stored_seen has caught up */
    volatile LONG stored_size;
    volatile LONG notes_there; /* `cannot` and `notes` say what there is to say after the first seconds */
    char cannot[SCENE_SAID];   /* what it can't show, a line each */
    char notes[SCENE_SAID];    /* what the scene's scripts did wrong, a line each */
#ifdef LW_TEST_SCENE
    LONG slowest_us, total_us, load_ms; /* test builds: a frame from asked to finished, without the first */
#endif

    char song[SCENE_SONG]; /* a text for each kind of news in nowplaying.h, one after another, each with its 0; empty: no news */
    char settings[SCENE_SETTINGS]; /* the user's, {"name": value}, UTF-8 (the engine writes) */
    char stored[SCENE_STORED + 1]; /* what the scene's scripts keep: the engine writes it before the start, then only the helper */
} SceneShare;

enum { SCENE_STARTING, SCENE_READY, SCENE_FAILED, SCENE_AGAIN /* a setting takes opening it again */ };
enum { SCENE_AT_NONE, SCENE_AT_DEVICE, SCENE_AT_FILES, SCENE_AT_SCENE, SCENE_AT_TEXTURE, SCENE_AT_FRAME, SCENE_AT_LIBRARY };

/* The helper's main: "-scene <share> <kick> <parent>". */
int scenehelp_run(const WCHAR *args);
