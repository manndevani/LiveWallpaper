/* model.h - the 3D model helper process ("livewall.exe -model").
 *
 * A .glb file (glTF 2.0) comes from strangers, so it is read here, in the
 * same sandbox as videos and pictures (sandbox.c), with one open file handle
 * and nothing else. The helper turns it into plain triangles, materials and
 * textures the graphics card reads as they are:
 *   1. It checks the whole file and reports how many bytes the result takes
 *      (state MODEL_SIZED), or why it can't be shown (MODEL_FAILED, why).
 *   2. The other side makes a block of that size, gives the helper a handle
 *      to it (`data`) and kicks.
 *   3. The helper fills it (state MODEL_READY).
 * The other side then ends the helper before it reads the block, so nothing
 * can change under it, and checks every number in it (src_model.c).
 *
 * The block (model_places): parts, textures' descriptions, vertices, for a
 * model that moves what each vertex hangs on, indices, the movement, then the
 * textures' data, each starting on a multiple of 16 bytes.
 *
 * Movement is worked out here too, not on the other side: the file's first
 * animation is played through once, and where every bone is goes into the
 * block for each of its frames. A bone is a joint of a skeleton, or a part
 * that moves as a whole. Bone 0 never moves: what stands still hangs on it.
 * A part can also change its shape (cloth, a face): for each of its shapes the block says how far every corner goes,
 * and for each frame how much of each shape there is. */
#pragma once
#include "common.h"

#define MODEL_FLAG L"model"
#define MODEL_MAX_FILE ((UINT64)512 << 20)
#define MODEL_MAX_TRIANGLES 1000000u
#define MODEL_MAX_PARTS 4096u
#define MODEL_MAX_TEXTURES 1024u
#define MODEL_MAX_SIDE 2048u                     /* a texture's side, in pixels */
#define MODEL_TEXTURE_BUDGET ((UINT64)96 << 20)  /* all textures together: past it, they are made smaller */
#define MODEL_MAX_BONES 4096u
#define MODEL_MOVES_BUDGET (16u << 20)           /* the movement: past it, fewer frames a second */
#define MODEL_MOVES_FPS 30u                      /* frames kept a second; what is between is blended */
#define MODEL_MOVES_MIN_FPS 8u                   /* fewer would show: the model then stands still */
#define MODEL_MAX_SHAPES 4096u
#define MODEL_MAX_DELTAS (4u << 20)              /* corners x shapes, 16 bytes each: a part past it keeps its shape */
#define MODEL_ALIGN(n) (((n) + 15) & ~(UINT64)15)

typedef struct {
    float pos[3];
    short normal[4];  /* -32767..32767; the last one is unused */
    float uv[2];
    BYTE color[4];    /* painted on the model itself, on top of its material */
} ModelVertex;        /* 32 bytes */

typedef struct {
    unsigned short bone[4];
    BYTE weight[4];   /* 255 together */
} ModelSkin;          /* 12 bytes, one for each vertex */

typedef struct { float m[12]; } ModelBone; /* three rows: a point as it is in ModelVertex -> where it is now */

typedef struct {
    float pos[3];     /* added to the corner's place, times how much there is of the shape */
    UINT normal;      /* the same for its normal: 10 bits each, -2..2 (model_turn) */
} ModelDelta;

enum { MODEL_BASE, MODEL_NORMAL, MODEL_ORM, MODEL_GLOW, MODEL_CLEAR, MODEL_SLOTS }; /* ORM: shade, roughness, metal; CLEAR: where it is glass */
enum { MODEL_BLEND = 1, MODEL_CUTOUT = 2, MODEL_TWO_SIDED = 4, MODEL_UNLIT = 8,
       MODEL_GLASS = 16,   /* light goes through and bends */
       MODEL_SOLID = 32 }; /* glass with an inside: its surface is closed all around, so how thick it is can be seen */

/* One draw: some of the triangles, with one material. */
typedef struct {
    UINT first, count;   /* indices */
    UINT flags;
    LONG tex[MODEL_SLOTS]; /* -1: none */
    float color[4], glow[3];
    float rough, metal, bump, cutoff;
    float clear, bend;   /* glass: how much light goes through, 0..1; how much it bends (1.5: window glass) */
    float spread;        /* how differently for red and blue: 1 as in cut crystal */
    float stain[3];      /* what is left of white light after `reach` (in the model's units; 0: all of it, however far) */
    float reach, thick;  /* thick: of glass without an inside, as the file says */
    float mid[3];        /* its middle (as its vertices are), to draw see-through parts from far to near */
    UINT corner, corners; /* its vertices */
    UINT shape, shapes;  /* its shapes among all of them; 0: it keeps its own */
    UINT delta;          /* its first ModelDelta; then shape after shape of its first corner, of its second .. */
} ModelPart;

enum { MODEL_BC1, MODEL_BC3, MODEL_BC5, MODEL_FORMATS };
typedef struct {
    UINT w, h, levels, format;
    LONG srgb;
    UINT64 at;           /* in the block; smaller and smaller copies follow each other */
} ModelTexture;

typedef struct {
    /* written by the side showing it */
    UINT64 file;         /* the model, open for reading (a handle in the helper) */
    UINT side;           /* no texture larger than this */
    UINT64 data;         /* the block (a handle in the helper), once sized */
    volatile LONG quit;

    /* written by the helper */
    volatile LONG state; /* MODEL_* */
    LONG why;            /* MODEL_WHY_* */
    UINT64 size;
    UINT parts, textures, vertices, indices;
    UINT bones, frames;  /* 0: nothing moves. The first and the last frame are length seconds apart */
    float length;
    UINT shapes, deltas; /* only of one that moves: it has at least bone 0 then */
} ModelShare;

/* Where everything in the block starts. */
typedef struct {
    UINT64 textures, vertices, skins, indices, moves, weights, deltas, data; /* weights: frames x shapes, floats */
} ModelPlaces;

static __inline ModelPlaces model_places(const ModelShare *s)
{
    ModelPlaces p;
    p.textures = MODEL_ALIGN((UINT64)s->parts * sizeof(ModelPart));
    p.vertices = MODEL_ALIGN(p.textures + (UINT64)s->textures * sizeof(ModelTexture));
    p.skins = MODEL_ALIGN(p.vertices + (UINT64)s->vertices * sizeof(ModelVertex));
    p.indices = MODEL_ALIGN(p.skins + (s->bones ? (UINT64)s->vertices * sizeof(ModelSkin) : 0));
    p.moves = MODEL_ALIGN(p.indices + (UINT64)s->indices * sizeof(UINT));
    p.weights = MODEL_ALIGN(p.moves + (UINT64)s->bones * s->frames * sizeof(ModelBone));
    p.deltas = MODEL_ALIGN(p.weights + (UINT64)s->shapes * s->frames * sizeof(float));
    p.data = MODEL_ALIGN(p.deltas + (UINT64)s->deltas * sizeof(ModelDelta));
    return p;
}

enum { MODEL_STARTING, MODEL_SIZED, MODEL_READY, MODEL_FAILED };
enum { MODEL_WHY_STOPPED, MODEL_WHY_MISSING, MODEL_WHY_NOT_GLB, MODEL_WHY_DAMAGED, MODEL_WHY_BIG_FILE,
       MODEL_WHY_TRIANGLES, MODEL_WHY_OUTSIDE, MODEL_WHY_PACKED, MODEL_WHY_EMPTY, MODEL_WHY_MEMORY, MODEL_WHYS };

/* Bytes of a texture with its smaller copies. */
static __inline UINT64 model_texture_size(UINT w, UINT h, UINT levels, UINT format)
{
    UINT64 n = 0;
    UINT i;
    for (i = 0; i < levels; i++) {
        UINT64 bw = (max(1u, w >> i) + 3) / 4, bh = (max(1u, h >> i) + 3) / 4;
        n += bw * bh * (format == MODEL_BC1 ? 8 : 16);
    }
    return n;
}

/* Reading it, wherever that is done: first how large the result is (s: side in, the rest out; FALSE: s->why says why),
   then the result, into out, of s->size bytes. The file has to stay where it is until then. */
BOOL model_measure(ModelShare *s, const BYTE *file, UINT64 size);
BOOL model_fill(BYTE *out);

/* What that needs of the system (glbdec.c on Windows, linux/modelread.c): a picture in the file, its size and its
   pixels, 32-bit BGRA, at w x h (FALSE leaves dst as it was), and work(arg) on up to `most` threads at once. */
BOOL picture_size(const BYTE *p, UINT64 len, UINT *w, UINT *h);
BOOL picture_pixels(const BYTE *p, UINT64 len, UINT w, UINT h, BYTE *dst);
void work_together(void (*work)(void *arg), void *arg, UINT most);

/* For src_model.c: the file, read with textures no larger than `side`: 0, and what it is and its block, or MODEL_WHY_* + 1.
   On Windows the helper reads it, and has ended when this returns; on Linux all of this is in one (linux/modelhelp.c).
   Always followed by model_read_end(), which lets go of the block. */
LONG model_read(const WCHAR *path, UINT side, ModelShare *got, const BYTE **block);
void model_read_end(void);

/* The Letters look's letters to choose from. */
enum { FROM = '!', MANY = '~' - '!' + 1 };

#ifdef _WIN32
/* The helper's main: "-model <share> <kick> <done> <parent>". */
int glbdec_run(const WCHAR *args);
#endif
