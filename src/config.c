/* config.c - config.ini read/write via the Win32 profile API (no parser). */
#include "common.h"
#include "config.h"

const Builtin g_builtins[] = {
    {L"builtin:aurora", L"Aurora", FALSE},
    {L"builtin:dunes", L"Dunes", FALSE},
    {L"builtin:nightsky", L"Night Sky", FALSE},
    {L"builtin:wave", L"Wave", FALSE},
    {L"builtin:halo", L"Halo", FALSE, TRUE},
    {L"builtin:ripples", L"Ripples", TRUE},
    {L"builtin:glowgrid", L"Glow Grid", TRUE},
};
const UINT g_builtin_count = sizeof g_builtins / sizeof g_builtins[0];

static void ini_path(WCHAR *p)
{
    app_dir(p);
    str_cat(p, L"\\config.ini", MAX_PATH);
}

static UINT get_uint(const WCHAR *path, const WCHAR *sec, const WCHAR *key, UINT def, UINT lo, UINT hi)
{
    UINT v = GetPrivateProfileIntW(sec, key, def, path);
    return v < lo || v > hi ? def : v;
}

static void put_uint(const WCHAR *path, const WCHAR *sec, const WCHAR *key, UINT v)
{
    WCHAR b[16];
    wsprintfW(b, L"%u", v);
    WritePrivateProfileStringW(sec, key, b, path);
}

static const WCHAR *const kLookName[LOOKS] = {L"studio", L"dots", L"letters", L"pencil", L"pixels"};

/* What the desktop and the lock screen each have their own of: the desktop's
   place in the file (the lock screen's is [lockscreen], the same key). */
static const struct {
    const WCHAR *sec, *key;
    UINT def, lo, hi;
    const WCHAR *const *names; /* written as one of these, not as a number */
} kShow[SHOW_KEYS] = {
    {L"wallpaper", L"speed", 100, 10, 400, NULL},
    {L"wallpaper", L"brightness", 100, 10, 100, NULL},
    {L"wallpaper", L"breathing", BREATH_CALM, 0, BREATHS - 1, NULL},
    {L"model", L"look", LOOK_STUDIO, 0, LOOKS - 1, kLookName},
    {L"model", L"turn", 0, 0, 1, NULL},
};

static UINT named(const WCHAR *const *names, UINT n, const WCHAR *s, UINT def)
{
    UINT i;
    for (i = 0; i < n; i++)
        if (str_ieq(s, names[i]))
            return i;
    return def;
}

UINT look_named(const WCHAR *name, UINT def) { return named(kLookName, LOOKS, name, def); }

UINT *config_show(Config *c, ShowKey k)
{
    UINT *at[SHOW_KEYS];
    at[SHOW_SPEED] = &c->speed;
    at[SHOW_BRIGHTNESS] = &c->brightness;
    at[SHOW_BREATH] = &c->breath;
    at[SHOW_LOOK] = &c->model_look;
    at[SHOW_TURN] = &c->model_turn;
    return at[k];
}

void config_for_lock(Config *c)
{
    UINT k;
    for (k = 0; k < SHOW_KEYS; k++)
        if (c->lock_show[k] != SHOW_SAME)
            *config_show(c, (ShowKey)k) = c->lock_show[k];
}

static UINT get_show(const WCHAR *path, const WCHAR *sec, UINT k, UINT def)
{
    WCHAR b[16];
    GetPrivateProfileStringW(sec, kShow[k].key, L"", b, 16, path);
    if (!b[0])
        return def;
    if (!kShow[k].names)
        return get_uint(path, sec, kShow[k].key, def, kShow[k].lo, kShow[k].hi);
    return named(kShow[k].names, kShow[k].hi + 1, b, def);
}

static void put_show(const WCHAR *path, const WCHAR *sec, UINT k, UINT v)
{
    if (v == SHOW_SAME)
        WritePrivateProfileStringW(sec, kShow[k].key, NULL, path);
    else if (kShow[k].names)
        WritePrivateProfileStringW(sec, kShow[k].key, kShow[k].names[v], path);
    else
        put_uint(path, sec, kShow[k].key, v);
}

BOOL config_load(Config *c)
{
    WCHAR path[MAX_PATH], key[16];
    UINT i, n;
    BOOL exists;

    ini_path(path);
    exists = GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;

    GetPrivateProfileStringW(L"wallpaper", L"current", g_builtins[0].id, c->current, MAX_PATH, path);
    c->fit = (Fit)get_uint(path, L"wallpaper", L"fit", FIT_COVER, 0, 2);
    for (i = 0; i < SHOW_KEYS; i++) {
        *config_show(c, (ShowKey)i) = get_show(path, kShow[i].sec, i, kShow[i].def);
        c->lock_show[i] = get_show(path, L"lockscreen", i, SHOW_SAME);
    }
    c->fps = get_uint(path, L"engine", L"fps", 60, 1, 240);
    /* "resolution" replaced the old "scale" key (default half) in 0.1.1, so
       existing installs move to the new default, Auto. */
    c->scale = get_uint(path, L"engine", L"resolution", 0, 0, 4);
    c->pause_covered = get_uint(path, L"engine", L"pause_when_covered", 1, 0, 1);
    c->pause_battery = get_uint(path, L"engine", L"pause_on_battery", 1, 0, 1);
    c->low_power = get_uint(path, L"engine", L"integrated_gpu", 0, 0, 1);
    c->autostart = get_uint(path, L"engine", L"start_with_windows", 1, 0, 1);
    GetPrivateProfileStringW(L"engine", L"autostart_exe", L"", c->autostart_exe, MAX_PATH + 16, path);
    GetPrivateProfileStringW(L"lockscreen", L"wallpaper", L"", c->lock, MAX_PATH, path);
    c->lock_picture = get_uint(path, L"lockscreen", L"match_picture", 0, 0, 1);
    c->lock_hotkey = get_uint(path, L"lockscreen", L"shortcut", 1, 0, 1);
    GetPrivateProfileStringW(L"lockscreen", L"grace_before", L"", c->grace_before, 16, path);
    c->update_check = get_uint(path, L"update", L"check", 1, 0, 1);
    c->clock = get_uint(path, L"clock", L"style", CLOCK_OFF, 0, CLOCK_STYLES - 1);
    c->clock_size = get_uint(path, L"clock", L"size", 100, CLOCK_SIZE_MIN, CLOCK_SIZE_MAX);
    c->clock_x = get_uint(path, L"clock", L"x", CLOCK_AUTO, 0, CLOCK_AUTO);
    c->clock_y = get_uint(path, L"clock", L"y", CLOCK_AUTO, 0, CLOCK_AUTO);
    GetPrivateProfileStringW(L"clock", L"screen", L"", c->clock_screen, SCREEN_ID_MAX, path);
    c->web_internet = get_uint(path, L"web", L"internet", 0, 0, 1);
    c->own_sound = get_uint(path, L"wallpaper", L"sound", 0, 0, 1);
    c->scene_ultra = get_uint(path, L"scene", L"ultra", 0, 0, 1);
    c->scene_sound = get_uint(path, L"scene", L"sound", 0, 0, 1);
    c->scene_media = get_uint(path, L"scene", L"media", 0, 0, 1);

    n = get_uint(path, L"pause_apps", L"count", 0, 0, PAUSE_APP_MAX);
    c->pause_app_count = 0;
    for (i = 0; i < n; i++) {
        UINT k = c->pause_app_count;
        wsprintfW(key, L"app%u", i);
        GetPrivateProfileStringW(L"pause_apps", key, L"", c->pause_app[k], PAUSE_APP_NAME, path);
        wsprintfW(key, L"name%u", i);
        GetPrivateProfileStringW(L"pause_apps", key, L"", c->pause_app_label[k], PAUSE_APP_NAME, path);
        if (c->pause_app[k][0])
            c->pause_app_count++;
    }

    c->rot_on = get_uint(path, L"rotation", L"on", 0, 0, 1);
    c->rot_every = get_uint(path, L"rotation", L"every", 60, 0, 60 * 24 * 7);
    c->rot_shuffle = get_uint(path, L"rotation", L"shuffle", 0, 0, 1);
    c->rot_changed = GetPrivateProfileIntW(L"rotation", L"changed", 0, path);
    n = get_uint(path, L"rotation", L"count", 0, 0, ROT_MAX);
    c->rot_count = 0;
    for (i = 0; i < n; i++) {
        wsprintfW(key, L"%u", i);
        GetPrivateProfileStringW(L"rotation", key, L"", c->rot[c->rot_count], MAX_PATH, path);
        if (c->rot[c->rot_count][0] && rot_index(c, c->rot[c->rot_count]) < 0) /* looks at the ones before */
            c->rot_count++; /* skips empty keys and repeats */
    }

    n = get_uint(path, L"library", L"count", 0, 0, LIB_MAX);
    c->lib_count = 0;
    for (i = 0; i < n; i++) {
        wsprintfW(key, L"%u", i);
        GetPrivateProfileStringW(L"library", key, L"", c->lib[c->lib_count], MAX_PATH, path);
        if (c->lib[c->lib_count][0])
            c->lib_count++;
    }

    n = get_uint(path, L"screens", L"count", 0, 0, SCREEN_MAX);
    c->screen_count = 0;
    for (i = 0; i < n; i++) {
        UINT k = c->screen_count;
        wsprintfW(key, L"id%u", i);
        GetPrivateProfileStringW(L"screens", key, L"", c->screen_id[k], SCREEN_ID_MAX, path);
        wsprintfW(key, L"wall%u", i);
        GetPrivateProfileStringW(L"screens", key, L"", c->screen_wall[k], MAX_PATH, path);
        if (c->screen_id[k][0] && c->screen_wall[k][0])
            c->screen_count++;
    }
    return exists;
}

void config_save(const Config *c)
{
    WCHAR path[MAX_PATH], key[16];
    UINT i;

    ini_path(path);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        /* A UTF-16 BOM makes the profile API store Unicode, so non-ASCII
           paths survive. */
        HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            static const BYTE bom[2] = {0xFF, 0xFE};
            DWORD w;
            WriteFile(f, bom, 2, &w, NULL);
            CloseHandle(f);
        }
    }

    WritePrivateProfileStringW(L"wallpaper", L"current", c->current, path);
    put_uint(path, L"wallpaper", L"fit", c->fit);
    for (i = 0; i < SHOW_KEYS; i++) {
        put_show(path, kShow[i].sec, i, *config_show((Config *)c, (ShowKey)i));
        put_show(path, L"lockscreen", i, c->lock_show[i]);
    }
    put_uint(path, L"engine", L"fps", c->fps);
    put_uint(path, L"engine", L"resolution", c->scale);
    WritePrivateProfileStringW(L"engine", L"scale", NULL, path); /* pre-0.1.1 key */
    put_uint(path, L"engine", L"pause_when_covered", c->pause_covered ? 1 : 0);
    put_uint(path, L"engine", L"pause_on_battery", c->pause_battery ? 1 : 0);
    put_uint(path, L"engine", L"integrated_gpu", c->low_power ? 1 : 0);
    put_uint(path, L"engine", L"start_with_windows", c->autostart ? 1 : 0);
    WritePrivateProfileStringW(L"engine", L"autostart_exe", c->autostart_exe, path);
    WritePrivateProfileStringW(L"lockscreen", L"wallpaper", c->lock, path);
    put_uint(path, L"lockscreen", L"match_picture", c->lock_picture ? 1 : 0);
    put_uint(path, L"lockscreen", L"shortcut", c->lock_hotkey ? 1 : 0);
    WritePrivateProfileStringW(L"lockscreen", L"grace_before", c->grace_before[0] ? c->grace_before : NULL, path);
    put_uint(path, L"update", L"check", c->update_check ? 1 : 0);
    put_uint(path, L"clock", L"style", c->clock);
    put_uint(path, L"clock", L"size", c->clock_size);
    put_uint(path, L"clock", L"x", c->clock_x);
    put_uint(path, L"clock", L"y", c->clock_y);
    WritePrivateProfileStringW(L"clock", L"screen", c->clock_screen, path);
    put_uint(path, L"web", L"internet", c->web_internet ? 1 : 0);
    put_uint(path, L"wallpaper", L"sound", c->own_sound ? 1 : 0);
    put_uint(path, L"scene", L"ultra", c->scene_ultra ? 1 : 0);
    put_uint(path, L"scene", L"sound", c->scene_sound ? 1 : 0);
    put_uint(path, L"scene", L"media", c->scene_media ? 1 : 0);
    WritePrivateProfileStringW(L"scene", L"we_folder", NULL, path); /* gone since 0.9.1: scenes never read Wallpaper Engine's folder */

    WritePrivateProfileStringW(L"pause_apps", NULL, NULL, path);
    if (c->pause_app_count) {
        put_uint(path, L"pause_apps", L"count", c->pause_app_count);
        for (i = 0; i < c->pause_app_count; i++) {
            wsprintfW(key, L"app%u", i);
            WritePrivateProfileStringW(L"pause_apps", key, c->pause_app[i], path);
            wsprintfW(key, L"name%u", i);
            WritePrivateProfileStringW(L"pause_apps", key, c->pause_app_label[i][0] ? c->pause_app_label[i] : NULL,
                                       path);
        }
    }

    /* Key by key: [rotation] changed belongs to the engine (config_rotated)
       and must survive Settings saving. */
    put_uint(path, L"rotation", L"on", c->rot_on ? 1 : 0);
    put_uint(path, L"rotation", L"every", c->rot_every);
    put_uint(path, L"rotation", L"shuffle", c->rot_shuffle ? 1 : 0);
    {
        UINT old = get_uint(path, L"rotation", L"count", 0, 0, ROT_MAX);
        put_uint(path, L"rotation", L"count", c->rot_count);
        for (i = 0; i < c->rot_count || i < old; i++) {
            wsprintfW(key, L"%u", i);
            WritePrivateProfileStringW(L"rotation", key, i < c->rot_count ? c->rot[i] : NULL, path);
        }
    }

    WritePrivateProfileStringW(L"library", NULL, NULL, path); /* rewrite the whole section */
    put_uint(path, L"library", L"count", c->lib_count);
    for (i = 0; i < c->lib_count; i++) {
        wsprintfW(key, L"%u", i);
        WritePrivateProfileStringW(L"library", key, c->lib[i], path);
    }

    WritePrivateProfileStringW(L"screens", NULL, NULL, path);
    if (c->screen_count) {
        put_uint(path, L"screens", L"count", c->screen_count);
        for (i = 0; i < c->screen_count; i++) {
            wsprintfW(key, L"id%u", i);
            WritePrivateProfileStringW(L"screens", key, c->screen_id[i], path);
            wsprintfW(key, L"wall%u", i);
            WritePrivateProfileStringW(L"screens", key, c->screen_wall[i], path);
        }
    }
}

Kind kind_of(const WCHAR *id)
{
    static const WCHAR *video[] = {L".mp4", L".m4v", L".mov", L".mkv", L".webm", L".wmv", L".avi"};
    static const WCHAR *image[] = {L".png", L".jpg", L".jpeg", L".bmp", L".webp", L".tif", L".tiff", L".jxr"};
    const WCHAR *e;
    UINT i;

    if (str_starts(id, L"builtin:"))
        return builtin_find(id) ? KIND_SHADER : KIND_UNKNOWN;
    e = path_ext(id);
    if (str_ieq(e, L".hlsl") || str_ieq(e, L".fx") || str_ieq(e, L".glsl") || str_ieq(e, L".frag"))
        return KIND_CUSTOM_SHADER; /* .glsl: Shadertoy-style, through the GLSL names in src_shader.c kPrefix */
    if (str_ieq(e, L".gif"))
        return KIND_GIF;
    if (str_ieq(e, L".html") || str_ieq(e, L".htm"))
        return KIND_WEB;
    if (str_ieq(path_file(id), L"project.json"))
        return KIND_SCENE;
    if (str_ieq(e, L".glb"))
        return KIND_MODEL;
    for (i = 0; i < sizeof video / sizeof video[0]; i++)
        if (str_ieq(e, video[i]))
            return KIND_VIDEO;
    for (i = 0; i < sizeof image / sizeof image[0]; i++)
        if (str_ieq(e, image[i]))
            return KIND_IMAGE;
    return KIND_UNKNOWN;
}

const WCHAR *kind_label(Kind k)
{
    switch (k) {
    case KIND_SHADER: return L"Shader";
    case KIND_CUSTOM_SHADER: return L"Shader";
    case KIND_VIDEO: return L"Video";
    case KIND_GIF: return L"GIF";
    case KIND_IMAGE: return L"Image";
    case KIND_WEB: return L"Web page";
    case KIND_SCENE: return L"Scene";
    case KIND_MODEL: return L"3D model";
    default: return L"File";
    }
}

const Builtin *builtin_find(const WCHAR *id)
{
    UINT i;
    for (i = 0; i < g_builtin_count; i++)
        if (str_ieq(id, g_builtins[i].id))
            return &g_builtins[i];
    return NULL;
}

const WCHAR *display_name(const WCHAR *id)
{
    const Builtin *b = builtin_find(id);
    return b ? b->name : path_file(id);
}

BOOL lib_add(Config *c, const WCHAR *path)
{
    UINT i;
    if (kind_of(path) == KIND_UNKNOWN || kind_of(path) == KIND_SHADER)
        return FALSE;
    for (i = 0; i < c->lib_count; i++)
        if (str_ieq(c->lib[i], path))
            return TRUE; /* already there */
    if (c->lib_count >= LIB_MAX)
        return FALSE;
    str_copy(c->lib[c->lib_count++], path, MAX_PATH);
    return TRUE;
}

void lib_remove(Config *c, UINT index)
{
    UINT i;
    if (index >= c->lib_count)
        return;
    for (i = index; i + 1 < c->lib_count; i++)
        str_copy(c->lib[i], c->lib[i + 1], MAX_PATH);
    c->lib_count--;
    c->lib[c->lib_count][0] = 0;
}

const WCHAR *config_wall_for(const Config *c, const WCHAR *screen_id)
{
    UINT i;
    if (screen_id)
        for (i = 0; i < c->screen_count; i++)
            if (str_ieq(c->screen_id[i], screen_id))
                return c->screen_wall[i];
    return c->current;
}

void config_set_wall(Config *c, const WCHAR *screen_id, const WCHAR *wall)
{
    UINT i;
    if (!screen_id) {
        str_copy(c->current, wall, MAX_PATH);
        c->screen_count = 0;
        return;
    }
    for (i = 0; i < c->screen_count && !str_ieq(c->screen_id[i], screen_id); i++)
        ;
    if (str_ieq(wall, c->current)) { /* same as the rest: no override needed */
        if (i < c->screen_count) {
            for (; i + 1 < c->screen_count; i++) {
                str_copy(c->screen_id[i], c->screen_id[i + 1], SCREEN_ID_MAX);
                str_copy(c->screen_wall[i], c->screen_wall[i + 1], MAX_PATH);
            }
            c->screen_count--;
        }
        return;
    }
    if (i == c->screen_count) {
        if (i >= SCREEN_MAX)
            return;
        str_copy(c->screen_id[i], screen_id, SCREEN_ID_MAX);
        c->screen_count++;
    }
    str_copy(c->screen_wall[i], wall, MAX_PATH);
}

UINT config_minutes(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (UINT)(u.QuadPart / 600000000ull); /* 100 ns ticks per minute */
}

int rot_index(const Config *c, const WCHAR *id)
{
    UINT i;
    for (i = 0; i < c->rot_count; i++)
        if (str_ieq(c->rot[i], id))
            return (int)i;
    return -1;
}

static BOOL rot_usable(const WCHAR *id)
{
    if (str_starts(id, L"builtin:"))
        return builtin_find(id) != NULL;
    return GetFileAttributesW(id) != INVALID_FILE_ATTRIBUTES;
}

const WCHAR *rot_next(const Config *c)
{
    static UINT64 seed;
    int at = rot_index(c, c->current);
    UINT i, n = 0, pick;
    BOOL ok[ROT_MAX];

    for (i = 0; i < c->rot_count; i++) {
        ok[i] = (int)i != at && rot_usable(c->rot[i]);
        n += ok[i];
    }
    if (!n)
        return NULL;
    if (c->rot_shuffle) {
        if (!seed) {
            LARGE_INTEGER q;
            QueryPerformanceCounter(&q);
            seed = (UINT64)q.QuadPart | 1;
        }
        seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; /* xorshift64 */
        pick = (UINT)(seed % n);
        for (i = 0; i < c->rot_count; i++)
            if (ok[i] && !pick--)
                return c->rot[i];
    }
    /* In order: the first usable one after current, wrapping round; from the
       start if current isn't in the list. */
    for (i = 1; i <= c->rot_count; i++) {
        UINT k = (UINT)(at + (int)i) % c->rot_count;
        if (ok[k])
            return c->rot[k];
    }
    return NULL;
}

void config_rotated(const WCHAR *id)
{
    WCHAR path[MAX_PATH];
    ini_path(path);
    if (id)
        WritePrivateProfileStringW(L"wallpaper", L"current", id, path);
    put_uint(path, L"rotation", L"changed", config_minutes());
}

void config_current_on_disk(WCHAR *out)
{
    WCHAR path[MAX_PATH];
    ini_path(path);
    GetPrivateProfileStringW(L"wallpaper", L"current", g_builtins[0].id, out, MAX_PATH, path);
}
