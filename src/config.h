/* config.h - settings and the wallpaper library, stored in
 * %APPDATA%\livewall\config.ini. The single source of truth shared by the
 * engine and the settings window. */
#pragma once
#include "common.h"
#include "screens.h"
#include "clockface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LIB_MAX 64
#define FPS_SCREEN 0 /* as many frames a second as the screen shows */
#define PAUSE_APP_MAX 10 /* as many as fit in Settings' panel */
#define PAUSE_APP_NAME 64
#define ROT_MAX 32 /* wallpapers in the rotation */

/* A KIND_WEB page is shown by a helper process with a window of its own
   (web.h), never by a Source. A KIND_SCENE is a Wallpaper Engine project's
   project.json (src_scene.c). Both come with a preview picture and settings. */
typedef enum { KIND_SHADER, KIND_CUSTOM_SHADER, KIND_VIDEO, KIND_GIF, KIND_IMAGE, KIND_WEB, KIND_SCENE, KIND_MODEL, KIND_UNKNOWN } Kind;
#define KIND_IN_HELPER(k) ((k) == KIND_WEB || (k) == KIND_SCENE)
typedef enum { FIT_COVER, FIT_CONTAIN, FIT_STRETCH } Fit;
typedef enum { BREATH_CALM, BREATH_BOX, BREATH_478, BREATHS } Breath; /* the rhythms: gfx.c, breath_at */

typedef enum { LOOK_STUDIO, LOOK_DOTS, LOOK_LETTERS, LOOK_PENCIL, LOOK_PIXELS, LOOKS } Look; /* how a 3D model is drawn (src_model.c) */

/* What the desktop and the lock screen each have their own of. */
typedef enum { SHOW_SPEED, SHOW_BRIGHTNESS, SHOW_BREATH, SHOW_LOOK, SHOW_KEYS } ShowKey;
#define SHOW_SAME 0xFFFFFFFFu /* the lock screen has none of its own: it goes with the desktop */

typedef struct {
    const WCHAR *id, *name;
    BOOL interactive;
    BOOL breathes; /* follows a breathing rhythm in real seconds: Speed doesn't apply, and each screen gets a whole picture */
} Builtin;

extern const Builtin g_builtins[];
extern const UINT g_builtin_count;

typedef struct {
    WCHAR current[MAX_PATH]; /* "builtin:<name>" or a file path */
    UINT fps;                /* frame cap while visible; FPS_SCREEN: the screen's own rate */
    UINT scale;              /* shaders render at 1/scale resolution, 0 as 1: only ever what the user chose */
    UINT speed;              /* animation speed, percent */
    UINT brightness;         /* percent */
    UINT breath;             /* the rhythm of a wallpaper that breathes (Breath) */
    Fit fit;                 /* images and video */
    BOOL pause_covered, pause_battery, low_power, autostart;
    WCHAR autostart_exe[MAX_PATH + 16]; /* what the startup task runs: "<exe> -startup" */
    WCHAR lock[MAX_PATH];    /* lock screen wallpaper; empty = same as the desktop */
    BOOL lock_picture;       /* also set the Windows lock screen picture to match */
    BOOL lock_hotkey;        /* Ctrl+Alt+L starts the screen saver (and so the lock) */
    BOOL update_check;       /* look for a new version of livewall once a day (update.h) */
    UINT clock;              /* the desktop clock (clock.h): a ClockStyle, CLOCK_OFF = none */
    UINT clock_size;         /* percent */
    UINT clock_x, clock_y;   /* its middle, thousandths of its screen; CLOCK_AUTO = the style's own place */
    WCHAR clock_screen[SCREEN_ID_MAX]; /* "" = the main screen */
    BOOL web_internet;       /* web page wallpapers may go online (off: blocked, web.c) */
    UINT model_look;         /* a Look; the rest a 3D model has is its own (pose.h) */
    UINT lock_show[SHOW_KEYS]; /* the lock screen's own of these, or SHOW_SAME */
    BOOL own_sound;          /* a video, scene or web page plays the sound that comes with it */
    BOOL scene_ultra;        /* scenes made for Wallpaper Engine's Ultra get its glow (docs/SCENES.md) */
    BOOL scene_sound;        /* sound-reactive scenes hear what this PC plays (web.c, audio capture) */
    BOOL scene_media;        /* scenes may show what another app is playing (src_scene.c, web.c, nowplaying.c) */
    WCHAR grace_before[16];  /* Windows' grace period before livewall set it to 0, put back on
                                Exit. "" = livewall didn't change it, "-" = it was not set */
    UINT pause_app_count;    /* the wallpaper pauses while one of these is the window in front */
    WCHAR pause_app[PAUSE_APP_MAX][PAUSE_APP_NAME];       /* the program's file name, "blender.exe" */
    WCHAR pause_app_label[PAUSE_APP_MAX][PAUSE_APP_NAME]; /* what Settings shows, "Blender" */
    /* Rotation: the engine moves current to the next of these wallpapers
       every rot_every minutes (0: at each sign-in), waiting while it's
       paused. rot_changed is written by the engine only (config_rotated). */
    BOOL rot_on, rot_shuffle;
    UINT rot_every;
    UINT rot_changed;        /* minutes since 1601 (config_minutes) of the last change */
    UINT rot_count;
    WCHAR rot[ROT_MAX][MAX_PATH];
    UINT lib_count;
    WCHAR lib[LIB_MAX][MAX_PATH]; /* files the user added */
    UINT screen_count;       /* screens with their own wallpaper; the rest show current */
    WCHAR screen_id[SCREEN_MAX][SCREEN_ID_MAX];
    WCHAR screen_wall[SCREEN_MAX][MAX_PATH];
} Config;

BOOL config_load(Config *c); /* FALSE if there was no file yet (defaults filled in) */
void config_save(const Config *c);

/* "pencil" -> LOOK_PENCIL; def if there is no such look. */
UINT look_named(const WCHAR *name, UINT def);
/* The desktop's value of what the lock screen can have its own of. */
UINT *config_show(Config *c, ShowKey k);
/* Puts the lock screen's own values where the desktop's are, for the program that shows it. Never save c after this. */
void config_for_lock(Config *c);

Kind kind_of(const WCHAR *id);
const WCHAR *kind_label(Kind k);
const Builtin *builtin_find(const WCHAR *id);
const WCHAR *display_name(const WCHAR *id);
BOOL lib_add(Config *c, const WCHAR *path);
void lib_remove(Config *c, UINT index);

/* The wallpaper shown on this screen: its own, or current. */
const WCHAR *config_wall_for(const Config *c, const WCHAR *screen_id);
/* Show wall on one screen (screen_id), or on all of them (NULL, which also
   clears every screen's own wallpaper). */
void config_set_wall(Config *c, const WCHAR *screen_id, const WCHAR *wall);

/* Rotation. Minutes since 1601 (UTC), the clock rotation counts in. */
UINT config_minutes(void);
/* The wallpaper rotation moves to after c->current, or NULL if there is none
   (fewer than two that still exist). */
const WCHAR *rot_next(const Config *c);
int rot_index(const Config *c, const WCHAR *id); /* -1 if not in the rotation */
/* Writes only [wallpaper] current (if id) and [rotation] changed = now, so
   nothing else the user set is overwritten. */
void config_rotated(const WCHAR *id);
/* [wallpaper] current as it is on disk now. */
void config_current_on_disk(WCHAR *out);

#ifdef __cplusplus
}
#endif
