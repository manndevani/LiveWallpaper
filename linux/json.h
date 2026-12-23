/* json.h - a little JSON reader, for the descriptions wallpapers come with
 * (import.c) and the settings pages come with (props.c). It never copies the
 * text: a Json is a place in it. */
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef struct { const char *p, *end; } Json;

int utf8_len(const char *s);                    /* bytes in the character at s; 0 if it is not valid UTF-8 */
void j_ws(Json *j);
bool j_string(Json *j, char *out, size_t cap); /* a string at j->p; out may be NULL to skip it */
bool j_skip(Json *j);                          /* past any value */
/* The top-level value for key (any case), as text. False if it isn't there. */
bool j_get(const char *text, size_t len, const char *key, char *out, size_t cap);
/* Walking: open a { or [, then j_member (key; j is on its value) or j_item
   (j is on the item) until false. Each value must be read or skipped. */
bool j_open(Json *j, char c);
bool j_member(Json *j, char *key, size_t cap);
bool j_item(Json *j);
bool j_find(Json *j, const char *key);         /* into the object at j, onto key's value */
bool j_raw(Json *j, char *out, size_t cap);    /* any value, as the JSON it is written in */
bool j_quote(const char *text, char *out, size_t cap); /* text as a JSON string */
char *json_file(const char *path, size_t *len); /* the file (its first 4 MB), 0-ended, to free(); NULL if missing */
