/* The C library FreeType gets: in the browser player (WebAssembly) and in the scene player in C (src/native/text.c).
   setjmp is used only to stop checking a broken character map. In WebAssembly that check traps, and the player falls
   back to the browser's text. On Windows it is made from two calls of the system, as livewall has no C runtime. */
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
#if defined(_MSC_VER)
/* The registers (a CONTEXT, 1232 bytes on x64) and whether we came back to them. What a caller keeps in a register or
   on the stack is needed on both ways out of its one setjmp, so it is still there. */
typedef struct __declspec(align(16)) { unsigned char registers[1232]; volatile int back; } lw_jmp_buf;
__declspec(dllimport) void __stdcall RtlCaptureContext(void *registers);
__declspec(dllimport) void __cdecl RtlRestoreContext(void *registers, void *none);
#define ft_jmp_buf lw_jmp_buf
#define ft_setjmp(b) ((b).back = 0, RtlCaptureContext((void *)&(b)), (b).back)
#define ft_longjmp(b, v) ((b).back = (v), RtlRestoreContext((void *)&(b), 0))
#elif defined(__wasm__)
#define ft_jmp_buf int
#define ft_longjmp(b, v) __builtin_trap()
#define ft_setjmp(b) 0
#else
#include <setjmp.h>
#define ft_jmp_buf jmp_buf
#define ft_longjmp longjmp
#define ft_setjmp setjmp
#endif
#endif
