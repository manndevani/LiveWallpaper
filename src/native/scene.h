/* scene.h - playing a Wallpaper Engine scene in C (docs/NATIVE_SCENES.md, part 3). Comments
 * here that point to src/scene/player.js, models.js, particles.js and the like mean the browser player this one was
 * made from: removed on 2026-12-26, still in git (last in commit 3a331c4), with where each rule was measured. The first half is for the program around it, the rest is shared by the files here. */
#pragma once
#include "clip.h"

typedef struct Scene Scene;
typedef struct {
    FindFile find;         /* project.json, the scene's files, then livewall's own (base.js) */
    void *with;
    Bytes random;          /* base_random.bin */
    Gfx *gfx;
    const char *settings;  /* {"name": value, ...}: what the user chose, or NULL */
    int ultra;             /* HDR scenes in floating point */
    uint32_t w, h;         /* the size of the first frame, for scripts that ask while the scene opens */
    double day;            /* the time of day then, 0 to 1 */
    int media;             /* the user lets scenes show the playing song */
    int aloud;             /* its sound layers are heard (noise.c), once scene_hush says so */
    const char *stored;    /* what the scene's scripts kept the last time ("store"), or NULL */
    void (*store)(void *with, const char *text, size_t n); /* they have something to keep, or NULL */
    FindFile font;         /* one of Windows' or livewall's fonts by its file ("arial.ttf"), or the nearest there is; asked while the scene opens; the bytes
                             stay until it is closed */
} SceneHost;

Scene *scene_open(const SceneHost *h);  /* NULL: no scene there, or no memory. The files must stay until this returns; project.json until scene_close.
                                          And the scene's files too when it has videos: */
enum { KEEP_SCENE = 1, KEEP_ALL = 3 }; /* its own package: a video is read as it plays; livewall's too: its scripts make layers */
void scene_hush(Scene *s, int quiet); /* a pause: its sounds stop, and go on where they were */
void scene_rest(Scene *s); /* no frames are wanted for a while */
int scene_keeps_files(const Scene *s); /* what `find` gave that is still read when the scene is open */
/* Its videos: in step with the frames, as time passes; exactly (tests, where frames come faster than that); or standing still
   for now, because these frames are only passed through. */
enum { VIDEOS_LIVE, VIDEOS_EXACT, VIDEOS_WAIT };
void scene_videos(Scene *s, int how);
void scene_close(Scene *s);
/* What of the scene isn't shown, a line each: what isn't done here yet, or is missing or damaged. The rest plays. */
const char *scene_cannot(const Scene *s);
/* One frame at t seconds, dt after the one before, into `out` (a texture of w x h that can be drawn into). */
void scene_frame(Scene *s, double t, double dt, GfxTex *out, uint32_t w, uint32_t h);
/* The user changed some: all that differ from the scene's own, {"name": value, ...}. 0: not readable; 2: a picture was
 * chosen, which takes opening the scene again. */
int scene_set(Scene *s, Bytes settings);
void scene_button(Scene *s, int down);          /* the left mouse button */
void scene_pointer(Scene *s, float x, float y); /* the mouse as a part of the screen, 0,0 its top left */
void scene_clock(Scene *s, double day);          /* the time of day, 0 to 1 */
void scene_ultra(Scene *s, int on);
const char *scene_notes(Scene *s);              /* what its scripts did wrong, a line each */
size_t scripts_memory(const Scene *s);
/* What another app plays, when the user lets scenes show it (SceneHost.media). Each change is an object for the scripts
   (livewallMedia in src/scene/scripts.js), {"kind": ...}; the cover comes as its file, n 0: the song has none. */
enum { SONG_STATUS, SONG_PLAYBACK, SONG_PROPERTIES, SONG_TIMELINE, SONG_COVER, SONG_KINDS };
int scene_asks(const Scene *s);                 /* it shows the song: worth calling */
void scene_song(Scene *s, int kind, Bytes json);
void scene_cover(Scene *s, Bytes file);
int scene_hears(const Scene *s);                /* it moves with sound: scene_sound is worth calling */
void scene_sound(Scene *s, const float in[128]); /* what the PC plays now: 64 bands left, 64 right */

/* ---- values (values.c) ---- */
typedef struct { const Js *j; uint32_t v; } Ref; /* a value in a JSON file; v 0: none */

typedef struct Doc { struct Doc *next; char *name; Js j; int ok; } Doc;
typedef struct {        /* a setting of the scene */
    char *name, *picture; /* picture: the one it chose, when it chooses one */
    Ref self, given;      /* given: what the user chose (while loading) */
    int label, changed;   /* changed: it isn't the scene's own now */
} Prop;

typedef struct {        /* a keyframe animation, worked out for every whole frame (anim.c) */
    Ref of;             /* the value it drives (while loading) */
    double fps, duration, time, spf, rate;
    double passed[4];   /* the times the last step went through, for its events: from, to, and again from, to */
    uint32_t length, channels, base_n;
    int32_t lead;       /* the animation whose clock it follows, or -1 */
    float *table[4], base[4];
    uint8_t mode, back, done, playing, passes;
} Anim;
enum { ANIM_LOOP, ANIM_MIRROR, ANIM_SINGLE };

enum { V_BOOL, V_NUM, V_VEC, V_EXACT }; /* V_EXACT: numbers written as doubles */
typedef struct {        /* a value that can change while the scene plays: by keyframes, or by one of its settings */
    void *to;
    float def[4];
    int32_t anim, prop; /* -1: not by that */
    char *equals;       /* on when the setting is this, off when not */
    uint8_t kind, n, *count;
} Link;

/* ---- pictures and materials (material.c) ---- */
typedef struct {             /* a video that is a texture: its clock runs with the scene's (video.c) */
    Clip *clip;
    double time, length;
    float rate;
    uint8_t playing, once, broken; /* once: it doesn't start over */
    uint32_t ended;          /* how often it came to its end */
} Video;

typedef struct PicJob PicJob;
typedef struct {
    GfxTex *tex, **pages;   /* pages: a sprite sheet on several pictures; tex is the one its frame is on */
    uint32_t page_count, w, h, still, frame_count;
    float res[4], u, v, (*sizes)[2], frame_w, frame_h;
    double total;           /* seconds of a sprite sheet: rounded less, it would change frames a moment off */
    TexFrame *frames;
    int format, flags, mips;
    Bytes later;            /* its file, copied: nothing that shows needs it yet (picture_later) */
    PicJob *job;            /* it is being opened (material.c) */
    uint8_t how, target, held, in_use, unused; /* unused: frames since it was last drawn into */
    uint32_t notes, by;     /* the drawing of these notes that filled it (layers.c) */
    char *name;
    Video *video;
} Pic;

typedef struct { int16_t engine; int16_t unit; uint16_t count, at; uint8_t type, cols, rows; Bytes name; const char *label; } Const; /* label: the name scenes use, kept for scripts */
typedef struct Program {
    struct Program *next;
    MeshPart mesh[MESH_PARTS]; /* a figure's: what its corners hold */
    uint64_t key;
    GfxProg *prog;
    Const *c[2];
    uint32_t n[2], size[2], id;
    uint16_t samples;       /* the texture units it reads */
    uint8_t in_pixels;      /* its vertex half places the corners with the matrix */
    uint8_t shadowed;       /* it reads the shadow picture */
} Program;

enum { FROM_FILE, FROM_BEFORE, FROM_SCREEN, FROM_LAST, FROM_LAYER, FROM_BUFFER, FROM_MIRROR };
typedef struct { uint8_t kind; int16_t at; } Source;

enum { BLEND_NORMAL, BLEND_TRANSLUCENT, BLEND_ADDITIVE, BLEND_COVERAGE, BLEND_OTHER };
typedef struct { float v[4]; uint8_t n; } Fixed;
typedef struct {
    Program *p;
    Fixed *fixed;           /* for each constant of both halves */
    Pic *file[GFX_UNITS];
    char *unit[GFX_UNITS];  /* the name of what each unit reads */
    Source from[GFX_UNITS];
    uint8_t blend, first;   /* first: unit 0 takes the picture so far */
    uint8_t state;          /* in 3D: GFX_NEARER, GFX_MARKS and GFX_FRONT (depth_of) */
    uint16_t copies;        /* a mesh is drawn so many times (fur) */
    uint8_t song[GFX_UNITS]; /* 1: the playing song's cover, 2: the one before; while there is none, file */
} Material;

typedef struct { char name[60]; int32_t value; } Option;
typedef struct {            /* what a material is made from */
    const char *shader;
    Option option[64];
    uint32_t options, given; /* given: how many objects in `values`, the last one counts most */
    Ref values[3], by_setting;
    char *tex[GFX_UNITS];
    uint8_t song[GFX_UNITS]; /* as Material.song */
    uint8_t blend, corners; /* corners: GFX_QUAD, the particles' or a figure's */
    uint8_t sheet;          /* particles: when their picture is a sprite sheet, 1: its frames, 2: blended into each other */
} Recipe;

/* ---- layers (layers.c) ---- */
typedef struct { char *key, *name; int32_t effect; float scale, fit, w, h; int format, repeat; Pic *pic; } Buffer; /* w, h: when its size is given */
typedef struct { uint8_t unit; Source from; char *name; } Bind;
typedef struct {
    Material *mat;
    Bind *binds;
    uint32_t bind_count;
    uint8_t copy, swap, to_buffer;
    int16_t source, target;  /* buffers; -1: there is none of that name */
} Pass;
typedef struct { float shown; int32_t id, at; Pass *pass; uint32_t passes; } Effect; /* at: which of the scene file's */

typedef struct {             /* an effect chain that may stand still */
    uint64_t *list;
    uint32_t n, cap, marks, *mark;
    int32_t cut, wait, misses;
    uint8_t noted, moves;    /* moves: its last picture was seen to change, so it is drawn straight onto the scene */
    Pic *pic;
} Kept;

typedef struct Figure Figure; /* a jointed one (figure.c) */
typedef struct Text Text;     /* a text layer's (text.c) */
typedef struct Fonts Fonts;
typedef struct Scripts Scripts; /* (script.c) */
typedef struct Model Model;   /* a 3D one (model.c) */
typedef struct Path Path;     /* the 3D camera's */
typedef struct Noise Noise;   /* a sound layer (noise.c) */
typedef struct Light Light;   /* (light.c) */
typedef struct Lights Lights;

typedef struct Layer {
    Figure *figure;
    Text *text;
    double sheet_at;         /* a sprite sheet's own time, set by a script; -1: the scene's */
    Material *base, *blend_out, *paint; /* paint: draws the layer's picture for the effects, where its own look goes on first */
    Effect *effect;
    Buffer *buffer;
    uint32_t effects, buffers;
    float w, h, ax, ay;
    uint8_t keep, passthrough, fullscreen, solid, shape;
    uint8_t unseen;          /* nothing to draw: only a place for the mouse */
    uint8_t bare;            /* passthrough, but told not to start from what is under it */
    uint8_t direct;          /* its last effect pass may be drawn straight onto the scene */
    uint8_t adds;            /* a solid layer or a text whose colour blend mode is "add" (31): drawn so, without a picture */
    Pic *composite;
    Kept kept;
} Layer;

typedef struct {
    Ref o;
    char *name;
    int32_t id, parent, spot; /* spot: the point of its parent's figure it hangs on (figure_spot), or -1; -2: not looked up yet */
    float origin[3], scale[3], angles[3], color[3], depth[2], alpha, brightness, own, zoom, intensity, fov, sort;
    int8_t edge[2];
    uint8_t camera, perspective, wanted, may_show, shown, dead;
    uint32_t stamp;          /* m and shown were worked out for this one (place_of) */
    int32_t at;              /* its place in the drawing order, while that is made */
    float m[16];
    Layer *layer;
    struct Parts *parts;
    Model *model;
    Light *light;
} Node;

typedef struct {             /* scene.json's "general", as far as it is used here */
    float shake, shake_speed, shake_rough, shake_amount, zoom, fov, clear[3], ambient[3], skylight[3];
    float parallax, parallax_amount, parallax_mouse, parallax_delay, bloom, hdr, sorted;
    float fov3, near_, far_; /* the 3D camera's */
    float hdr_strength, hdr_threshold, hdr_feather, hdr_scatter, hdr_steps, tint[3];
} General;

enum { OP_DRAW, OP_CLEAR, OP_COPY };
typedef struct { uint8_t kind; GfxDraw d; GfxTex *from; uint32_t bytes[2]; float color[4]; } Op;

enum { SOUND_IN = 128 };
typedef struct {             /* what the PC plays (sound.c) */
    float in[SOUND_IN], state[SOUND_IN], shown[SOUND_IN], gain[SOUND_IN / 8];
    float band[3][64 + 32 + 16]; /* left, right and (for scripts) their average: how loud each band is, in 64, 32 and 16 of them */
    int heard;
} Sound;

typedef struct {             /* the 3D camera, this frame (camera_frame) */
    float eye[3], ahead[3], right[3], up[3]; /* where it is and its axes */
    float at[3];             /* the eye as models' shaders get it */
    float vp[16], mirror[16];
    float lens[2];           /* how far to the side and up it sees, for each step ahead */
} Shot;

typedef struct { float vp[16]; uint32_t x, y, w, h; } Caster; /* what a light sees, and its part of the shadow picture */

typedef struct Block { struct Block *next; size_t used, size; } Block;
typedef struct { int32_t node; uint8_t group; } Turn;
typedef struct { float order, away; uint32_t turn; } Later; /* what is seen through, in a scene that sorts it */
typedef struct { int32_t node; uint8_t alpha; Pic *behind; } Group; /* alpha: scene_alpha outside it */

struct Scene {
    SceneHost host;
    Gfx *g;
    Block *blocks;
    Doc *docs;
    Str cannot;
    int failed;              /* out of memory while loading */
    int may_wait, waits;     /* waits: what is made now is hidden, so its pictures are left for when it shows */
    Js project, chosen;      /* chosen: only while loading, or while scripts may make layers */
    char *chosen_text;
    Ref scene;
    Prop *prop;
    uint32_t props;
    Link *link;
    uint32_t links, link_cap;
    Anim *anim;
    uint32_t anims, anim_cap;
    General general;
    float flat[2];           /* the flat scene's size */
    int deep;                /* it is a 3D scene */
    Clips *clips;
    uint8_t videos, video_how, keeps_files;
    float eye[3], ahead[3], center[3], up[3];
    Shot shot;
    Path *path;
    Lights *lights;
    int mirrors;             /* something in it reads the mirrored picture */
    Pic *depth, *mirror, *mirror_depth, *shadow;
    Material *caster;        /* draws into the shadow picture */
    Node *node;
    int32_t *parents_first, *cameras, *order; /* order: the layers as they are drawn, when scripts may change that */
    uint32_t nodes, node_cap, camera_count, ordered, turns, stamp, fit_stamp;
    Turn *turn;
    Later *later;
    Scripts *scripts;
    Fonts *fonts;
    int new_texts;           /* a script may give a layer another text */
    int scripted, makes;     /* it has scripts; they make layers of their own */
    int32_t cam;             /* the camera layer that sets the view, or -1 */
    double fit, camera_zoom;
    int button, drew;         /* a frame, already */
    /* loading only */
    struct Opened *opened;
    /* pictures and programs */
    Pic **pic;
    uint32_t pics, pic_cap, stills;
    Work *work;             /* while the scene opens: its threads */
    PicJob *opening, *opening_last; /* the pictures these open, oldest first, */
    size_t opening_held, opening_room; /* and the memory they take and may take */
    int one_by_one;         /* something there went wrong */
    Program *programs;
    uint32_t program_count;
    Material *copy, *tinted, *under, *bloom[4], *hdr[5];
    uint8_t no_bloom, no_hdr_bloom; /* a step of it is missing */
    /* this frame */
    double time, dt, day, mouse[2]; /* mouse: where it is in the scene */
    Sound sound;
    int hears;               /* something in it moves with the sound */
    Noise *noise;
    int hushed;              /* nothing is heard for now */
    uint32_t dice;           /* for sounds at random */
    int asks;                /* something in it shows the playing song (song.c) */
    uint8_t song_again;      /* kinds told again after a pause, as bits */
    uint64_t song_had[SONG_KINDS]; /* a sum of the last of each */
    Pic *cover[2];           /* this song's, and the one before */
    uint32_t w, h;
    float pointer[2], pointer_last[2], para_size[2], para[2], proj[16], persp[16], margin[2];
    int para_on, screen_hdr;
    Pic out, *screen, *behind, *last, screen_size;
    int copied, last_used, scene_alpha; /* scene_alpha: what drawing on `screen` does to its alpha (GFX_ALPHA...) */
    int finished;            /* the layer being drawn has effects: in a group, the larger alpha stays */
    Group group[8];
    uint32_t groups;
    /* drawings (layers.c) */
    Op *op;
    uint32_t ops, op_cap;
    uint8_t *bytes;
    uint32_t bytes_n, bytes_cap;
    int taking;
    uint32_t pieces;         /* of the next drawing: particles */
    const GfxMesh *mesh;     /* the next drawing's: a figure or a model */
    uint8_t state;           /* of the drawings on the screen from now on (GFX_NEARER ...) */
    const Caster *part;      /* the next drawing's part of the picture, or NULL */
    uint32_t notes_id;
    uint64_t *note;
    uint32_t notes, note_cap, *mark, marks, mark_cap, reused;
    uint64_t kept_bytes;
};

void picture_now(Scene *s, Pic *p); /* one that was left for later is needed */
int pictures_ready(Scene *s); /* waits for those being opened. 0: open the scene without `work` */
int32_t node_make(Scene *s, const char *json, size_t n); /* a layer a script asks for; -1: it couldn't be */
void parents_first(Scene *s);
void turns(Scene *s);
void place_of(Scene *s, int32_t node); /* where it is now (m, shown), worked out once a stamp */
void pointer_scene(Scene *s, double at[2]);
void general_put(Scene *s, const char *key, const double *v, uint32_t n);
void look(Scene *s, const float eye[3], const float center[3], const float up[3]);
void shake(const Scene *s, int flat, double o[3]); /* how far the camera is shaken now */

/* ---- scripts (script.c) ---- */
int scripts_open(Scene *s, Ref project); /* 0: they couldn't be started */
void scripts_frame(Scene *s);
void scripts_set(Scene *s, const Js *now); /* the settings changed */
void scripts_song(Scene *s, Bytes json);
void scripts_close(Scene *s);

/* ---- the playing song (song.c) ---- */
Pic *cover(Scene *s, int which); /* 1: this song's, 2: the one before; NULL: there is none */

/* ---- text (text.c) ---- */
Text *text_open(Scene *s, Node *n, Layer *l, Recipe *r); /* NULL: it couldn't be; said why */
void text_set(Text *t, const char *utf8, size_t n);
void text_size(Text *t, double points);
void text_width(Text *t, double most);
void text_look(Text *t, uint32_t what, const double v[3]);
void text_draw(Scene *s, Layer *l);    /* makes its picture again if it changed */
void text_settings(Scene *s, Text *t, int32_t prop, Ref v); /* this setting is v now */
const Material *text_back(const Text *t, float color[3], float *brightness, float inner[2]); /* what draws its background, or NULL; inner: its size */
const float *text_vars(const Text *t);  /* g_RenderVar0 to 3, or NULL */
void text_close(Text *t);
void fonts_rest(Scene *s);  /* the scene is open: what no text needs again is let go of */
void fonts_close(Scene *s);

/* ---- sound layers (noise.c) ---- */
enum { NOISE_ASK, NOISE_PLAY, NOISE_PAUSE, NOISE_STOP };
int noise_open(Scene *s, Node *n);     /* 0: no memory */
int noise_tell(Scene *s, int32_t node, int what); /* whether it plays now */
void noise_volume(Scene *s, int32_t node, double v); /* a script's choice */
void noise_step(Scene *s);
void noise_close(Scene *s);

void sound_step(Scene *s, double dt);
const float *sound_bands(const Scene *s, int side, int n);
int sound_named(Bytes rest);

void *keep(Scene *s, size_t n);       /* zeroed memory that lasts as long as the scene; NULL sets s->failed */
char *keep_text(Scene *s, const char *p, size_t n);
int room(void **p, uint32_t *cap, uint32_t want, size_t size); /* a list that grows; its new part is zeroed */
void cannot(Scene *s, const char *what, const char *which);
int text_is(const char *a, const char *b);
int same_text(Ref v, const char *want);          /* whether a value, written as text, is this text */
const char *text_after(const char *s, const char *start); /* what follows start, or NULL */
void number_text(char *out, int32_t v); /* at most 12 with the 0 */
void text_join(char *out, size_t cap, const char *a, const char *b, const char *c);

Bytes scene_file(Scene *s, const char *name);
Ref scene_json(Scene *s, const char *name);
int values_open(Scene *s);
void values_close(Scene *s);
void values_step(Scene *s, double dt);
int type_of(Ref r);
Ref in(Ref o, const char *key);
Ref item(Ref list, uint32_t i);
uint32_t length_of(Ref r);
Ref value(Scene *s, Ref r);           /* the value itself: a setting's, or the plain one */
int changeable(Ref r);
char *text_of(Scene *s, Ref r);       /* kept; NULL when it isn't text */
double number(Ref r, double def);     /* of a plain value */
int truth(Ref r, int def);
uint32_t numbers(Ref r, float *out, uint32_t n);
uint32_t numbers_exact(Ref r, double *out, uint32_t n);
void tie(Scene *s, Ref r, int kind, uint32_t n, void *to, const float *def, uint8_t *count);
int32_t anim_make(Scene *s, Ref r, Ref a);
void anim_step(Anim *a, double dt);
void anim_follow(Anim *a, const Anim *lead);
void anim_read(const Anim *a, float *out);

typedef struct {            /* one of livewall's own; nat_free its levels and frames, also when it couldn't be made */
    uint8_t *level[8];
    uint32_t w, h, levels, frame_count;
    int format, flags, nomip;
    TexFrame *frames;        /* a sprite sheet's */
    float frame_w, frame_h;
} OwnPicture;
int base_picture(const char *name, Bytes random, OwnPicture *o); /* 0: there is none of that name, or no memory */

void depth_of(Material *m, Ref pass);  /* what the material's file says of 3D scenes */
void recipe_option(Recipe *r, const char *name, int32_t v);
void recipe_options(Scene *s, Recipe *r, Ref o);
uint8_t blend_named(Scene *s, Ref r, uint8_t def);
Material *material(Scene *s, const Recipe *r);
Material *material_file(Scene *s, const char *path, Ref values); /* one of the bloom chain's */
void pictures(Scene *s, Recipe *r, Ref first, Ref second, Ref user);
void sources(Scene *s, Material *m, const Node *n, const Layer *l, int32_t effect);
int32_t node_of(const Scene *s, double id);
void effects(Scene *s, Node *n, Layer *l, Recipe *r); /* a layer's, with their buffers */
void materials_loaded(Scene *s);      /* lets go of what only loading needs */
void targets_unused(Scene *s);
Pic *target(Scene *s, double w, double h, int format, int how);
Pic *new_pic(Scene *s);
void sized(Pic *p, uint32_t w, uint32_t h);
void pic_free(Scene *s, Pic *p);
void sheet_frame(Scene *s, Pic *p, double at, float uv[4]); /* at: seconds, or -1 for the scene's time */

typedef struct { int16_t what; uint16_t n; float v[4]; const float *list; } Over; /* list: the numbers, when they are more than 4 */
typedef struct {
    const float *mvp, *model, *vp, *fx, *fx_back; /* NULL: the identity */
    float color[4], frame[4], eye; /* eye: how far the camera is, when it isn't 1 */
    const float *at;                      /* or where it is, in 3D */
    const Shot *shot;                     /* its axes, for what turns to face it */
    const Pic *tex[GFX_UNITS];
    Over over[8];
    uint32_t overs;
} Ctx;
enum { E_NONE = -1, E_SOUND = 99, E_BRIGHTNESS = 100, E_USER_ALPHA, E_RENDER0, E_RENDER1, E_RENDER2, E_RENDER3, E_BLOOM_STRENGTH, E_BLOOM_TINT, E_BLOOM_PARAMS, E_BLOOM_SCATTER, E_FACE_RIGHT, E_FACE_UP, E_FACE_TO,
    E_BONES, E_SHAPE_COUNT, E_SHAPE_SCALE, E_SHAPE_OFFSETS, E_SHAPE_WEIGHTS, E_TEXEL = 1 };
int16_t engine_named(Bytes name, int16_t *unit);
void constants(Scene *s, const Material *m, const Ctx *c, uint8_t *out[2]);

extern const float kIdentity[16];
void mul4(float *o, const float *a, const float *b);
void place_turn_size(float *m, const double *at, const float *turn, const float *size);
void invert4(float *o, const float *m);

int layers_open(Scene *s);
void layers_draw(Scene *s, GfxTex *out);
void layers_close(Scene *s);

/* ---- a .mdl file's meshes (figure.c) ---- */
typedef struct { Bytes corners, order; uint32_t parts, stride; } MdlMesh; /* parts: what its corners have, stride bytes each */
uint32_t mdl_count(Bytes file);       /* 0: not such a file */
int mdl_meshes(Bytes file, uint32_t skin, int (*each)(void *with, const MdlMesh *m, Bytes material), void *with); /* 0: damaged, or each said so */
GfxMesh *mesh_make(Scene *s, const MdlMesh *m, const MeshPart mesh[MESH_PARTS], uint32_t bones);

/* ---- 3D: the camera and models (model.c) ---- */
void path_open(Scene *s, Ref camera);
void path_at(Scene *s, double t);     /* where it is after t seconds */
void path_step(Scene *s, double dt);
void camera_frame(Scene *s);
typedef struct { uint8_t how, world; float axis[3]; } Facing; /* how: 0 to the screen, 1 upright, 2 fixed; world: the layer doesn't turn it */
void faces(const Scene *s, const Facing *f, const float *m, float (*o)[3]); /* right, up and towards the viewer for a particle, in its layer's space */
int model_open(Scene *s, Node *n, Recipe *r); /* 0: there is nothing of it to draw */
void model_close(Model *m);
const float *model_box(const Model *m); /* its lowest and its highest corner, or NULL */
int model_mirrored(const Model *m);
int model_casts(const Model *m);
const Material *model_piece(const Model *m, uint32_t i, const GfxMesh **mesh, const GfxMesh **bare); /* NULL: there are no more */
Ref model_values(const Model *m, uint32_t i); /* the values in the file of that piece's material */

/* ---- lights (light.c) ---- */
int lights_open(Scene *s);
int light_open(Scene *s, Node *n, const char *kind); /* 0: a kind that isn't known */
int light_named(Bytes name);          /* a value shaders read of the lights; -1: not one */
const float *light_values(const Scene *s, int i, uint32_t *n);
int light_into(const Scene *s, const ShaderFile *f, int puppet, ShaderFile *lit); /* 1: lit is the shader with the light written in (str_free its halves) */
int lights_shadow(const Scene *s);    /* some may cast shadows */
int shadow_size(const Scene *s, uint32_t *w, uint32_t *h); /* 0: there is no shadow picture */
const Caster *shadow_casters(const Scene *s, uint32_t *n);
void lights_frame(Scene *s);          /* after camera_frame */

/* ---- videos (video.c) ---- */
int video_open(Scene *s, Pic *p, const Tex *t); /* 0: it can't be played */
void videos_step(Scene *s, double dt);
void video_show(Scene *s, const Pic *p);  /* its frame for now, before it is read */
Video *video_of(const Scene *s, int32_t node);

/* ---- jointed figures (figure.c) ---- */
Figure *figure_open(Scene *s, const char *path, Ref layers); /* NULL: not there, or damaged. layers: the scene's "animationlayers" */
uint32_t figure_bones(const Figure *f);
int figure_shapes(const Figure *f);   /* it has blend shapes */
int figure_mesh(Scene *s, Figure *f, const Program *p); /* onto the graphics card, for this program. 0: it couldn't */
const float *figure_pose(Scene *s, Figure *f); /* 12 numbers for each bone, where it is now */
void figure_values(Scene *s, Figure *f, Ctx *c); /* for the next drawing, which draws it */
int32_t figure_spot(const Figure *f, const char *name, size_t n); /* one of its named points (the file's attachments); -1: it has none of that name */
int figure_spot_place(Scene *s, Figure *f, int32_t spot, float m[16]); /* where it is now, in the layer; 0: there is none */
int spot_place(Scene *s, const Node *n, int32_t spot, float m[16]); /* the same of a layer, which may have no figure */
int32_t spot_named(const Node *n, const char *name, size_t len);
void figure_settings(const Scene *s, Figure *f); /* what the settings decide may have changed */
typedef struct { float *blend, *shown, *additive; double fps; uint32_t length; int mode; } FigureLayer;
int figure_layer(Figure *f, uint32_t i, FigureLayer *o); /* one of its animation layers; 0: there are no more */
void figure_clock(Figure *f, uint32_t i, double at, double since, double rate, double paused); /* paused: where it stands, or -1 */
void figure_close(Figure *f);

/* ---- particles (particles.c) ---- */
typedef struct Parts Parts;
typedef struct {             /* one drawing: a system's particles in one space, by one of its renderers */
    const Material *mat;
    const Facing *facing;
    float model[16], trail[4], sheet[4];
    uint32_t quads;
    uint8_t corners, started, all;
    /* where parts_next and parts_corners are */
    const void *system;
    uint32_t def, group, view, now, at, seg, cut, first;
    int32_t space;
} Flock;
Parts *parts_open(Scene *s, Node *n, Recipe *r);
void parts_close(Parts *p);
void parts_step(Parts *p, const float *m, const double *pointer);
int parts_next(Parts *p, Flock *f);
void parts_corners(Flock *f, float *out, uint32_t quads);
/* For scripts. */
double *parts_change(Parts *p, uint32_t i, uint32_t *n); /* the layer's i-th change: 7 numbers, the colour, 8 control points, their 8 angles */
void parts_given(Parts *p, int what, int i); /* one is set from now on: 0 the colour (0 to 1), 1 a control point, 2 its angles */
void parts_color(const Parts *p, double out[3]);
void parts_point(const Parts *p, int i, double out[3]);
void parts_pause(Parts *p, int on);
void parts_burst(Parts *p, uint32_t n);
void parts_again(Parts *p);  /* from its start */
void parts_clear(Parts *p);
