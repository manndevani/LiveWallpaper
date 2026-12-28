/* modelset.c - livewall -model: the names and limits of a 3D model's settings, from the table that both systems share
 * (../src/pose.c). Apart, as pose.h and lw.h have some names in common. */
#include "../src/pose.h"
#include "modelset.h"
#include <stdio.h>

_Static_assert((int)SET_KEYS == POSE_KEYS && (int)SET_SPIN == POSE_SPEED && (int)SET_X == POSE_X && (int)SET_ROOM == POSE_ROOM, "modelset.h");
_Static_assert((int)SET_SPINS == MOVE_SPIN && (int)SET_MOUSE == MOVE_MOUSE, "modelset.h");

const char *model_set_key(int i)
{
    static char key[32];
    if (i < 0 || i >= POSE_KEYS) return NULL;
    snprintf(key, sizeof key, "%ls", pose_key((PoseKey)i));
    return key;
}

int model_set_ok(const char *key, const char *value)
{
    int k = 0;
    WCHAR words[128];
    Pose p;
    while (k < POSE_KEYS && strcmp(key, model_set_key(k))) k++;
    if (k == POSE_KEYS) return -1;
    if (!value) return 1;
    if (strlen(value) > 30 || strpbrk(value, ",=\r\n")) return 0;
    p.v[k] = INT32_MIN; /* it stays if pose_words doesn't take the value */
    swprintf(words, sizeof words / sizeof *words, L"%s=%s", key, value);
    pose_words(words, &p);
    return p.v[k] != INT32_MIN;
}

static void read_words(const char *words, Pose *p)
{
    WCHAR w[256];
    pose_first(p);
    swprintf(w, sizeof w / sizeof *w, L"%s", words);
    pose_words(w, p);
}

void model_set_read(const char *words, int v[SET_KEYS])
{
    Pose p;
    read_words(words, &p);
    memcpy(v, p.v, sizeof p.v);
}

void model_set_range(int i, int *lo, int *hi) { pose_range((PoseKey)i, lo, hi); }

void model_set_value(int i, int v, char *out, size_t cap)
{
    const WCHAR *name = pose_name((PoseKey)i, v);
    if (name) snprintf(out, cap, "%ls", name);
    else snprintf(out, cap, "%d", v);
}

void model_set_show(const char *words)
{
    Pose p;
    int lo, hi;
    read_words(words, &p);
    for (int k = 0; k < POSE_KEYS; k++) {
        const WCHAR *name = pose_name((PoseKey)k, p.v[k]);
        if (name) printf("  %-6s %-9ls", model_set_key(k), name);
        else printf("  %-6s %-9d", model_set_key(k), p.v[k]);
        pose_range((PoseKey)k, &lo, &hi);
        if (!name) printf("(%d to %d)\n", lo, hi);
        else for (int i = lo; i <= hi; i++) printf("%s%ls%s", i == lo ? "(" : "", pose_name((PoseKey)k, i), i < hi ? ", " : ")\n");
    }
}
