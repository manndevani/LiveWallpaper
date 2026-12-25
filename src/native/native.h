/* native.h - the scene player in C (docs/NATIVE_SCENES.md): reading a Wallpaper Engine scene's files.
 *
 * Plain C for Windows and Linux: no system calls and no C runtime beyond memcpy, memset and memcmp.
 * The files come from strangers. Every offset and size is checked, and nothing here writes outside
 * the buffers it is given. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Given by the program around it (util.c on Windows). nat_alloc gives zeroed memory, or NULL. */
void *nat_alloc(size_t n);
void nat_free(void *p);

typedef struct { const uint8_t *p; size_t n; } Bytes; /* a piece of a file; p is NULL when there is none */

/* ---- scene.pkg (pkg.c) ---- */
typedef struct { const char *name; uint32_t name_len; Bytes data; } PkgFile;
typedef struct { PkgFile *files; uint32_t count; } Pkg;

int pkg_open(Pkg *k, Bytes file); /* 0: not a package, or damaged. `file` must stay where it is. */
void pkg_close(Pkg *k);
Bytes pkg_get(const Pkg *k, const char *name, size_t len); /* "\" counts as "/" */

/* ---- JSON (json.c) ----
 * Reads what Wallpaper Engine reads: also comments, commas before a closing bracket and numbers
 * that start with 0. The text is never copied; values are numbers into `t`, and 0 means "none", so
 * looking inside something missing is safe. */
enum { JS_NONE, JS_OBJECT, JS_ARRAY, JS_STRING, JS_NUMBER, JS_TRUE, JS_FALSE, JS_NULL };
typedef struct {
    uint32_t at, len;  /* its text; a string without the quotes, still with its escapes */
    uint32_t next;     /* the value after this one and all it holds */
    uint32_t count : 29, type : 3;
} JsTok;
typedef struct { const char *text; uint32_t len; JsTok *t; uint32_t n, cap; } Js;

int js_open(Js *j, Bytes text); /* the outermost value is number 1. 0: not readable. */
void js_close(Js *j);
uint32_t js_get(const Js *j, uint32_t obj, const char *key); /* of two members with one name: the last */
uint32_t js_first(const Js *j, uint32_t v);                  /* first item, or first key of an object */
uint32_t js_next(const Js *j, uint32_t v);                   /* the item after it; count them yourself */
double js_num(const Js *j, uint32_t v, double def);          /* also from a string that holds a number */
size_t js_str(const Js *j, uint32_t v, char *out, size_t cap); /* UTF-8, ended with 0; its whole length */

double nat_number(const char *s, const char *end, const char **after); /* *after == s: no number there */

/* ---- .tex (tex.c) ---- */
enum { TEX_RGBA8 = 0, TEX_DXT5 = 4, TEX_DXT3 = 6, TEX_DXT1 = 7, TEX_RG8 = 8, TEX_R8 = 9 };
enum { TEX_NEAREST = 1, TEX_CLAMP = 2 };
typedef struct {
    uint32_t w, h;
    Bytes raw;         /* as it is in the file */
    uint32_t unpacked; /* 0: raw is the data itself; else its size once unpacked (LZ4) */
} TexMip;
typedef struct { uint32_t image; float time, x, y, w, h; } TexFrame;
typedef struct {
    int32_t format, flags;
    uint32_t tex_w, tex_h, img_w, img_h; /* the texture, and the part of it the picture fills */
    int32_t file;      /* -1: pixels in `format`; else each mip is a whole picture file (PNG, JPEG) */
    int video;         /* the first mip is a whole MP4 */
    TexMip *mips;      /* images * their mips, one image after the other */
    uint32_t *first;   /* where image i starts in mips; first[images] is the end */
    uint32_t images;
    TexFrame *frames;  /* a sprite sheet's */
    uint32_t frame_count;
    float frame_w, frame_h;
} Tex;

int tex_open(Tex *t, Bytes file); /* 0: unknown or damaged. `file` must stay where it is. */
void tex_close(Tex *t);
int tex_unpack(const TexMip *m, uint8_t *out); /* out: m->unpacked bytes. 0: damaged */
