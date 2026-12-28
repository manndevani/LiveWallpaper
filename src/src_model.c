/* src_model.c - your own 3D model in a studio room (docs/STAGE.md).
 *
 * The file is read in the sandboxed helper (model.h, glbdec.c). It hands over
 * triangles and textures ready for the graphics card, and is gone before
 * anything here looks at them; every number is then checked.
 *
 * A model that doesn't move is drawn once, into a picture the size of the
 * screen, and everything else is let go of: from then on it costs what a
 * still picture costs. A screen of another size reads the file again.
 *
 * How it stands and in which light is the user's (pose.h, source_pose).
 *
 * One with an animation, or that is set to spin or to follow the mouse, is
 * drawn anew for every frame. Its bones' places were worked out by the helper
 * (model.h); here two of them are blended and handed to the card.
 *
 * Glass bends the light that goes through it (stage.hlsl, ps_glass): the view
 * is drawn without it first, and the glass is then drawn from that picture.
 *
 * A look (source_look: dots, letters, pencil, pixels) is drawn from the
 * finished view and from which way and how far each point of the model is
 * (looks.hlsl). Studio, the first look, needs none of that and makes none. */
#include "common.h"
#include "config.h"
#include "source.h"
#include "model.h"
#include "preview.h"
#include "room.h"
#include "rooms.h"
#ifdef _WIN32
#include "sandbox.h"
#include <intrin.h>
#endif
#include "vs_model.h"
#include "vs_shadow.h"
#include "vs_moving.h"
#include "vs_moving_shadow.h"
#include "ps_model.h"
#include "ps_room.h"
#include "ps_place.h"
#include "ps_above.h"
#include "ps_contact.h"
#include "ps_dark.h"
#include "ps_fall.h"
#include "ps_seen.h"
#include "ps_glass.h"
#include "ps_behind.h"
#include "ps_tint.h"
#include "ps_veil.h"
#include "ps_cover.h"
#include "ps_pane.h"
#include "ps_dots_first.h"
#include "ps_dots.h"
#include "ps_letters_first.h"
#include "ps_letters.h"
#include "ps_pencil_first.h"
#include "ps_pencil.h"
#include "ps_pixels_first.h"
#include "ps_pixels.h"

#define OPEN_WAIT_MS 30000
#define SMALL_VIEW 640   /* up to this wide (Settings' small pictures), small textures do */
#define SMALL_SIDE 512
#define SHADOW_SIDE 4096
#define SHADOW_SIDE_SMALL 1024
#define SHADOW_SIDE_MOVING 2048
#define ABOVE_SIDE 128   /* the contact shadow of a moving model, worked out beforehand (stage.hlsl) */
#define CONTACT_SIDE 256
#define DARK_SIDE 256    /* and its shadow from the lamp */
#define FALL_SIDE 256
#define PANE_SIDE (md.moving ? 256u : 512u) /* the light on the floor after glass */
#define SMOOTH_PIXELS (3000u * 1700u) /* past this many, a moving model's edges are smoothed with 2 samples, not 4 */
#define GLASS_DEEP 3.6f  /* the longest way through a model 2 units large (set_stage), corner to corner */
#define TURN_S 60.0      /* once around */
#define MOUSE_TURN 40.0f /* degrees it turns when the pointer is at the screen's side, */
#define MOUSE_TILT 14.0f /* and tilts when it is at the top or bottom */
#define MOUSE_S 0.12f    /* how long it takes to catch up with it, about */
#define REACH_SIDE 8     /* find_far: each side of a cube, REACH_SIDE x REACH_SIDE directions */
#define REACH (6 * REACH_SIDE * REACH_SIDE)
#define LETTERS 32       /* as in looks.hlsl */
#define SLANT_X 0.92388f /* the dots' slanted grid, as in looks.hlsl */
#define SLANT_Y 0.38268f
#define ROOM_RINGS 40
#define ROOM_STEPS 96

typedef struct {
    float beam[4], low[4], high[4], left[4], right[4], top[4], floor[4], wall[4]; /* stage.hlsl says what they are */
} MoodConsts;
typedef struct {
    float view[16], light[16], under[16];
    float place[4], turn[3][4], eye[4], sun[4], soft[4];
    MoodConsts mood;
    float pane[4], lens[4];
    RoomRays rays;
    float sunny_x[4], sunny_y[4], around[4];
} StageConsts;
typedef struct {
    float color[4], glow[4], surf[4], has[4], kind[4], glass[4], stain[4], inside[4];
} PartConsts;

typedef struct { float shape, much; } ShapeUse; /* shape: counted from the part's first */

typedef struct { UINT corner, shapes, delta, first, count, pad[3]; } ShapeConsts;

typedef struct {
    ID3D11Texture2D *t;
    ID3D11DepthStencilView *z;
    ID3D11ShaderResourceView *s;
} Depth;

typedef struct {
    ID3D11RenderTargetView *rtv;
    ID3D11ShaderResourceView *s;
} Small;

/* How a look is drawn: its two programs, and the size of a dot, letter or
   large pixel on a screen 1080 high (0: its first picture is as large as the
   view and stays the same). */
typedef struct {
    const BYTE *first, *ps;
    UINT first_size, ps_size;
    float w, h, least;
    BOOL whole, slanted, letters; /* whole: in whole screen pixels */
} LookDef;
#define PROGRAM(n) g_ps_##n##_first, g_ps_##n, sizeof g_ps_##n##_first, sizeof g_ps_##n
static const LookDef kLook[LOOKS] = {
    {0}, /* LOOK_STUDIO: the view as it is */
    {PROGRAM(dots), 6, 6, 3, FALSE, TRUE, FALSE},
    {PROGRAM(letters), 7, 13, 5, TRUE, FALSE, TRUE},
    {PROGRAM(pencil), 0, 0, 0, FALSE, FALSE, FALSE},
    {PROGRAM(pixels), 6, 6, 2, TRUE, FALSE, FALSE},
};

/* A light: where the lamp stands, how soft its shadow is, and the rest. */
typedef struct {
    float lamp[3], blur;
    MoodConsts c;
} Mood;
static const Mood kMood[LIGHTS] = {
    {{-0.55f, 0.95f, 0.45f}, 0.055f, /* LIGHT_STUDIO */
     {{2.3f, 2.3f, 2.3f}, {0.34f, 0.325f, 0.31f, 0.60f}, {0.62f, 0.63f, 0.65f, 0.80f},
      {3.4f, 3.25f, 3.05f, 0.86f}, {1.5f, 1.6f, 1.75f, 0.24f}, {0.9f, 0.9f, 0.9f, 0.30f},
      {0.56f, 0.548f, 0.535f, 1.42f}, {0.40f, 0.392f, 0.386f}}},
    {{-0.35f, 1.00f, 0.40f}, 0.12f, /* LIGHT_SOFT */
     {{1.5f, 1.47f, 1.42f}, {0.50f, 0.485f, 0.47f, 0.66f}, {0.88f, 0.88f, 0.89f, 0.85f},
      {1.8f, 1.75f, 1.7f, 0.94f}, {1.3f, 1.3f, 1.35f, 0.10f}, {1.2f, 1.2f, 1.2f, 0.12f},
      {0.80f, 0.785f, 0.77f, 1.42f}, {0.68f, 0.668f, 0.655f}}},
    {{-0.95f, 0.75f, 0.10f}, 0.035f, /* LIGHT_DRAMATIC */
     {{6.0f, 5.4f, 4.7f}, {0.045f, 0.043f, 0.042f, 0.16f}, {0.08f, 0.08f, 0.088f, 0.90f},
      {2.6f, 2.3f, 1.95f, 0.22f}, {0.75f, 0.90f, 1.15f, 0.90f}, {0.12f, 0.12f, 0.12f, 0.65f},
      {0.095f, 0.091f, 0.087f, 1.42f}, {0.020f, 0.0195f, 0.020f}}},
    {{0.75f, 0.80f, -0.45f}, 0.05f, /* LIGHT_NIGHT: the moon behind it, a warm window in front */
     {{2.6f, 3.4f, 5.2f}, {0.022f, 0.030f, 0.060f, 0.30f}, {0.07f, 0.10f, 0.19f, 0.85f},
      {2.1f, 1.15f, 0.55f, 0.35f}, {1.2f, 1.7f, 2.8f, 0.90f}, {0.12f, 0.18f, 0.34f, 0.50f},
      {0.036f, 0.050f, 0.092f, 1.42f}, {0.010f, 0.014f, 0.030f}}},
};

/* What one screen's view is drawn into. */
typedef struct {
    UINT x, y, w, h, samples; /* its place in the back buffer */
    UINT ax, ay, aw, ah;      /* the part of it that is drawn anew each frame (find_area); all of it, if `kept` isn't there */
    Small kept;               /* the whole view: the room, drawn once, and the last frame's part */
    ID3D11Texture2D *kept_t;
    BOOL room_done;           /* the room is in it */
    RoomView room;            /* another room than the studio: its pictures, */
    int room_nr, room_x, room_y; /* and what they were made for */
    Small mirror;             /* for a room with water: the model upside down */
    Depth mirror_z;
    ID3D11Texture2D *col, *flat; /* flat: without the extra samples, if there are any */
    ID3D11RenderTargetView *rtv;
    Depth z;
    /* for a look */
    ID3D11ShaderResourceView *pic;  /* the finished view */
    Small seen, first;
    Depth seen_z;
    ID3D11ShaderResourceView *letters;
    UINT fw, fh;           /* first's size */
    float cw, ch;          /* a dot's, letter's or pixel's size */
    BOOL first_done;       /* it stays the same, and is there */
    /* for glass */
    ID3D11Texture2D *behind;            /* the view without it, with smaller copies */
    ID3D11ShaderResourceView *behind_s;
    Depth solid, solid_far;             /* how far away: the rest, and the far side of that, */
    Depth front, back;                  /* the glass's near side, and where light leaves it */
    Small back_n;                       /* the way it faces there */
} View;

static struct {
    WCHAR path[MAX_PATH];
    BOOL loaded;
    BOOL broken;           /* the card couldn't draw it moving */
    BOOL waiting;          /* its room is still being drawn (source_patient) */
    BOOL rough, anew;      /* it is there, but still grainy (source_early); and it has just changed */
    BOOL moving;           /* drawn anew each frame */
    BOOL live;             /* Settings' preview: how it stands may change at any moment */
    UINT look;             /* config.h, LOOK_... */
    Pose set;
    double last;           /* the time of the last frame; below 0: none yet */
    float spun;            /* MOVE_SPIN: how far around, 0..1 */
    float at[2];           /* MOVE_MOUSE: where it looks, in the back buffer */
    BOOL looks;            /* there is a pointer to look at */
    /* the model: until it is drawn, or if it moves, all the time */
    ModelPart *parts;
    UINT nparts, ntex;
    UINT veils;              /* see-through parts that throw a shadow (is_veil) */
    UINT solids, glasses;    /* parts of each kind; the rest is see-through without bending light */
    float nudge[2];          /* the whole view moved by so much of a pixel, */
    UINT picture;            /* for picture 1, 2 ... of those a still one is made of (draw_many) */
    float lo[3], hi[3];
    float all_lo[3], all_hi[3]; /* the same, but surely around all of it: lo and hi of one that moves are looked up at some moments */
    float tips[REACH][3];  /* its outermost points all around, from its middle; 0: none that way */
    ID3D11Buffer *verts, *index, *room_verts, *room_index, *stage, *part;
    ID3D11ShaderResourceView *tex[MODEL_MAX_TEXTURES];
    ID3D11VertexShader *vs, *vs_shadow;
    ID3D11PixelShader *ps, *ps_place, *ps_room, *ps_above, *ps_contact, *ps_dark, *ps_fall, *ps_seen, *ps_first, *ps_look, *ps_glass, *ps_behind, *ps_tint, *ps_pane, *ps_veil, *ps_cover;
    ID3D11InputLayout *layout;
    ID3D11SamplerState *samp[3];
    ID3D11RasterizerState *one_side, *two_sides, *far_side;
    ID3D11DepthStencilState *no_write;
    ID3D11BlendState *blend, *over, *times, *add, *most; /* times: what is there times what is drawn; add: a share of it on top */
    /* its movement */
    ModelBone *moves, *now;  /* frames x bones; the bones at this moment */
    UINT *lead;              /* per part: the bone its middle goes with */
    UINT bones, frames;
    float length;
    float *much;             /* frames x shapes: how much there is of each (model.h) */
    ShapeUse *use;           /* for each part from its first shape on: those there are at this moment, */
    UINT *used;              /* and how many of them: also at the part's first shape, for parts change places (sort_parts) */
    UINT shapes;
    BOOL shape_set;          /* the vertex shader was told of a part's shapes, not of none */
    ID3D11Buffer *deltas, *uses, *shape;
    ID3D11ShaderResourceView *deltas_view, *uses_view;
    ID3D11Buffer *skin, *pose;
    ID3D11ShaderResourceView *pose_view;
    ID3D11VertexShader *vs_moving, *vs_moving_shadow;
    ID3D11InputLayout *layout_moving;
    /* what it is drawn into */
    Depth lamp, under;
    Small tint, pane;     /* the lamp's picture of the glass, and its light on the floor after it (PANE_SIDE) */
    Small cover;          /* in a room: what is see-through, as the lamp sees it (ps_cover) */
    Small above, contact; /* only for a model that moves */
    Small dark, fall;     /* the same */
    UINT shadow_side;
    ID3D11ShaderResourceView *sunny; /* another room: how much of the sun's light comes to the model, */
    int sunny_nr;                    /* there, */
    int sunny_scale;                 /* for a model of this size */
    View view[SCREEN_MAX];
    UINT views, vw, vh;   /* made for a back buffer of this size */
    /* what stays: the finished picture */
    ID3D11PixelShader *blit;
    ID3D11ShaderResourceView *pic;
    UINT pw, ph;
} md;

#ifdef _WIN32
/* ---- the helper -------------------------------------------------------- */

typedef struct {
    Sandboxed helper;
    HANDLE kick, done, map;
    ModelShare *sh;
} Reader;

static void reader_end(Reader *r)
{
    if (r->sh) {
        r->sh->quit = 1;
        if (r->kick)
            SetEvent(r->kick);
    }
    sandbox_end(&r->helper);
    if (r->sh)
        UnmapViewOfFile(r->sh);
    if (r->map)
        CloseHandle(r->map);
    if (r->kick)
        CloseHandle(r->kick);
    if (r->done)
        CloseHandle(r->done);
    memset(r, 0, sizeof *r);
}

static BOOL reader_wait(Reader *r, LONG state)
{
    HANDLE w[2];
    w[0] = r->done;
    w[1] = r->helper.process;
    return WaitForMultipleObjects(2, w, FALSE, OPEN_WAIT_MS) == WAIT_OBJECT_0 && r->sh->state == state;
}

/* Starts the helper and has it check the file. 0, or MODEL_WHY_* + 1. */
static LONG reader_start(Reader *r, const WCHAR *path, UINT side)
{
    SECURITY_ATTRIBUTES inh = {sizeof inh, NULL, TRUE};
    HANDLE file, share, self = NULL, pass[5];
    WCHAR args[96];
    LONG why = MODEL_WHY_STOPPED;
    BOOL ok;
    memset(r, 0, sizeof *r);
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, &inh, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return MODEL_WHY_MISSING + 1;
    share = CreateFileMappingW(INVALID_HANDLE_VALUE, &inh, PAGE_READWRITE, 0, sizeof(ModelShare), NULL);
    r->kick = CreateEventW(&inh, FALSE, FALSE, NULL);
    r->done = CreateEventW(&inh, FALSE, FALSE, NULL);
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE, TRUE, 0);
    r->sh = share ? (ModelShare *)MapViewOfFile(share, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ModelShare)) : NULL;
    ok = r->sh && r->kick && r->done && self;
    if (ok) {
        r->sh->file = (UINT64)(ULONG_PTR)file;
        r->sh->side = side;
        wsprintfW(args, L"%s %u %u %u %u", MODEL_FLAG, (UINT)(ULONG_PTR)share, (UINT)(ULONG_PTR)r->kick,
                  (UINT)(ULONG_PTR)r->done, (UINT)(ULONG_PTR)self);
        pass[0] = share;
        pass[1] = r->kick;
        pass[2] = r->done;
        pass[3] = self;
        pass[4] = file;
        ok = sandbox_start(args, pass, 5, SANDBOX_MB, &r->helper);
    }
    CloseHandle(file); /* the helper has its own copies now */
    if (share)
        CloseHandle(share);
    if (self)
        CloseHandle(self);
    if (ok && reader_wait(r, MODEL_SIZED))
        return 0;
    if (r->sh && r->sh->state == MODEL_FAILED)
        why = r->sh->why;
    return (why >= 0 && why < MODEL_WHYS ? why : MODEL_WHY_STOPPED) + 1;
}

static Reader reading;
static const BYTE *block_read;

LONG model_read(const WCHAR *path, UINT side, ModelShare *got, const BYTE **block)
{
    HANDLE theirs = NULL;
    LONG why = reader_start(&reading, path, side);
    BOOL ok;
    memset(got, 0, sizeof *got);
    if (why)
        return why;
    *got = *reading.sh; /* from here on, only this copy counts */
    ok = got->size && got->size <= ((UINT64)1 << 30);
    if (ok)
        reading.map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, (DWORD)(got->size >> 32), (DWORD)got->size, NULL);
    ok = reading.map && DuplicateHandle(GetCurrentProcess(), reading.map, reading.helper.process, &theirs, FILE_MAP_WRITE, FALSE, 0);
    if (!ok)
        return MODEL_WHY_STOPPED + 1;
    reading.sh->data = (UINT64)(ULONG_PTR)theirs;
    SetEvent(reading.kick);
    ok = reader_wait(&reading, MODEL_READY);
    if (ok) {
        TerminateProcess(reading.helper.process, 0); /* its work is done: nothing changes the block from here */
        ok = WaitForSingleObject(reading.helper.process, 5000) == WAIT_OBJECT_0;
    }
    if (ok)
        block_read = (const BYTE *)MapViewOfFile(reading.map, FILE_MAP_READ, 0, 0, (SIZE_T)got->size);
    *block = block_read;
    return block_read ? 0 : MODEL_WHY_DAMAGED + 1;
}

void model_read_end(void)
{
    if (block_read)
        UnmapViewOfFile(block_read);
    block_read = NULL;
    reader_end(&reading);
}
#endif /* _WIN32 */

static const WCHAR *why_text(LONG why)
{
    switch (why - 1) {
    case MODEL_WHY_MISSING: return L"the file can't be found or opened";
    case MODEL_WHY_NOT_GLB: return L"it isn't a .glb file (glTF 2.0)";
    case MODEL_WHY_DAMAGED: return L"the file is damaged";
    case MODEL_WHY_BIG_FILE: return L"the file is larger than 512 MB";
    case MODEL_WHY_TRIANGLES: return L"it is too detailed (livewall shows up to 1 million triangles)";
    case MODEL_WHY_OUTSIDE: return L"parts of it are in other files (save it again as one .glb file)";
    case MODEL_WHY_PACKED: return L"it is saved in a packed form livewall can't read (save it again without compression)";
    case MODEL_WHY_EMPTY: return L"there is no 3D shape in it";
    case MODEL_WHY_MEMORY: return L"it needs more memory than livewall gives a model";
    }
    return L"it couldn't be read";
}

#ifdef _WIN32
BOOL model_problem(const WCHAR *path, WCHAR *out, int max)
{
    Reader r;
    LONG why = reader_start(&r, path, SMALL_SIDE);
    reader_end(&r);
    out[0] = 0;
    if (why)
        str_copy(out, why_text(why), max);
    return why != 0;
}
#else
const WCHAR *model_wrong; /* linux/modelhelp.c: why the last one couldn't be opened */
#endif

/* ---- to the graphics card ------------------------------------------------ */

static ID3D11Buffer *buffer(const void *data, UINT size, UINT bind)
{
    D3D11_BUFFER_DESC d;
    D3D11_SUBRESOURCE_DATA s;
    ID3D11Buffer *b = NULL;
    memset(&d, 0, sizeof d);
    memset(&s, 0, sizeof s);
    d.ByteWidth = size;
    d.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
    d.BindFlags = bind;
    s.pSysMem = data;
    return SUCCEEDED(ID3D11Device_CreateBuffer(gfx.dev, &d, data ? &s : NULL, &b)) ? b : NULL;
}

static BOOL make_model_texture(UINT i, const ModelTexture *t, const BYTE *block)
{
    static const DXGI_FORMAT kFormat[MODEL_FORMATS][2] = {{DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB},
                                                          {DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB},
                                                          {DXGI_FORMAT_BC5_UNORM, DXGI_FORMAT_BC5_UNORM}};
    D3D11_TEXTURE2D_DESC d;
    D3D11_SUBRESOURCE_DATA s[16];
    ID3D11Texture2D *tex = NULL;
    HRESULT hr;
    UINT l;
    memset(&d, 0, sizeof d);
    d.Width = t->w;
    d.Height = t->h;
    d.MipLevels = t->levels;
    d.ArraySize = 1;
    d.Format = kFormat[t->format][t->srgb != 0];
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    block += t->at;
    for (l = 0; l < t->levels; l++) {
        s[l].pSysMem = block;
        s[l].SysMemPitch = (max(1u, t->w >> l) + 3) / 4 * (t->format == MODEL_BC1 ? 8 : 16);
        s[l].SysMemSlicePitch = 0;
        block += (SIZE_T)s[l].SysMemPitch * ((max(1u, t->h >> l) + 3) / 4);
    }
    hr = ID3D11Device_CreateTexture2D(gfx.dev, &d, s, &tex);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)tex, NULL, &md.tex[i]);
    RELEASE(tex);
    return SUCCEEDED(hr);
}

static BOOL sane(float x) { return x > -1e30f && x < 1e30f; }

/* ---- movement ------------------------------------------------------------- */

/* The bones at a moment: between the two frames around it. */
static void pose_now(double time)
{
    double at = time / md.length;
    float t, *o = (float *)md.now;
    const float *a, *b;
    UINT f, i;
    at = (at - (double)(LONGLONG)at) * (md.frames - 1);
    if (at < 0)
        at = 0;
    f = min((UINT)at, md.frames - 2);
    t = (float)(at - f);
    a = (const float *)(md.moves + (SIZE_T)f * md.bones);
    b = a + (SIZE_T)md.bones * 12;
    for (i = 0; i < md.bones * 12; i++)
        o[i] = a[i] + (b[i] - a[i]) * t;
    if (md.shapes) {
        a = md.much + (SIZE_T)f * md.shapes;
        b = a + md.shapes;
        for (i = 0; i < md.nparts; i++) {
            const ModelPart *p = &md.parts[i];
            UINT k, n = 0;
            for (k = p->shape; k < p->shape + p->shapes; k++) {
                float m = a[k] + (b[k] - a[k]) * t;
                if (m > 1e-5f || m < -1e-5f) { /* mostly all but one or two are 0 */
                    md.use[p->shape + n].shape = (float)(k - p->shape);
                    md.use[p->shape + n++].much = m;
                }
            }
            if (p->shapes)
                md.used[p->shape] = n;
        }
    }
}

/* Where a corner of part i is in its shape of this moment. */
static void shaped(UINT i, const ModelDelta *d, UINT corner, const float pos[3], float o[3])
{
    const ModelPart *p = &md.parts[i];
    UINT k, e;
    memcpy(o, pos, 3 * sizeof(float));
    d += p->delta + (SIZE_T)(corner - p->corner) * p->shapes;
    for (k = 0; k < md.used[p->shape]; k++) {
        const ShapeUse *u = &md.use[p->shape + k];
        for (e = 0; e < 3; e++)
            o[e] += d[(UINT)u->shape].pos[e] * u->much;
    }
}

static void moved(const ModelBone *b, const float p[3], float o[3])
{
    UINT r;
    for (r = 0; r < 3; r++)
        o[r] = b->m[r * 4] * p[0] + b->m[r * 4 + 1] * p[1] + b->m[r * 4 + 2] * p[2] + b->m[r * 4 + 3];
}

#define REACH_POSES 48
#define REACH_POINTS 60000u /* a model with more: every second, third .. point */

/* The room it takes while it moves: looked up at moments spread over the animation. */
static void find_reach(const ModelVertex *v, const ModelSkin *s, const ModelDelta *d, UINT n)
{
    UINT i, k, e, part, step = n / REACH_POINTS + 1;
    for (e = 0; e < REACH_POSES; e++) {
        pose_now(md.length * (e + 0.5) / REACH_POSES);
        for (i = 0, part = 0; i < n; i += step) {
            float p[3] = {0, 0, 0}, one[3], at[3];
            while (part < md.nparts && i >= md.parts[part].corner + md.parts[part].corners) /* they are in order */
                part++;
            if (part < md.nparts && md.parts[part].shapes && i >= md.parts[part].corner)
                shaped(part, d, i, v[i].pos, at);
            else
                memcpy(at, v[i].pos, sizeof at);
            for (k = 0; k < 4; k++)
                if (s[i].weight[k]) {
                    float w = s[i].weight[k] / 255.0f;
                    moved(&md.now[s[i].bone[k]], at, one);
                    p[0] += one[0] * w, p[1] += one[1] * w, p[2] += one[2] * w;
                }
            for (k = 0; k < 3; k++) {
                md.lo[k] = min(md.lo[k], p[k]);
                md.hi[k] = max(md.hi[k], p[k]);
            }
        }
    }
}

/* A box that it never leaves (all_lo, all_hi). A point is always between where its bones would take it, and a moment
   between the two frames around it: so the box around each bone's own points, moved as that bone moves, holds them all. */
static void box_none(float o[6])
{
    o[0] = o[1] = o[2] = 1e30f;
    o[3] = o[4] = o[5] = -1e30f;
}

static void box_add(float o[6], const float p[3])
{
    UINT k;
    for (k = 0; k < 3; k++) {
        o[k] = min(o[k], p[k]);
        o[k + 3] = max(o[k + 3], p[k]);
    }
}

/* own: room for a box for each bone. Only the corners from..to; shape: what their shapes do in each frame, or none:
   then two boxes a frame, one that holds the corners, and one that holds how far they are from their own place. */
static void find_box(const ModelVertex *v, const ModelSkin *s, UINT from, UINT to, float (*own)[6], const float (*shape)[12])
{
    UINT i, j, k, f;
    for (i = 0; i < md.bones; i++)
        box_none(own[i]);
    for (i = from; i < to; i++)
        for (j = 0; j < 4; j++)
            if (s[i].weight[j])
                box_add(own[s[i].bone[j]], v[i].pos);
    for (f = 0; f < md.frames; f++)
        for (i = 0; i < md.bones; i++) {
            const ModelBone *b = &md.moves[(SIZE_T)f * md.bones + i];
            float mid[3], half[3], at[3];
            if (own[i][0] > own[i][3])
                continue; /* nothing hangs on it */
            for (k = 0; k < 3; k++) {
                float lo = own[i][k], hi = own[i][k + 3];
                if (shape) { /* it is in both */
                    lo = max(shape[f][k], lo + shape[f][k + 6]);
                    hi = min(shape[f][k + 3], hi + shape[f][k + 9]);
                }
                mid[k] = (lo + hi) * 0.5f;
                half[k] = (hi - lo) * 0.5f;
            }
            moved(b, mid, at);
            for (k = 0; k < 3; k++) {
                float e = 0;
                for (j = 0; j < 3; j++)
                    e += (b->m[k * 4 + j] < 0 ? -b->m[k * 4 + j] : b->m[k * 4 + j]) * half[j];
                md.all_lo[k] = min(md.all_lo[k], at[k] - e);
                md.all_hi[k] = max(md.all_hi[k], at[k] + e);
            }
        }
}

/* A box around the sum of boxes, each times how much there is of it. */
static void box_sum(float o[6], const float b[6], float much)
{
    UINT k;
    for (k = 0; k < 3; k++) {
        o[k] += much * b[much < 0 ? k + 3 : k];
        o[k + 3] += much * b[much < 0 ? k : k + 3];
    }
}

/* What find_box needs of a part that changes its shape. With a the corner itself and b, c .. where its shapes would
   take it, it is at much of b and of c, and what is left to 1 of a: boxes around those give one around all of it. */
static BOOL find_shape(const ModelVertex *v, const ModelDelta *d, const ModelPart *p, float (*shape)[12])
{
    float (*box)[12] = (float (*)[12])mem_alloc((SIZE_T)p->shapes * sizeof *box), own[6], (*now)[12];
    UINT i, k, f, e;
    if (!box)
        return FALSE;
    now = (float (*)[12])mem_alloc((SIZE_T)md.frames * sizeof *now);
    if (!now) {
        mem_free(box);
        return FALSE;
    }
    box_none(own);
    for (k = 0; k < p->shapes; k++)
        box_none(box[k]), box_none(box[k] + 6);
    d += p->delta;
    for (i = p->corner; i < p->corner + p->corners; i++) {
        box_add(own, v[i].pos);
        for (k = 0; k < p->shapes; k++, d++) {
            float to[3];
            for (e = 0; e < 3; e++)
                to[e] = v[i].pos[e] + d->pos[e];
            box_add(box[k], to);
            box_add(box[k] + 6, d->pos);
        }
    }
    for (f = 0; f < md.frames; f++) {
        const float *much = md.much + (SIZE_T)f * md.shapes + p->shape;
        float left = 1;
        memset(now[f], 0, sizeof now[f]);
        for (k = 0; k < p->shapes; k++)
            if (much[k] != 0) {
                box_sum(now[f], box[k], much[k]);
                box_sum(now[f] + 6, box[k] + 6, much[k]);
                left -= much[k];
            }
        box_sum(now[f], own, left);
    }
    for (f = 0; f < md.frames; f++) /* between two frames the bones of one also meet the shape of the other */
        for (k = 0; k < 12; k++) {
            const float *a = now[f ? f - 1 : f], *b = now[f + 1 < md.frames ? f + 1 : f];
            shape[f][k] = k % 6 < 3 ? min(now[f][k], min(a[k], b[k])) : max(now[f][k], max(a[k], b[k]));
        }
    mem_free(now);
    mem_free(box);
    return TRUE;
}

static BOOL find_all(const ModelVertex *v, const ModelSkin *s, const ModelDelta *d, UINT n)
{
    float (*own)[6] = (float (*)[6])mem_alloc((SIZE_T)md.bones * sizeof *own); /* each bone's points: from, to */
    float (*shape)[12] = md.shapes ? (float (*)[12])mem_alloc((SIZE_T)md.frames * sizeof *shape) : NULL;
    UINT i, k, from = 0;
    BOOL ok = own && (shape || !md.shapes);
    for (k = 0; k < 3; k++)
        md.all_lo[k] = md.lo[k], md.all_hi[k] = md.hi[k];
    for (i = 0; ok && i < md.nparts; i++) {
        const ModelPart *p = &md.parts[i];
        if (!p->shapes)
            continue;
        if (p->corner > from)
            find_box(v, s, from, p->corner, own, NULL);
        ok = find_shape(v, d, p, shape);
        if (ok)
            find_box(v, s, p->corner, p->corner + p->corners, own, (const float (*)[12])shape);
        from = p->corner + p->corners;
    }
    if (ok && from < n)
        find_box(v, s, from, n, own, NULL);
    mem_free(shape);
    mem_free(own);
    return ok;
}

/* A buffer that the vertex shader reads; changing: written anew for every picture. */
static BOOL view_buffer(const void *data, UINT size, UINT each, DXGI_FORMAT format, ID3D11Buffer **b, ID3D11ShaderResourceView **view)
{
    D3D11_BUFFER_DESC d;
    D3D11_SUBRESOURCE_DATA s;
    D3D11_SHADER_RESOURCE_VIEW_DESC v;
    memset(&d, 0, sizeof d);
    memset(&s, 0, sizeof s);
    d.ByteWidth = size;
    d.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DYNAMIC;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    d.CPUAccessFlags = data ? 0 : D3D11_CPU_ACCESS_WRITE;
    s.pSysMem = data;
    memset(&v, 0, sizeof v);
    v.Format = format;
    v.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    v.Buffer.NumElements = size / each;
    return SUCCEEDED(ID3D11Device_CreateBuffer(gfx.dev, &d, data ? &s : NULL, b)) &&
           SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)*b, &v, view));
}

static BOOL refresh(ID3D11Buffer *b, const void *data, SIZE_T size)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ID3D11DeviceContext_Map(gfx.ctx, (ID3D11Resource *)b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return FALSE;
    memcpy(m.pData, data, size);
    ID3D11DeviceContext_Unmap(gfx.ctx, (ID3D11Resource *)b, 0);
    return TRUE;
}

/* The shapes that parts change into. */
static BOOL take_shapes(const BYTE *block, const ModelShare *sh, const ModelPlaces *at)
{
    const ModelDelta *d = (const ModelDelta *)(block + at->deltas);
    const float *m = (const float *)(block + at->weights);
    const UINT *index = (const UINT *)(block + at->indices);
    SIZE_T i, n = (SIZE_T)sh->shapes * sh->frames;
    UINT k, e, from = 0, shape = 0, next = 0;
    if (!sh->shapes || !sh->deltas)
        return TRUE;
    for (i = 0; i < n; i++)
        if (!(m[i] >= -1000 && m[i] <= 1000))
            return FALSE;
    for (i = 0; i < sh->deltas; i++)
        for (k = 0; k < 3; k++)
            if (!(d[i].pos[k] > -1e20f && d[i].pos[k] < 1e20f))
                return FALSE;
    for (k = 0; k < md.nparts; k++) {
        const ModelPart *p = &md.parts[k];
        if (p->corner < from || p->corner > sh->vertices || p->corners > sh->vertices - p->corner)
            return FALSE;
        from = p->corner + p->corners;
        if (!p->shapes)
            continue;
        if (p->shape > sh->shapes || p->shapes > sh->shapes - p->shape || p->delta > sh->deltas ||
            (UINT64)p->corners * p->shapes > sh->deltas - p->delta)
            return FALSE;
        if (p->shape < next && (p->shape != shape || p->shapes != next - shape))
            return FALSE; /* all of another part's, or none of them */
        shape = p->shape;
        next = shape + p->shapes;
        for (e = p->first; e < p->first + p->count; e++)
            if (index[e] < p->corner || index[e] - p->corner >= p->corners)
                return FALSE;
    }
    md.shapes = sh->shapes;
    md.much = (float *)mem_alloc(n * sizeof(float));
    md.use = (ShapeUse *)mem_alloc((SIZE_T)md.shapes * sizeof(ShapeUse));
    md.used = (UINT *)mem_alloc((SIZE_T)md.shapes * sizeof(UINT));
    if (!md.much || !md.use || !md.used)
        return FALSE;
    memcpy(md.much, m, n * sizeof(float));
    md.shape = buffer(NULL, sizeof(ShapeConsts), D3D11_BIND_CONSTANT_BUFFER);
    return md.shape &&
           view_buffer(d, sh->deltas * sizeof(ModelDelta), sizeof(ModelDelta), DXGI_FORMAT_R32G32B32A32_UINT, &md.deltas, &md.deltas_view) &&
           view_buffer(NULL, md.shapes * sizeof(ShapeUse), sizeof(ShapeUse), DXGI_FORMAT_R32G32_FLOAT, &md.uses, &md.uses_view);
}

static BOOL take_moves(const BYTE *block, const ModelShare *sh, const ModelPlaces *at)
{
    const ModelSkin *s = (const ModelSkin *)(block + at->skins);
    const float *m = (const float *)(block + at->moves);
    const ModelDelta *d = (const ModelDelta *)(block + at->deltas);
    SIZE_T i, n;
    UINT k;
    if (sh->bones > MODEL_MAX_BONES || sh->frames < 2 || !(sh->length > 0.001f && sh->length < 1e6f) ||
        (UINT64)sh->bones * sh->frames * sizeof(ModelBone) > MODEL_MOVES_BUDGET)
        return FALSE;
    for (i = 0; i < sh->vertices; i++)
        for (k = 0; k < 4; k++)
            if (s[i].bone[k] >= sh->bones)
                return FALSE;
    n = (SIZE_T)sh->bones * sh->frames;
    for (i = 0; i < n * 12; i++)
        if (!sane(m[i]))
            return FALSE;
    md.bones = sh->bones;
    md.frames = sh->frames;
    md.length = sh->length;
    md.moves = (ModelBone *)mem_alloc(n * sizeof(ModelBone));
    md.now = (ModelBone *)mem_alloc((SIZE_T)md.bones * sizeof(ModelBone));
    md.lead = (UINT *)mem_alloc((SIZE_T)md.nparts * sizeof(UINT));
    if (!md.moves || !md.now || !md.lead)
        return FALSE;
    memcpy(md.moves, m, n * sizeof(ModelBone));
    for (k = 0; k < md.nparts; k++) { /* the heaviest bone of its first corner */
        const ModelSkin *c = md.parts[k].count ? &s[((const UINT *)(block + at->indices))[md.parts[k].first]] : s;
        UINT e, best = 0;
        for (e = 1; e < 4; e++)
            if (c->weight[e] > c->weight[best])
                best = e;
        md.lead[k] = c->bone[best];
    }
    if (!take_shapes(block, sh, at))
        return FALSE;
    find_reach((const ModelVertex *)(block + at->vertices), s, d, sh->vertices);
    if (!find_all((const ModelVertex *)(block + at->vertices), s, d, sh->vertices))
        return FALSE;

    md.skin = buffer(s, sh->vertices * sizeof(ModelSkin), D3D11_BIND_VERTEX_BUFFER);
    return md.skin &&
           view_buffer(NULL, md.bones * sizeof(ModelBone), sizeof(ModelBone) / 3, DXGI_FORMAT_R32G32B32A32_FLOAT, &md.pose, &md.pose_view);
}

/* The point that is farthest out in every direction, so that it can be put on
   the floor whichever way it lies (lowest). For one that moves, the corners
   of the box around all of its movement. */
static void find_far(const ModelVertex *v, UINT n)
{
    static float best[REACH];
    float mid[3], p[3];
    UINT i, k, n8 = md.bones ? 8 : n;
    memset(best, 0, sizeof best);
    memset(md.tips, 0, sizeof md.tips);
    for (k = 0; k < 3; k++)
        mid[k] = (md.lo[k] + md.hi[k]) * 0.5f;
    for (i = 0; i < n8; i++) {
        float a[3], d = 0;
        UINT side = 0, cell;
        for (k = 0; k < 3; k++) {
            p[k] = (md.bones ? (i >> k & 1 ? md.hi[k] : md.lo[k]) : v[i].pos[k]) - mid[k];
            a[k] = p[k] < 0 ? -p[k] : p[k];
            d += p[k] * p[k];
        }
        if (a[1] > a[side])
            side = 1;
        if (a[2] > a[side])
            side = 2;
        if (a[side] <= 0)
            continue;
        {
            UINT s = (UINT)((p[(side + 1) % 3] / a[side] + 1) * 0.5f * (REACH_SIDE - 0.001f));
            UINT t = (UINT)((p[(side + 2) % 3] / a[side] + 1) * 0.5f * (REACH_SIDE - 0.001f));
            cell = ((side * 2 + (p[side] < 0)) * REACH_SIDE + min(s, REACH_SIDE - 1u)) * REACH_SIDE + min(t, REACH_SIDE - 1u);
        }
        if (d > best[cell]) {
            best[cell] = d;
            memcpy(md.tips[cell], p, sizeof p);
        }
    }
}

/* The helper isn't trusted: everything the block says is checked, and only
   then used. The helper has ended, so it can't change any more. */
static BOOL take(const BYTE *block, const ModelShare *sh)
{
    const ModelVertex *v;
    const ModelTexture *t;
    ModelPlaces at;
    UINT i, k;
    if (!sh->parts || sh->parts > MODEL_MAX_PARTS || sh->textures > MODEL_MAX_TEXTURES || !sh->vertices ||
        sh->vertices > MODEL_MAX_TRIANGLES * 4 || !sh->indices || sh->indices > MODEL_MAX_TRIANGLES * 3)
        return FALSE;
    if (sh->bones > MODEL_MAX_BONES || sh->shapes > MODEL_MAX_SHAPES || sh->deltas > MODEL_MAX_DELTAS || (sh->shapes && !sh->bones) ||
        (UINT64)sh->frames * ((UINT64)sh->bones * sizeof(ModelBone) + sh->shapes * sizeof(float)) > MODEL_MOVES_BUDGET)
        return FALSE;
    at = model_places(sh);
    if (at.data > sh->size)
        return FALSE;

    md.parts = (ModelPart *)mem_alloc((SIZE_T)sh->parts * sizeof(ModelPart));
    if (!md.parts)
        return FALSE;
    memcpy(md.parts, block, (SIZE_T)sh->parts * sizeof(ModelPart));
    md.nparts = sh->parts;
    md.ntex = sh->textures;
    for (i = 0; i < md.nparts; i++) {
        const ModelPart *p = &md.parts[i];
        if (p->first > sh->indices || p->count > sh->indices - p->first)
            return FALSE;
        for (k = 0; k < MODEL_SLOTS; k++)
            if (p->tex[k] < -1 || p->tex[k] >= (LONG)md.ntex)
                return FALSE;
        if (p->flags & MODEL_GLASS) {
            if (!(p->bend >= 1 && p->bend <= 3 && p->clear >= 0 && p->clear <= 1 && p->spread >= 0 && p->spread <= 10))
                return FALSE;
            md.glasses++;
        } else if (!(p->flags & MODEL_BLEND)) {
            md.solids++;
        } else if (!(p->flags & MODEL_UNLIT)) {
            md.veils++;
        }
    }

    for (i = 0; i < sh->indices; i++)
        if (((const UINT *)(block + at.indices))[i] >= sh->vertices)
            return FALSE;

    v = (const ModelVertex *)(block + at.vertices);
    for (k = 0; k < 3; k++) {
        md.lo[k] = 1e30f;
        md.hi[k] = -1e30f;
    }
    for (i = 0; i < sh->vertices; i++)
        for (k = 0; k < 3; k++) {
            if (!sane(v[i].pos[k]))
                return FALSE;
            md.lo[k] = min(md.lo[k], v[i].pos[k]);
            md.hi[k] = max(md.hi[k], v[i].pos[k]);
        }
    if (sh->bones) {
        for (k = 0; k < 3; k++) { /* its points aren't where they are drawn: find_reach */
            md.lo[k] = 1e30f;
            md.hi[k] = -1e30f;
        }
        if (!take_moves(block, sh, &at))
            return FALSE;
    } else {
        memcpy(md.all_lo, md.lo, sizeof md.lo);
        memcpy(md.all_hi, md.hi, sizeof md.hi);
    }
    find_far(v, sh->vertices);

    t = (const ModelTexture *)(block + at.textures);
    for (i = 0; i < md.ntex; i++) {
        if (!t[i].w || !t[i].h || t[i].w > MODEL_MAX_SIDE || t[i].h > MODEL_MAX_SIDE || (t[i].w & 3) || (t[i].h & 3) ||
            !t[i].levels || t[i].levels > 12 || (max(t[i].w, t[i].h) >> (t[i].levels - 1)) == 0 ||
            t[i].format >= MODEL_FORMATS || t[i].at > sh->size ||
            model_texture_size(t[i].w, t[i].h, t[i].levels, t[i].format) > sh->size - t[i].at)
            return FALSE;
        if (!make_model_texture(i, &t[i], block))
            return FALSE;
    }
    md.verts = buffer(v, sh->vertices * sizeof(ModelVertex), D3D11_BIND_VERTEX_BUFFER);
    md.index = buffer(block + at.indices, sh->indices * sizeof(UINT), D3D11_BIND_INDEX_BUFFER);
    return md.verts && md.index;
}

/* sin and cos, for whole turns split evenly: a point turned step by step. */
static void turn_step(float *c, float *s, float dc, float ds)
{
    float x = *c * dc - *s * ds;
    *s = *s * dc + *c * ds;
    *c = x;
}

/* The room: a floor whose edge curves up into the wall, turned all around. */
#define ROOM_RADIUS 9.0f
#define ROOM_CURVE 4.0f
static BOOL make_room(void)
{
    static ModelVertex v[(ROOM_RINGS + 1) * (ROOM_STEPS + 1)];
    static UINT ix[ROOM_RINGS * ROOM_STEPS * 6];
    float bc = 1, bs = 0; /* along the curve: 30 steps of a quarter turn */
    UINT i, j, n = 0;
    for (i = 0; i <= ROOM_RINGS; i++) {
        float r, y, c = 1, s = 0;
        if (i <= 5) {
            r = (ROOM_RADIUS - ROOM_CURVE) * i / 5;
            y = 0;
        } else if (i <= 35) {
            turn_step(&bc, &bs, 0.99862953f, 0.05233596f); /* 3 degrees */
            r = ROOM_RADIUS - ROOM_CURVE + ROOM_CURVE * bs;
            y = ROOM_CURVE * (1 - bc);
        } else {
            r = ROOM_RADIUS;
            y = ROOM_CURVE + (i - 35) * 6.0f;
        }
        for (j = 0; j <= ROOM_STEPS; j++) {
            ModelVertex *o = &v[i * (ROOM_STEPS + 1) + j];
            o->pos[0] = r * c;
            o->pos[1] = y;
            o->pos[2] = r * s;
            turn_step(&c, &s, 0.99785892f, 0.06540313f); /* 360 / 96 degrees */
        }
    }
    for (i = 0; i < ROOM_RINGS; i++)
        for (j = 0; j < ROOM_STEPS; j++) {
            UINT a = i * (ROOM_STEPS + 1) + j, b = a + ROOM_STEPS + 1;
            ix[n++] = a, ix[n++] = a + 1, ix[n++] = b;
            ix[n++] = b, ix[n++] = a + 1, ix[n++] = b + 1;
        }
    md.room_verts = buffer(v, sizeof v, D3D11_BIND_VERTEX_BUFFER);
    md.room_index = buffer(ix, sizeof ix, D3D11_BIND_INDEX_BUFFER);
    return md.room_verts && md.room_index;
}

static BOOL make_state(void)
{
    static const D3D11_INPUT_ELEMENT_DESC in[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R16G16B16A16_SNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"BLENDWEIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 8, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    D3D11_SAMPLER_DESC s;
    D3D11_RASTERIZER_DESC r;
    D3D11_DEPTH_STENCIL_DESC z;
    D3D11_BLEND_DESC b;
    HRESULT hr = ID3D11Device_CreateVertexShader(gfx.dev, g_vs_model, sizeof g_vs_model, NULL, &md.vs);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateVertexShader(gfx.dev, g_vs_shadow, sizeof g_vs_shadow, NULL, &md.vs_shadow);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_model, sizeof g_ps_model, NULL, &md.ps);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_place, sizeof g_ps_place, NULL, &md.ps_place);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_room, sizeof g_ps_room, NULL, &md.ps_room);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_above, sizeof g_ps_above, NULL, &md.ps_above);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_contact, sizeof g_ps_contact, NULL, &md.ps_contact);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_dark, sizeof g_ps_dark, NULL, &md.ps_dark);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_fall, sizeof g_ps_fall, NULL, &md.ps_fall);
    if (SUCCEEDED(hr) && (md.look || md.glasses))
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_seen, sizeof g_ps_seen, NULL, &md.ps_seen);
    if (SUCCEEDED(hr) && md.veils)
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_veil, sizeof g_ps_veil, NULL, &md.ps_veil);
    if (SUCCEEDED(hr) && md.veils)
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_cover, sizeof g_ps_cover, NULL, &md.ps_cover);
    if (SUCCEEDED(hr) && md.glasses)
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_glass, sizeof g_ps_glass, NULL, &md.ps_glass);
    if (SUCCEEDED(hr) && md.glasses)
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_behind, sizeof g_ps_behind, NULL, &md.ps_behind);
    if (SUCCEEDED(hr) && md.glasses)
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_tint, sizeof g_ps_tint, NULL, &md.ps_tint);
    if (SUCCEEDED(hr) && md.glasses)
        hr = ID3D11Device_CreatePixelShader(gfx.dev, g_ps_pane, sizeof g_ps_pane, NULL, &md.ps_pane);
    if (md.look) {
        const LookDef *l = &kLook[md.look];
        if (SUCCEEDED(hr))
            hr = ID3D11Device_CreatePixelShader(gfx.dev, l->first, l->first_size, NULL, &md.ps_first);
        if (SUCCEEDED(hr))
            hr = ID3D11Device_CreatePixelShader(gfx.dev, l->ps, l->ps_size, NULL, &md.ps_look);
    }
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateInputLayout(gfx.dev, in, 4, g_vs_model, sizeof g_vs_model, &md.layout);
    if (md.bones) {
        if (SUCCEEDED(hr))
            hr = ID3D11Device_CreateVertexShader(gfx.dev, g_vs_moving, sizeof g_vs_moving, NULL, &md.vs_moving);
        if (SUCCEEDED(hr))
            hr = ID3D11Device_CreateVertexShader(gfx.dev, g_vs_moving_shadow, sizeof g_vs_moving_shadow, NULL,
                                                 &md.vs_moving_shadow);
        if (SUCCEEDED(hr))
            hr = ID3D11Device_CreateInputLayout(gfx.dev, in, 6, g_vs_moving, sizeof g_vs_moving, &md.layout_moving);
    }

    memset(&s, 0, sizeof s); /* the textures: sharp at a slant */
    s.Filter = D3D11_FILTER_ANISOTROPIC;
    s.MaxAnisotropy = 16;
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    s.ComparisonFunc = D3D11_COMPARISON_NEVER;
    s.MaxLOD = D3D11_FLOAT32_MAX;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateSamplerState(gfx.dev, &s, &md.samp[0]);
    s.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT; /* the shadow */
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    s.BorderColor[0] = s.BorderColor[1] = s.BorderColor[2] = s.BorderColor[3] = 1;
    s.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateSamplerState(gfx.dev, &s, &md.samp[1]);
    s.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; /* the contact picture */
    s.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateSamplerState(gfx.dev, &s, &md.samp[2]);

    memset(&r, 0, sizeof r);
    r.FillMode = D3D11_FILL_SOLID;
    r.CullMode = D3D11_CULL_BACK;
    r.FrontCounterClockwise = TRUE;
    r.DepthClipEnable = TRUE;
    r.MultisampleEnable = TRUE;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateRasterizerState(gfx.dev, &r, &md.one_side);
    r.CullMode = D3D11_CULL_NONE;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateRasterizerState(gfx.dev, &r, &md.two_sides);
    r.CullMode = D3D11_CULL_FRONT;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateRasterizerState(gfx.dev, &r, &md.far_side);
    memset(&z, 0, sizeof z); /* see-through parts: hidden by the rest, hide nothing */
    z.DepthEnable = TRUE;
    z.DepthFunc = D3D11_COMPARISON_LESS;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateDepthStencilState(gfx.dev, &z, &md.no_write);
    memset(&b, 0, sizeof b);
    b.RenderTarget[0].BlendEnable = TRUE;
    b.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    b.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    b.RenderTarget[0].BlendOp = b.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateBlendState(gfx.dev, &b, &md.blend);
    b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; /* onto nothing: how much of it is covered is kept too */
    b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateBlendState(gfx.dev, &b, &md.over);
    b.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO;
    b.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_COLOR;
    b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_SRC_ALPHA;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateBlendState(gfx.dev, &b, &md.times);
    b.RenderTarget[0].SrcBlend = b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    b.RenderTarget[0].DestBlend = b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateBlendState(gfx.dev, &b, &md.add);
    b.RenderTarget[0].SrcBlend = b.RenderTarget[0].SrcBlendAlpha = b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    b.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_COLOR;
    b.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
    if (SUCCEEDED(hr) && md.veils)
        hr = ID3D11Device_CreateBlendState(gfx.dev, &b, &md.most);
    md.stage = buffer(NULL, sizeof(StageConsts), D3D11_BIND_CONSTANT_BUFFER);
    md.part = buffer(NULL, sizeof(PartConsts), D3D11_BIND_CONSTANT_BUFFER);
    return SUCCEEDED(hr) && md.stage && md.part;
}

static void free_depth(Depth *o)
{
    RELEASE(o->s);
    RELEASE(o->z);
    RELEASE(o->t);
}

static void free_small(Small *o)
{
    RELEASE(o->s);
    RELEASE(o->rtv);
}

/* What it is drawn into. */
static void free_views(void)
{
    UINT i;
    for (i = 0; i < SCREEN_MAX; i++) {
        View *v = &md.view[i];
        free_depth(&v->z);
        free_small(&v->kept);
        RELEASE(v->kept_t);
        room_view_free(&v->room);
        free_small(&v->mirror);
        free_depth(&v->mirror_z);
        free_depth(&v->seen_z);
        free_small(&v->seen);
        free_small(&v->first);
        free_depth(&v->solid);
        free_depth(&v->solid_far);
        free_depth(&v->front);
        free_depth(&v->back);
        free_small(&v->back_n);
        RELEASE(v->behind_s);
        RELEASE(v->behind);
        RELEASE(v->letters);
        RELEASE(v->pic);
        RELEASE(v->flat);
        RELEASE(v->rtv);
        RELEASE(v->col);
    }
    free_depth(&md.lamp);
    free_depth(&md.under);
    free_small(&md.cover);
    free_small(&md.tint);
    free_small(&md.pane);
    free_small(&md.above);
    free_small(&md.contact);
    free_small(&md.dark);
    free_small(&md.fall);
    memset(md.view, 0, sizeof md.view);
    md.views = 0;
}

/* Everything but the finished picture. */
static void unload(void)
{
    UINT i;
    free_views();
    mem_free(md.moves);
    mem_free(md.now);
    mem_free(md.lead);
    mem_free(md.much);
    mem_free(md.use);
    mem_free(md.used);
    md.much = NULL;
    md.use = NULL;
    md.used = NULL;
    md.shapes = 0;
    RELEASE(md.deltas_view);
    RELEASE(md.deltas);
    RELEASE(md.uses_view);
    RELEASE(md.uses);
    RELEASE(md.shape);
    md.moves = md.now = NULL;
    md.lead = NULL;
    md.bones = md.frames = 0;
    RELEASE(md.skin);
    RELEASE(md.pose_view);
    RELEASE(md.pose);
    RELEASE(md.vs_moving);
    RELEASE(md.vs_moving_shadow);
    RELEASE(md.layout_moving);
    mem_free(md.parts);
    md.parts = NULL;
    for (i = 0; i < md.ntex; i++)
        RELEASE(md.tex[i]);
    md.nparts = md.ntex = md.solids = md.glasses = md.veils = 0;
    RELEASE(md.verts);
    RELEASE(md.index);
    RELEASE(md.room_verts);
    RELEASE(md.room_index);
    RELEASE(md.stage);
    RELEASE(md.part);
    RELEASE(md.vs);
    RELEASE(md.vs_shadow);
    RELEASE(md.ps);
    RELEASE(md.ps_room);
    RELEASE(md.ps_place);
    RELEASE(md.sunny);
    room_close();
    RELEASE(md.ps_above);
    RELEASE(md.ps_contact);
    RELEASE(md.ps_dark);
    RELEASE(md.ps_fall);
    RELEASE(md.ps_seen);
    RELEASE(md.ps_first);
    RELEASE(md.ps_look);
    RELEASE(md.ps_glass);
    RELEASE(md.ps_behind);
    RELEASE(md.ps_tint);
    RELEASE(md.ps_veil);
    RELEASE(md.ps_cover);
    RELEASE(md.most);
    RELEASE(md.ps_pane);
    RELEASE(md.layout);
    for (i = 0; i < 3; i++)
        RELEASE(md.samp[i]);
    RELEASE(md.one_side);
    RELEASE(md.two_sides);
    RELEASE(md.far_side);
    RELEASE(md.no_write);
    RELEASE(md.blend);
    RELEASE(md.over);
    RELEASE(md.times);
    RELEASE(md.add);
    md.loaded = FALSE;
}

static BOOL load(void)
{
    const BYTE *block = NULL;
    ModelShare got;
    DWORD t = GetTickCount();
    UINT side = gfx.bw && gfx.bw <= SMALL_VIEW ? SMALL_SIDE : MODEL_MAX_SIDE;
    LONG why = model_read(md.path, side, &got, &block);
    BOOL ok = !why;
    if (ok) {
        why = MODEL_WHY_DAMAGED + 1; /* if it isn't what it said it would be */
        ok = take(block, &got);
        if (ok && !(make_state() && make_room())) {
            ok = FALSE;
            why = MODEL_WHY_MEMORY + 1; /* the card's */
        }
    }
    model_read_end();
    if (ok) {
        log_line(L"model: %s: %u triangles, %u parts, %u textures, %u KB, read in %u ms", path_file(md.path),
                 got.indices / 3, got.parts, got.textures, (UINT)(got.size >> 10), GetTickCount() - t);
        if (got.bones)
            log_line(L"model: it moves: %u bones, %u shapes, %u frames, %u ms", got.bones, got.shapes, got.frames, (UINT)(got.length * 1000));
    } else {
        log_line(L"model: cannot show %s: %s", md.path, why_text(why));
#ifndef _WIN32
        model_wrong = why_text(why);
#endif
    }
    if (!ok)
        unload();
    md.loaded = ok;
    return ok;
}

/* ---- drawing ------------------------------------------------------------- */

static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
#ifdef _WIN32
static float root(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x > 0 ? x : 0))); }
#else
static float root(float x) { return sqrtf(x > 0 ? x : 0); }
#endif
static void unit(float v[3])
{
    float l = root(dot3(v, v));
    v[0] /= l;
    v[1] /= l;
    v[2] /= l;
}

/* Rows: a room point times m gives x, y, z seen from `eye` along -z. */
static void look(const float eye[3], const float back[3], const float up[3], float right[3], float top[3], float m[16])
{
    UINT i;
    right[0] = up[1] * back[2] - up[2] * back[1];
    right[1] = up[2] * back[0] - up[0] * back[2];
    right[2] = up[0] * back[1] - up[1] * back[0];
    unit(right);
    top[0] = back[1] * right[2] - back[2] * right[1];
    top[1] = back[2] * right[0] - back[0] * right[2];
    top[2] = back[0] * right[1] - back[1] * right[0];
    for (i = 0; i < 3; i++) {
        m[i * 4] = right[i];
        m[i * 4 + 1] = top[i];
        m[i * 4 + 2] = back[i];
        m[i * 4 + 3] = 0;
    }
    m[12] = -dot3(right, eye);
    m[13] = -dot3(top, eye);
    m[14] = -dot3(back, eye);
    m[15] = 1;
}

/* m, then x and y times sx and sy, z from near..far to 0..1, straight (a
   lamp) or as an eye sees it. */
static void project(float m[16], float sx, float sy, float zn, float zf, BOOL eye)
{
    UINT i;
    for (i = 0; i < 4; i++) {
        float *r = m + i * 4, z = r[2], w = r[3];
        r[0] *= sx;
        r[1] *= sy;
        if (eye) {
            r[2] = z * zf / (zn - zf) + w * zn * zf / (zn - zf);
            r[3] = -z;
        } else {
            r[2] = (-z - zn * w) / (zf - zn);
        }
    }
}

#define HALF_VIEW 0.2867f /* tangent of half the view's height: 32 degrees, a long lens */
#define FILL 0.66f        /* how much of the view the model takes, at most */

#define PANE_SHADOW 0.75f /* how much of the lamp's light glass takes from the floor under it, at most */
#define FILL_TURNED 0.88f /* the same for one the user turned: it only goes farther away when it has to */

/* Cosine and sine of a share of a whole turn: a series for an eighth of it,
   where it is exact enough, then doubled three times. */
static void turn_of(double share, float o[2])
{
    double x = (share - (double)(LONGLONG)share) * 6.283185307179586 / 8, x2 = x * x, s, c, t;
    UINT i;
    s = x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72))));
    c = 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56)));
    for (i = 0; i < 3; i++) {
        t = 2 * s * c;
        c = c * c - s * s;
        s = t;
    }
    o[0] = (float)c;
    o[1] = (float)s;
}

/* m, then turned around an axis (of length 1) by so many degrees. */
static void turn_by(float m[3][3], const float a[3], float degrees)
{
    float o[3][3], t[3][3], cs[2], k;
    UINT i, j;
    if (degrees == 0)
        return;
    turn_of(degrees / 360.0, cs);
    k = 1 - cs[0];
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            t[i][j] = a[i] * a[j] * k + (i == j ? cs[0] : 0);
    t[0][1] -= a[2] * cs[1], t[0][2] += a[1] * cs[1];
    t[1][0] += a[2] * cs[1], t[1][2] -= a[0] * cs[1];
    t[2][0] -= a[1] * cs[1], t[2][1] += a[0] * cs[1];
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            o[i][j] = t[i][0] * m[0][j] + t[i][1] * m[1][j] + t[i][2] * m[2][j];
    memcpy(m, o, sizeof o);
}

/* How far back the eye has to go to have a box in view, its middle in the
   middle; `m` is how it lies, tx and ty how much of the view it may take. */
static float fit(const float size[3], float m[3][3], const float right[3], const float top[3], const float back[3],
                 float tx, float ty)
{
    float d = 0;
    UINT i, k;
    for (k = 0; k < 8; k++) { /* each corner */
        float q[3], p[3], x, y, z;
        for (i = 0; i < 3; i++)
            q[i] = size[i] * (k >> i & 1 ? 0.5f : -0.5f);
        for (i = 0; i < 3; i++)
            p[i] = dot3(m[i], q);
        x = dot3(p, right);
        y = dot3(p, top);
        z = dot3(p, back);
        d = max(d, z + (x < 0 ? -x : x) / tx);
        d = max(d, z + (y < 0 ? -y : y) / ty);
    }
    return d;
}

/* How far its lowest point is under its middle, for a model of scale s that
   lies as `m` says. One that spins: at its lowest all the way around, so it
   doesn't bob. m is then how it lies before that. */
static float lowest(float m[3][3], float s, BOOL spins)
{
    float low = 0, a = root(m[1][0] * m[1][0] + m[1][2] * m[1][2]);
    UINT i;
    for (i = 0; i < REACH; i++) {
        const float *p = md.tips[i];
        float y = spins ? m[1][1] * p[1] - a * root(p[0] * p[0] + p[2] * p[2]) : dot3(m[1], p);
        low = min(low, y);
    }
    return -low * s;
}

/* Where the pointer makes it look, in a view: -1..1 to the side and up or down. */
static void looks_at(const View *v, float o[2])
{
    float x, y;
    o[0] = o[1] = 0;
    if (md.set.v[POSE_MOVE] != MOVE_MOUSE || !md.looks)
        return;
    x = (md.at[0] - v->x) / (v->w * 0.5f) - 1 - md.set.v[POSE_X] / 100.0f;
    y = (md.at[1] - v->y) / (v->h * 0.5f) - 1 + md.set.v[POSE_Y] / 100.0f;
    o[0] = max(-1.0f, min(1.0f, x));
    o[1] = max(-1.0f, min(1.0f, y));
}

/* The room it stands in, as in rooms.h; NULL: the studio. The other looks have a background of their own. */
static const RoomDef *room_of(void) { return md.look || !md.set.v[POSE_ROOM] ? NULL : &kRoom[md.set.v[POSE_ROOM] - 1]; }

#define ROOM_ASPECT 1.6f /* the rooms are made for screens at least this wide; on others the eye sees more above and below */
#define LAMP_FAR 2.5f    /* about how far a shadow falls, where only one softness is possible */

/* Which way the eye looks through each pixel of the view. x, y: how far the picture is shifted. */
static void set_rays(RoomRays *o, const float back[3], const float right[3], const float top[3], float tx, float ty, float x, float y,
                     float w, float h)
{
    UINT i;
    for (i = 0; i < 3; i++) {
        o->ray[i] = -back[i] - right[i] * (1 + x) * tx + top[i] * (1 - y) * ty;
        o->ray_x[i] = right[i] * 2 * tx / w;
        o->ray_y[i] = top[i] * -2 * ty / h;
    }
    o->ray[3] = 1;
}

#define SUNNY 1.9f       /* half as wide as the sun's picture, for a model of 100% */

/* The room, the lamp and the eye for a view: the model's largest side is made
   2 units, it stands on the floor, and the eye goes as far back as it takes to
   have all of it in view. Then what the user chose (md.set): how it lies, its
   size, and where in the view it is. `spun` and `look_to` say how it stands at
   this moment (md.spun, looks_at): the eye never moves with them, so the room
   stays the same picture. */
static void set_stage(StageConsts *c, const View *v, float spun, const float look_to[2])
{
    static const float kUp[3] = {0, 1, 0}, kNorth[3] = {0, 0, 1};
    static const float kIs[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const Mood *mood = &kMood[md.set.v[POSE_LIGHT]];
    const RoomDef *rd = room_of();
    BOOL spins = md.set.v[POSE_MOVE] == MOVE_SPIN, looks = md.set.v[POSE_MOVE] == MOVE_MOUSE;
    float back[3] = {0.36f, 0.17f, 0.92f}, lamp[3], right[3], top[3], size[3], reach[3], mid[3], eye[3];
    float ahead[3], lies[3][3], m[3][3], stands, w = (float)v->w, h = (float)v->h;
    float s, d, tx = HALF_VIEW * w / h, ty = HALF_VIEW, r, by = md.set.v[POSE_SCALE] / 100.0f;
    UINT i, k;
    memset(c, 0, sizeof *c);
    c->mood = mood->c;
    memcpy(lamp, mood->lamp, sizeof lamp);
    if (rd) {
        memset(&c->mood, 0, sizeof c->mood);
        for (i = 0; i < 3; i++) {
            c->mood.beam[i] = rd->beam[i] * 3.14159265f;
            back[i] = rd->eye[i] - rd->at[i];
            lamp[i] = rd->sun[i];
        }
        r = w / h < ROOM_ASPECT ? ROOM_ASPECT * h / w : 1;
        ty = r / rd->zoom;
        tx = ty * w / h;
    }
    for (i = 0; i < 3; i++)
        size[i] = md.hi[i] - md.lo[i];
    s = max(max(size[0], size[1]), max(size[2], 1e-20f));
    s = 2.0f / s;
    if (rd) { /* no wider than what it stands on */
        r = 0.5f * (spins ? root(size[0] * size[0] + size[2] * size[2]) : max(size[0], size[2]));
        if (r * s > rd->fits[0])
            s = rd->fits[0] / r;
    }
    for (i = 0; i < 3; i++) {
        c->place[i] = -(md.lo[i] + size[i] * 0.5f);
        size[i] *= s;
    }
    c->place[3] = s * by;
    if (spins) /* it needs room whichever way it stands */
        size[0] = size[2] = root(size[0] * size[0] + size[2] * size[2]);

    unit(back);
    eye[0] = eye[1] = eye[2] = 0;
    look(eye, back, kUp, right, top, c->view); /* for right and top */
    ahead[0] = right[2] < 0 ? -right[2] : right[2]; /* the way the eye looks, level */
    ahead[1] = 0;
    ahead[2] = right[0];

    /* How it lies: turned around itself, then tilted and leaned as seen from
       the eye. The pointer comes on top, and never changes how far away it is. */
    memcpy(lies, kIs, sizeof lies);
    if (!spins)
        turn_by(lies, kUp, (float)md.set.v[POSE_TURN]);
    turn_by(lies, right, (float)md.set.v[POSE_TILT]);
    turn_by(lies, ahead, (float)-md.set.v[POSE_LEAN]);
    d = max(fit(size, (float (*)[3])kIs, right, top, back, tx * FILL, ty * FILL),
            fit(size, lies, right, top, back, tx * FILL_TURNED, ty * FILL_TURNED));
    memcpy(m, kIs, sizeof m);
    turn_by(m, kUp, md.set.v[POSE_TURN] + spun * 360.0f + look_to[0] * MOUSE_TURN);
    turn_by(m, right, md.set.v[POSE_TILT] + look_to[1] * MOUSE_TILT);
    turn_by(m, ahead, (float)-md.set.v[POSE_LEAN]);
    for (i = 0; i < 3; i++) {
        size[i] *= by;
        memcpy(c->turn[i], m[i], sizeof m[i]);
    }
    mid[0] = mid[2] = 0;
    mid[1] = m[1][1] == 1 ? size[1] * 0.5f : lowest(spins ? lies : m, s * by, spins);
    c->turn[1][3] = mid[1];
    stands = looks ? lies[1][1] == 1 ? size[1] * 0.5f : lowest(lies, s * by, FALSE) : mid[1]; /* before it looks anywhere */
    for (i = 0; i < 3; i++) { /* the box around it as it lies */
        const float *t = spins ? lies[i] : m[i];
        reach[i] = 0;
        for (k = 0; k < 3; k++)
            reach[i] += (t[k] < 0 ? -t[k] : t[k]) * size[k];
    }
    d = max(d, 0.5f * (looks ? root(dot3(size, size)) : dot3(reach, back)) + 0.4f); /* never into it, however large */
    /* A little above the middle of the picture: the shadow needs room too. */
    for (i = 0; i < 3; i++)
        eye[i] = rd ? rd->eye[i] - rd->base[i] : (i == 1 ? stands : 0) + back[i] * d - top[i] * d * ty * 0.05f;
    if (rd)
        d = 2 + root(dot3(eye, eye)); /* the near side of what is seen stays about the same */
    look(eye, back, kUp, right, top, c->view);
    c->lens[0] = w;
    c->lens[1] = h;
    c->lens[2] = max(d * 0.05f, 0.05f);
    c->lens[3] = (d + 60 - c->lens[2]) / (d + 60);
    project(c->view, 1 / tx, 1 / ty, c->lens[2], d + 60, TRUE);
    if (rd) {
        set_rays(&c->rays, back, right, top, tx, ty, md.set.v[POSE_X] / 100.0f, md.set.v[POSE_Y] / 100.0f, w, h);
        c->around[1] = rd->fits[1];
        c->around[2] = rd == &kRoom[ROOM_WATER] ? -rd->base[1] : -99;
    }
    c->pane[0] = (float)md.picture;
    c->pane[1] = (float)PANE_SIDE;
    c->pane[3] = md.glasses ? PANE_SHADOW : 0;
    memcpy(c->eye, eye, sizeof eye);
    for (i = 0; i < 4; i++) { /* where in the view: the whole picture moves with it, as with a shifted lens */
        c->view[i * 4] += c->view[i * 4 + 3] * (md.set.v[POSE_X] / 100.0f + md.nudge[0] * 2 / w);
        c->view[i * 4 + 1] += c->view[i * 4 + 3] * (md.set.v[POSE_Y] / 100.0f + md.nudge[1] * 2 / h);
    }

    unit(lamp);
    r = 0.5f * root(dot3(size, size)) + 0.05f; /* around all of it, wherever the lamp is */
    for (i = 0; i < 3; i++)
        eye[i] = mid[i] + lamp[i] * 8;
    look(eye, lamp, kUp, right, top, c->light);
    project(c->light, 1 / r, 1 / r, 8 - r - 0.1f, 8 + r + 4, FALSE);
    memcpy(c->sun, lamp, sizeof lamp);
    c->soft[0] = mood->blur / r;
    if (rd) {
        float q = SUNNY * max(by, 1.0f); /* the sun's picture: around all of it, however it turns */
        c->soft[0] = rd->soft * LAMP_FAR / (2 * r);
        c->around[0] = rd->soft / (2 * r);
        c->around[3] = md.veils ? 1.0f : 0.0f;
        for (i = 0; i < 3; i++) {
            c->sunny_x[i] = right[i] * 0.5f / q;
            c->sunny_y[i] = top[i] * -0.5f / q;
        }
        c->sunny_x[3] = 0.5f - c->sunny_x[1] * by;
        c->sunny_y[3] = 0.5f - c->sunny_y[1] * by;
    }

    /* Seen from below the floor, straight up; its depth is the height (0..1). */
    r = max(reach[0], reach[2]) * 0.5f + 0.7f;
    for (i = 0; i < 3; i++)
        eye[i] = 0;
    back[0] = 0, back[1] = -1, back[2] = 0;
    look(eye, back, kNorth, right, top, c->under);
    project(c->under, 1 / r, 1 / r, -0.001f, 1, FALSE);
    c->soft[1] = 0.32f / (2 * r);
    c->soft[2] = ROOM_RADIUS;
    c->soft[3] = md.moving ? 1.0f : 0.0f;
}

/* A point of the room in a view, in its pixels: from[] and to[] grow around it. FALSE: it is behind the eye. */
static BOOL around(const StageConsts *c, float x, float y, float z, float from[2], float to[2])
{
    const float *m = c->view;
    float w = x * m[3] + y * m[7] + z * m[11] + m[15], p[2];
    UINT i;
    if (w < c->lens[2])
        return FALSE;
    p[0] = ((x * m[0] + y * m[4] + z * m[8] + m[12]) / w * 0.5f + 0.5f) * c->lens[0];
    p[1] = (0.5f - (x * m[1] + y * m[5] + z * m[9] + m[13]) / w * 0.5f) * c->lens[1];
    for (i = 0; i < 2; i++) {
        from[i] = min(from[i], p[i]);
        to[i] = max(to[i], p[i]);
    }
    return TRUE;
}

#define AROUND 24         /* looks at one that spins, on its way around */
#define ASIDE 5           /* at one that looks at the pointer: to each side, and up and down */
#define BETWEEN 1.02f     /* how much farther out a corner may be between two of these (1 / cos of half a step) */
#define CLOSE_BY 0.36f    /* how far the contact shadow reaches (0.32, set_stage) */
#define WORTH_IT 0.85f    /* a part of the view larger than this: the whole of it is as cheap */

/* The part of a view that ever changes: the model and its shadows, wherever its movement takes it. The rest is the
   room, which is drawn once. */
static void find_area(View *v)
{
    static StageConsts c;
    const RoomDef *rd = room_of();
    float from[2] = {1e30f, 1e30f}, to[2] = {-1e30f, -1e30f}, whole[2];
    UINT move = md.set.v[POSE_MOVE], n = move == MOVE_SPIN ? AROUND : move == MOVE_MOUSE ? ASIDE * ASIDE : 1, e, k, i;
    v->ax = v->ay = 0;
    v->aw = v->w;
    v->ah = v->h;
    if (!md.moving || md.live)
        return;
    for (e = 0; e < n; e++) {
        float look_to[2] = {0, 0}, soft, more = n > 1 ? BETWEEN : 1;
        if (move == MOVE_MOUSE) {
            look_to[0] = (e % ASIDE) * 2.0f / (ASIDE - 1) - 1;
            look_to[1] = (e / ASIDE) * 2.0f / (ASIDE - 1) - 1;
        }
        set_stage(&c, v, move == MOVE_SPIN ? (float)e / n : 0, look_to);
        soft = 2 * kMood[md.set.v[POSE_LIGHT]].blur / c.sun[1] + 0.02f; /* the shadow's soft edge, on the floor */
        if (rd)
            soft = rd->soft * LAMP_FAR * 2 / c.sun[1] + 0.05f;
        for (k = 0; k < 8; k++) { /* each corner of the box around it, */
            float q[3], p[3], x, z;
            UINT s;
            for (i = 0; i < 3; i++)
                q[i] = ((k >> i & 1 ? md.all_hi[i] : md.all_lo[i]) + c.place[i]) * c.place[3] * more;
            for (i = 0; i < 3; i++)
                p[i] = dot3(c.turn[i], q) + c.turn[i][3];
            if (!around(&c, p[0], p[1], p[2], from, to))
                return;
            if (rd) { /* its shadow falls on the lowest ground or on the wall, and on what is between; water shows it too */
                float t = (p[1] - rd->fits[2]) / c.sun[1];
                if (c.sun[2] > 0.001f)
                    t = min(t, (p[2] + rd->fits[1]) / c.sun[2]);
                t = max(t, 0.0f);
                for (i = 0; i < 3; i++)
                    q[i] = p[i] - c.sun[i] * t;
                for (s = 0; s < 8; s++)
                    if (!around(&c, q[0] + (s & 1 ? soft : -soft), q[1] + (s & 2 ? soft : -soft), q[2] + (s & 4 ? soft : -soft), from, to))
                        return;
                for (s = 0; s < 4; s++)
                    if (!around(&c, p[0] + (s & 1 ? CLOSE_BY : -CLOSE_BY), 0, p[2] + (s & 2 ? CLOSE_BY : -CLOSE_BY), from, to))
                        return;
                if (c.around[2] > -90 && !around(&c, p[0], 2 * c.around[2] - p[1] - 0.1f, p[2], from, to))
                    return;
                continue;
            }
            x = p[0] - c.sun[0] / c.sun[1] * p[1]; /* and where its shadow falls */
            z = p[2] - c.sun[2] / c.sun[1] * p[1];
            for (s = 0; s < 4; s++)
                if (!around(&c, p[0] + (s & 1 ? CLOSE_BY : -CLOSE_BY), 0, p[2] + (s & 2 ? CLOSE_BY : -CLOSE_BY), from, to) ||
                    !around(&c, x + (s & 1 ? soft : -soft), 0, z + (s & 2 ? soft : -soft), from, to))
                    return;
        }
    }
    whole[0] = (float)v->w;
    whole[1] = (float)v->h;
    for (i = 0; i < 2; i++) { /* at least a little, if it is out of sight */
        from[i] = max(0.0f, min(whole[i] - 16, from[i] - 4));
        to[i] = max(from[i] + 16, min(whole[i], to[i] + 4));
    }
    if ((to[0] - from[0]) * (to[1] - from[1]) > whole[0] * whole[1] * WORTH_IT)
        return;
    v->ax = (UINT)from[0] & ~7u; /* in steps of 8: the smaller copies that glass is seen through (GenerateMips) */
    v->ay = (UINT)from[1] & ~7u; /* then share their pixels with those of the whole view */
    v->aw = min(((UINT)to[0] + 8) & ~7u, v->w) - v->ax;
    v->ah = min(((UINT)to[1] + 8) & ~7u, v->h) - v->ay;
}

/* Only that part of the view, as if it were all of it. */
static void only_area(StageConsts *c, const View *v)
{
    float w = (float)v->w, h = (float)v->h, aw = (float)v->aw, ah = (float)v->ah;
    UINT i;
    for (i = 0; i < 4; i++) {
        float *r = c->view + i * 4;
        r[0] = r[0] * (w / aw) + r[3] * ((w - 2 * v->ax) / aw - 1);
        r[1] = r[1] * (h / ah) + r[3] * (1 - (h - 2 * v->ay) / ah);
    }
    c->pane[2] = h / ah;
    for (i = 0; i < 3; i++)
        c->rays.ray[i] += c->rays.ray_x[i] * v->ax + c->rays.ray_y[i] * v->ay;
    c->lens[0] = aw;
    c->lens[1] = ah;
}

enum { AS_IT_IS, BEHIND_GLASS, FAR_SIDE, BOTH_SIDES };
/* room: how many of the room's units one of the model's is. */
/* Before a part is drawn: the shapes it has at this moment. */
static void set_shape(const ModelPart *p)
{
    ShapeConsts c;
    if (!md.shapes || (!p->shapes && !md.shape_set))
        return;
    md.shape_set = p->shapes != 0;
    memset(&c, 0, sizeof c);
    if (p->shapes) {
        c.corner = p->corner;
        c.shapes = p->shapes;
        c.delta = p->delta;
        c.first = p->shape;
        c.count = md.used[p->shape];
    }
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.shape, 0, NULL, &c, 0, 0);
}

static void draw_part(const ModelPart *p, float room, UINT how)
{
    ID3D11ShaderResourceView *t[MODEL_SLOTS];
    PartConsts c;
    UINT k;
    memset(&c, 0, sizeof c);
    memcpy(c.color, p->color, sizeof c.color);
    memcpy(c.glow, p->glow, sizeof p->glow);
    c.glow[3] = p->bump;
    c.surf[0] = p->rough;
    c.surf[1] = p->metal;
    c.surf[2] = p->cutoff;
    for (k = 0; k < MODEL_SLOTS; k++) {
        t[k] = p->tex[k] >= 0 ? md.tex[p->tex[k]] : NULL;
        if (k < MODEL_CLEAR)
            c.has[k] = t[k] ? 1.0f : 0.0f;
    }
    c.kind[0] = p->flags & MODEL_CUTOUT ? 1.0f : 0.0f;
    c.kind[1] = p->flags & MODEL_UNLIT ? 1.0f : 0.0f;
    c.kind[2] = p->flags & (MODEL_BLEND | MODEL_GLASS) ? 1.0f : 0.0f;
    if (p->flags & MODEL_GLASS) {
        c.glass[0] = p->clear;
        c.glass[1] = p->bend;
        c.glass[2] = p->spread;
        c.glass[3] = t[MODEL_CLEAR] ? 1.0f : 0.0f;
        memcpy(c.stain, p->stain, sizeof p->stain);
        c.stain[3] = p->reach > 0 && room > 0 ? 1 / (p->reach * room) : 0;
        c.inside[0] = p->flags & MODEL_SOLID ? 1.0f : 0.0f;
        c.inside[1] = p->thick * room;
        c.inside[2] = GLASS_DEEP * md.set.v[POSE_SCALE] / 100.0f;
        c.inside[3] = md.solids || md.glasses > 1 ? 1.0f : 0.0f;
        if (how == BEHIND_GLASS) {
            c.kind[3] = 1;
            c.color[3] = 1 - p->clear;
        }
    }
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.part, 0, NULL, &c, 0, 0);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, MODEL_CLEAR, t);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 8, 1, &t[MODEL_CLEAR]);
    ID3D11DeviceContext_RSSetState(gfx.ctx, how == FAR_SIDE ? md.far_side : how == BOTH_SIDES ? md.two_sides
                                   : (p->flags & (MODEL_TWO_SIDED | MODEL_SOLID)) == MODEL_TWO_SIDED ? md.two_sides : md.one_side);
    set_shape(p);
    ID3D11DeviceContext_DrawIndexed(gfx.ctx, p->count, p->first, 0);
}

static void set_mesh(ID3D11Buffer *v, ID3D11Buffer *i)
{
    UINT stride = sizeof(ModelVertex), at = 0;
    ID3D11DeviceContext_IASetVertexBuffers(gfx.ctx, 0, 1, &v, &stride, &at);
    ID3D11DeviceContext_IASetIndexBuffer(gfx.ctx, i, DXGI_FORMAT_R32_UINT, 0);
}

/* The model itself is next; its bones' places are where they were set last. */
static void set_model(BOOL shadow)
{
    set_mesh(md.verts, md.index);
    if (md.bones) {
        UINT stride = sizeof(ModelSkin), at = 0;
        ID3D11DeviceContext_IASetVertexBuffers(gfx.ctx, 1, 1, &md.skin, &stride, &at);
        ID3D11DeviceContext_VSSetShaderResources(gfx.ctx, 0, 1, &md.pose_view);
        if (md.shapes) {
            ID3D11ShaderResourceView *t[2];
            t[0] = md.deltas_view;
            t[1] = md.uses_view;
            ID3D11DeviceContext_VSSetShaderResources(gfx.ctx, 1, 2, t);
            ID3D11DeviceContext_VSSetConstantBuffers(gfx.ctx, 3, 1, &md.shape);
        }
    }
    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, md.bones ? md.layout_moving : md.layout);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, shadow ? (md.bones ? md.vs_moving_shadow : md.vs_shadow)
                                                    : (md.bones ? md.vs_moving : md.vs), NULL, 0);
}

static void set_view(float x, float y, float w, float h)
{
    D3D11_VIEWPORT vp;
    vp.TopLeftX = x;
    vp.TopLeftY = y;
    vp.Width = w;
    vp.Height = h;
    vp.MinDepth = 0;
    vp.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(gfx.ctx, 1, &vp);
}

static BOOL make_depth(Depth *o, UINT w, UINT h, UINT samples, BOOL read)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_DEPTH_STENCIL_VIEW_DESC zd;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd;
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R32_TYPELESS;
    d.SampleDesc.Count = samples;
    d.BindFlags = D3D11_BIND_DEPTH_STENCIL | (read ? D3D11_BIND_SHADER_RESOURCE : 0);
    memset(&zd, 0, sizeof zd);
    zd.Format = DXGI_FORMAT_D32_FLOAT;
    zd.ViewDimension = samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
    memset(&sd, 0, sizeof sd);
    sd.Format = DXGI_FORMAT_R32_FLOAT;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    return SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &o->t)) &&
           SUCCEEDED(ID3D11Device_CreateDepthStencilView(gfx.dev, (ID3D11Resource *)o->t, &zd, &o->z)) &&
           (!read || SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)o->t, &sd, &o->s)));
}

/* A picture to draw into and then read. */
static BOOL make_picture_of(Small *o, UINT w, UINT h, DXGI_FORMAT format, UINT levels)
{
    D3D11_TEXTURE2D_DESC d;
    ID3D11Texture2D *t = NULL;
    BOOL ok;
    memset(&d, 0, sizeof d);
    d.Width = w;
    d.Height = h;
    d.MipLevels = levels;
    d.ArraySize = 1;
    d.Format = format;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = levels == 1 ? 0 : D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &t)) &&
         SUCCEEDED(ID3D11Device_CreateRenderTargetView(gfx.dev, (ID3D11Resource *)t, NULL, &o->rtv)) &&
         SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)t, NULL, &o->s));
    RELEASE(t);
    return ok;
}
static BOOL make_small(Small *o, UINT w, UINT h, DXGI_FORMAT format) { return make_picture_of(o, w, h, format, 1); }
/* The same with smaller and smaller copies of it (GenerateMips). */
static BOOL make_mipped(Small *o, UINT w, UINT h, DXGI_FORMAT format) { return make_picture_of(o, w, h, format, 0); }

/* One full pass of `ps` from one picture into another. */
static void draw_small(const Small *to, UINT side, ID3D11ShaderResourceView *from, ID3D11PixelShader *ps)
{
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, (ID3D11RenderTargetView **)&to->rtv, NULL);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 6, 1, &from);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, ps, NULL, 0);
    set_view(0, 0, (float)side, (float)side);
    ID3D11DeviceContext_Draw(gfx.ctx, 3, 0);
}

/* The model's shadows on the floor: close under it, from what the picture from below shows, and the lamp's. */
static void draw_floor_shadows(const StageConsts *c)
{
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, c, 0, 0);
    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, NULL);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, gfx.vs, NULL, 0);
    ID3D11DeviceContext_RSSetState(gfx.ctx, NULL);
    draw_small(&md.above, ABOVE_SIDE, md.under.s, md.ps_above);
    draw_small(&md.contact, CONTACT_SIDE, md.above.s, md.ps_contact);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 5, 1, &md.lamp.s);
    draw_small(&md.dark, DARK_SIDE, NULL, md.ps_dark);
    draw_small(&md.fall, FALL_SIDE, md.dark.s, md.ps_fall);
}

/* It keeps some of the light out. Not what has its own light only: a glow, or a shadow that is painted on. */
static BOOL is_veil(const ModelPart *p) { return (p->flags & (MODEL_BLEND | MODEL_GLASS | MODEL_UNLIT)) == MODEL_BLEND; }

/* The see-through parts as `matrix` sees them, as from the eye, with the pictures on them. */
static void draw_veils(const StageConsts *c, const float matrix[16], ID3D11PixelShader *ps)
{
    static StageConsts one;
    UINT i;
    one = *c;
    memcpy(one.view, matrix, sizeof one.view);
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, &one, 0, 0);
    set_model(FALSE);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, ps, NULL, 0);
    for (i = 0; i < md.nparts; i++)
        if (is_veil(&md.parts[i]))
            draw_part(&md.parts[i], c->place[3], BOTH_SIDES);
}

/* How much light they stop. The studio's shadows are soft enough to do without (ps_veil); a room's aren't. */
static BOOL draw_cover(const StageConsts *c)
{
    static const float kNone[4] = {0, 0, 0, 0};
    UINT side = md.shadow_side / 2;
    if (!md.cover.s && !make_small(&md.cover, side, side, DXGI_FORMAT_R8G8B8A8_UNORM))
        return FALSE;
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &md.cover.rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, md.cover.rtv, kNone);
    set_view(0, 0, (float)side, (float)side);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, md.most, NULL, 0xFFFFFFFF);
    draw_veils(c, c->light, md.ps_cover);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, NULL, NULL, 0xFFFFFFFF);
    return TRUE;
}

/* What keeps the light out, as `matrix` sees it, only how far away it is. */
static void draw_shadow(const Depth *to, UINT side, StageConsts *c, const float matrix[16], BOOL veils)
{
    static StageConsts one;
    UINT i;
    one = *c;
    memcpy(one.light, matrix, sizeof one.light);
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, &one, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 0, NULL, to->z);
    ID3D11DeviceContext_ClearDepthStencilView(gfx.ctx, to->z, D3D11_CLEAR_DEPTH, 1, 0);
    set_view(0, 0, (float)side, (float)side);
    set_model(TRUE);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, NULL, NULL, 0);
    ID3D11DeviceContext_RSSetState(gfx.ctx, md.two_sides);
    for (i = 0; i < md.nparts; i++)
        if (!(md.parts[i].flags & (MODEL_BLEND | MODEL_GLASS))) {
            set_shape(&md.parts[i]);
            ID3D11DeviceContext_DrawIndexed(gfx.ctx, md.parts[i].count, md.parts[i].first, 0);
        }
    if (veils)
        draw_veils(c, matrix, md.ps_veil);
}

/* The light on the floor after the glass: first the lamp's picture of the glass, then from that. */
static void draw_pane(const StageConsts *c)
{
    static const float kWhite[4] = {1, 1, 1, 1};
    static ID3D11ShaderResourceView *none[1];
    UINT i, side = md.shadow_side / 8;
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, c, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &md.tint.rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, md.tint.rtv, kWhite);
    set_view(0, 0, (float)side, (float)side);
    set_model(TRUE);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_tint, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, md.times, NULL, 0xFFFFFFFF);
    for (i = 0; i < md.nparts; i++)
        if (md.parts[i].flags & MODEL_GLASS)
            draw_part(&md.parts[i], c->place[3], BOTH_SIDES);
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, NULL, NULL, 0xFFFFFFFF);

    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, NULL);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, gfx.vs, NULL, 0);
    ID3D11DeviceContext_RSSetState(gfx.ctx, NULL);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &md.pane.rtv, NULL);
    ID3D11DeviceContext_GenerateMips(gfx.ctx, md.tint.s);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 15, 1, &md.tint.s);
    draw_small(&md.pane, PANE_SIDE, NULL, md.ps_pane);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 15, 1, none);
}

static float far_away(UINT part, const StageConsts *c)
{
    float p[3], d[3], q[3];
    UINT k;
    memcpy(p, md.parts[part].mid, sizeof p);
    if (md.bones)
        moved(&md.now[md.lead[part]], md.parts[part].mid, p);
    for (k = 0; k < 3; k++)
        d[k] = (p[k] + c->place[k]) * c->place[3]; /* as in stage.hlsl */
    for (k = 0; k < 3; k++)
        q[k] = dot3(c->turn[k], d) + c->turn[k][3] - c->eye[k];
    return dot3(q, q);
}

static void swap_parts(UINT a, UINT b)
{
    ModelPart t = md.parts[a];
    md.parts[a] = md.parts[b];
    md.parts[b] = t;
    if (md.lead) {
        UINT l = md.lead[a];
        md.lead[a] = md.lead[b];
        md.lead[b] = l;
    }
}

/* The solid parts, then the glass, then what is see-through and bends nothing. */
static UINT rank(UINT i) { return md.parts[i].flags & MODEL_GLASS ? 1 : md.parts[i].flags & MODEL_BLEND ? 2 : 0; }

/* See-through parts go last, the farthest first. */
static void sort_parts(const StageConsts *c)
{
    UINT i, k, n = 0;
    for (i = 0; i < md.nparts; i++) /* the solid ones first, in their order */
        if (!rank(i)) {
            if (i != n)
                swap_parts(i, n);
            n++;
        }
    for (i = n + 1; i < md.nparts; i++)
        for (k = i; k > n && (rank(k - 1) > rank(k) || (rank(k - 1) == rank(k) && far_away(k - 1, c) < far_away(k, c))); k--)
            swap_parts(k, k - 1);
}

/* All of them, white on black, w x h each, side by side: a byte for each pixel. */
#ifdef _WIN32
static BOOL write_letters(int w, int h, BYTE *px)
{
    BITMAPINFO bi;
    TEXTMETRICW tm;
    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = CreateFontW(-(h * 24 / 25), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HBITMAP bmp;
    HGDIOBJ old_font, old_bmp;
    BYTE *bits = NULL;
    int i;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w * MANY;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bmp = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0) : NULL;
    if (bmp && font) {
        old_font = SelectObject(dc, font);
        old_bmp = SelectObject(dc, bmp);
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        memset(&tm, 0, sizeof tm);
        GetTextMetricsW(dc, &tm);
        for (i = 0; i < MANY; i++) {
            WCHAR c = (WCHAR)(FROM + i);
            RECT r;
            r.left = w * i, r.right = r.left + w, r.top = 0, r.bottom = h;
            ExtTextOutW(dc, r.left, -(int)((tm.tmHeight - h + 1) / 2), ETO_CLIPPED, &r, &c, 1, NULL);
        }
        GdiFlush();
        for (i = 0; i < w * MANY * h; i++)
            px[i] = bits[i * 4];
        SelectObject(dc, old_font);
        SelectObject(dc, old_bmp);
    }
    if (bmp)
        DeleteObject(bmp);
    if (font)
        DeleteObject(font);
    if (dc)
        DeleteDC(dc);
    return bmp && font;
}
#else
BOOL write_letters(int w, int h, BYTE *px); /* linux/modelhelp.c */
#endif

/* The letters of the Letters look, w x h each, side by side in one picture: a
   space, then from the emptiest to the fullest. */
static ID3D11ShaderResourceView *make_letters(int w, int h)
{
    static UINT ink[MANY];
    static BYTE pick[LETTERS];
    static BOOL taken[MANY];
    D3D11_TEXTURE2D_DESC d;
    D3D11_SUBRESOURCE_DATA sd;
    ID3D11Texture2D *t = NULL;
    ID3D11ShaderResourceView *s = NULL;
    BYTE *all = (BYTE *)mem_alloc((SIZE_T)w * h * MANY), *px = (BYTE *)mem_alloc((SIZE_T)w * h * LETTERS);
    UINT i, k, lo = ~0u, hi = 0;
    int x, y;
    if (all && px && write_letters(w, h, all)) {
        for (i = 0; i < MANY; i++) {
            ink[i] = 0;
            taken[i] = FALSE;
            for (y = 0; y < h; y++)
                for (x = 0; x < w; x++)
                    ink[i] += all[y * w * MANY + (int)i * w + x];
            lo = min(lo, ink[i]);
            hi = max(hi, ink[i]);
        }
        for (k = 1; k < LETTERS; k++) { /* even steps of ink, each letter once */
            UINT want = lo + (hi - lo) * (k - 1) / (LETTERS - 2), best = 0, off = ~0u;
            for (i = 0; i < MANY; i++) {
                UINT o = ink[i] > want ? ink[i] - want : want - ink[i];
                if (!taken[i] && o < off)
                    best = i, off = o;
            }
            taken[best] = TRUE;
            for (i = k; i > 1 && ink[pick[i - 1]] > ink[best]; i--) /* the nearest one left may be emptier than the last */
                pick[i] = pick[i - 1];
            pick[i] = (BYTE)best;
        }
        for (y = 0; y < h; y++)
            for (k = 0; k < LETTERS; k++)
                for (x = 0; x < w; x++)
                    px[(y * LETTERS + (int)k) * w + x] = k ? all[y * w * MANY + pick[k] * w + x] : 0;
        memset(&d, 0, sizeof d);
        d.Width = (UINT)w * LETTERS;
        d.Height = (UINT)h;
        d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sd.pSysMem = px;
        sd.SysMemPitch = d.Width;
        sd.SysMemSlicePitch = 0;
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, &sd, &t)))
            ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)t, NULL, &s);
        RELEASE(t);
    }
    mem_free(all);
    mem_free(px);
    return s;
}

/* A still picture with glass is the average of many, each moved by a part of a pixel: what is seen in the glass has
   edges of its own, which the card's smoothing doesn't reach. A look has its own sharp edges. */
static BOOL one_by_one(void) { return md.glasses && !md.moving && !md.look; }

/* What a look needs besides the view itself. */
static BOOL make_look(View *v)
{
    const LookDef *l = &kLook[md.look];
    float k = v->h / 1080.0f;
    v->fw = v->w;
    v->fh = v->h;
    if (l->w > 0) {
        v->cw = max(l->w * k, l->least);
        v->ch = max(l->h * k, l->least * l->h / l->w);
        if (l->whole) {
            v->cw = (float)(int)(v->cw + 0.5f);
            v->ch = (float)(int)(v->ch + 0.5f);
        }
        if (l->slanted) { /* room for the corners of the turned view, and one more on each side */
            v->fw = (UINT)((v->w * SLANT_X + v->h * SLANT_Y) / v->cw) + 4;
            v->fh = (UINT)((v->w * SLANT_Y + v->h * SLANT_X) / v->ch) + 4;
        } else {
            v->fw = (UINT)(v->w / v->cw) + 1;
            v->fh = (UINT)(v->h / v->ch) + 1;
        }
    }
    return SUCCEEDED(ID3D11Device_CreateShaderResourceView(
               gfx.dev, (ID3D11Resource *)(v->kept_t ? v->kept_t : v->samples > 1 ? v->flat : v->col), NULL, &v->pic)) &&
           make_small(&v->seen, v->w, v->h, DXGI_FORMAT_R16G16B16A16_FLOAT) && make_depth(&v->seen_z, v->w, v->h, 1, FALSE) &&
           make_small(&v->first, v->fw, v->fh, DXGI_FORMAT_R8G8B8A8_UNORM) &&
           (!l->letters || (v->letters = make_letters((int)v->cw, (int)v->ch)) != NULL);
}

/* What glass needs. */
static BOOL make_glass(View *v)
{
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof d);
    d.Width = v->aw;
    d.Height = v->ah;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS; /* MipLevels 0: all of them */
    return SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &v->behind)) &&
           SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)v->behind, NULL, &v->behind_s)) &&
           make_depth(&v->solid, v->aw, v->ah, 1, TRUE) && make_depth(&v->solid_far, v->aw, v->ah, 1, TRUE) &&
           make_depth(&v->front, v->aw, v->ah, 1, TRUE) &&
           make_depth(&v->back, v->aw, v->ah, 1, TRUE) &&
           make_small(&v->back_n, v->aw, v->ah, DXGI_FORMAT_R16G16B16A16_FLOAT);
}

/* One screen's view, w x h at x, y in the back buffer. */
static BOOL make_view(View *v, UINT x, UINT y, UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC d;
    UINT samples, q;
    BOOL ok = TRUE;
    v->x = x;
    v->y = y;
    v->w = w;
    v->h = h;
    find_area(v);
    if (v->aw < w || v->ah < h) {
        ok = make_small(&v->kept, w, h, DXGI_FORMAT_B8G8R8A8_UNORM);
        if (ok)
            ID3D11RenderTargetView_GetResource(v->kept.rtv, (ID3D11Resource **)&v->kept_t);
    }
    /* drawn once: the smoothest edges the card has. Glass is drawn many times over instead (make_picture). */
    for (samples = one_by_one() ? 1 : !md.moving ? 8 : gfx.software ? 1 : (UINT64)v->aw * v->ah > SMOOTH_PIXELS ? 2 : 4; samples > 1; samples /= 2)
        if (SUCCEEDED(ID3D11Device_CheckMultisampleQualityLevels(gfx.dev, DXGI_FORMAT_B8G8R8A8_UNORM, samples, &q)) && q &&
            SUCCEEDED(ID3D11Device_CheckMultisampleQualityLevels(gfx.dev, DXGI_FORMAT_D32_FLOAT, samples, &q)) && q)
            break;
    v->samples = samples;
    memset(&d, 0, sizeof d);
    d.Width = v->aw;
    d.Height = v->ah;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = samples;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | (md.look && samples == 1 ? D3D11_BIND_SHADER_RESOURCE : 0);
    ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &v->col)) &&
         SUCCEEDED(ID3D11Device_CreateRenderTargetView(gfx.dev, (ID3D11Resource *)v->col, NULL, &v->rtv)) &&
         make_depth(&v->z, v->aw, v->ah, samples, FALSE);
    d.SampleDesc.Count = 1;
    if (md.look)
        d.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    return ok && (samples == 1 || SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &v->flat))) &&
           (!md.look || make_look(v)) && (!md.glasses || make_glass(v));
}

/* A view for each screen, and the shadows' pictures, for the back buffer's size. */
static BOOL make_views(void)
{
    UINT i, side, wide = 0;
    BOOL ok = TRUE;
    free_views();
    md.vw = gfx.bw;
    md.vh = gfx.bh;
    for (i = 0; i < max(gfx.parts, 1u) && ok; i++) {
        UINT x0 = 0, y0 = 0, x1 = gfx.bw, y1 = gfx.bh;
        if (gfx.parts) {
            const RECT *r = &gfx.part[i];
            x0 = (UINT)max(r->left, 0) * gfx.bw / gfx.ww, y0 = (UINT)max(r->top, 0) * gfx.bh / gfx.wh;
            x1 = min((UINT)max(r->right, 0) * gfx.bw / gfx.ww, gfx.bw);
            y1 = min((UINT)max(r->bottom, 0) * gfx.bh / gfx.wh, gfx.bh);
        }
        if (x1 > x0 && y1 > y0) {
            ok = make_view(&md.view[md.views++], x0, y0, x1 - x0, y1 - y0);
            wide = max(wide, x1 - x0);
        }
    }
    side = wide <= SMALL_VIEW ? SHADOW_SIDE_SMALL : md.moving ? SHADOW_SIDE_MOVING : SHADOW_SIDE;
    md.shadow_side = side;
    ok = ok && make_depth(&md.lamp, side, side, 1, TRUE) && make_depth(&md.under, side / 4, side / 4, 1, TRUE) &&
         (!md.glasses || (make_mipped(&md.tint, side / 8, side / 8, DXGI_FORMAT_R8G8B8A8_UNORM) &&
                          make_small(&md.pane, PANE_SIDE, PANE_SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT))) &&
         (!md.moving || (make_small(&md.above, ABOVE_SIDE, ABOVE_SIDE, DXGI_FORMAT_R16_UNORM) &&
                         make_small(&md.contact, CONTACT_SIDE, CONTACT_SIDE, DXGI_FORMAT_R16_UNORM) &&
                         make_small(&md.dark, DARK_SIDE, DARK_SIDE, DXGI_FORMAT_R16_UNORM) &&
                         make_small(&md.fall, FALL_SIDE, FALL_SIDE, DXGI_FORMAT_R16_UNORM)));
    if (!ok)
        free_views();
    return ok;
}


/* The finished view, drawn again in the chosen look, into `rtv` at its place there. */
static void draw_look(View *v, const StageConsts *c, ID3D11RenderTargetView *rtv)
{
    static const float kNone[4] = {0, 0, 0, 0};
    const LookDef *l = &kLook[md.look];
    ID3D11ShaderResourceView *in[4];
    PartConsts p;
    UINT i;
    memset(in, 0, sizeof in);
    /* The model again, for how it lies: no light, so it costs little. */
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 4, in);
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, c, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &v->seen.rtv, v->seen_z.z);
    set_view(0, 0, (float)v->w, (float)v->h);
    ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, v->seen.rtv, kNone);
    ID3D11DeviceContext_ClearDepthStencilView(gfx.ctx, v->seen_z.z, D3D11_CLEAR_DEPTH, 1, 0);
    set_model(FALSE);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_seen, NULL, 0);
    for (i = 0; i < md.nparts; i++)
        draw_part(&md.parts[i], c->place[3], AS_IT_IS);

    memset(&p, 0, sizeof p);
    p.color[0] = (float)v->w;
    p.color[1] = (float)v->h;
    p.color[2] = v->cw;
    p.color[3] = v->ch;
    p.glow[0] = (float)v->x;
    p.glow[1] = (float)v->y;
    p.glow[2] = v->h / 1080.0f;
    if (l->slanted) { /* the grid's first place, left of and above the view's corners */
        p.surf[0] = -1;
        p.surf[1] = -(float)(int)(v->w * SLANT_Y / v->ch) - 2;
    }
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.part, 0, NULL, &p, 0, 0);
    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, NULL);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, gfx.vs, NULL, 0);
    ID3D11DeviceContext_RSSetState(gfx.ctx, NULL);
    in[0] = v->pic;
    in[1] = v->seen.s;
    if (!v->first_done) {
        ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &v->first.rtv, NULL);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 4, in);
        ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_first, NULL, 0);
        set_view(0, 0, (float)v->fw, (float)v->fh);
        ID3D11DeviceContext_Draw(gfx.ctx, 3, 0);
        v->first_done = l->w <= 0;
    }
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &rtv, NULL);
    in[2] = v->first.s;
    in[3] = v->letters;
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 4, in);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_look, NULL, 0);
    set_view((float)v->x, (float)v->y, (float)v->w, (float)v->h);
    ID3D11DeviceContext_Draw(gfx.ctx, 3, 0);
    gfx_unbind();
}

/* What is drawn next lies over what is there (TRUE), or takes its place. */
static void see_through(BOOL on)
{
    static const float kNoBlend[4] = {0, 0, 0, 0};
    ID3D11DeviceContext_OMSetBlendState(gfx.ctx, on ? md.blend : NULL, kNoBlend, 0xFFFFFFFF);
    ID3D11DeviceContext_OMSetDepthStencilState(gfx.ctx, on ? md.no_write : NULL, 0);
}

/* How far away parts from..to are, or their far side; `face`: and the way they face, NULL if that doesn't matter. */
static void draw_depth(const Depth *o, const Small *face, UINT from, UINT to, float room, UINT how, BOOL clear)
{
    static const float kNone[4] = {0, 0, 0, 0};
    UINT i;
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, face != NULL, face ? (ID3D11RenderTargetView **)&face->rtv : NULL, o->z);
    if (clear)
        ID3D11DeviceContext_ClearDepthStencilView(gfx.ctx, o->z, D3D11_CLEAR_DEPTH, 1, 0);
    if (face)
        ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, face->rtv, kNone);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_seen, NULL, 0);
    for (i = from; i < to; i++)
        if (how != FAR_SIDE || (md.parts[i].flags & (MODEL_GLASS | MODEL_SOLID)) != MODEL_GLASS) /* a pane has no far side */
            draw_part(&md.parts[i], room, how);
}

/* The glass, from the view as it is without it: in a few layers, the farthest first, so that glass is seen through
   other glass. */
#define LAYERS 6
static void draw_glass(View *v, const StageConsts *c)
{
    static ID3D11ShaderResourceView *none[6];
    ID3D11ShaderResourceView *in[5];
    float room = c->place[3];
    UINT i, l, layers = min(md.glasses, (UINT)LAYERS);
    draw_depth(&v->solid, NULL, 0, md.solids, room, AS_IT_IS, TRUE);
    draw_depth(&v->solid_far, NULL, 0, md.solids, room, FAR_SIDE, TRUE);
    in[1] = v->solid.s, in[2] = v->front.s, in[3] = v->back.s, in[4] = v->back_n.s;
    for (l = 0; l < layers; l++) {
        UINT from = md.solids + md.glasses * l / layers, to = md.solids + md.glasses * (l + 1) / layers;
        draw_depth(&v->front, NULL, from, to, room, AS_IT_IS, TRUE);
        draw_depth(&v->back, &v->back_n, from, to, room, FAR_SIDE, TRUE);

        /* What stands behind it: its own other sides, see-through parts. */
        ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &v->rtv, v->z.z);
        in[0] = NULL;
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 9, 5, in);
        see_through(TRUE);
        ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_behind, NULL, 0);
        for (i = from; i < md.nparts; i = i + 1 == to ? md.solids + md.glasses : i + 1)
            draw_part(&md.parts[i], room, BEHIND_GLASS);
        see_through(FALSE);
        gfx_unbind();
        if (v->samples > 1)
            ID3D11DeviceContext_ResolveSubresource(gfx.ctx, (ID3D11Resource *)v->behind, 0, (ID3D11Resource *)v->col, 0,
                                                   DXGI_FORMAT_B8G8R8A8_UNORM);
        else
            ID3D11DeviceContext_CopySubresourceRegion(gfx.ctx, (ID3D11Resource *)v->behind, 0, 0, 0, 0,
                                                      (ID3D11Resource *)v->col, 0, NULL);
        ID3D11DeviceContext_GenerateMips(gfx.ctx, v->behind_s);

        in[0] = v->behind_s;
        ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &v->rtv, v->z.z);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 9, 5, in);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 16, 1, &v->solid_far.s);
        ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_glass, NULL, 0);
        for (i = to; i-- > from;) /* the nearest first: what it hides isn't worked out */
            draw_part(&md.parts[i], room, AS_IT_IS);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 8, 6, none);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 16, 1, none);
        if (l + 1 < layers) { /* the next layer's light may meet this one */
            draw_depth(&v->solid, NULL, from, to, room, AS_IT_IS, FALSE);
            draw_depth(&v->solid_far, NULL, from, to, room, FAR_SIDE, FALSE);
        }
    }
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &v->rtv, v->z.z);
}

/* Another room, from its pictures. */
static void draw_place(const View *v, const StageConsts *c)
{
    BOOL empty = v->kept_t && !v->room_done; /* the room without the model */
    ID3D11ShaderResourceView *in[3], *more[2];
    more[0] = empty ? NULL : v->mirror.s;
    more[1] = empty ? NULL : md.cover.s;
    in[0] = v->room.rest, in[1] = v->room.sun, in[2] = v->room.far_;
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, c, 0, 0);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 18, 3, in);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 24, 2, more);
    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, NULL);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, gfx.vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_place, NULL, 0);
    ID3D11DeviceContext_RSSetState(gfx.ctx, NULL);
    ID3D11DeviceContext_Draw(gfx.ctx, 3, 0);
}

/* The model as water shows it: upside down, and from below. Its left is right too, so that its sides stay the right way out. */
static void draw_mirror(View *v, const StageConsts *c)
{
    static const float kNone[4] = {0, 0, 0, 0};
    static StageConsts one;
    float h = c->around[2];
    UINT i;
    one = *c;
    for (i = 0; i < 4; i++) {
        one.view[12 + i] += 2 * h * one.view[4 + i];
        one.view[4 + i] = -one.view[4 + i];
    }
    for (i = 0; i < 4; i++)
        one.view[i * 4] = -one.view[i * 4];
    one.eye[1] = 2 * h - one.eye[1];
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, &one, 0, 0);
    set_view(0, 0, (float)v->aw, (float)v->ah);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, &v->mirror.rtv, v->mirror_z.z);
    ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, v->mirror.rtv, kNone);
    ID3D11DeviceContext_ClearDepthStencilView(gfx.ctx, v->mirror_z.z, D3D11_CLEAR_DEPTH, 1, 0);
    set_model(FALSE);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps, NULL, 0);
    for (i = 0; i < md.solids; i++)
        draw_part(&md.parts[i], c->place[3], AS_IT_IS);
    if (i < md.nparts) { /* of glass only what it throws back */
        see_through(TRUE);
        ID3D11DeviceContext_OMSetBlendState(gfx.ctx, md.over, kNone, 0xFFFFFFFF);
        for (; i < md.nparts; i++)
            draw_part(&md.parts[i], c->place[3], BEHIND_GLASS);
        see_through(FALSE);
    }
}

/* The room around it. Its own units are the stage's, and it stands still. */
static void draw_room(const View *v, const StageConsts *c)
{
    static StageConsts room;
    if (room_of()) {
        draw_place(v, c);
        return;
    }
    room = *c;
    memset(room.place, 0, sizeof room.place);
    memset(room.turn, 0, sizeof room.turn);
    room.place[3] = room.turn[0][0] = room.turn[1][1] = room.turn[2][2] = 1;
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, &room, 0, 0);
    set_mesh(md.room_verts, md.room_index);
    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, md.layout);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, md.vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps_room, NULL, 0);
    ID3D11DeviceContext_RSSetState(gfx.ctx, md.one_side);
    ID3D11DeviceContext_DrawIndexed(gfx.ctx, ROOM_RINGS * ROOM_STEPS * 6, 0, 0);
}

/* The shadows' pictures, for what draws the room. */
static void set_shadows(void)
{
    ID3D11ShaderResourceView *maps[3];
    maps[0] = md.lamp.s;
    maps[1] = md.under.s;
    maps[2] = md.contact.s;
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 5, 3, maps);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 14, 1, &md.pane.s);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 17, 1, &md.fall.s);
    maps[0] = room_around();
    maps[1] = room_blurred();
    maps[2] = md.sunny;
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 21, 3, maps);
}

/* The pictures of another room, if they aren't there yet or are of something else. It takes a moment: the empty room
   doesn't change, so this isn't done for every frame. */
static BOOL make_room_view(View *v, const StageConsts *c)
{
    RoomState st;
    int nr = md.set.v[POSE_ROOM];
    float r = SUNNY * max(md.set.v[POSE_SCALE] / 100.0f, 1.0f);
    const RoomDef *rd = room_of();
    if (!rd)
        return TRUE;
    if (!room_open(nr - 1))
        return FALSE;
    if (!md.sunny || md.sunny_nr != nr || md.sunny_scale != md.set.v[POSE_SCALE]) {
        float mid[3], x[3], y[3];
        UINT i;
        for (i = 0; i < 3; i++) {
            mid[i] = rd->base[i] + (i == 1 ? md.set.v[POSE_SCALE] / 100.0f : 0);
            x[i] = c->sunny_x[i] * 2 * r * r;
            y[i] = c->sunny_y[i] * -2 * r * r;
        }
        if (!room_sun(&md.sunny, mid, x, y))
            return FALSE;
        md.sunny_nr = nr;
        md.sunny_scale = md.set.v[POSE_SCALE];
    }
    if (v->room_nr != nr || v->room_x != md.set.v[POSE_X] || v->room_y != md.set.v[POSE_Y])
        room_view_free(&v->room);
    else if (v->room.rest && !v->room.mark)
        return TRUE;
    v->room_nr = nr;
    v->room_x = md.set.v[POSE_X];
    v->room_y = md.set.v[POSE_Y];
    st = room_view(&v->room, v->w, v->h, &c->rays, !source_patient ? ROOM_ALL : source_early ? ROOM_EARLY : ROOM_PIECES);
    if (st == ROOM_FAILED)
        return FALSE;
    if (st == ROOM_WAIT && !v->room.rest) {
        md.waiting = TRUE;
        return FALSE;
    }
    if (v->room.mark)
        md.rough = TRUE;
    if (st == ROOM_WAIT)
        return TRUE;
    md.anew = TRUE;
    v->room_done = FALSE;
    if (c->around[2] > -90 && !v->mirror.s)
        return make_small(&v->mirror, v->aw, v->ah, DXGI_FORMAT_R8G8B8A8_UNORM) && make_depth(&v->mirror_z, v->aw, v->ah, 1, FALSE);
    return TRUE;
}

/* The other rooms, on every screen, before anything is drawn. FALSE: the card can't, or not yet (md.waiting). */
static BOOL make_rooms(void)
{
    static StageConsts c;
    float look_to[2];
    UINT i, round;
    md.waiting = md.rough = md.anew = FALSE;
    for (round = 0; round < 2 && room_of(); round++) { /* first those that have nothing to show yet, before others get finer */
        for (i = 0; i < md.views; i++) {
            if (round ? md.rough && md.view[i].room.mark : md.view[i].room.rest != NULL)
                continue; /* finer one after the other: each is given as much as the card does between two calls */
            looks_at(&md.view[i], look_to);
            set_stage(&c, &md.view[i], md.spun, look_to);
            if (!make_room_view(&md.view[i], &c))
                return FALSE;
        }
    }
    return TRUE;
}

/* The empty room, once, into the view's kept picture: with shadow pictures that nothing is in. */
static void keep_room(View *v, const StageConsts *c)
{
    static const float kOne[4] = {1, 1, 1, 1};
    static ID3D11ShaderResourceView *none[3];
    ID3D11DeviceContext_ClearDepthStencilView(gfx.ctx, md.lamp.z, D3D11_CLEAR_DEPTH, 1, 0);
    ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, md.contact.rtv, kOne);
    ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, md.fall.rtv, kOne);
    if (md.glasses)
        ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, md.pane.rtv, kOne);
    set_view(0, 0, (float)v->w, (float)v->h);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, (ID3D11RenderTargetView **)&v->kept.rtv, NULL);
    set_shadows();
    draw_room(v, c);
    gfx_unbind();
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 5, 3, none);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 14, 1, none);
    ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 17, 1, none);
    v->room_done = TRUE;
}

/* A picture of w x h into another, at x, y there. */
static void put(ID3D11Texture2D *to, UINT x, UINT y, ID3D11Texture2D *from, UINT w, UINT h)
{
    D3D11_BOX box;
    box.left = box.top = box.front = 0;
    box.right = w;
    box.bottom = h;
    box.back = 1;
    ID3D11DeviceContext_CopySubresourceRegion(gfx.ctx, (ID3D11Resource *)to, 0, x, y, 0, (ID3D11Resource *)from, 0, &box);
}

/* One screen's view, into `to` (and its `rtv`) at its place there. */
static void draw_view(View *v, const StageConsts *all, ID3D11Texture2D *to, ID3D11RenderTargetView *rtv)
{
    static const float kBlack[4] = {0, 0, 0, 1};
    static StageConsts near_;
    const StageConsts *c = &near_;
    ID3D11Texture2D *done = v->samples > 1 ? v->flat : v->col;
    UINT i;
    near_ = *all;
    only_area(&near_, v);
    set_shadows();
    if (v->mirror.rtv && c->around[2] > -90 && room_of())
        draw_mirror(v, c);
    set_model(FALSE);
    ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, c, 0, 0);
    set_view(0, 0, (float)v->aw, (float)v->ah);
    ID3D11DeviceContext_OMSetRenderTargets(gfx.ctx, 1, (ID3D11RenderTargetView **)&v->rtv, v->z.z);
    ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, v->rtv, kBlack);
    ID3D11DeviceContext_ClearDepthStencilView(gfx.ctx, v->z.z, D3D11_CLEAR_DEPTH, 1, 0);
    set_shadows();
    ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps, NULL, 0);
    for (i = 0; i < md.solids; i++)
        draw_part(&md.parts[i], c->place[3], AS_IT_IS);

    draw_room(v, c);

    if (i < md.nparts) {
        ID3D11DeviceContext_UpdateSubresource(gfx.ctx, (ID3D11Resource *)md.stage, 0, NULL, c, 0, 0);
        set_model(FALSE);
        if (md.glasses)
            draw_glass(v, c);
        ID3D11DeviceContext_PSSetShader(gfx.ctx, md.ps, NULL, 0);
        see_through(TRUE);
        for (i += md.glasses; i < md.nparts; i++)
            draw_part(&md.parts[i], c->place[3], AS_IT_IS);
        see_through(FALSE);
    }
    gfx_unbind();
    if (v->samples > 1)
        ID3D11DeviceContext_ResolveSubresource(gfx.ctx, (ID3D11Resource *)v->flat, 0, (ID3D11Resource *)v->col, 0,
                                               DXGI_FORMAT_B8G8R8A8_UNORM);
    if (v->kept_t) {
        put(v->kept_t, v->ax, v->ay, done, v->aw, v->ah);
        done = v->kept_t;
    }
    if (md.look)
        draw_look(v, all, rtv);
    else
        put(to, v->x, v->y, done, v->w, v->h);
}

/* The model as it is at a moment, on every screen, into `to` (as large as the
   back buffer). FALSE: the card can't. */
static BOOL draw_model(ID3D11Texture2D *to, ID3D11RenderTargetView *rtv, double time)
{
    static StageConsts c;
    static ID3D11ShaderResourceView *none[9];
    ID3D11Buffer *cbs[2];
    float look_to[2];
    UINT i, stride = 0, at = 0;
    if (!md.views && !make_views())
        return FALSE;
    if (!make_rooms())
        return FALSE;
    if (md.bones) {
        pose_now(time);
        if (!refresh(md.pose, md.now, (SIZE_T)md.bones * sizeof(ModelBone)) ||
            (md.shapes && !refresh(md.uses, md.use, (SIZE_T)md.shapes * sizeof(ShapeUse))))
            return FALSE;
        md.shape_set = TRUE; /* not known */
    }
    cbs[0] = md.stage;
    cbs[1] = md.part;
    ID3D11DeviceContext_VSSetConstantBuffers(gfx.ctx, 1, 2, cbs);
    ID3D11DeviceContext_PSSetConstantBuffers(gfx.ctx, 1, 2, cbs);
    ID3D11DeviceContext_PSSetSamplers(gfx.ctx, 1, 3, md.samp);
    for (i = 0; i < md.views; i++) {
        View *v = &md.view[i];
        BOOL keep = v->kept_t && !v->room_done;
        looks_at(v, look_to);
        set_stage(&c, v, md.spun, look_to);
        if (keep)
            keep_room(v, &c);
        if (keep && v->room.rest && !room_part(&v->room, v->ax, v->ay, v->aw, v->ah)) /* the rest never changes */
            return FALSE;
    }
    for (i = 0; i < md.views; i++) {
        looks_at(&md.view[i], look_to);
        set_stage(&c, &md.view[i], md.spun, look_to);
        c.eye[3] = md.look ? 1.0f : 0.0f;
        if (!i || md.set.v[POSE_MOVE] == MOVE_MOUSE) { /* the lamp sees the same on every screen, unless it looks at the pointer */
            BOOL cover = md.veils && room_of();
            draw_shadow(&md.lamp, md.shadow_side, &c, c.light, md.veils && !cover);
            draw_shadow(&md.under, md.shadow_side / 4, &c, c.under, md.veils != 0);
            if (cover && !draw_cover(&c))
                return FALSE;
            if (md.glasses)
                draw_pane(&c);
            if (md.moving)
                draw_floor_shadows(&c);
        }
        sort_parts(&c);
        draw_view(&md.view[i], &c, to, rtv);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 1, 7, none);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 14, 1, none);
        ID3D11DeviceContext_PSSetShaderResources(gfx.ctx, 17, 9, none);
    }

    /* Back to what the rest of livewall draws with (gfx_init). */
    ID3D11DeviceContext_VSSetShaderResources(gfx.ctx, 0, 3, none);
    ID3D11DeviceContext_RSSetState(gfx.ctx, NULL);
    ID3D11DeviceContext_IASetInputLayout(gfx.ctx, NULL);
    set_mesh(NULL, NULL);
    cbs[0] = cbs[1] = NULL;
    ID3D11DeviceContext_VSSetConstantBuffers(gfx.ctx, 3, 1, cbs);
    ID3D11DeviceContext_IASetVertexBuffers(gfx.ctx, 1, 1, cbs, &stride, &at);
    ID3D11DeviceContext_VSSetConstantBuffers(gfx.ctx, 1, 2, cbs);
    ID3D11DeviceContext_PSSetConstantBuffers(gfx.ctx, 1, 2, cbs);
    ID3D11DeviceContext_VSSetShader(gfx.ctx, gfx.vs, NULL, 0);
    return TRUE;
}

/* The average of AVERAGE pictures, each moved by a part of a pixel, into `to` (md.pic shows it). */
#define AVERAGE 16
static BOOL draw_many(ID3D11Texture2D *to, ID3D11RenderTargetView *rtv)
{
    static const float kNone[4] = {0, 0, 0, 0};
    ID3D11RenderTargetView *was = gfx.rtv;
    Small sum = {NULL, NULL};
    FrameConsts c;
    UINT i;
    BOOL ok = make_small(&sum, gfx.bw, gfx.bh, DXGI_FORMAT_R16G16B16A16_FLOAT);
    memset(&c, 0, sizeof c);
    c.res[0] = (float)gfx.bw;
    c.res[1] = (float)gfx.bh;
    c.fit[0] = c.fit[1] = 1;
    c.dim = 1 - 1.0f / AVERAGE; /* each one's share; not as a blend factor, which the driver in WSL takes for 0 */
    if (ok)
        ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, sum.rtv, kNone);
    for (i = 0; i < AVERAGE && ok; i++) { /* 4 x 4, each row and column a little further: no two on one line */
        md.nudge[0] = ((i & 3) + ((i >> 2) + 0.5f) / 4) / 4 - 0.5f;
        md.nudge[1] = ((i >> 2) + ((i & 3) + 0.5f) / 4) / 4 - 0.5f;
        md.picture = i + 1;
        ok = draw_model(to, rtv, 0);
        gfx.rtv = sum.rtv;
        ID3D11DeviceContext_OMSetBlendState(gfx.ctx, md.add, kNone, 0xFFFFFFFF);
        gfx_draw(md.blit, md.pic, &c);
        ID3D11DeviceContext_OMSetBlendState(gfx.ctx, NULL, kNone, 0xFFFFFFFF);
        gfx.rtv = was;
        gfx_unbind();
        ID3D11DeviceContext_Flush(gfx.ctx); /* in pieces, so that the desktop can draw in between */
    }
    md.nudge[0] = md.nudge[1] = 0;
    md.picture = 0;
    c.dim = 0;
    if (ok) {
        gfx.rtv = rtv;
        gfx_draw(md.blit, sum.s, &c);
        gfx.rtv = was;
    }
    gfx_unbind();
    free_small(&sum);
    return ok;
}

/* The finished picture for the back buffer's size, a view for each screen. */
static BOOL make_picture(void)
{
    static const float kBlack[4] = {0, 0, 0, 1};
    D3D11_TEXTURE2D_DESC d;
    ID3D11Texture2D *t = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    BOOL ok, rough;
    if (!md.loaded && !load())
        return FALSE;
    if (md.views && (md.vw != gfx.bw || md.vh != gfx.bh)) /* the screen changed while its room was being drawn */
        free_views();
    if ((md.views || make_views()) && !make_rooms() && md.waiting)
        return FALSE;
    rough = md.rough;
    if (rough && !md.anew) { /* nothing new to show yet */
        md.waiting = TRUE;
        return FALSE;
    }
    RELEASE(md.pic);
    memset(&d, 0, sizeof d);
    d.Width = gfx.bw;
    d.Height = gfx.bh;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, NULL, &t)) &&
         SUCCEEDED(ID3D11Device_CreateRenderTargetView(gfx.dev, (ID3D11Resource *)t, NULL, &rtv));
    if (ok) {
        ID3D11DeviceContext_ClearRenderTargetView(gfx.ctx, rtv, kBlack);
        ok = SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)t, NULL, &md.pic)) &&
             (one_by_one() && !rough ? draw_many(t, rtv) : draw_model(t, rtv, 0));
    }
    if (!ok)
        RELEASE(md.pic);
    RELEASE(rtv);
    RELEASE(t);
    if (ok && rough) { /* a better one follows */
        md.waiting = TRUE;
        return TRUE;
    }
    unload(); /* it is all in the picture now */
    gfx_give_back();
    md.pw = gfx.bw;
    md.ph = gfx.bh;
    if (!ok)
        log_line(L"model: the graphics card could not draw it at %ux%u", gfx.bw, gfx.bh);
    return ok;
}

/* ---- the source ------------------------------------------------------------ */

static void md_close(void)
{
    unload();
    RELEASE(md.pic);
    RELEASE(md.blit);
    memset(&md, 0, sizeof md);
}

static BOOL md_open(const WCHAR *path, SourceInfo *info)
{
    memset(&md, 0, sizeof md);
    str_copy(md.path, path, MAX_PATH);
    md.look = source_look < LOOKS ? source_look : LOOK_STUDIO;
    md.blit = picture_shader();
    if (!md.blit || !load()) {
        md_close();
        return FALSE;
    }
    md.set = source_pose;
    md.last = -1;
    md.live = source_live;
    md.moving = md.set.v[POSE_MOVE] != MOVE_STATIC || md.bones || md.live;
    info->animated = md.moving;
    info->moves = md.bones != 0;
    info->interactive = md.set.v[POSE_MOVE] == MOVE_MOUSE;
    info->full_res = !md.moving; /* drawn once, so always as sharp as the screen */
    return TRUE;
}

/* The setting changed (engine.c, model_anew): a moving one just goes on. */
static void md_again(void)
{
    if (!md.live && memcmp(&md.set, &source_pose, sizeof md.set))
        free_views(); /* another part of the view changes now, or another room is around it */
    md.set = source_pose;
}

/* On to this frame's moment. FALSE: it stands as it did, and there is nothing to draw. */
static BOOL step(const FrameInfo *f)
{
    BOOL first = md.last < 0, new = first || md.bones;
    double dt = first ? 0 : (f->time - md.last) / (source_speed > 0 ? source_speed : 1); /* Speed is for its own animation */
    md.last = f->time;
    dt = dt < 0 ? 0 : dt;
    if (md.set.v[POSE_MOVE] != MOVE_SPIN && md.spun != 0) { /* it stood turned somewhere on the way around */
        md.spun = 0;
        new = TRUE;
    }
    if (md.set.v[POSE_MOVE] == MOVE_SPIN && md.set.v[POSE_SPEED] && dt > 0) {
        double x = md.spun + dt / TURN_S * md.set.v[POSE_SPEED] / 100.0;
        x -= (double)(LONGLONG)x;
        md.spun = (float)(x < 0 ? x + 1 : x);
        new = TRUE;
    }
    /* The pointer, also while it is over a program's window. The screen saver has none, and leaves all of it 0. */
    if (md.set.v[POSE_MOVE] == MOVE_MOUSE && (f->mouse_on > 0 || f->mouse[0] != 0 || f->mouse[1] != 0)) {
        float k = md.looks ? (float)(dt / (dt + MOUSE_S)) : 1, x = f->mouse[0] - md.at[0], y = f->mouse[1] - md.at[1];
        if (!md.looks || x > 0.5f || x < -0.5f || y > 0.5f || y < -0.5f) {
            md.at[0] += x * k;
            md.at[1] += y * k;
            md.looks = new = TRUE;
        }
    }
    return new;
}

static BOOL md_waiting(void) { return md.waiting || md.rough; }

static BOOL md_draw(const FrameInfo *f, BOOL force)
{
    FrameConsts c;
    if (!gfx.rtv || !md.blit)
        return FALSE;
    if (md.moving) {
        if (!step(f) && !force && !md.waiting && md.pw == gfx.bw && md.ph == gfx.bh &&
            (!md.rough || !make_rooms() || !md.anew)) /* the model stands still: only when its room got finer */
            return FALSE;
        if (md.pw != gfx.bw || md.ph != gfx.bh) {
            free_views();
            md.broken = FALSE; /* it may be able to at this size */
        }
        if (gfx.parts)
            gfx_clear(); /* what lies between screens of different sizes */
        md.pw = gfx.bw;
        md.ph = gfx.bh;
        if (!md.broken && !draw_model(gfx.backbuf, gfx.rtv, f->time)) {
            if (md.waiting)
                return FALSE;
            md.broken = TRUE;
            log_line(L"model: the graphics card could not draw it at %ux%u", gfx.bw, gfx.bh);
        }
        return !md.broken;
    }
    if (md.pw != gfx.bw || md.ph != gfx.bh) { /* the first time, or another screen size */
        if (!md.rough)
            RELEASE(md.pic);
        if (!make_picture() && md.waiting)
            return FALSE;
        force = TRUE;
    }
    if (!force || !md.pic)
        return FALSE;
    gfx_consts(&c, f);
    c.fit[2] = c.fit[3] = 0;
    gfx_draw(md.blit, md.pic, &c);
    return TRUE;
}

/* It could be read, but not drawn. */
static BOOL md_failed(void) { return md.moving ? md.broken : md.pw && !md.pic; }

/* A long pause: what it is drawn into goes. The next frame makes it again. */
static void md_park(BOOL park)
{
    if (park && md.moving) {
        free_views();
        gfx_give_back();
    }
}

const Source src_model = {md_open, md_close, md_draw, NULL, md_failed, md_park, md_again, NULL, NULL, NULL, md_waiting};
