/* libc.h - Windows' C library, for the parts others wrote (libc.c). */
#pragma once

/* Loads it, and all of its functions that are used. FALSE: something is missing. */
BOOL libc_load(void);
