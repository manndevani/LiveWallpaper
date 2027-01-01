/* helper.h - what the programs that read other people's files share: the video
 * helper (decoder.c), the scene helper (scenehelp.c) and the model helper
 * (modelhelp.c). Each runs locked in
 * (helper_enter), gets what it needs as open files, and hands its frames back
 * over a socket: on the graphics card as dma-bufs, or in shared memory where
 * the driver can't share them. The engine's side is frames.c.
 *
 * lw.h can't be included beside src/native (both have a Shader). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

#define HELPER_FILE 3    /* the file it reads */
#define HELPER_SOCK 4    /* the engine; it ends when this closes */
#define HELPER_BUFFERS 3 /* the engine holds one, the helper draws into another, one spare */
#define HELPER_SIDE 8192 /* a frame's longest side */
#define HELPER_FDS 4     /* files with one message, at most */
#define STORED_MOST (32 << 10) /* what a scene's scripts may keep, in bytes; more isn't kept */

/* One DecMsg per packet; files ride along with BUFFER, SHM, OPEN, SETTINGS,
   SHADERS, STORE and FONT, and what the PC plays (floats) comes after an ASK. */
enum {
    DEC_BUFFER = 1, /* helper: frame buffer index of count (w x h), as a dma-buf: fourcc, modifier, planes, stride, offset */
    DEC_SHM,        /* helper: count frame buffers of w x h RGBA in one shared memory block, one after another */
    DEC_FRAME,      /* helper: buffer index holds a new frame (of generation gen), shown after seek number value */
    DEC_ERROR,      /* helper: text says why it stopped */
    DEC_LOG,        /* helper: a line for livewall.log (the helper can't write files) */
    SCN_READY,      /* scene helper: loaded; value 1: it moves with sound, index 1: it shows the playing song. Again, when
                       it starts to only while it plays. Model helper: loaded; count 1: the model has an animation of its own */
    SCN_CANNOT,     /* scene helper: text says what of the scene isn't shown */
    SCN_AGAIN,      /* scene helper: a changed setting takes opening the scene again */
    SCN_SHADERS,    /* scene helper: compiled shaders to keep for the next time, as a file in memory */
    SCN_STORE,      /* scene helper: what the scene's scripts keep for the next time, as a file in memory: STORED_MOST at most */
    SCN_FONT,       /* scene helper, while it opens the scene: one of Windows' fonts, text its file ("arial.ttf").
                       The answer: the same text, with the font's file if there is one */
    SCN_SONG,       /* livewall-playing, and from the engine on to the scene helper: news of the playing song. value: its kind
                       (playing.h), with it as a file in memory; none with a cover: the song has none */
    DEC_SOUND,      /* helper: the wallpaper's own sound, as a pipe of samples (sound.h, sound_play) */
    MDL_SAME,       /* model helper: the answer to SCN_ASK when nothing changed, or its scene is still being drawn. value: as asked */
    MDL_DONE,       /* model helper: the last frame is the only one there will be. It isn't needed any more */
    DEC_PAUSE = 16, /* engine: value 1 pause, 0 play */
    DEC_SEEK,       /* engine: to t seconds; value numbers the seeks, so frames from before it can be told apart */
    DEC_RELEASE,    /* engine: done with buffer index of generation gen */
    DEC_SIZE,       /* engine: the largest area drawn, w x h (the helper draws no bigger than needed) */
    DEC_NO_IMPORT,  /* engine: couldn't use the dma-buf; send shared memory instead */
    DEC_ALOUD,      /* engine, to the video helper: value 1: the user wants to hear the video, 0: not any more */
    SCN_OPEN,       /* engine: project.json, the settings (SCN_SETTINGS), what its scripts kept (SCN_STORE) and, if there are
                       any, the shaders kept; value: [scene] ultra, index: [scene] media, w x h: the size of the first frame;
                       count 1: its sounds are heard */
    SCN_SETTINGS,   /* engine: the user's settings, {"name": value}, as a file in memory */
    SCN_ULTRA,      /* engine: value */
    SCN_ASK,        /* engine: draw the frame at t seconds and send it as value; index 1: play up to it from the start;
                       count 1: the left mouse button is down */
    MDL_OPEN,       /* engine, to the model helper: text: how the user set the model up (pose.h, pose_words), value: its look,
                       count: the speed in percent, planes: a moving one is drawn so many times smaller; index:
                       MDL_EARLY, MDL_LIVE; w x h: the size of the first frame, if known (small ones need less of its pictures) */
    MDL_SET,        /* engine: text and count have changed */
};
enum {
    MDL_EARLY = 1,  /* shown while still grainy: the lock screen, which has nothing else to show */
    MDL_LIVE = 2,   /* the preview in Settings: it stays ready to be set up another way, also if nothing moves */
};
typedef struct {
    int type, gen, index, count, w, h, planes, value;
    uint32_t fourcc;
    uint64_t modifier;
    int stride[4], offset[4];
    double t;
    float x, y;       /* the mouse, as a part of the screen from its top left */
    char text[200];
} DecMsg;

/* Seconds, on a clock that is never set back. */
static inline double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* egl.c */
extern EGLDisplay g_egl_dpy;
extern EGLContext g_egl_ctx;
extern EGLConfig  g_egl_cfg;
extern char g_card[256];                /* the graphics card and its driver */
bool egl_setup(EGLenum platform, void *native_display);
bool egl_offscreen(void);               /* the same without a window */
void lw_log(const char *fmt, ...);      /* egl_setup uses it: each program has its own */

/* helper.c, for the helpers only */
void helper_memory(uint64_t more);      /* before helper_enter: it may use this many bytes more than usual */
void helper_enter(const char *name);    /* locks it in; name: "video helper", for the log */
void helper_send(const DecMsg *m, const int *fds, int nfds);
void helper_say(int type, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
typedef struct {
    int gen, w, h;
    bool shm;                              /* shared memory instead of dma-bufs */
    GLuint tex[HELPER_BUFFERS], fbo[HELPER_BUFFERS];
    bool busy[HELPER_BUFFERS];             /* the engine has it */
    uint8_t *map;
    size_t map_size;
} HelperFrames;
extern HelperFrames g_frames;
bool helper_frames(int w, int h);       /* (re)makes them and hands them to the engine; false: said why */
bool helper_no_import(void);            /* DEC_NO_IMPORT came; true: make them again */
void helper_release(const DecMsg *m);
int  helper_free(void);                 /* a buffer to draw into, or -1: the engine has all of them */
void helper_done(int i, int value);     /* it is drawn: off to the engine */
