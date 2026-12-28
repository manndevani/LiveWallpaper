/* modelset.h - a 3D model's settings by number, for the commands and the
 * Settings window: what ../src/pose.h has, under names that lw.h doesn't have. */
#pragma once
#include <stdbool.h>
#include <stddef.h>

enum { SET_MOVE, SET_SPIN, SET_SCALE, SET_TURN, SET_TILT, SET_LEAN, SET_X, SET_Y, SET_LIGHT, SET_ROOM, SET_KEYS }; /* PoseKey */
enum { SET_STILL, SET_SPINS, SET_MOUSE }; /* SET_MOVE: Move */
enum { SET_STUDIO }; /* the look (lw.h, Look) that has rooms */

int  model_set_ok(const char *key, const char *value); /* 1: a model can be set to that; 0: not to that; -1: there is no such setting */
const char *model_set_key(int i);       /* NULL: no more; good until the next call */
void model_set_show(const char *words); /* prints every setting: its value, and what it can be */
void model_set_read(const char *words, int v[SET_KEYS]); /* model_words() as numbers; "": as every model starts */
void model_set_range(int i, int *lo, int *hi);
void model_set_value(int i, int v, char *out, size_t cap); /* as in config.ini: "30", "spin" */
