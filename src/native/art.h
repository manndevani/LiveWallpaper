/* art.h - drawing one frame of a particle picture that has a real shape (art.c), for base.c. */
#pragma once
enum { ART_NONE, ART_MAPLE, ART_OAK, ART_TOOTHED, ART_PETAL, ART_BUBBLE, ART_THREADS, ART_PUFFS, ART_LIT, ART_SHARD, ART_GLINTS, ART_FROST }; /* as in tools/native/shapes.js */
typedef struct {
    uint8_t *out;                      /* its first pixel */
    int row, w, h, channels;           /* row: pixels from one line to the next */
    int frame, frames;
    double x, y, turn, wide, thin;     /* its middle and spreads, as parts of the frame's width; how it is turned */
    double gain, most, rgb[3];         /* how bright, the most cover, its colour in the middle */
    double (*curve)(const void *with, double d); /* its cover at that part of the way out, 0 to 1 */
    const void *with;
    float *room;                       /* w x h of them, to work in */
} ArtFrame;
struct Art *art_open(int kind, int seed);
void art_frame(struct Art *a, const ArtFrame *f);
void art_close(struct Art *a);
