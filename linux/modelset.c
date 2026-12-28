/* modelset.c - livewall -model: the names and limits of a 3D model's settings, from the table that both systems share
 * (../src/pose.c). Apart, as pose.h and lw.h have some names in common. */
#include "../src/pose.h"
#include <stdbool.h>
#include <stdio.h>

int  model_set_ok(const char *key, const char *value);
void model_set_show(const char *words);
const char *model_set_key(int i);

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

void model_set_show(const char *words)
{
    WCHAR w[256];
    Pose p;
    int lo, hi;
    pose_first(&p);
    swprintf(w, sizeof w / sizeof *w, L"%s", words);
    pose_words(w, &p);
    for (int k = 0; k < POSE_KEYS; k++) {
        const WCHAR *name = pose_name((PoseKey)k, p.v[k]);
        if (name) printf("  %-6s %-9ls", model_set_key(k), name);
        else printf("  %-6s %-9d", model_set_key(k), p.v[k]);
        pose_range((PoseKey)k, &lo, &hi);
        if (!name) printf("(%d to %d)\n", lo, hi);
        else for (int i = lo; i <= hi; i++) printf("%s%ls%s", i == lo ? "(" : "", pose_name((PoseKey)k, i), i < hi ? ", " : ")\n");
    }
}
