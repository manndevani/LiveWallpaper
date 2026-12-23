/* props.h - the list of settings a page or scene comes with, for showing them
 * (the commands in props.c, the Settings window in settings.c). */
#pragma once
#include "lw.h"
#include "json.h"

typedef enum { PROP_SLIDER, PROP_BOOL, PROP_COLOR, PROP_CHOICE, PROP_TEXT, PROP_FILE, PROP_FOLDER, PROP_LABEL } PropType;

typedef struct {
    char key[64], label[128], def[PROP_LIT];
    char folder[64];     /* PROP_FOLDER: a file from this folder beside the page */
    char filter[64];     /* PROP_FILE: "image" or "video"; PROP_FOLDER: "*.jpg|*.png" */
    char cond[160];      /* Wallpaper Engine's "condition", e.g. "use_image.value" (props_shown) */
    PropType type;
    double min, max, step, order;
    Json options;        /* Wallpaper Engine "options" or Lively "items": the [ */
} Prop;

typedef struct {
    bool lively;
    char *text;          /* the settings file; the options point into it */
    Prop *p;
    int count;
} Props;

bool props_load(const char *page, Props *ps);   /* false if it has none to set */
void props_free(Props *ps);
void props_value(const Config *c, const char *page, const Prop *p, char *lit, size_t cap); /* the picked value as JSON, or the page's own */
void props_text(const Props *ps, const Prop *p, const char *lit, char *out, size_t cap); /* as a person writes it */
bool props_choice(const Props *ps, const Prop *p, int n, char *label, size_t cap, char *lit, size_t lcap); /* choice n */
/* What a person wrote as the page's JSON value. False, with the reason in why, if it can't be. */
bool props_parse(const Props *ps, const Prop *p, const char *value, char *lit, size_t cap, char *why, size_t wcap);
/* Does setting i apply now? Its condition holds for the others' values. One
   livewall can't read counts as yes: never hide a setting by mistake. */
bool props_shown(const Config *c, const char *page, const Props *ps, int i);
