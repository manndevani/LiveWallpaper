/* room.h - the scenes a 3D model can stand in (rooms.h, docs/STAGE.md). A room is worked out once, into three
 * pictures the size of the view; src_model.c puts the model and its shadows into them (ps_place, stage.hlsl). */
#pragma once
#include "common.h"
#include "gfx.h"

typedef struct {
    float eye[3], at[3], zoom, sun[3], soft, beam[3], base[3];
    float fits[3]; /* half as wide as a model may be, the wall behind it, the ground around it */
} RoomDef;
extern const RoomDef kRoom[];

typedef struct {
    float ray[4], ray_x[4], ray_y[4]; /* a pixel of the view -> the way the eye looks through it */
} RoomRays;

/* What a view needs of its room: all of it, or the part a, b, w, h of it (room_part). */
typedef struct {
    ID3D11ShaderResourceView *rest, *sun, *far_; /* roots of light / 2: without the sun's, the sun's; and how far away */
    /* While it is being drawn: */
    ID3D11RenderTargetView *sum_to[2];
    ID3D11ShaderResourceView *sum[2];
    RoomRays rays;
    ID3D11Query *mark; /* the card has done what it was last given */
    UINT done, bite; /* strips done, and how many it gets at a time */
    LONGLONG given;  /* when it got the last ones */
} RoomView;
typedef enum { ROOM_FAILED, ROOM_WAIT, ROOM_READY } RoomState;

BOOL room_open(int nr);  /* its program and its light; TRUE too if it is open already */
void room_close(void);
/* whole: all at once. Otherwise as much as the card does between two calls: ROOM_WAIT until it is done, and rays count
   at the first call (o is empty then). */
RoomState room_view(RoomView *o, UINT w, UINT h, const RoomRays *rays, BOOL whole);
BOOL room_part(RoomView *o, UINT x, UINT y, UINT w, UINT h); /* from then on only this part of it */
void room_view_free(RoomView *o);
/* What of the sun's light comes to the model: a picture around mid, x and y its half sides. */
BOOL room_sun(ID3D11ShaderResourceView **o, const float mid[3], const float x[3], const float y[3]);
/* What the model sees all around itself: as it is, and more and more blurred (an array). */
ID3D11ShaderResourceView *room_around(void);
ID3D11ShaderResourceView *room_blurred(void);
