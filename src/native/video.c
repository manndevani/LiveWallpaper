/* video.c - textures that are videos: their clocks, and what scripts do with them (getVideoTexture). The frames
 * themselves come from clip.h, and only while something that is drawn reads them. */
#include "scene.h"
#include <string.h>

int video_open(Scene *s, Pic *p, const Tex *t)
{
    const TexMip *m = &t->mips[t->first[0]];
    Bytes file = m->raw;
    uint32_t w = 0, h = 0;
    Video *v = keep(s, sizeof *v);
    if (!v || t->first[1] == t->first[0])
        return 0;
    if (m->unpacked) {
        uint8_t *open = keep(s, m->unpacked);
        if (!open || !tex_unpack(m, open))
            return 0;
        file.p = open;
        file.n = m->unpacked;
    } else {
        s->keeps_files |= KEEP_SCENE;
    }
    v->clip = clip_open(&s->clips, s->g, file, &p->tex, &w, &h, &v->length);
    if (!v->clip)
        return 0;
    v->rate = 1;
    v->playing = 1;
    p->video = v;
    p->w = t->img_w;
    p->h = t->img_h;
    p->res[0] = p->res[2] = (float)t->img_w;
    p->res[1] = p->res[3] = (float)t->img_h;
    p->u = p->v = 1;
    p->mips = 1;
    p->format = TEX_RGBA8;
    p->flags = t->flags;
    p->how = (uint8_t)(t->flags & TEX_CLAMP ? GFX_CLAMP : 0);
    p->still = 0;
    s->videos = 1;
    return 1;
}

void videos_step(Scene *s, double dt)
{
    uint32_t i;
    clips_rest(s->clips, 0);
    for (i = 0; s->videos && i < s->pics; i++) {
        Video *v = s->pic[i]->video;
        if (!v || !v->playing)
            continue;
        v->time += dt * v->rate;
        if (v->length <= 0 || v->time < v->length)
            continue;
        v->ended++;
        if (v->once) {
            v->time = v->length;
            v->playing = 0;
        } else {
            v->time -= v->length * nat_floor(v->time / v->length);
        }
    }
}

void video_show(Scene *s, const Pic *p)
{
    Video *v = p->video;
    if (v->broken || s->video_how == VIDEOS_WAIT)
        return;
    if (!clip_show(v->clip, v->time, v->playing ? v->rate : 0, s->video_how == VIDEOS_EXACT)) {
        v->broken = 1; /* it keeps its last frame */
        cannot(s, "a video that stopped", p->name);
    }
}

Video *video_of(const Scene *s, int32_t node) /* of the layer's own picture */
{
    const Layer *l = node >= 0 && (uint32_t)node < s->nodes ? s->node[node].layer : NULL;
    return l && l->base && l->base->file[0] ? l->base->file[0]->video : NULL;
}

void scene_videos(Scene *s, int how) { s->video_how = (uint8_t)how; }
void scene_rest(Scene *s) { clips_rest(s->clips, 1); }
int scene_keeps_files(const Scene *s) { return s->keeps_files; }
