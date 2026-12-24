/* clockface.h - draws the desktop clock into plain pixels. Shared: Windows
 * (clock.c, settings.cpp) and Linux (linux/clock.c, settings.c) hand it the
 * text as coverage, so the clock looks the same everywhere. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { CLOCK_OFF, CLOCK_BOLD, CLOCK_THIN, CLOCK_HANDS, CLOCK_SMALL, CLOCK_STYLES } ClockStyle;

#define CLOCK_SIZE_MIN 50 /* percent */
#define CLOCK_SIZE_MAX 200
#define CLOCK_AUTO 1001   /* a place not chosen yet: the style's own (places are 0..1000) */

typedef struct {
    int style;            /* ClockStyle */
    int size;             /* percent */
    int x, y;             /* the clock's middle, in thousandths of the screen, or CLOCK_AUTO */
    int hour, minute, second;
} ClockLook;

typedef enum { CLOCK_TIME, CLOCK_HOUR, CLOCK_MINUTE, CLOCK_DATE, CLOCK_DATE_SHORT } ClockWhat;
typedef enum { CLOCK_LIGHT, CLOCK_REGULAR, CLOCK_SEMIBOLD } ClockWeight;

/* A line of text as coverage (0..255 a pixel, w to a row). base: the row the
   letters stand on; cap: how tall a capital or a digit is. */
typedef struct {
    unsigned char *px;    /* from clock_alloc; clock_face frees it */
    int w, h, base, cap;
} ClockText;

/* The platform's part: the text for what, at a font size of px pixels.
   Returns 0 if it can't. */
typedef int (*ClockTextFn)(void *ctx, ClockWhat what, ClockWeight weight, int px, ClockText *out);

typedef struct {
    unsigned *px;         /* w x h, 0xAARRGGBB, colour already multiplied by alpha; clock_free it */
    int w, h;
    int x, y;             /* where its corner goes on the screen */
    int cx, cy, cw, ch;   /* the clock itself inside the picture (the rest is its soft shadow) */
} ClockPic;

/* Where its middle is, in thousandths: as chosen, or the style's own place. */
void clock_place(const ClockLook *l, int *x, int *y);

/* Draws the clock for a screen of sw x sh pixels. Returns 0 if it can't. */
int clock_face(const ClockLook *l, int sw, int sh, ClockTextFn text, void *ctx, ClockPic *out);

void *clock_alloc(unsigned long long n); /* zeroed */
void clock_free(void *p);

#ifdef __cplusplus
}
#endif
