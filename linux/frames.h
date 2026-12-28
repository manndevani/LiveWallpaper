/* frames.h - the engine's side of a helper program (helper.h): starting it,
 * talking to it, and its newest frame as a texture. */
#pragma once
#include <sys/types.h>
#include "helper.h"

typedef struct {
    int sock;            /* poll() this; -1: no helper */
    pid_t pid;
    const char *name;    /* "video helper", for the log */
    int want;            /* frames of another value than this aren't wanted; -1: all are */
    bool ready, fresh;   /* a frame is here; and it is a new one (the caller takes this back) */
    int value;           /* the newest frame's */
    int gen, w, h, shown; /* the buffers' generation and size; the buffer held now (-1: none) */
    bool aloud;          /* the user wants to hear it: its sound is played, else refused */
    int lines;           /* it has written to the log */
    char why[200];       /* what it said when it gave up */
    bool shm;
    GLuint tex[HELPER_BUFFERS]; /* dma-bufs: one texture each; shared memory: tex[0] only */
    EGLImageKHR img[HELPER_BUFFERS];
    uint8_t *map;
    size_t map_size;
} Frames;
#define FRAMES_NONE {.sock = -1, .shown = -1, .want = -1}

/* argv[0] is started, from PATH if it is a bare name, with `file` as its
   HELPER_FILE and the socket as its HELPER_SOCK, and nothing else of ours. */
bool frames_start(Frames *f, const char *name, char *const argv[], int file);
/* more: bytes after the message. False: it wasn't sent. */
bool frames_send(Frames *f, const DecMsg *m, const void *more, size_t size, const int *fds, int nfds);
/* Takes what the helper sent. other: the messages that aren't about frames
   (fds are closed after it); false ends the helper. Returns false once the
   helper has ended; the frames already here stay. */
typedef bool (*FramesOther)(void *with, const DecMsg *m, const int *fds, int nfds);
bool frames_service(Frames *f, FramesOther other, void *with);
#ifndef FRAMES_PIXELS
GLuint frames_tex(const Frames *f);     /* the newest frame, 0 if there is none; its first row is the top */
#else /* in Settings, which has no OpenGL: always from shared memory, so send DEC_NO_IMPORT before the first DEC_SIZE */
const uint8_t *frames_pixels(const Frames *f); /* w x h RGBA, the top row first; until the next frames_service */
#endif
void frames_stop(Frames *f);            /* ends the helper; the frame stays */
void frames_settle(Frames *f);          /* the same, and what else it had for frames goes */
void frames_close(Frames *f);           /* and drops the frame */
