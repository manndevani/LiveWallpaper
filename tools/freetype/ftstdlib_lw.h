/* FreeType's C library for a freestanding WebAssembly build. setjmp is used only to stop checking a
   broken character map: here that check traps, and the player falls back to the browser's text. */
#ifndef FTSTDLIB_LW_H_
#define FTSTDLIB_LW_H_
#include <stddef.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#define ft_ptrdiff_t ptrdiff_t
#define FT_CHAR_BIT CHAR_BIT
#define FT_USHORT_MAX USHRT_MAX
#define FT_INT_MAX INT_MAX
#define FT_INT_MIN INT_MIN
#define FT_UINT_MAX UINT_MAX
#define FT_LONG_MIN LONG_MIN
#define FT_LONG_MAX LONG_MAX
#define FT_ULONG_MAX ULONG_MAX
#ifdef LLONG_MAX
#define FT_LLONG_MAX LLONG_MAX
#define FT_LLONG_MIN LLONG_MIN
#define FT_ULLONG_MAX ULLONG_MAX
#endif
#define ft_memchr memchr
#define ft_memcmp memcmp
#define ft_memcpy memcpy
#define ft_memmove memmove
#define ft_memset memset
#define ft_strcat strcat
#define ft_strcmp strcmp
#define ft_strcpy strcpy
#define ft_strlen strlen
#define ft_strncmp strncmp
#define ft_strncpy strncpy
#define ft_strrchr strrchr
#define ft_strstr strstr
#define FT_FILE void
#define ft_fclose(f) 0
#define ft_fopen(n, m) ((void*)0)
#define ft_fread(b, s, n, f) 0
#define ft_fseek(f, o, w) (-1)
#define ft_ftell(f) 0
#define ft_snprintf(...) 0
#define ft_qsort qsort
#define ft_scalloc calloc
#define ft_sfree free
#define ft_smalloc malloc
#define ft_srealloc realloc
#define ft_strtol strtol
#define ft_getenv(n) ((char*)0)
#define ft_jmp_buf int
#define ft_longjmp(b, v) __builtin_trap()
#define ft_setjmp(b) 0
#endif
