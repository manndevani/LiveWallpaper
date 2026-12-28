/* plain.h - what the files Windows and Linux share need of windows.h, for Linux: common.h brings it in there. */
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

typedef int BOOL;
typedef unsigned char BYTE;
typedef int32_t LONG;
typedef uint32_t UINT, DWORD;
typedef int64_t LONGLONG;
typedef uint64_t UINT64;
typedef size_t SIZE_T;
typedef wchar_t WCHAR;
typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { DWORD LowPart; LONG HighPart; } LUID;
typedef void *HWND;
#define MAX_PATH 260
#define TRUE 1
#define FALSE 0
#define __inline inline
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define InterlockedIncrement(p) __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST)

void *nat_alloc(size_t n); /* zeroed; linux/helper.c */
void nat_free(void *p);
/* As in common.h, for the 3D model's program (linux/modelhelp.c). */
void str_copy(WCHAR *dst, const WCHAR *src, int cap);
void str_cat(WCHAR *dst, const WCHAR *src, int cap);
static inline BOOL str_ieq(const WCHAR *a, const WCHAR *b) { return !wcscasecmp(a, b); }
const WCHAR *path_file(const WCHAR *path);
void log_line(const WCHAR *fmt, ...);
DWORD GetTickCount(void);
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
BOOL QueryPerformanceCounter(LARGE_INTEGER *t);
BOOL QueryPerformanceFrequency(LARGE_INTEGER *t);
#define wsprintfW(out, ...) swprintf(out, sizeof(out) / sizeof *(out), __VA_ARGS__) /* out: an array */
#define mem_alloc nat_alloc
#define mem_free nat_free
