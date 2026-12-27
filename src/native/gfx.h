/* gfx.h - what the C scene player asks of the graphics card. One file per system does it:
 * gfx_d3d11.c on Windows, gfx_gles.c on Linux. Row 0 is the top of every picture. */
#pragma once
#include "native.h"
#include "work.h"

typedef struct Gfx Gfx;
typedef struct GfxTex GfxTex;
typedef struct GfxProg GfxProg;
typedef struct GfxMesh GfxMesh;

/* The numbers of TEX_RGBA8 and the others in native.h, then those only drawn into. */
enum { GFX_R16F = 32, GFX_RG16F, GFX_RGBA16F, GFX_RGBA16S, GFX_DEPTH }; /* RGBA16S: from -1 to 1, not drawn into. DEPTH: how far away what is drawn is, 0 to 1 */
/* can be drawn into; has smaller copies made from it; the edges of what is drawn into it are smoothed, where the card can
   (a depth picture that goes with it needs it too, and can't be read) */
enum { GFX_TARGET = 1, GFX_MAKE_MIPS = 2, GFX_SMOOTH = 4 };
enum { GFX_SAMPLES = 2 };                             /* places looked at in every pixel then: what Wallpaper Engine starts with ("x2") */
enum { GFX_POINT = 1, GFX_CLAMP = 2, GFX_ANISO = 4, GFX_COMPARE = 8 }; /* how a texture is read; COMPARE: a depth picture, whether something is nearer */
/* What a drawing does to the alpha that is there, as Wallpaper Engine (its blend states: 0x140328AA0). In a picture: its
   own for GFX_COPY, a * a + (1 - a) * old for GFX_OVER, a * a + old for GFX_ADD. On the scene: nothing. In a group that
   starts empty: the larger of both. */
enum { GFX_ALPHA, GFX_ALPHA_STAYS, GFX_ALPHA_LARGER, GFX_ALPHAS };
enum { GFX_COPY, GFX_OVER, GFX_ADD, GFX_BLENDS };                 /* how a drawing goes onto what is there */
enum { GFX_UNITS = 16 };

/* mips: count levels, each half the size of the one before (none: an empty picture). NULL: it can't. */
GfxTex *gfx_texture(Gfx *g, uint32_t w, uint32_t h, int format, const uint8_t *const *mips, uint32_t count, int how);
void gfx_drop(GfxTex *t);
void gfx_make_mips(Gfx *g, GfxTex *t);
void gfx_fill(Gfx *g, GfxTex *t, const float *rgba); /* a depth picture: with "nothing is there" */
void gfx_copy(Gfx *g, GfxTex *to, GfxTex *from); /* same size and format */

/* A whole PNG or JPEG file as RGBA, 4 bytes a pixel (nat_free it). NULL: not readable. */
uint8_t *gfx_decode(Gfx *g, Bytes file, uint32_t most, uint32_t *w, uint32_t *h); /* most: its longest side; a larger one: NULL */

/* why: what the compiler says when it returns NULL. */
/* What a program is drawn with: one flat picture (GfxDraw.quad), or many small pieces of 4 corners each (gfx_corners),
 * every corner so many numbers. Sprites: a_Position 3, a_TexCoordVec4 4, a_TexCoordC2 2, a_Color 4, a_TexCoordVec4C1 4.
 * Pieces of a rope: a_PositionVec4, a_TexCoordVec4 and its C1, C2 and C3 4 each, a_TexCoordC4 2, a_Color 4.
 * Or a mesh of its own (GfxDraw.mesh): mesh_lay says which numbers its corners have.
 */
enum { GFX_QUAD, GFX_SPRITES, GFX_ROPE, GFX_MESH };
enum { GFX_SPRITE_FLOATS = 17, GFX_ROPE_FLOATS = 26 };
GfxProg *gfx_program(Gfx *g, const Shader *s, int corners, Str *why);
void gfx_program_free(GfxProg *p);
/* While w is given, programs are made by its threads: gfx_program always gives one, to be drawn with only after
   gfx_together(g, NULL), which waits for them all. 0: one of them can't be made (which and why is not said).
   OpenGL's belong to one thread: there nothing changes. */
int gfx_together(Gfx *g, Work *w);
int gfx_anywhere(Gfx *g); /* gfx_texture without `how` may be called on any thread */

/* A figure's mesh. Its corners hold only the parts the program reads, one after the other (figure.c). */
enum { MESH_PARTS = 8 };
typedef struct {
    int16_t input;            /* which of the vertex half's inputs it is; -1: not read */
    uint16_t at;              /* bytes into the corner */
    uint8_t numbers, whole;   /* whole: 4 bytes of whole numbers; else floats */
} MeshPart;
uint32_t mesh_lay(const Shader *s, MeshPart part[MESH_PARTS]); /* a corner's size in bytes */
/* order: which corners make the triangles, 16 bits each or, when wide, 32. NULL: it can't. */
GfxMesh *gfx_mesh(Gfx *g, const void *corners, uint32_t bytes, const void *order, uint32_t count, int wide);
void gfx_mesh_free(GfxMesh *m);

/* near and far: only what is nearer than what is there is drawn; it says how near it is itself; a mesh's far sides are
   left out; and (shadows) what is steep counts as a little farther away. */
enum { GFX_NEARER = 1, GFX_MARKS = 2, GFX_FRONT = 4, GFX_SLOPE = 8 };
typedef struct {
    GfxProg *prog;
    GfxTex *to;               /* NULL: only into `depth` */
    GfxTex *depth;            /* of the same size, for GFX_NEARER and GFX_MARKS, or NULL */
    GfxTex *tex[GFX_UNITS];
    uint8_t how[GFX_UNITS];   /* how each is read */
    const uint8_t *values[2]; /* the constants of the vertex and the pixel half */
    float quad[8];            /* x0 y0 x1 y1, then the texture's u0 v0 u1 v1 */
    uint8_t blend, alpha, state; /* state: GFX_NEARER and the others */
    uint16_t part[4];         /* x, y, width and height: only this part of the picture; width 0: all of it */
    uint16_t copies;          /* a mesh drawn more than once (the shader has gl_InstanceID) */
    const GfxMesh *mesh;      /* for a mesh */
    uint32_t pieces;          /* for sprites and ropes: how many of those gfx_corners was given to draw */
} GfxDraw;
void gfx_put(Gfx *g, const GfxDraw *d);
/* Where to write the corners of the next drawing's pieces: 4 for each, in order and written only once, never read (it is
   the graphics card's memory). At most GFX_PIECES at a time. NULL: it can't. gfx_put comes next. */
enum { GFX_PIECES = 4096 };
float *gfx_corners(Gfx *g, int corners, uint32_t pieces);
/* A picture's pixels, 4 bytes each, back from the graphics card (slow: it waits for it). 0: it can't. */
int gfx_read(Gfx *g, GfxTex *t, uint8_t *rgba);

/* Compiled shaders, kept between runs. gfx_kept takes what gfx_keep wrote the time before; it must stay
   where it is until gfx_keep, which writes the ones used this time and forgets them. */
void gfx_kept(Gfx *g, Bytes file);
int gfx_keep(Gfx *g, Str *file); /* 1: something new is in it */

#ifdef _WIN32
Gfx *gfx_open_d3d11(void *device, void *context, void *wic); /* ID3D11Device and its context, IWICImagingFactory */
void *gfx_device(Gfx *g); /* the ID3D11Device */
int gfx_compiled(Gfx *g, const Str *hlsl, int half, const uint8_t **p, uint32_t *n, Str *why); /* a shader's code ("wl_entry"; half: 0 vertex, 1 pixel), kept between runs */
GfxTex *gfx_wrap(Gfx *g, void *texture); /* an ID3D11Texture2D made elsewhere, to draw into; it keeps its own hold on it */
void gfx_handed_over(GfxTex *t); /* after its keyed mutex was released: Windows has taken t off the card, to draw into or to read */
#endif
#ifdef NAT_GLES
Gfx *gfx_open_gles(void); /* on the OpenGL ES 3.0 context that is current, which nothing else may use */
GfxTex *gfx_wrap(Gfx *g, unsigned texture, uint32_t w, uint32_t h); /* a texture made elsewhere, to draw into; it stays its maker's */
void gfx_rest(Gfx *g);   /* the card has done all that was asked (glFinish or a picture read back): what drawings needed can go */
unsigned gfx_lend(Gfx *g, GfxTex *t); /* leaves the context as OpenGL starts, for others to draw with; t's framebuffer, or 0. gfx_forget comes next */
void gfx_forget(Gfx *g); /* others used the context since the last call here */
#endif
void gfx_close(Gfx *g);
