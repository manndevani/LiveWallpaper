/* mpv_lib.c - see mpv_lib.h. */
#ifdef __linux__
#include "mpv_lib.h"
#include <dlfcn.h>
#include <string.h>

MpvLib g_mpv;

int mpv_lib(void)
{
    static const char *const kLib[] = { "libmpv.so.2", "libmpv.so.1", "libmpv.so" };
    static const struct { const char *name; void **to; } kSym[] = {
        { "mpv_create", (void **)&M.create }, { "mpv_initialize", (void **)&M.initialize }, { "mpv_set_option_string", (void **)&M.option },
        { "mpv_set_property_async", (void **)&M.set }, { "mpv_get_property", (void **)&M.get }, { "mpv_observe_property", (void **)&M.observe }, { "mpv_command", (void **)&M.command },
        { "mpv_command_async", (void **)&M.later }, { "mpv_wait_event", (void **)&M.event }, { "mpv_terminate_destroy", (void **)&M.destroy },
        { "mpv_stream_cb_add_ro", (void **)&M.stream }, { "mpv_render_context_create", (void **)&M.render_create },
        { "mpv_render_context_update", (void **)&M.render_update }, { "mpv_render_context_render", (void **)&M.render },
        { "mpv_render_context_free", (void **)&M.render_free } };
    uint32_t i;
    if (M.lib)
        return M.whole;
    for (i = 0; !M.lib && i < sizeof kLib / sizeof *kLib; i++)
        M.lib = dlopen(kLib[i], RTLD_NOW | RTLD_LOCAL);
    for (i = 0; M.lib && i < sizeof kSym / sizeof *kSym; i++)
        if (!(*kSym[i].to = dlsym(M.lib, kSym[i].name)))
            return 0;
    return M.whole = M.lib != NULL;
}

/* ---- the file, from memory ---- */

typedef struct { Bytes b; uint64_t at; } Reader;
static int64_t reads(void *p, char *to, uint64_t n)
{
    Reader *r = p;
    uint64_t left = r->b.n - r->at;
    n = n < left ? n : left;
    memcpy(to, r->b.p + r->at, n);
    r->at += n;
    return (int64_t)n;
}
static int64_t seeks(void *p, int64_t to)
{
    Reader *r = p;
    if (to < 0 || (uint64_t)to > r->b.n)
        return MPV_ERROR_GENERIC;
    r->at = (uint64_t)to;
    return to;
}
static int64_t size(void *p) { return (int64_t)((Reader *)p)->b.n; }
static void closes(void *p) { nat_free(p); }
int mpv_from_memory(void *with, char *uri, mpv_stream_cb_info *i)
{
    Reader *r = nat_alloc(sizeof *r);
    (void)uri;
    if (!r)
        return MPV_ERROR_LOADING_FAILED;
    r->b = *(const Bytes *)with;
    i->cookie = r;
    i->read_fn = reads;
    i->seek_fn = seeks;
    i->size_fn = size;
    i->close_fn = closes;
    return 0;
}
#endif
