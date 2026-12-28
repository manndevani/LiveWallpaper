/* pose.h - how the user set up a 3D model (src_model.c): how it moves, how it
 * stands, how large it is, where, and in which light. Every model has its own:
 *     [model.1a2b3c4d]     props.h, wall_section: from the model's path
 *     path=C:\...\robot.glb
 *     move=spin            the desktop's
 *     lock.move=still      the lock screen's own; missing: the desktop's
 * Only what differs from the start is in the file. Settings writes it and
 * posts livewall.reload. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { MOVE_STATIC, MOVE_SPIN, MOVE_MOUSE, MOVES } Move;
typedef enum { LIGHT_STUDIO, LIGHT_SOFT, LIGHT_DRAMATIC, LIGHT_NIGHT, LIGHTS } Light;
typedef enum {
    POSE_MOVE,  /* a Move */
    POSE_SPEED, /* MOVE_SPIN: percent of once a minute; below 0 the other way around */
    POSE_SCALE, /* percent */
    POSE_TURN, POSE_TILT, POSE_LEAN, /* degrees */
    POSE_X, POSE_Y, /* percent of the way from the screen's middle to its edge */
    POSE_LIGHT, /* a Light */
    POSE_ROOM,  /* 0: the studio, in one of those lights; or a room of rooms.h, + 1, which has its own */
    POSE_KEYS
} PoseKey;

typedef struct { int v[POSE_KEYS]; } Pose;

void pose_first(Pose *p);                               /* as every model starts */
void pose_range(PoseKey k, int *lo, int *hi);
#ifndef _WIN32
const WCHAR *pose_key(PoseKey k);                       /* its name in config.ini */
const WCHAR *pose_name(PoseKey k, int v);               /* v's name there; NULL: it is a number */
#endif
void pose_load(const WCHAR *id, BOOL lock, Pose *p);    /* lock: as the lock screen shows it */
void pose_save(const WCHAR *id, BOOL lock, const Pose *p, const Pose *was); /* what differs from was */
BOOL pose_lock_own(const WCHAR *id);                    /* the lock screen has something of its own */
void pose_lock_follow(const WCHAR *id);                 /* it goes with the desktop again */

/* From words as in config.ini, "turn=30,light=night" (-snapshot): sets those in p. */
void pose_words(const WCHAR *s, Pose *p);

/* What the next model that opens looks like (as gfx.h's source_...). */
extern Pose source_pose;
/* What takes long is done a little with each draw(), which returns FALSE until then: the engine and the screen saver
   go on answering meanwhile. FALSE: all of it at once (pictures of it). */
extern BOOL source_patient;
extern BOOL source_early; /* and shows it as soon as it can be told what it is, grainy at first: the lock screen, which has nothing else to show */
extern BOOL source_live;  /* it stays ready to be drawn anew, also if nothing moves: Settings' preview */
/* For wallpaper id: its pose and this look. id NULL: as every model starts, for the library's pictures. */
void source_model(const WCHAR *id, BOOL lock, UINT look);

#ifdef __cplusplus
}
#endif
