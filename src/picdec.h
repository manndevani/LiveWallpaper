/* picdec.h - the picture helper process ("livewall.exe -picture").
 *
 * Pictures and GIFs are decoded here, not in the process that shows them,
 * for the same reason as videos (decoder.h): a booby-trapped file attacks the
 * decoder, and this process runs in the same sandbox (sandbox.c), with one
 * open file handle and nothing else.
 *
 * It decodes with Windows' own WIC and hands over plain pixels (32-bit
 * premultiplied BGRA) through shared memory:
 *   1. It reads the size and reports out_w/out_h (state PIC_SIZED, then
 *      `done`). A still is scaled down to cover the screen (screen_w/h).
 *   2. The other side checks the size, makes a pixel block of out_w*out_h*4
 *      bytes, gives the helper a handle to it (`pixels`), sets want = 1 and
 *      kicks.
 *   3. Each time want goes up, the helper writes the next picture (a GIF's
 *      next frame, with the GIF's rules for clearing the previous one), sets
 *      ready = want and delay_cs, and sets `done`. It never writes while
 *      ready == want, so the other side can read the block without a lock.
 * A still's helper is ended as soon as its one picture is read. */
#pragma once
#include "common.h"

#define PICTURE_FLAG L"picture"
#define PIC_MAX_STILL 8192u /* pixels on a side */
#define PIC_MAX_GIF 4096u

typedef struct {
    /* written by the side showing it */
    UINT64 file;          /* the picture, open for reading (a handle in the helper) */
    UINT screen_w, screen_h;
    UINT64 pixels;        /* the pixel block (a handle in the helper), once sized */
    volatile LONG want;   /* pictures asked for */
    volatile LONG quit;

    /* written by the helper */
    volatile LONG state;  /* PIC_* */
    HRESULT error;
    UINT out_w, out_h;
    LONG gif;             /* an animated GIF: more frames follow */
    volatile LONG ready;  /* pictures written */
    UINT delay_cs;        /* how long the last one shows, 1/100 s */
} PicShare;

enum { PIC_STARTING, PIC_SIZED, PIC_FAILED };

/* The helper's main: "-picture <share> <kick> <done> <parent>". */
int picdec_run(const WCHAR *args);
