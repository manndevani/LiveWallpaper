/* rooms.h - the scenes a 3D model can stand in: what both the program (src_model.c) and its shaders (rooms.hlsl) need
 * to know. Read by the C compiler and by fxc, so only #defines of plain numbers.
 * In a room's own units: the floor is y = 0, a model is 2 units large.
 *   EYE, AT   where the eye is, and what it looks at      ZOOM  1 / tangent of half the view's height
 *   SUN       towards the light                           SOFT  how wide it is (radians): how soft shadows are
 *   BEAM      its colour                                  BASE  where the model stands
 *   FITS      how far a model may reach to each side; how far behind it the wall is; how high the ground around it is */
#ifndef ROOMS_H /* fxc doesn't know #pragma once */
#define ROOMS_H
#define ROOMS 12
#define ROOM_WATER 8 /* the one with a pool, which shows the model upside down */

#define ROOM0_EYE -0.90, 1.50, 7.40      /* Window light */
#define ROOM0_AT -1.05, 1.35, 0.0
#define ROOM0_ZOOM 2.95
#define ROOM0_SUN -1.0, 0.62, 0.75
#define ROOM0_SOFT 0.022
#define ROOM0_BEAM 2.6, 2.4, 2.1
#define ROOM0_BASE 0.0, 0.0, 0.0
#define ROOM0_FITS 1.15, 1.1, 0.00

#define ROOM1_EYE -0.80, 1.95, 8.20      /* Dark corner */
#define ROOM1_AT -0.75, 1.55, 0.0
#define ROOM1_ZOOM 2.85
#define ROOM1_SUN -1.0, 0.95, 0.62
#define ROOM1_SOFT 0.008
#define ROOM1_BEAM 4.0, 3.5, 2.9
#define ROOM1_BASE 0.0, 0.8, 0.0
#define ROOM1_FITS 0.66, 2.0, -0.80

#define ROOM2_EYE -1.40, 1.80, 7.20      /* Shelf */
#define ROOM2_AT -0.85, 0.95, 0.0
#define ROOM2_ZOOM 2.95
#define ROOM2_SUN -1.0, 0.80, 0.95
#define ROOM2_SOFT 0.016
#define ROOM2_BEAM 2.0, 1.93, 1.8
#define ROOM2_BASE 0.35, 0.0, 0.0
#define ROOM2_FITS 0.5, 1.0, -4.00

#define ROOM3_EYE -0.85, 1.25, 7.00      /* Clay */
#define ROOM3_AT -1.0, 1.1, 0.0
#define ROOM3_ZOOM 2.7
#define ROOM3_SUN 1.0, 0.75, 0.70
#define ROOM3_SOFT 0.06
#define ROOM3_BEAM 1.9, 1.6, 1.3
#define ROOM3_BASE 0.0, 0.0, 0.0
#define ROOM3_FITS 1, 1.3, -4.00

#define ROOM4_EYE -0.90, 1.55, 7.20      /* Blinds */
#define ROOM4_AT -1.05, 1.25, 0.0
#define ROOM4_ZOOM 2.85
#define ROOM4_SUN -1.0, 0.55, 0.80
#define ROOM4_SOFT 0.012
#define ROOM4_BEAM 3.4, 2.7, 1.8
#define ROOM4_BASE 0.0, 0.0, 0.0
#define ROOM4_FITS 1.15, 1.1, 0.00

#define ROOM5_EYE -0.90, 1.55, 7.20      /* Leaves */
#define ROOM5_AT -1.05, 1.25, 0.0
#define ROOM5_ZOOM 2.85
#define ROOM5_SUN -1.0, 0.62, 0.72
#define ROOM5_SOFT 0.0075
#define ROOM5_BEAM 2.7, 2.5, 2.0
#define ROOM5_BASE 0.0, 0.0, 0.0
#define ROOM5_FITS 1.15, 1.1, 0.00

#define ROOM6_EYE -0.60, 2.10, 8.40      /* Podium */
#define ROOM6_AT -0.85, 1.5, 0.0
#define ROOM6_ZOOM 2.75
#define ROOM6_SUN -0.8, 1.0, 0.8
#define ROOM6_SOFT 0.02
#define ROOM6_BEAM 1.45, 1.3, 1.2
#define ROOM6_BASE 0.0, 0.66, 0.0
#define ROOM6_FITS 0.86, 3.0, -0.66

#define ROOM7_EYE -1.30, 1.70, 8.60      /* Arch */
#define ROOM7_AT -0.95, 1.4, 0.0
#define ROOM7_ZOOM 2.8
#define ROOM7_SUN -0.62, 0.62, -0.90
#define ROOM7_SOFT 0.014
#define ROOM7_BEAM 5.2, 3.7, 2.3
#define ROOM7_BASE 0.25, 0.0, 0.6
#define ROOM7_FITS 1, 2.1, 0.00

#define ROOM8_EYE -0.75, 1.40, 8.60      /* Water */
#define ROOM8_AT -0.9, 1.05, 0.0
#define ROOM8_ZOOM 2.9
#define ROOM8_SUN -1.0, 0.60, 0.70
#define ROOM8_SOFT 0.015
#define ROOM8_BEAM 2.5, 2.2, 2.0
#define ROOM8_BASE 0.0, 0.12, 0.0
#define ROOM8_FITS 0.8, 3.2, -0.12

#define ROOM9_EYE -0.95, 1.60, 8.40      /* Sand */
#define ROOM9_AT -1.05, 1.2, 0.0
#define ROOM9_ZOOM 2.7
#define ROOM9_SUN -1.0, 0.33, -0.10
#define ROOM9_SOFT 0.012
#define ROOM9_BEAM 4.2, 2.5, 1.35
#define ROOM9_BASE 0.0, -0.03, 0.0
#define ROOM9_FITS 1.2, 14.0, -0.60

#define ROOM10_EYE -1.50, 1.90, 9.40     /* Gallery */
#define ROOM10_AT -0.95, 1.75, 0.0
#define ROOM10_ZOOM 2.6
#define ROOM10_SUN -0.28, 1.0, 0.12
#define ROOM10_SOFT 0.02
#define ROOM10_BEAM 4.4, 4.3, 4.1
#define ROOM10_BASE 0.0, 0.95, 0.0
#define ROOM10_FITS 0.47, 4.0, -0.95

#define ROOM11_EYE -0.90, 1.50, 7.40     /* Sunset lamp */
#define ROOM11_AT -1.05, 1.35, 0.0
#define ROOM11_ZOOM 2.9
#define ROOM11_SUN 0.55, 0.32, 1.0
#define ROOM11_SOFT 0.012
#define ROOM11_BEAM 2.7, 2.7, 2.7
#define ROOM11_BASE 0.0, 0.0, 0.0
#define ROOM11_FITS 1.15, 1.3, 0.00
#endif
