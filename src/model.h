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
 * The block: parts, textures' descriptions, vertices, indices, then the
 * textures' data, each starting on a multiple of 16 bytes. */
#pragma once
#include "common.h"

#define MODEL_FLAG L"model"
#define MODEL_MAX_FILE ((UINT64)512 << 20)
#define MODEL_MAX_TRIANGLES 1000000u
#define MODEL_MAX_PARTS 4096u
#define MODEL_MAX_TEXTURES 1024u
#define MODEL_MAX_SIDE 2048u                     /* a texture's side, in pixels */
#define MODEL_TEXTURE_BUDGET ((UINT64)96 << 20)  /* all textures together: past it, they are made smaller */
#define MODEL_ALIGN(n) (((n) + 15) & ~(UINT64)15)

typedef struct {
    float pos[3];
    short normal[4];  /* -32767..32767; the last one is unused */
    float uv[2];
    BYTE color[4];    /* painted on the model itself, on top of its material */
} ModelVertex;        /* 32 bytes */

enum { MODEL_BASE, MODEL_NORMAL, MODEL_ORM, MODEL_GLOW, MODEL_SLOTS }; /* ORM: shade, roughness, metal */
enum { MODEL_BLEND = 1, MODEL_CUTOUT = 2, MODEL_TWO_SIDED = 4, MODEL_UNLIT = 8 };

/* One draw: some of the triangles, with one material. */
typedef struct {
    UINT first, count;   /* indices */
    UINT flags;
    LONG tex[MODEL_SLOTS]; /* -1: none */
    float color[4], glow[3];
    float rough, metal, bump, cutoff;
    float mid[3];        /* its middle, to draw see-through parts from far to near */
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
} ModelShare;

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

/* The helper's main: "-model <share> <kick> <done> <parent>". */
int glbdec_run(const WCHAR *args);
