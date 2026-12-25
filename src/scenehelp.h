/* scenehelp.h - the scene helper process ("livewall.exe -scene"): a Steam
 * scene played by the scene player in C (src\native, docs/NATIVE_SCENES.md).
 *
 * A scene's files come from strangers, so they are read and drawn in a
 * separate process with almost no rights (sandbox.c), as videos are
 * (decoder.h). It gets the scene's two files as open handles, and draws into
 * one texture both processes share on the graphics card.
 *
 * It draws a frame only when asked (want goes up, then kick), so the engine's
 * clock, frame cap and pauses are the scene's too, and a paused scene costs
 * nothing. The texture has a keyed mutex: key 1 means "a new frame is in it",
 * key 0 "the engine has taken it".
 *
 * What the C player can't show yet it says itself (SCENE_CANNOT); the engine
 * then uses the browser player (web.c) and remembers that. */
#pragma once
#include "common.h"

#define SCENE_FLAG L"scene"
#define SCENE_SETTINGS (3 * 65536) /* bytes: as many letters as props.h gives, in UTF-8 */
#define SCENE_SOUND 128            /* AUDIOCAP_VALUES */

typedef struct {
    /* written by the engine (the helper only reads these) */
    LUID adapter;          /* the graphics card to draw on: the engine's */
    UINT64 project, package; /* the scene's files, open for reading (handles in the helper) */
    UINT64 kept;           /* compiled shaders from the last time, or 0 */
    volatile LONG tex_gen; /* goes up when tex changes */
    UINT64 tex;            /* the shared texture (NT handle in the helper) */
    LONG ultra;            /* [scene] ultra */
    double run_to;         /* previews: the first frame is the one at this many seconds */
    double time;           /* the engine's clock, seconds */
    float mouse[2];        /* where the mouse was last on the desktop, 0..1 */
    float sound[SCENE_SOUND];
    volatile LONG want;    /* frames asked for */
    volatile LONG settings_gen; /* goes up when settings change; only once settings_seen has caught up */
    UINT64 fresh;          /* memory for fresh_size bytes (a handle in the helper) */
    volatile LONG quit;

    /* written by the helper */
    volatile LONG state;   /* SCENE_* */
    HRESULT error;
    LONG error_at;         /* SCENE_AT_* */
    volatile LONG drawn;   /* = want once that frame is in the texture */
    volatile LONG settings_seen;
    LONG hears;            /* the scene moves with sound */
    volatile LONG fresh_size; /* shaders were compiled: so many bytes to keep for the next time */
    volatile LONG fresh_done; /* they are in `fresh` */
    char cannot[1024];     /* what it can't show, a line each */
#ifdef LW_TEST_SCENE
    LONG slowest_us, total_us, load_ms; /* test builds: a frame from asked to finished, without the first */
#endif

    char settings[SCENE_SETTINGS]; /* the user's, {"name": value}, UTF-8 (the engine writes) */
} SceneShare;

enum { SCENE_STARTING, SCENE_READY, SCENE_FAILED, SCENE_CANNOT, SCENE_AGAIN /* a setting takes opening it again */ };
enum { SCENE_AT_NONE, SCENE_AT_DEVICE, SCENE_AT_FILES, SCENE_AT_SCENE, SCENE_AT_TEXTURE, SCENE_AT_FRAME };

/* The helper's main: "-scene <share> <kick> <parent>". */
int scenehelp_run(const WCHAR *args);
