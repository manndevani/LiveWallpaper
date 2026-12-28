/* plain.h - what the files Windows and Linux share need of windows.h, for Linux: common.h brings it in there. */
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef int BOOL;
typedef unsigned char BYTE;
typedef int32_t LONG;
typedef uint32_t UINT, DWORD;
typedef int64_t LONGLONG;
typedef uint64_t UINT64;
typedef size_t SIZE_T;
#define TRUE 1
#define FALSE 0
#define __inline inline
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define InterlockedIncrement(p) __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST)

void *nat_alloc(size_t n); /* zeroed; linux/helper.c */
void nat_free(void *p);
#define mem_alloc nat_alloc
#define mem_free nat_free
