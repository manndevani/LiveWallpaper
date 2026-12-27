/* gfx.h - the Direct3D 11 device, the swap chain on our wallpaper window,
 * and the one fullscreen-triangle draw everything uses. C only. */
#pragma once
#include "common.h"
#include "config.h"
#include <d3d11.h>
#include <dxgi1_2.h>

#define PERIOD_S 120.0 /* built-in shaders loop seamlessly every PERIOD_S seconds */

/* What a source needs to know to draw one frame. */
typedef struct {
    double time;        /* seconds of animation (only advances while running) */
    float phase;        /* 0..2pi, loops every PERIOD_S */
    float mouse[2];     /* cursor, back-buffer pixels */
    float click[2];     /* last click on the desktop, back-buffer pixels */
    float click_age;    /* seconds since that click (large when none) */
    float mouse_on;     /* 1 while the cursor is over the desktop */
    BOOL held;          /* the left button was pressed on the desktop and is still down */
} FrameInfo;

/* Mirrors cbuffer Frame in src/shaders/common.hlsli (64 bytes). */
typedef struct {
    float res[2], phase, time;
    float mouse[2], click[2];
    float click_age, mouse_on, dim, breath;
    float fit[4];
} FrameConsts;

typedef struct {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGIFactory2 *fac;
    IDXGISwapChain1 *sc;
    ID3D11Texture2D *backbuf;
    ID3D11RenderTargetView *rtv;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps_dim;
    ID3D11PixelShader *ps_fade;
    ID3D11ShaderResourceView *fade; /* the last frame before a change, while it fades out (gfx_fade_*) */
    ID3D11BlendState *blend;
    ID3D11Buffer *cb;
    ID3D11SamplerState *samp;
    UINT ww, wh;     /* window size */
    UINT bw, bh;     /* back buffer size */
    UINT scale;
    RECT part[SCREEN_MAX]; /* the screens in the window, if it spans more than one (gfx_screens) */
    UINT parts;            /* 0: just one */
    UINT fix_w, fix_h; /* back buffer size a source asked for (gfx_content_size), 0 = none */
    BOOL dimmed;       /* this frame was drawn with source_dim applied: gfx_dim has nothing to do */
    UINT ease;       /* extra resolution divider from the speed guard (0 or 1 = none) */
    double gpu_sum;  /* GPU seconds of the frames timed since the engine last reset it */
    UINT gpu_n;      /* how many frames that is */
    int card;        /* the Card asked for */
    LUID luid;       /* the one that draws */
    BOOL software;   /* no usable GPU driver: Direct3D's CPU renderer (WARP) */
} Gfx;

extern Gfx gfx;
extern Fit source_fit;     /* how images and video fill the screen */
extern float source_dim;    /* brightness: 0 as is .. 1 black; shaders and images apply it as they draw */
extern float source_speed; /* playback speed, 1 = normal */
extern UINT source_fps;    /* the frame cap: videos show at most this many frames a second */
extern UINT source_breath; /* Halo's rhythm: config.h, Breath */

extern BOOL source_ultra;   /* [scene] ultra, sound and media: only scenes look */
extern BOOL source_sound;
extern BOOL source_media;
extern BOOL source_aloud;   /* the wallpaper's own sound is heard (config.h, own_sound) */
extern BOOL source_turn;    /* a 3D model turns around slowly (config.h, model_turn) */
extern UINT source_look;    /* how it is drawn: config.h, Look */
extern UINT source_w, source_h; /* the area it is opened for; 0: the picture there is now (previews) */

float phase_at(double t);
float breath_at(double t, UINT rhythm); /* 0..1, breathed out .. in, t seconds into it */

/* Which graphics card draws. */
typedef enum {
    CARD_SCREEN, /* the one the main screen hangs on */
    CARD_SAVING, /* the one that needs the least power ("Use power-saving graphics") */
    CARD_FAST    /* the fastest: for a scene that is too slow on the others */
} Card;
BOOL gfx_init(Card card);
BOOL gfx_has_faster(void); /* another card than the one that draws is the PC's fastest */
BOOL gfx_faster_than(const LUID *card);
void gfx_early(Card card); /* gets a card ready in the background, for the next gfx_init */
void gfx_early_drop(void);
void gfx_early_end(void);
void gfx_free(void);
BOOL gfx_attach(HWND wnd, UINT w, UINT h, UINT scale);
void gfx_detach(void);
BOOL gfx_resize(UINT w, UINT h, UINT scale);
BOOL gfx_content_size(UINT cw, UINT ch); /* see gfx.c */
void gfx_content(UINT cw, UINT ch, UINT *fw, UINT *fh); /* the size that would give; 0: the window's */
void gfx_screens(HWND wnd); /* which screens wnd covers (NULL: the whole desktop), for gfx.part */

void gfx_consts(FrameConsts *c, const FrameInfo *f);
void gfx_fit(UINT cw, UINT ch, Fit fit, float out[4]);
void gfx_draw(ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, const FrameConsts *c);
void gfx_draw_in(ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, const FrameConsts *c, float x, float y,
                 float w, float h); /* only this part of the back buffer */
void gfx_dim(float amount); /* darken the frame: 0 none, 1 black */
void gfx_clear(void);
BOOL gfx_card(Card card, LUID *out); /* which graphics card that would be */
BOOL gfx_adapter(LUID *out); /* which graphics card this is: a helper must use the same one to share a picture */
/* The fade between two wallpapers: save copies the frame just drawn (call
   it before present; the swap chain discards the back buffer after), draw
   lays it over the new frame at opacity 0..1, free lets it go. */
BOOL gfx_fade_save(void);
void gfx_fade_draw(float opacity);
void gfx_fade_free(void);
/* The saved frame as plain pixels, and back: it moves to another graphics card that way. The caller frees them. */
BYTE *gfx_fade_lift(UINT *w, UINT *h);
void gfx_fade_put(const BYTE *px, UINT w, UINT h);
void gfx_unbind(void);
/* After a lot of drawing memory was released and nothing more will be drawn:
   the driver gives it back now, not after frames that never come. Waits for
   the card, so not for every frame. */
void gfx_give_back(void);
HRESULT gfx_present(void);

/* GPU time of one frame: call begin before drawing and end after it (before
   present). Results arrive a few frames later in gpu_sum / gpu_n; nothing
   waits for the GPU. Frames are skipped while the GPU is behind. */
void gfx_time_begin(void);
void gfx_time_end(void);
