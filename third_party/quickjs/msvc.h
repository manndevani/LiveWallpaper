/* msvc.h - what QuickJS takes from gcc, for Microsoft's compiler. Put before each of its files (/FI). livewall's own. */
#pragma once
#include <intrin.h>
#include <malloc.h>
#include <math.h>
#include <stdint.h>
#define __attribute__(x)
#define __attribute(x)
#define __builtin_expect(x, y) (x)
#define __builtin_frame_address(n) _AddressOfReturnAddress()
#define __builtin_clz lw_clz
#define __builtin_clzll lw_clzll
#define __builtin_ctz lw_ctz
#define __builtin_ctzll lw_ctzll
static __forceinline int lw_clz(unsigned v) { unsigned long i; _BitScanReverse(&i, v); return 31 - (int)i; }
static __forceinline int lw_clzll(uint64_t v) { unsigned long i; _BitScanReverse64(&i, v); return 63 - (int)i; }
static __forceinline int lw_ctz(unsigned v) { unsigned long i; _BitScanForward(&i, v); return (int)i; }
static __forceinline int lw_ctzll(uint64_t v) { unsigned long i; _BitScanForward64(&i, v); return (int)i; }
typedef intptr_t ssize_t;
#define timegm _mkgmtime
