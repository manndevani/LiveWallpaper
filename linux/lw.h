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
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

#ifndef LW_VERSION
#define LW_VERSION "dev" /* the Makefile passes the version from src/version.h */
#endif
#define PERIOD_S 120.0 /* built-in shaders loop seamlessly every PERIOD_S seconds */
#define LIB_MAX 64
#define PATH_LEN 1024
#define ROT_MAX 32  /* wallpapers in the rotation (as on Windows) */
#define APP_MAX 10  /* programs that pause the wallpaper (as on Windows) */
#define APP_NAME 64
#define SCREEN_MAX 8 /* screens with a wallpaper of their own (as on Windows) */
#define SCREEN_ID 64 /* a screen's connector name: "DP-1", "HDMI-A-1" */

typedef enum { KIND_SHADER, KIND_CUSTOM_SHADER, KIND_MEDIA, KIND_UNKNOWN } Kind;
typedef enum { MEDIA_NONE, MEDIA_VIDEO, MEDIA_GIF, MEDIA_PICTURE } MediaKind;
typedef enum { FIT_COVER, FIT_CONTAIN, FIT_STRETCH } Fit;

typedef struct {
    char current[PATH_LEN]; /* "builtin:<name>" or a file path */
    int fps;                /* frame cap while visible */
    int resolution;         /* shaders: 0 auto, 1 full, 2 half */
    int speed;              /* animation speed, percent */
    int brightness;         /* percent */
    Fit fit;
    bool pause_covered, pause_battery, autostart;
    char lock[PATH_LEN];    /* lock screen wallpaper; "" = the same as the desktop */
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
} Config;

typedef struct {
    const char *id, *name, *src;
    bool interactive;
} Builtin;

/* config.c */
extern const Builtin g_builtins[];
extern const int g_builtin_count;
const char *config_dir(void);           /* ~/.config/livewall (created) */
bool config_load(Config *c);            /* false if there was no file yet */
void config_save(const Config *c);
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
unsigned version_parse(const char *s);  /* "v1.2.3" -> 0x010203, 0 if not a release number */
const char *screen_wall_of(const Config *c, const char *id); /* the screen's own wallpaper, or NULL */
Kind kind_of(const char *id);
const Builtin *builtin_find(const char *id);
bool lib_add(Config *c, const char *path);
void lw_log(const char *fmt, ...);
bool on_path(const char *prog);
const char *self_exe(void);             /* this program's path, to start copies of it */

/* What a frame needs to know. Mouse and click are in pixels, y down. */
typedef struct {
    double time;
    float phase;
    float mouse[2], click[2];
    float click_age, mouse_on;
} Frame;
float phase_at(double t);

/* gl.c - shaders and the fullscreen pass, on whatever context is current. */
typedef struct Shader Shader;
Shader *shader_load(const char *id);    /* builtin:<name> or a .glsl/.frag file */
void shader_draw(Shader *s, int w, int h, const Frame *f, int scale);
void shader_free(Shader *s);
void dim_draw(float brightness);        /* darkens what is already drawn */
/* The fade between two wallpapers (main.c): fade_target gives a framebuffer
   to draw surface i's old frame into (-1 if it can't; bind 0 after),
   fade_draw lays it over the new frame at opacity 0..1, fade_free lets every
   copy go. */
#define FADE_MAX 8
int  fade_target(int i, int w, int h);
void fade_draw(int i, float opacity);
bool fade_any(void);
void fade_free(void);

/* media.c - libmpv. All functions are safe to call when libmpv is missing. */
/* media.c - videos, GIFs and pictures, decoded by the helper (decoder.c). */
bool media_open(const char *path, Fit fit);
int  media_fd(void);                    /* poll() this while a file is open; -1 if none */
void media_service(void);               /* call when media_fd() is readable */
void media_draw(int fbo, int w, int h, bool flip_y);
bool media_has_frame(void);             /* consume the "new frame" flag */
bool media_ready(void);                 /* the first frame is here */
void media_pause(bool pause);
void media_seek(double sec);
void media_close(void);

/* decoder.c - the helper (livewall -decode), started by media.c with the
   file on fd 3 and a SOCK_SEQPACKET socket on fd 4. It runs sandboxed and
   hands frames back on the graphics card (dma-buf), or in shared memory where
   the driver can't share them. One DecMsg per packet; fds ride along with
   BUFFER and SHM. */
enum {
    DEC_BUFFER = 1, /* helper: frame buffer index of count (w x h), as a dma-buf: fourcc, modifier, planes, stride, offset */
    DEC_SHM,        /* helper: count frame buffers of w x h RGBA in one shared memory block, one after another */
    DEC_FRAME,      /* helper: buffer index holds a new frame (of generation gen), shown after seek number value */
    DEC_ERROR,      /* helper: text says why it stopped */
    DEC_LOG,        /* helper: a line for livewall.log (the helper can't write files) */
    DEC_PAUSE = 16, /* engine: value 1 pause, 0 play */
    DEC_SEEK,       /* engine: to t seconds; value numbers the seeks, so frames from before it can be told apart */
    DEC_RELEASE,    /* engine: done with buffer index of generation gen */
    DEC_SIZE,       /* engine: the largest area drawn, w x h (the helper draws no bigger than needed) */
    DEC_NO_IMPORT,  /* engine: couldn't use the dma-buf; send shared memory instead */
};
typedef struct {
    int type, gen, index, count, w, h, planes, value;
    uint32_t fourcc;
    uint64_t modifier;
    int stride[4], offset[4];
    double t;
    char text[200];
} DecMsg;
int decoder_run(void);                  /* livewall -decode */
void tex_draw(unsigned tex, int tw, int th, int w, int h, Fit fit, bool flip_y); /* gl.c: a texture, fitted */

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
    bool (*covered)(void);             /* a fullscreen/maximized window hides the desktop */
    bool (*waiting)(void);             /* every surface is waiting for the compositor (hidden) */
    int  (*focused_pid)(void);         /* the process of the window in front, 0 if not known */
    void (*refresh)(void);             /* draw again on exactly the screens screen_wanted() names */
    int  (*screens)(char ids[][SCREEN_ID], int max); /* the connected screens */
    void (*pointer)(int i, Frame *f, double now); /* fill mouse/click for surface i */
    void (*shutdown)(void);
} Backend;
extern const Backend wayland_backend, x11_backend;
/* Which screens this process draws on (main.c). A screen without a name
   (an old compositor) is the engine's. */
bool screen_wanted(const char *id);
/* The connected screens, without starting to draw (for commands). */
int wayland_list_screens(char ids[][SCREEN_ID], int max);
int x11_list_screens(char ids[][SCREEN_ID], int max);

MediaKind media_kind(const char *path);

/* import.c - Wallpaper Engine (project.json) and Lively (LivelyInfo.json)
   packages, as a folder or a .zip, turned into the video, GIF or picture
   they show (the Windows version's import.c, same rules). */
typedef enum { IMPORT_NONE, IMPORT_OK, IMPORT_UNSUPPORTED, IMPORT_BROKEN } ImportResult;
ImportResult import_resolve(const char *path, char *out, size_t cap, char *why, size_t whycap);
bool import_title(const char *file, char *out, size_t cap); /* the package's title, if file came from one */

/* crash.c - crash reports (the Windows version's crash.c, same rules). */
void crash_watch(const char *role);       /* "engine", "screen" or "lock": first thing in that part */
int crash_run(int argc, char **argv);    /* livewall -crash <pid> <part> <seconds>: started by a part that faulted */
int crash_report(bool open_page);        /* livewall -report [open] */

/* apps.c - which program is in front (Pause for apps). */
int app_in_front(const Config *c, const Backend *b); /* index into c->app, or -1 */

extern EGLDisplay g_egl_dpy;
extern EGLContext g_egl_ctx;
extern EGLConfig  g_egl_cfg;
bool egl_setup(EGLenum platform, void *native_display);
