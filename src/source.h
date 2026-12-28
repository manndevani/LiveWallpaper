/* source.h - a "source" is anything that can draw the wallpaper: a shader,
 * a video, or an image/GIF. The engine owns timing and pausing; a source only
 * opens a file, draws when asked, and closes. One source is open at a time. */
#pragma once
#include "gfx.h"
#include "pose.h"

typedef struct {
    BOOL animated;    /* FALSE: draw once, no frame timer (still images) */
    BOOL full_res;    /* ignore the shader-quality setting (images, video) */
    BOOL interactive; /* wants the cursor position and clicks */
    BOOL breathes;    /* plays in real seconds, whatever the speed setting */
    BOOL moves;       /* a 3D model with an animation of its own */
    UINT tick_fps;    /* wake-up rate override, 0 = use the fps setting */
} SourceInfo;

/* How far the next wallpaper is. */
typedef enum {
    NEXT_WAIT,   /* nothing new */
    NEXT_DREW,   /* it has drawn one more frame, unseen, in *us microseconds */
    NEXT_FAILED
} NextState;

typedef struct Source {
    BOOL (*open)(const WCHAR *id, SourceInfo *info);
    void (*close)(void);
    /* Draw into gfx.rtv / gfx.backbuf. Returns TRUE when a new frame was
       drawn and needs presenting. force: draw even if nothing changed. */
    BOOL (*draw)(const FrameInfo *f, BOOL force);
    void (*play)(BOOL on); /* optional: start/stop background decoding */
    BOOL (*failed)(void);  /* optional: playback broke after opening */
    /* optional: after a long pause, free the decoder (TRUE) and bring it
       back where it stopped (FALSE). The last frame stays on screen. */
    void (*park)(BOOL park);
    /* optional: config.ini may have changed (a scene's own settings) */
    void (*again)(void);
    /* optional: one that takes a moment to open can be made ready while the wallpaper before it plays on (engine.c,
       next_tick); open() then takes it. card: the one it will be drawn on; NULL: the one in use. next_step: a tick. */
    BOOL (*next_open)(const WCHAR *path, const LUID *card);
    NextState (*next_step)(double time, UINT *us);
    void (*next_drop)(void);
    /* optional: draw() returned FALSE because the picture isn't ready yet: it wants to be asked again (source_patient) */
    BOOL (*waiting)(void);
} Source;

extern const Source src_shader, src_video, src_image, src_model, src_scene;

/* The shader that draws a picture with a fit (blit.hlsl), new each time; NULL if the card can't. */
ID3D11PixelShader *picture_shader(void);

/* Previews only: moves the open video to `at` seconds, or a third of the way
   in if it is shorter, so a video that starts from black still gives a real
   picture. Waits (up to ~3 s) for the length to be known and the jump done. */
void video_preview_seek(double at);

/* A wallpaper that was too slow on the card it was drawn on: remembered, for these files, settings and this livewall. */
BOOL wall_on_fast(const WCHAR *path);
void wall_to_fast(const WCHAR *path);
BOOL scene_was_fine(const WCHAR *path); /* timed before, and it kept up */
void scene_is_fine(const WCHAR *path);
/* The next scene once more, for the case that it is too slow: made ready like next_open, stepped like next_step until its
   first frame. take: it is the next one now, in the other's place. */
BOOL scene_spare_open(const WCHAR *path, const LUID *card);
NextState scene_spare_step(double time);
BOOL scene_spare_take(void);
void scene_spare_drop(void);
/* Previews only: the open scene played up to `at` seconds; its picture is ready when this returns TRUE. */
BOOL scene_preview(double at);
extern UINT scene_preview_frames; /* it then plays on for so many frames, as on the desktop (tests) */

static __inline const Source *source_for(Kind k)
{
    if (k == KIND_SCENE)
        return &src_scene;
    if (k == KIND_VIDEO)
        return &src_video;
    if (k == KIND_GIF || k == KIND_IMAGE)
        return &src_image;
    if (k == KIND_MODEL)
        return &src_model;
    return &src_shader;
}
