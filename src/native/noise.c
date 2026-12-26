/* noise.c - a scene's sound layers: src/scene/sounds.js in C. A layer has a list of files, a volume (which may be a
 * setting or follow a script) and a way to play: "loop" plays the list over and over, "random" one of them and another
 * after mintime to maxtime seconds, "single" the list once. Nothing is opened unless the user wants to hear it. */
#include "scene.h"
#include "voice.h"
#include <string.h>

enum { LOOP, RANDOM, SINGLE };
enum { FILES_MOST = 256, VOICES_MOST = 32 }; /* files of one layer; layers open at once: each has a thread */

typedef struct { Bytes b; char ext[8]; } File;
struct Noise {
    Noise *next;
    int32_t node;
    File *file;
    uint32_t files, at, open; /* open: the file `voice` has */
    float volume;             /* the scene's; may be tied to a setting */
    double said, min, max;    /* said: the volume a script chose, or below 0 */
    double again, began;      /* scene seconds: when a random one is due (below 0: not known yet); when this one started */
    uint32_t bad;             /* files in a row that ended at once */
    uint8_t how, playing;
    Voice *voice;
};

static double chance(Scene *s) /* 0 to 1 */
{
    uint32_t x = s->dice ? s->dice : (uint32_t)(s->day * 86400000) | 1;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->dice = x;
    return x / 4294967296.0;
}

static int another(Scene *s) /* for one more: of the ones that are silent now, one goes */
{
    Noise *n, *idle = NULL;
    int open = 0;
    for (n = s->noise; n; n = n->next)
        if (n->voice) {
            open++;
            if (!n->playing)
                idle = n;
        }
    if (open >= VOICES_MOST && idle) {
        voice_close(idle->voice);
        idle->voice = NULL;
        open--;
    }
    return open < VOICES_MOST;
}

static void start(Scene *s, Noise *n)
{
    if (n->how == RANDOM)
        n->at = (uint32_t)(chance(s) * n->files) % n->files;
    n->again = -1;
    n->began = s->time;
    if (n->voice && n->open == n->at) {
        voice_seek(n->voice, 0);
    } else {
        voice_close(n->voice);
        n->voice = NULL;
        n->open = n->at;
        if (!another(s)) {
            n->bad = n->files; /* silent */
            return;
        }
        n->voice = voice_open(n->file[n->at].b, n->file[n->at].ext, n->how == LOOP && n->files == 1, 1);
    }
    voice_volume(n->voice, n->said >= 0 ? (float)n->said : n->volume);
    voice_play(n->voice, !s->hushed);
}

static void play(Scene *s, Noise *n)
{
    if (n->playing && n->how != SINGLE)
        return;
    if (!n->playing && n->how == LOOP && n->voice && !voice_ended(n->voice)) { /* it was paused */
        n->playing = 1;
        voice_play(n->voice, !s->hushed);
        return;
    }
    n->playing = 1;
    n->at = 0;
    n->bad = 0;
    start(s, n);
}

static void halt(Noise *n, int stop)
{
    n->playing = 0;
    voice_play(n->voice, 0);
    if (stop) {
        n->at = 0;
        if (n->voice && n->open == 0)
            voice_seek(n->voice, 0);
        else if (n->voice) {
            voice_close(n->voice);
            n->voice = NULL;
        }
    }
}

int noise_open(Scene *s, Node *node)
{
    Ref list = in(node->o, "sound"), one;
    uint32_t i, count = type_of(list) == JS_ARRAY ? length_of(list) : 1;
    Noise *n;
    char *how;
    static const float kFull = 1;
    if (!s->host.aloud)
        return 1;
    if (count > FILES_MOST)
        count = FILES_MOST;
    n = keep(s, sizeof *n);
    if (!n || !(n->file = keep(s, (count + 1) * sizeof *n->file)))
        return 0;
    for (i = 0; i < count; i++) {
        File *f = &n->file[n->files];
        char *name;
        size_t len, dot;
        one = type_of(list) == JS_ARRAY ? item(list, i) : list;
        name = text_of(s, value(s, one));
        if (!name || !*name)
            continue;
        f->b = scene_file(s, name);
        if (!f->b.p)
            continue;
        len = dot = strlen(name);
        while (dot && name[dot] != '.')
            dot--;
        if (len - dot < sizeof f->ext)
            memcpy(f->ext, name + dot, len - dot);
        n->files++;
    }
    if (!n->files)
        return 1;
    s->keeps_files |= KEEP_SCENE; /* they are read as they play */
    how = text_of(s, value(s, in(node->o, "playbackmode")));
    n->how = how && text_is(how, "random") ? RANDOM : how && text_is(how, "single") ? SINGLE : LOOP;
    n->min = number(value(s, in(node->o, "mintime")), 1);
    n->max = number(value(s, in(node->o, "maxtime")), 5);
    n->said = n->again = -1;
    n->node = (int32_t)(node - s->node);
    n->volume = 1;
    if (in(node->o, "volume").v)
        tie(s, in(node->o, "volume"), V_NUM, 1, &n->volume, &kFull, NULL);
    n->next = s->noise;
    s->noise = n;
    if (!truth(value(s, in(node->o, "startsilent")), 0))
        play(s, n);
    return 1;
}

static Noise *noise_of(const Scene *s, int32_t node)
{
    Noise *n;
    for (n = s->noise; n && n->node != node; n = n->next)
        ;
    return n;
}

int noise_tell(Scene *s, int32_t node, int what)
{
    Noise *n = noise_of(s, node);
    if (!n)
        return 0;
    if (what == NOISE_PLAY)
        play(s, n);
    else if (what == NOISE_PAUSE || what == NOISE_STOP)
        halt(n, what == NOISE_STOP);
    return n->playing && !(n->how == SINGLE && n->at + 1 >= n->files && voice_ended(n->voice));
}

void noise_volume(Scene *s, int32_t node, double v)
{
    Noise *n = noise_of(s, node);
    if (n)
        n->said = v > 0 ? v : 0;
}

void noise_step(Scene *s)
{
    Noise *n;
    for (n = s->noise; n; n = n->next) {
        if (s->node[n->node].dead) {
            if (n->voice)
                voice_close(n->voice);
            n->voice = NULL;
            n->playing = 0;
            continue;
        }
        if (!n->playing)
            continue;
        voice_volume(n->voice, n->said >= 0 ? (float)n->said : n->volume);
        if (n->bad >= n->files || !voice_ended(n->voice))
            continue;
        if (n->how == RANDOM && n->again < 0) {
            n->again = s->time + n->min + chance(s) * (n->max > n->min ? n->max - n->min : 0);
            continue;
        }
        if (n->how == RANDOM && s->time < n->again)
            continue;
        n->bad = n->how != RANDOM && s->time - n->began < 0.1 ? n->bad + 1 : 0; /* it can't be played: not again each frame */
        if (n->bad >= n->files)
            continue;
        if (n->how != RANDOM && ++n->at >= n->files) {
            n->at = 0;
            if (n->how == SINGLE) {
                n->playing = 0;
                continue;
            }
        }
        start(s, n);
    }
}

void scene_hush(Scene *s, int quiet)
{
    Noise *n;
    s->hushed = quiet;
    for (n = s->noise; n; n = n->next)
        voice_play(n->voice, n->playing && !quiet);
}

void noise_close(Scene *s)
{
    Noise *n;
    for (n = s->noise; n; n = n->next)
        voice_close(n->voice);
}
