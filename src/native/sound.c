/* sound.c - what the PC plays, for scenes that move with it: src/scene/audio.js in C (FINDINGS.md "Wallpaper
 * Engine audio input"). 128 numbers come in, 64 bands of the left channel and then 64 of the right; the scene
 * sees them evened out and smoothed, in 64, 32 and 16 bands. */
#include "scene.h"
#include <string.h>

enum { GROUP = 8 };          /* bands that share a gain */
static const double kSilence = 1e-4; /* below this overall peak everything shows 0 */
static const double kFloor = 0.333;  /* a group's peak is at least this share of the overall peak */
static const double kGainDown = -0.5, kLeastGain = 0.001; /* the gain moves to the peak by 1 a second, half as fast down */
static const double kFollow = 20, kChange = 40; /* the smoothing, and the most it may change, a second */

static double least(double a, double b) { return a < b ? a : b; }
static double most(double a, double b) { return a > b ? a : b; }

void scene_sound(Scene *s, const float in[SOUND_IN])
{
    memcpy(s->sound.in, in, sizeof s->sound.in);
    s->sound.heard = 1;
}

int scene_hears(const Scene *s) { return s->hears; }

void sound_step(Scene *s, double dt)
{
    Sound *a = &s->sound;
    double top = 0, step = least(dt, 1), follow = least(dt * kFollow, 1), up = least(dt * kChange, 1), down = most(-dt * kChange, -1);
    float peak[SOUND_IN / GROUP], *to[2];
    int i, j, side, n, loud;
    if (!s->hears || !a->heard) /* nothing ever came: all of it is 0 already */
        return;
    for (j = 0; j < SOUND_IN / GROUP; j++) {
        peak[j] = 0;
        for (i = 0; i < GROUP; i++)
            peak[j] = a->in[j * GROUP + i] > peak[j] ? a->in[j * GROUP + i] : peak[j];
        top = most(top, peak[j]);
    }
    loud = top >= kSilence;
    if (loud && a->gain[0] <= kSilence)
        for (j = 0; j < SOUND_IN / GROUP; j++)
            a->gain[j] = 1;
    for (j = 0; j < SOUND_IN / GROUP; j++) {
        double d;
        peak[j] = (float)most(peak[j], top * kFloor);
        d = (double)peak[j] - a->gain[j];
        a->gain[j] = d > kSilence ? (float)(a->gain[j] + least(step, d)) : d < -kSilence ? (float)(a->gain[j] + least(step, -d) * kGainDown) : peak[j];
    }
    for (i = 0; loud && i < SOUND_IN; i++) { /* when silent they keep their last state */
        double d, now = a->state[i] + (a->in[i] / most(a->gain[i / GROUP], kLeastGain) - a->state[i]) * follow;
        a->state[i] = (float)now;
        d = now - a->shown[i];
        a->shown[i] = (float)(a->shown[i] + (d > 0 ? least(d, up) : most(d, down)));
    }
    for (side = 0; side < 2; side++) {
        to[side] = a->band[side];
        if (loud)
            memcpy(to[side], a->shown + side * 64, 64 * sizeof(float));
        else
            memset(to[side], 0, 64 * sizeof(float));
        for (n = 32; n >= 16; n /= 2) { /* each band is the louder of two in the bigger set, which stands before it */
            float *from = to[side];
            to[side] += 2 * n;
            for (i = 0; i < n; i++)
                to[side][i] = from[2 * i] > from[2 * i + 1] ? from[2 * i] : from[2 * i + 1];
        }
    }
    if (s->scripted) {
        float *all = a->band[2];
        for (i = 0; i < 64; i++)
            all[i] = (float)(((double)a->band[0][i] + a->band[1][i]) * 0.5);
        for (n = 32; n >= 16; n /= 2) {
            float *from = all;
            all += 2 * n;
            for (i = 0; i < n; i++)
                all[i] = from[2 * i] > from[2 * i + 1] ? from[2 * i] : from[2 * i + 1];
        }
    }
}

const float *sound_bands(const Scene *s, int side, int n) { return s->sound.band[side] + (n == 64 ? 0 : n == 32 ? 64 : 96); }

/* g_AudioSpectrum<16|32|64><Left|Right>: which set and side, or -1. */
int sound_named(Bytes rest)
{
    static const struct { const char *name; int what; } kSet[] = { { "16Left", 16 }, { "16Right", 17 }, { "32Left", 32 }, { "32Right", 33 }, { "64Left", 64 }, { "64Right", 65 } };
    uint32_t i;
    for (i = 0; i < sizeof kSet / sizeof *kSet; i++)
        if (strlen(kSet[i].name) == rest.n && !memcmp(kSet[i].name, rest.p, rest.n))
            return kSet[i].what;
    return -1;
}
