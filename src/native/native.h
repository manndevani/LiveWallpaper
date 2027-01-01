/* native.h - the scene player in C (docs/NATIVE_SCENES.md): reading a Wallpaper Engine scene's files.
 *
 * Plain C for Windows and Linux: no system calls and no C runtime beyond memcpy, memset and memcmp.
 * The files come from strangers. Every offset and size is checked, and nothing here writes outside
 * the buffers it is given. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Given by the program around it (util.c on Windows). nat_alloc gives zeroed memory, or NULL. */
void *nat_alloc(size_t n);
void nat_free(void *p);

typedef struct { const uint8_t *p; size_t n; } Bytes; /* a piece of a file; p is NULL when there is none */

/* ---- scene.pkg (pkg.c) ---- */
typedef struct { const char *name; uint32_t name_len; Bytes data; } PkgFile;
typedef struct { PkgFile *files; uint32_t count; uint8_t folder; } Pkg; /* folder: made from loose files, whose names mean the same in any case */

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

/* ---- maths (maths.c) ---- */
double nat_sqrt(double x);
double nat_floor(double x);
void nat_sincos(double x, double *s, double *c);
double nat_tan(double x);
double nat_atan2(double y, double x);
double nat_log(double x); /* x of more than 0 */
double nat_exp(double x);
double nat_pow(double x, double y); /* x of 0 and more */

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

/* ---- text that grows (prep.c) ---- */
typedef struct { char *p; size_t n, cap; int bad; } Str; /* bad: no memory, or past its limit */
void str_add(Str *s, const char *p, size_t n);
void str_z(Str *s, const char *z);
void str_int(Str *s, int32_t v);
void str_free(Str *s);

/* ---- a shader's text, without its macros (prep.c) ----
 * Includes put in, #if decided and macros written out, as Direct3D's own preprocessor would, so what is
 * left can be read piece by piece. An unknown name in #if counts as 0, an #endif too many is passed over. */
enum { PP_NAME = 1, PP_NUMBER, PP_SIGN };
typedef struct {
    const char *s;
    uint32_t len;
    uint8_t kind, space, line, fixed; /* fixed: a macro's own name inside itself, not written out again */
} PpTok;
typedef struct { PpTok *t; uint32_t n, cap; void *memory; } PpText;

/* Finds a file by name ("shaders/common.h"). */
typedef Bytes (*FindFile)(void *with, const char *name, size_t len);

int pp_include(Str *out, Bytes text, FindFile find, void *with, Str *missing);
int pp_run(PpText *out, const char *defines, Bytes text); /* defines: "#define A 1\n..." 0: too big, or no memory */
void pp_free(PpText *t);
int pp_is(const PpTok *t, const char *name);
static inline int pp_same(const PpTok *a, const PpTok *b) { return a->len == b->len && !memcmp(a->s, b->s, a->len); }
static inline const char *blanks(const char *p, const char *e) /* past spaces and tabs */
{
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    return p;
}
int32_t pp_number(const PpTok *t, uint32_t n); /* a sum of whole numbers, such as an array's size */

/* ---- shaders (shader.c) ---- */
typedef struct { Bytes name; int32_t value; } ShaderOption;      /* a [COMBO] and its default, as the file writes the name */
typedef struct { Bytes name, about; } ShaderSetting;             /* a uniform and the {JSON} behind it */
typedef struct {
    Str vs, fs;                /* the two halves, includes put in */
    ShaderOption *options;
    ShaderSetting *settings;
    uint32_t option_count, setting_count;
    int lit;                   /* the scene's lights are written in (light_into) */
} ShaderFile;

int shader_open(ShaderFile *f, const char *name, FindFile find, void *with, Str *missing);
void shader_close(ShaderFile *f);

enum { SV_FLOAT, SV_INT, SV_UINT, SV_BOOL };
typedef struct {
    Bytes name;
    uint8_t type, cols, rows;  /* float3: 3, 1. float4x3: 3 numbers in each of 4 rows */
    uint32_t count, at;        /* an array's length (0: not one); bytes into the constants, each row and item on 16 */
} ShaderConst;
typedef struct { Bytes name; uint8_t unit, cube3d, compare; } ShaderTexture;
typedef struct { Bytes name; uint8_t type, cols; } ShaderInput; /* the vertex half's input i has the semantic "A<i>" */
typedef struct {
    Str hlsl;                  /* or GLSL ES, with NAT_GLES */
    ShaderConst *consts;
    ShaderTexture *textures;
    ShaderInput *inputs;
    uint32_t const_count, texture_count, input_count, const_size;
} ShaderHalf;
typedef struct {
    ShaderHalf vs, fs;
    int needs_light;           /* it asks for the scene's lights (PerformLighting_V1), which nobody has written in (light.c) */
    PpText text[2];            /* the names above point into these */
#ifdef NAT_GLES
    Str why;                   /* when shader_make returns 0: what it didn't know, or empty */
#endif
} Shader;

/* options: "#define NAME value\n" for each. 0: it couldn't be read. */
int shader_make(Shader *s, const ShaderFile *f, const char *options);
void shader_free(Shader *s);
