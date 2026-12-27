/* preview.h - render any wallpaper into an offscreen image. Used for the
 * settings window thumbnails and for `livewall.exe -snapshot`. */
#pragma once
#include "common.h"
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

BOOL preview_begin(void); /* creates a GPU device if this process has none */
extern float source_speed; /* what view_draw's time runs at (gfx.h) */
void preview_end(void);
/* Renders id at time `at` (seconds) into bgra (w*h*4, top-down). */
/* The moment to take a wallpaper's still picture at: `at`, or a better one for
   a wallpaper that breathes. */
double preview_time(const WCHAR *id, double at);
BOOL preview_render(const WCHAR *id, UINT w, UINT h, double at, BYTE *bgra);
/* A 3D model kept open, to be drawn again and again (Settings' preview): as
   source_look and source_pose say when it opens, and source_pose at each
   picture. moves: it has an animation of its own. Making any other picture closes it. */
BOOL view_open(const WCHAR *id, UINT w, UINT h, BOOL *moves);
BOOL view_is_open(void);
/* mouse: where the pointer is in it, or NULL. force: also if it stands as it did. FALSE: no new picture. */
BOOL view_draw(double time, const float *mouse, BOOL force, BYTE *bgra);
void view_close(void);
BOOL preview_save_png(const WCHAR *path, UINT w, UINT h, const BYTE *bgra);
/* livewall.exe -snapshot <id or file> <out.png> [seconds]: returns exit code */
int snapshot_run(const WCHAR *id, const WCHAR *out, double at);
int check_run(const WCHAR *file, const WCHAR *out); /* -check: see preview.c */
/* -bootstill: the sign-in picture, see preview.c. bootstill_sig: what it is made from. */
int bootstill_run(void);
void bootstill_sig(const Config *c, WCHAR *out); /* MAX_PATH + 64 chars */
/* Why a custom .hlsl can't be shown ("line 12: undeclared identifier 'foo'"),
   or FALSE if it compiles. In src_shader.c. Loads the compiler for the call. */
BOOL shader_problem(const WCHAR *path, WCHAR *out, int max);
/* The same for a 3D model (src_model.c): read in its helper, not drawn. */
BOOL model_problem(const WCHAR *path, WCHAR *out, int max);

#ifdef __cplusplus
}
#endif
