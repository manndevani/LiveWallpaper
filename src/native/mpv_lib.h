/* mpv_lib.h - the system's libmpv, loaded when it is first needed, for clip_mpv.c and voice_mpv.c. */
#pragma once
#include "native.h"
#include <mpv/client.h>
#include <mpv/render_gl.h>
#include <mpv/stream_cb.h>

typedef struct {
    void *lib;
    int whole;
    __typeof__(mpv_create) *create;
    __typeof__(mpv_initialize) *initialize;
    __typeof__(mpv_set_option_string) *option;
    __typeof__(mpv_set_property_async) *set;
    __typeof__(mpv_get_property) *get;
    __typeof__(mpv_observe_property) *observe;
    __typeof__(mpv_command) *command;
    __typeof__(mpv_command_async) *later;
    __typeof__(mpv_wait_event) *event;
    __typeof__(mpv_terminate_destroy) *destroy;
    __typeof__(mpv_stream_cb_add_ro) *stream;
    __typeof__(mpv_render_context_create) *render_create;
    __typeof__(mpv_render_context_update) *render_update;
    __typeof__(mpv_render_context_render) *render;
    __typeof__(mpv_render_context_free) *render_free;
} MpvLib;
extern MpvLib g_mpv;
#define M g_mpv

int mpv_lib(void);                                                  /* 0: it isn't here */
int mpv_from_memory(void *bytes, char *uri, mpv_stream_cb_info *i); /* for M.stream: reads a Bytes */
