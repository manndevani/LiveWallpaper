/* props.h - the settings a web page wallpaper comes with, and the values the
 * user picked for them in Settings (the Customise panel).
 *
 * The page's own settings: Wallpaper Engine's project.json ("general" >
 * "properties") or Lively's LivelyProperties.json, beside the page or one
 * folder up. The user's values live in config.ini, one section per page:
 *     [page.1a2b3c4d]            FNV-1a of the page's path, lower case
 *     path=C:\...\index.html
 *     p.speed=v7                 "v" + the value as JSON (the profile API
 *     p.schemecolor=v"1 0 0"     would drop quotes around a whole value)
 * Settings writes them and posts livewall.reload; the engine tells the web
 * helper (MSG_WEB_PROPS), which hands the changes to the page. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Wallpaper Engine pages can have hundreds of settings (Customizable Module
   Visualizer: 336, in a project.json of 317 KB). A Prop is about 4 KB. */
#define PROP_MAX 400
#define PROPS_FILE_MAX (4 * 1024 * 1024) /* the largest settings file read */
#define PROP_OPT_MAX 16
#define PROP_LIT 200 /* a value as JSON */

typedef enum { PROP_SLIDER, PROP_BOOL, PROP_COLOR, PROP_CHOICE, PROP_TEXT, PROP_FILE, PROP_LABEL } PropType;

typedef struct {
    WCHAR label[40];
    WCHAR lit[32]; /* the value it stands for, as JSON */
} PropOption;

typedef struct {
    WCHAR key[64];
    WCHAR label[64];
    PropType type;
    WCHAR def[PROP_LIT]; /* the page's default, as JSON */
    WCHAR lit[PROP_LIT]; /* the user's value, or the default */
    double min, max, step;
    int nopt;
    PropOption opt[PROP_OPT_MAX];
    WCHAR folder[64], filter[64]; /* PROP_FILE (Lively's folderDropdown) */
    WCHAR cond[160];              /* Wallpaper Engine's "condition", e.g. "use_image.value" (props_shown) */
} Prop;

typedef struct {
    BOOL lively; /* FALSE: Wallpaper Engine */
    int count;
    Prop p[PROP_MAX];
} Props;

/* config.ini's path, and the name of the section that holds what the user
   picked for this one wallpaper: "<kind>.1a2b3c4d". sec: 24 chars at least. */
void wall_section(const WCHAR *kind, const WCHAR *id, WCHAR *ini, WCHAR *sec);
/* The page's settings file, if it has one. */
BOOL props_file(const WCHAR *page, WCHAR *file, BOOL *lively);
/* A text file (under PROPS_FILE_MAX, UTF-8) as UTF-16 on the heap; NULL if missing. */
WCHAR *props_read(const WCHAR *file, int *n);
/* The settings Settings can show, with the user's values. FALSE if none. */
BOOL props_load(const WCHAR *page, Props *out);
/* Keep the user's value (JSON), or forget it (NULL) so the default is used. */
void props_set(const WCHAR *page, const WCHAR *key, const WCHAR *lit);
void props_reset(const WCHAR *page);
/* The user's values as a JSON object of JSON texts, {"speed":"7"}. Returns its length. */
int props_user_json(const WCHAR *page, WCHAR *out, int cap);
/* The same as plain values, {"speed":7}, as the scene player in C reads them. */
int props_values_json(const WCHAR *page, WCHAR *out, int cap);
/* The same for the page itself: a file the user picked for a Wallpaper Engine
   "file" setting is given as base + key + "/" + a hash of its path + its extension, the address
   the web helper serves it at (web.c), not as a path on this PC. */
int props_page_json(const WCHAR *page, WCHAR *out, int cap, const WCHAR *base);
/* The file the user picked for Wallpaper Engine "file" setting key, if any. */
BOOL props_picked_file(const WCHAR *page, const WCHAR *key, WCHAR *path);
/* A Wallpaper Engine file setting (a file chosen with Windows' dialog), not
   Lively's list of the files in one of the page's folders. */
#define PROP_PICKS_FILE(ps, p) (!(ps)->lively && (p).type == PROP_FILE && !(p).folder[0])

/* Whether setting i applies now: its Wallpaper Engine "condition" holds for
   the other settings' current values. A condition livewall can't read shows
   the setting (never hide one by mistake). */
BOOL props_shown(const Props *ps, int i);

/* A JSON string's text (FALSE if lit isn't a string). */
BOOL prop_text(const WCHAR *lit, WCHAR *out, int cap);
/* Text as a JSON string. FALSE if it doesn't fit. */
BOOL prop_quote(const WCHAR *text, WCHAR *out, int cap);
double prop_num(const WCHAR *s);
/* v as JSON, rounded to step (at most 4 decimals). */
void prop_num_lit(double v, double step, WCHAR *out);

#ifdef __cplusplus
}
#endif
