/* lw.h - livewall for Linux: shared declarations.
 *
 * Same idea as the Windows engine: one small program that draws a shader,
 * video, GIF or picture behind the desktop, pauses when nobody can see it,
 * and reads ~/.config/livewall/config.ini (the single source of truth).
 *
 * Backends: Wayland (wlr-layer-shell "background" layer) and X11 (a
 * _NET_WM_WINDOW_TYPE_DESKTOP window). Drawing: EGL + OpenGL ES 2.0.
 * Video/GIF/pictures: libmpv, loaded at runtime (optional). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include "helper.h"           /* EGL and OpenGL ES, and the helpers' messages */
#include "../src/clockface.h" /* the desktop clock, drawn the same as on Windows */

#ifndef LW_VERSION
#define LW_VERSION "dev" /* the Makefile passes the version from src/version.h */
#endif
#define PERIOD_S 120.0 /* built-in shaders loop seamlessly every PERIOD_S seconds */
#define LIB_MAX 64
#define FPS_SCREEN 0 /* as many frames a second as the screen shows */
#define PATH_LEN 1024
#define ROT_MAX 32  /* wallpapers in the rotation (as on Windows) */
#define APP_MAX 10  /* programs that pause the wallpaper (as on Windows) */
#define APP_NAME 64
#define SCREEN_MAX 8 /* screens with a wallpaper of their own (as on Windows) */
#define SCREEN_ID 64 /* a screen's connector name: "DP-1", "HDMI-A-1" */

typedef enum { KIND_SHADER, KIND_CUSTOM_SHADER, KIND_MEDIA, KIND_WEB, KIND_SCENE, KIND_MODEL, KIND_UNKNOWN } Kind;
#define KIND_IN_PAGE(k) ((k) == KIND_WEB || (k) == KIND_SCENE) /* they come with a preview picture and settings of their own */
typedef enum { MEDIA_NONE, MEDIA_VIDEO, MEDIA_GIF, MEDIA_PICTURE } MediaKind;
typedef enum { FIT_COVER, FIT_CONTAIN, FIT_STRETCH } Fit;
typedef enum { BREATH_CALM, BREATH_BOX, BREATH_478, BREATHS } Breath; /* the rhythms: config.c, breath_at */

enum { LOOKS = 5 };     /* how a 3D model is drawn: g_looks */

/* What the lock screen can have of its own (as on Windows); what it has none of goes with the desktop. */
typedef enum { SHOW_SPEED, SHOW_BRIGHTNESS, SHOW_BREATH, SHOW_LOOK, SHOW_KEYS } ShowKey;
#define SHOW_SAME (-1)

typedef struct {
    char current[PATH_LEN]; /* "builtin:<name>" or a file path */
    int fps;                /* frame cap while visible; FPS_SCREEN: the screen's own rate */
    int resolution;         /* shaders: 0 and 1 full, 2 half; only ever what the user chose */
    int speed;              /* animation speed, percent */
    int brightness;         /* percent */
    int breath;             /* the rhythm of a wallpaper that breathes (Breath) */
    int look;               /* [model] look; the rest a 3D model has is its own (model_words) */
    bool for_lock;          /* config_for_lock: not in the file */
    Fit fit;
    bool pause_covered, pause_battery, autostart;
    char lock[PATH_LEN];    /* lock screen wallpaper; "" = the same as the desktop */
    int lock_show[SHOW_KEYS]; /* the lock screen's own of these, or SHOW_SAME */
    int lib_count;
    char lib[LIB_MAX][PATH_LEN];
    /* [rotation]: change wallpaper by itself. every: minutes, 0 = at each sign-in.
       changed: when it last changed, in minutes since 1601 UTC (the Windows unit),
       written only by the engine. */
    bool rot_on, rot_shuffle;
    int rot_every, rot_count;
    unsigned rot_changed;
    char rot[ROT_MAX][PATH_LEN];
    /* [pause_apps]: pause while one of these programs is the window in front.
       app: the program's file name ("blender"); label: the name to show. */
    int app_count;
    char app[APP_MAX][APP_NAME], app_label[APP_MAX][APP_NAME];
    /* [update]: the once-a-day version check. checked: day number since 1601. */
    bool update_check;
    unsigned update_checked;
    char update_latest[16], update_told[16];
    /* [screens]: screens with a wallpaper of their own; the rest show current. */
    int screen_count;
    char screen_id[SCREEN_MAX][SCREEN_ID], screen_wall[SCREEN_MAX][PATH_LEN];
    /* [clock], as on Windows: a ClockStyle; percent; its middle in thousandths of
       its screen (CLOCK_AUTO: the style's own place); "" = the main screen. */
    int clock, clock_size, clock_x, clock_y;
    char clock_screen[SCREEN_ID];
    /* [web] and [scene], as on Windows. sound: pages and scenes may move with
       the sound this PC plays. media: scenes may show what another app is playing. pages: the [page.…] and [model.…] sections as text (page_next, model_words). */
    bool web_internet, scene_ultra, scene_sound, scene_media;
    bool own_sound; /* [wallpaper] sound, as on Windows: a video, scene or web page plays the sound that comes with it */
    char pages[32768];
} Config;

typedef struct {
    const char *id, *name, *src;
    bool interactive;
    bool breathes; /* follows a breathing rhythm in real seconds: Speed doesn't apply */
} Builtin;

/* config.c */
extern const Builtin g_builtins[];
extern const int g_builtin_count;
const char *config_dir(void);           /* ~/.config/livewall (created) */
bool config_load(Config *c);            /* false if there was no file yet */
void config_save(const Config *c);
int *config_show(Config *c, ShowKey k);   /* where the desktop's own is kept */
int show_clamp(ShowKey k, int v);         /* within what that setting allows */
extern const char *const g_looks[LOOKS];
int look_named(const char *name);         /* -1: there is no such look */
void config_for_lock(Config *c);          /* as the lock screen shows it: its own values in the desktop's place */
/* Load, change and save under a file lock, so the engine and a command never
   lose each other's change. */
typedef void (*ConfigEditFn)(Config *c, void *arg);
bool config_edit(ConfigEditFn fn, void *arg);
int config_lock(void);                  /* a command that changes settings holds it throughout */
void config_unlock(int fd);
unsigned config_minutes(void);          /* now, in minutes since 1601 UTC */
unsigned config_day(void);              /* today, in days since 1601 UTC */
int rot_index(const Config *c, const char *id);
const char *rot_next(const Config *c);  /* the next usable wallpaper, or NULL */
bool rot_advance(const char *showing, char *next, size_t cap); /* moves config.ini on to it, unless another was chosen since */
unsigned rot_restart(void);             /* the wait for the next change starts now; returns the time written */
unsigned version_parse(const char *s);  /* "v1.2.3" -> 0x010203, 0 if not a release number */
const char *screen_wall_of(const Config *c, const char *id); /* the screen's own wallpaper, or NULL */
Kind kind_of(const char *id);
bool path_any_case(const char *root, const char *rel, char *out, size_t cap); /* rel under root, capitals ignored */
bool page_next(const Config *c, const char *page, size_t *at, char *key, size_t kcap, char *lit, size_t lcap);
bool page_put(Config *c, const char *page, const char *key, const char *lit); /* also a 3D model's: "turn" and "30" */
/* How the user set a 3D model up, "turn=30,light=night" (../src/pose.h): only what differs from how every model starts. */
#define MODEL_WORDS 200
void model_words(const Config *c, const char *path, bool lock, char *out, size_t cap);
bool model_lock_own(const Config *c, const char *path);          /* the lock screen has something of its own */
void model_forget(Config *c, const char *path, bool lock);       /* the desktop's settings of it, or the lock screen's own */
const Builtin *builtin_find(const char *id);
bool breathes(const char *id);          /* a built-in that follows a breathing rhythm */
float breath_at(double t, int rhythm);  /* 0..1, breathed out .. in, t seconds into it */
bool lib_add(Config *c, const char *path);
void lw_log(const char *fmt, ...);
bool on_path(const char *prog);
const char *self_exe(void);             /* this program's path, to start copies of it */
/* Gives a screen its own wallpaper, or (id NULL) the one of the others back.
   ids: the n connected screens. False if no more screens can have their own. */
bool screen_put(Config *c, const char *screen, const char *id, char ids[][SCREEN_ID], int n);
/* $env/sub, or ~/fallback/sub without that variable, created. */
bool user_dir(const char *env, const char *fallback, const char *sub, char *out, size_t cap);

/* ctl.c - the running engine, for the commands and the Settings window. */
typedef enum { ENGINE_OFF, ENGINE_STARTING, ENGINE_RUNNING, ENGINE_PAUSED, ENGINE_COVERED, ENGINE_BATTERY, ENGINE_APP, ENGINE_ERROR } EngineState;
pid_t engine_pid(EngineState *state);   /* 0 if it isn't running; state may be NULL */
bool engine_lock(void);                 /* the engine: be the only one */
void engine_say(EngineState state);     /* the engine: what it is doing, for engine_pid */
const char *engine_state_text(EngineState s); /* as Settings and the tray say it */
bool engine_rate(int *fps, int *w, int *h); /* what it draws; also asks it to count again, for the next call */
void engine_rate_say(int fps, int w, int h); /* the engine: its answer (SIGURG) */
void engine_signal(int sig);            /* SIGHUP: read config.ini again, SIGUSR1 pause, SIGUSR2 resume, SIGTERM stop */
void set_autostart(bool on);
const char *sibling(const char *name);  /* where another of livewall's programs is; good until the next call */
/* Runs argv[0] from PATH and keeps what it prints, up to cap - 1 bytes, with a
   0 after it. True if it ended well; false too if it printed more. */
bool run_capture(char *const argv[], char *out, size_t cap, size_t *len);

/* What a frame needs to know. Mouse and click are in pixels, y down. */
typedef struct {
    double time;
    float phase;
    float mouse[2], click[2];
    float click_age, mouse_on;
    bool held;               /* the left button was pressed on the desktop there and is still down */
    float breath; /* 0..1 (breath_at) */
} Frame;
float phase_at(double t);

/* gl.c - shaders and the fullscreen pass, on whatever context is current. */
typedef struct Shader Shader;
Shader *shader_load(const char *id);    /* builtin:<name> or a .glsl/.frag file */
const char *shader_why(void);           /* why the last shader_load failed, in a short sentence */
void shader_draw(Shader *s, int w, int h, const Frame *f, int scale);
void shader_free(Shader *s);
int  pick_scale(int res);                /* how many times smaller to draw, for the resolution setting */
void fake_mouse(Frame *f, int w, int h, double at); /* for pictures of an interactive wallpaper */
void dim_draw(float brightness);        /* darkens what is already drawn */
/* For a pass of a caller's own over the whole surface: fs is a fragment shader
   with "varying vec2 uv" (0..1, y up) and without a precision line. */
GLuint pass_program(const char *fs);
void pass_draw(void);
/* How much of the picture (tw x th) a w x h surface shows: uv around the middle times this. */
void fit_scale(int tw, int th, int w, int h, Fit fit, float *sx, float *sy);
/* The fade between two wallpapers: a change goes from the old one's last frame
   to the new one over half a second, instead of a hard cut. fade_target gives a
   framebuffer to draw surface i's old frame into (-1 if it can't; bind 0
   after). With all of them drawn, fade_keep starts the wait for the new one's
   first frame. For each new frame, fade_opacity says how much of the old one
   still shows (1 at first, 0 when done) and fade_draw lays it over. fade_stop
   lets every copy go; so does the last fade_opacity. */
#define FADE_MAX 8
#define FADE_WAIT_S 5.0                 /* the new one may take this long to show its first frame */
int  fade_target(int i, int w, int h);
void fade_keep(double now);
bool fade_on(void);
bool fade_late(double now);             /* the new one never drew */
float fade_opacity(double now);
void fade_draw(int i, float opacity);
void fade_stop(void);

/* media.c - videos, GIFs and pictures, decoded by the helper (decoder.c). */
bool media_open(const char *path, Fit fit, bool aloud);
void media_aloud(bool on);              /* its own sound is heard */
int  media_fd(void);                    /* poll() this while a file is open; -1 if none */
void media_service(void);               /* call when media_fd() is readable */
void media_draw(int fbo, int w, int h, bool flip_y);
bool media_has_frame(void);             /* consume the "new frame" flag */
bool media_ready(void);                 /* the first frame is here */
bool media_still(void);                 /* and it is the only one */
void media_pause(bool pause);
void media_seek(double sec);
void media_close(void);
void media_size(int w, int h);          /* an area of this size will show it */
void media_swap(void);                  /* the next one, made ready while another wallpaper plays, takes its place, or gives it back */

/* decoder.c - the helper (livewall -decode), started by media.c with the
   file on fd 3 and a SOCK_SEQPACKET socket on fd 4. It runs sandboxed and
   hands frames back (helper.h). */
int decoder_run(void);                  /* livewall -decode */
void tex_draw(unsigned tex, int tw, int th, int w, int h, Fit fit, bool flip_y); /* gl.c: a texture, fitted */

/* scene.c - Wallpaper Engine scenes, played in C by a helper program of their
   own, livewall-scene (scenehelp.c), and 3D models, by livewall-model (modelhelp.c). */
#define KIND_PLAYED(k) ((k) == KIND_SCENE || (k) == KIND_MODEL)
typedef enum { SCENE_PLAYS, SCENE_ENDED } SceneEvent; /* ENDED: open the wallpaper again */
struct pollfd;
int scenefold_pack(const char *project); /* scenefold.c: a scene kept as loose files, as a package in memory; -1: it can't be */
bool scene_open(const Config *c, const char *path);    /* false: it can't be, or it failed twice (said why) */
void scene_close(void);
void scene_swap(void);                 /* the next scene, made ready while this one plays on, takes its place, or gives it back */
void scene_want(int w, int h);          /* a screen of this size shows it */
bool scene_ready(void);                 /* there is a picture for every screen it started with */
bool scene_fresh(void);                 /* a new one, since scene_drawn() */
void scene_drawn(void);
void scene_mouse(int w, int h, float mx, float my); /* where scene_draw's mouse is, when there is nothing to draw */
bool scene_moves(void);                 /* more frames will come; no: a 3D model that stands still is there, and its program gone */
void scene_let_go(void);                /* the screens changed: no button is held any more */
void scene_draw(int w, int h, float mx, float my, double clicked, bool held, int who); /* into the viewport as it is; the mouse as a part of
                                           it, y down; clicked: when its button was pressed there (CLOCK_MONOTONIC), 0: not lately;
                                           held: it still is, on screen `who` */
void scene_ask(const Config *c, double t, bool tick); /* the next frame, for the ones that are done with the last; tick
                                           false: only where something but the time changed */
void scene_poll(void);                  /* now and then: what isn't needed any more goes */
int  scene_fds(struct pollfd *pf);      /* room for SCREEN_MAX; how many */
SceneEvent scene_service(void); /* when one of them is readable */
void scene_again(const Config *c);      /* config.ini changed */
bool scene_snapshot(const Config *c, const char *path, double at, int w, int h, int fbo);
bool model_check(const char *path, char *why, size_t cap); /* can this 3D model be shown? */
int  scene_font_run(int argc, char **argv); /* livewall -scene-font, started by scene.c */

/* png.c */
bool png_write(const char *path, const uint8_t *rgba, int w, int h);

/* Window-system backends (wayland.c / x11.c). */
typedef struct {
    bool (*init)(void);
    int  (*fd)(void);                  /* poll() this */
    bool (*dispatch)(bool readable);   /* readable: fd had data; false: just flush before polling.
                                          Returns false when the connection to the desktop is gone. */
    int  (*outputs)(void);             /* number of surfaces to draw */
    bool (*begin)(int i, int *w, int *h); /* make surface i current; false = skip it now */
    bool (*target)(int i, int *w, int *h); /* make surface i current even between frames (to copy it, not to swap) */
    void (*end)(int i);                 /* swap */
    bool (*part)(const char *id, int *x, int *y, int *w, int *h); /* where that screen is in the one surface for all; NULL:
                                          each screen has a surface of its own */
    bool (*covered)(void);             /* a fullscreen/maximized window hides the desktop */
    bool (*waiting)(void);             /* every surface is waiting for the compositor (hidden) */
    bool (*missed)(void);              /* a surface that was skipped can be drawn now */
    int  (*focused_pid)(void);         /* the process of the window in front, 0 if not known */
    void (*refresh)(void);             /* draw again on exactly the screens screen_wanted() names */
    int  (*screens)(char ids[][SCREEN_ID], int max); /* the connected screens */
    bool (*clock_size)(const char *id, int *x, int *y, int *w, int *h); /* the screen for the clock ("": the main one), in
                                          pixels, and where it starts in the wallpaper's surface; false = not now */
    bool (*clock_show)(const ClockPic *p); /* NULL: gone. False: this desktop can't show it by itself (clock_over) */
    void (*pointer)(int i, Frame *f, double now); /* fill mouse/click for surface i */
    void (*shutdown)(void);
    int (*hz)(void); /* the refresh rate of the fastest screen it draws on; 0: not known */
} Backend;
extern const Backend wayland_backend, x11_backend;
/* Which screens this process draws on (main.c). A screen without a name
   (an old compositor) is the engine's. */
bool screen_wanted(const char *id);
/* clock.c - the desktop clock. The two that return a bool: the wallpaper has to
   be drawn again to show it. seen: the desktop isn't covered. */
bool clock_poll(const Config *c, const Backend *b, bool seen);
int  clock_fd(void);                    /* poll() this for clock_service(); -1 if none */
bool clock_service(const Backend *b);
double clock_wait(void);                /* seconds until it has to be drawn again */
void clock_again(void);                 /* the screens changed */
void clock_over(int w, int h);          /* draws it into the current surface, where it can't have its own */
void clock_close(const Backend *b);
/* clocktext.c */
bool clock_picture(const Config *c, int w, int h, ClockPic *out);
int clock_draw_run(int argc, char **argv); /* livewall -clock-draw, started by clock.c */

/* The connected screens, without starting to draw (for commands). */
int wayland_list_screens(char ids[][SCREEN_ID], int max);
int x11_list_screens(char ids[][SCREEN_ID], int max);

MediaKind media_kind(const char *path);

/* page.c - web pages and Wallpaper Engine scenes, shown by a program of their
   own, livewall-web (web.c), so livewall never needs WebKitGTK. The helper
   reads config.ini itself; the engine tells it what only the engine knows.
   One line per message: to the helper "pause 0|1", "reload", "screens <name>…"
   ("*": all); from it "shown" once the page is on the screens. */
#define PAGE_EXIT_NO_WEBKIT 127 /* the system couldn't start it: WebKitGTK is missing */
#define PAGE_EXIT_FAILED 3
typedef enum { PAGE_NOTHING, PAGE_SHOWN, PAGE_ENDED } PageEvent;
bool page_open(const char *path);       /* the page before stays until page_drop_old() */
void page_leave(void);                  /* another kind of wallpaper comes next: same */
void page_drop_old(void);
bool page_running(void);
bool page_old(void);                    /* one is still there from before */
int  page_fd(void);                     /* poll() this; -1 if none */
PageEvent page_service(void);
void page_reaped(int pid, int status);  /* the engine's own waitpid got one of ours */
void page_pause(bool pause);
void page_reload(void);                 /* config.ini changed */
void page_screens(char ids[][SCREEN_ID], int n); /* n 0: every screen; sent only when it changed */
void page_close(void);
bool page_usable(char *why, size_t cap); /* can this PC show pages? */
int  page_snapshot(const char *path, const char *out, double at, int w, int h);

/* props.c - the settings a page or scene comes with (see also props.h). */
#define PROP_LIT 512 /* a value as JSON */
bool props_file(const char *page, char *file, size_t cap, bool *lively); /* the page's settings file, if it has one */
bool props_show(const Config *c, const char *page);     /* prints them; false if it has none */
bool props_set(Config *c, const char *page, const char *key, const char *value); /* says what is wrong itself */
char *props_page_json(const Config *c, const char *page, const char *base); /* for the page: {"speed":"7"}, to free();
                                           a picked file is given as an address under base. base NULL: {"speed":7}, a file as its path */
bool props_picked_file(const Config *c, const char *page, const char *key, char *path, size_t cap);

/* import.c - Wallpaper Engine (project.json) and Lively (LivelyInfo.json)
   packages, as a folder or a .zip, turned into the video, GIF or picture
   they show (the Windows version's import.c, same rules). */
typedef enum { IMPORT_NONE, IMPORT_OK, IMPORT_UNSUPPORTED, IMPORT_BROKEN } ImportResult;
ImportResult import_resolve(const char *path, char *out, size_t cap, char *why, size_t whycap);
bool import_title(const char *file, char *out, size_t cap); /* the package's title, if file came from one */
bool import_preview(const char *file, char *out, size_t cap); /* the picture a page's or scene's package shows itself with */
enum { SCENE_HAS_SONG = 1, SCENE_HAS_SOUND = 2 };
int  import_scene_has(const char *project_json); /* whether the scene can show what another app is playing, and has sounds of its own;
                                                     reads its scene file */
bool import_workshop_id(const char *project_json, char *out, size_t cap); /* its number on Steam's Workshop */
int import_workshop_dirs(char (*out)[PATH_LEN], int cap); /* where Steam keeps Wallpaper Engine's Workshop wallpapers: one for each drive that has any */
bool import_workshop_dir(char *out, size_t cap); /* the first of them */

/* kwin.c - what covers the desktop on KDE Plasma's Wayland session; elsewhere it stays quiet. */
void kwin_open(const char *screen);       /* screen: the one this copy draws, "" for the engine */
int  kwin_fd(void);                       /* poll() this for kwin_events(); -1 if none */
short kwin_events(void);
bool kwin_service(void);                  /* true: something changed */
bool kwin_hides(const char *screen);      /* a fullscreen or maximized window is over it */
int  kwin_pid(void);                      /* the process of the window in front; 0 none, -1 not known */
void kwin_close(void);

/* tray.c - the icon in the panel's tray, where there is one. */
void tray_open(const Config *c);          /* c: the engine's settings, read whenever the menu is made */
int  tray_fd(void);                       /* poll() this for tray_events(); -1 if none */
short tray_events(void);
bool tray_service(void);                  /* true: "Next wallpaper" was chosen */
void tray_config(void);                   /* c has changed */
void tray_state(EngineState s, bool paused); /* paused: by the user */
void tray_close(void);

/* crash.c - crash reports (the Windows version's crash.c, same rules). */
void crash_watch(const char *role);       /* "engine", "screen" or "lock": first thing in that part */
int crash_run(int argc, char **argv);    /* livewall -crash <pid> <part> <seconds>: started by a part that faulted */
int crash_report(bool open_page);        /* livewall -report [open] */

/* apps.c - which program is in front (Pause for apps). */
int app_in_front(const Config *c, const Backend *b); /* index into c->app, or -1 */

