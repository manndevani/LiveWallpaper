/* The one piece of <sys/time.h> QuickJS uses, for Microsoft's compiler; src/native/script.c has the function. */
#pragma once
struct timeval { long tv_sec, tv_usec; };
int gettimeofday(struct timeval *t, void *zone);
