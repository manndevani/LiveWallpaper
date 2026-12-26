/* glsl.h - between shader.c and glsl.c: a half's text written for OpenGL ES. */
#pragma once
#include "native.h"

/* What the half declares at its top; shader.c has written the declarations. */
typedef struct { const PpTok *name; uint8_t type, cols, rows, texture, compare; uint32_t count; } GlslName;

/* The tokens (drop[i] 1: leave out) as GLSL ES 3.00 with every change of a number's kind written out. Its main becomes
   f_main, and wl_start gives the half's own variables their first values. 0: something it doesn't know; why says what. */
int glsl_write(Str *out, const PpText *text, const uint8_t *drop, const GlslName *names, uint32_t count, Str *why);
void glsl_name(Str *s, const PpTok *name); /* what a variable is called there */
void glsl_type(Str *s, int type, int cols, int rows);
