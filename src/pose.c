/* pose.c - see pose.h. */
#include "common.h"
#include "config.h"
#include "gfx.h"
#include "pose.h"
#include "props.h"
#include "rooms.h"

static const WCHAR *const kMove[MOVES] = {L"still", L"spin", L"mouse"};
static const WCHAR *const kLight[LIGHTS] = {L"studio", L"soft", L"dramatic", L"night"};

static const WCHAR *const kRoomName[ROOMS + 1] = {L"studio", L"window", L"corner", L"shelf", L"clay", L"blinds", L"leaves",
                                                  L"podium", L"arch", L"water", L"sand", L"gallery", L"sunset"};

static const struct {
    const WCHAR *key;
    int def, lo, hi;
    const WCHAR *const *names; /* written as one of these, not as a number */
} kPose[POSE_KEYS] = {
    {L"move", MOVE_STATIC, 0, MOVES - 1, kMove},
    {L"spin", 100, -300, 300, NULL},
    {L"scale", 100, 25, 200, NULL},
    {L"turn", 0, -180, 180, NULL},
    {L"tilt", 0, -90, 90, NULL},
    {L"lean", 0, -180, 180, NULL},
    {L"x", 0, -100, 100, NULL},
    {L"y", 0, -100, 100, NULL},
    {L"light", LIGHT_STUDIO, 0, LIGHTS - 1, kLight},
    {L"scene", 0, 0, ROOMS, kRoomName},
};

Pose source_pose = {{MOVE_STATIC, 100, 100}};
BOOL source_live, source_patient, source_early;

void pose_first(Pose *p)
{
    UINT k;
    for (k = 0; k < POSE_KEYS; k++)
        p->v[k] = kPose[k].def;
}

void pose_range(PoseKey k, int *lo, int *hi)
{
    *lo = kPose[k].lo;
    *hi = kPose[k].hi;
}

#ifndef _WIN32
const WCHAR *pose_key(PoseKey k) { return kPose[k].key; }
const WCHAR *pose_name(PoseKey k, int v) { return kPose[k].names ? kPose[k].names[v] : NULL; }
#endif

#ifdef _WIN32 /* Linux keeps them in a file of its own kind (linux/config.c, model_words) */
static void key_of(WCHAR *out, UINT k, BOOL lock)
{
    str_copy(out, lock ? L"lock." : L"", 32);
    str_cat(out, kPose[k].key, 32);
}

#endif

/* v as the text says, or as it was if that is empty or nonsense. */
static void read(UINT k, const WCHAR *t, int *v)
{
    int i, n = 0;
    BOOL minus = t[0] == '-';
    if (!t[0])
        return;
    if (kPose[k].names) {
        for (i = 0; i <= kPose[k].hi; i++)
            if (str_ieq(t, kPose[k].names[i]))
                *v = i;
        return;
    }
    for (i = minus; t[i]; i++) {
        if (t[i] < '0' || t[i] > '9' || n > 9999)
            return;
        n = n * 10 + (t[i] - '0');
    }
    n = minus ? -n : n;
    if (n >= kPose[k].lo && n <= kPose[k].hi)
        *v = n;
}

#ifdef _WIN32
static void get(const WCHAR *ini, const WCHAR *sec, UINT k, BOOL lock, int *v)
{
    WCHAR key[32], b[32];
    key_of(key, k, lock);
    GetPrivateProfileStringW(sec, key, L"", b, 32, ini);
    read(k, b, v);
}

#endif

void pose_words(const WCHAR *s, Pose *p)
{
    WCHAR w[2][32];
    UINT k, i, n;
    while (*s) {
        w[0][0] = w[1][0] = 0;
        for (i = n = 0; *s && *s != ','; s++) {
            if (*s == '=') {
                i = 1;
                n = 0;
            } else if (n < 31) {
                w[i][n++] = *s;
                w[i][n] = 0;
            }
        }
        s += *s == ',';
        for (k = 0; k < POSE_KEYS; k++)
            if (str_ieq(w[0], kPose[k].key))
                read(k, w[1], &p->v[k]);
    }
}

#ifdef _WIN32
void pose_load(const WCHAR *id, BOOL lock, Pose *p)
{
    WCHAR ini[MAX_PATH], sec[32];
    UINT k;
    pose_first(p);
    wall_section(L"model", id, ini, sec);
    for (k = 0; k < POSE_KEYS; k++) {
        get(ini, sec, k, FALSE, &p->v[k]);
        if (lock)
            get(ini, sec, k, TRUE, &p->v[k]);
    }
}

void pose_save(const WCHAR *id, BOOL lock, const Pose *p, const Pose *was)
{
    WCHAR ini[MAX_PATH], sec[32], key[32], b[16];
    UINT k;
    wall_section(L"model", id, ini, sec);
    for (k = 0; k < POSE_KEYS; k++) {
        int v = p->v[k];
        if (v == was->v[k])
            continue;
        key_of(key, k, lock);
        wsprintfW(b, L"%d", v);
        WritePrivateProfileStringW(sec, key, !lock && v == kPose[k].def ? NULL : kPose[k].names ? kPose[k].names[v] : b, ini);
        WritePrivateProfileStringW(sec, L"path", id, ini); /* whose they are */
    }
}

BOOL pose_lock_own(const WCHAR *id)
{
    WCHAR ini[MAX_PATH], sec[32], key[32], b[4];
    UINT k;
    wall_section(L"model", id, ini, sec);
    for (k = 0; k < POSE_KEYS; k++) {
        key_of(key, k, TRUE);
        if (GetPrivateProfileStringW(sec, key, L"", b, 4, ini))
            return TRUE;
    }
    return FALSE;
}

void pose_lock_follow(const WCHAR *id)
{
    WCHAR ini[MAX_PATH], sec[32], key[32];
    UINT k;
    wall_section(L"model", id, ini, sec);
    for (k = 0; k < POSE_KEYS; k++) {
        key_of(key, k, TRUE);
        WritePrivateProfileStringW(sec, key, NULL, ini);
    }
}

void source_model(const WCHAR *id, BOOL lock, UINT look)
{
    source_look = id ? look : LOOK_STUDIO;
    if (id && kind_of(id) == KIND_MODEL)
        pose_load(id, lock, &source_pose);
    else
        pose_first(&source_pose);
}
#endif /* _WIN32 */
