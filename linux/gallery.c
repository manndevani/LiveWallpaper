/* gallery.c - see gallery.h. The downloads go through curl or wget, as the
 * version check does. The signature check is GnuTLS's, loaded when first
 * needed: nearly every desktop has it, and without it only the gallery is off. */
#include "gallery.h"
#include "json.h"
#include <dlfcn.h>
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef LW_GALLERY_URL /* a test build names a copy of the site on this PC, and its key */
#define LW_GALLERY_URL "https://manndevani.github.io/livewall-gallery/"
#define LW_GALLERY_PROTO "=https"
#else
#define LW_GALLERY_PROTO "=http,https"
#endif

/* The keys whose signature on signed.txt is accepted: a public P-256 point,
   x then y (the Windows version's gallery_keys). */
static const char *const kKeys[] = {
#ifdef LW_GALLERY_KEY
    LW_GALLERY_KEY,
#endif
    "425d0a3029245532a38069e6227212f1d2fbec94e79ba998063ea6a94186ced4"
    "339f9f98eeaf86e122943d861c15ecd645c3b902187fdb6f7fe830d8b44437cb",
};

#define INDEX_MAX   (1u << 20)
#define SIGNED_MAX  (64u << 10)
#define PREVIEW_MAX (8u << 20)
#define FILE_MAX    (60u << 20)

/* ---- downloading -------------------------------------------------------- */

static char *get(const char *rel, size_t max, size_t *len)
{
    char url[512], most[32];
    snprintf(url, sizeof url, LW_GALLERY_URL "%s", rel);
    snprintf(most, sizeof most, "%zu", max);
    char *curl[] = {"curl", "-fsS", "--proto", LW_GALLERY_PROTO, "--connect-timeout", "15", "--speed-limit", "1000", "--speed-time", "20",
                    "--max-filesize", most, "--", url, NULL};
    char *wget[] = {"wget", "-q", "-T", "20", "-t", "2", "--max-redirect=0", "-O", "-", "--", url, NULL};
    char *body = malloc(max + 2);
    if (body && (run_capture(curl, body, max + 2, len) || (!on_path("curl") && run_capture(wget, body, max + 2, len))) &&
        *len && *len <= max) return body;
    free(body);
    return NULL;
}

static bool sha_is(const char *data, size_t len, const char *hex)
{
    char *s = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)data, len);
    bool ok = s && !strcmp(s, hex);
    g_free(s);
    return ok;
}

static bool file_is(const char *path, const char *hex)
{
    char *data;
    gsize len;
    if (!g_file_get_contents(path, &data, &len, NULL)) return false;
    bool ok = sha_is(data, len, hex);
    g_free(data);
    return ok;
}

/* rel, if its fingerprint is right, at path (written beside it first: g_file_set_contents). */
static bool download_to(const char *rel, const char *hex, const char *path, size_t max)
{
    size_t len;
    if (file_is(path, hex)) return true;
    char *body = get(rel, max, &len);
    bool ok = body && sha_is(body, len, hex) && g_file_set_contents(path, body, (gssize)len, NULL);
    free(body);
    return ok;
}

/* ---- signed.txt ----------------------------------------------------------
       livewall gallery 1\n
       seq <n>\n                          raised at every signing
       <id> <sha256> <preview sha256>\n   one line per wallpaper
       sig <128 hex>\n                    ECDSA P-256 over the SHA-256 of all above */

typedef struct { unsigned char *data; unsigned size; } Datum; /* gnutls_datum_t */
enum { TLS_CURVE_P256 = 2, TLS_ECDSA_SHA256 = 14 };           /* gnutls.h; part of its fixed interface */

static bool hex_bytes(const char *s, unsigned char *out, int n)
{
    for (int i = 0; i < n; i++) {
        int a = g_ascii_xdigit_value(s[2 * i]), b = a < 0 ? -1 : g_ascii_xdigit_value(s[2 * i + 1]);
        if (b < 0) return false;
        out[i] = (unsigned char)(a * 16 + b);
    }
    return true;
}

static struct {
    int (*init)(void **key);
    void (*deinit)(void *key);
    int (*import)(void *key, int curve, const Datum *x, const Datum *y);
    int (*encode)(Datum *sig, const Datum *r, const Datum *s);
    int (*verify)(void *key, int algo, unsigned flags, const Datum *data, const Datum *sig);
    void (**free)(void *);
} tls;

static bool tls_load(void)
{
    static void *lib;
    if (tls.free) return true;
    if (!lib && !(lib = dlopen("libgnutls.so.30", RTLD_NOW | RTLD_LOCAL))) return false;
    *(void **)&tls.init = dlsym(lib, "gnutls_pubkey_init");
    *(void **)&tls.deinit = dlsym(lib, "gnutls_pubkey_deinit");
    *(void **)&tls.import = dlsym(lib, "gnutls_pubkey_import_ecc_raw");
    *(void **)&tls.encode = dlsym(lib, "gnutls_encode_rs_value");
    *(void **)&tls.verify = dlsym(lib, "gnutls_pubkey_verify_data2");
    if (!tls.init || !tls.deinit || !tls.import || !tls.encode || !tls.verify) return false;
    *(void **)&tls.free = dlsym(lib, "gnutls_free");
    return tls.free != NULL;
}

static bool signature_ok(const char *text, size_t len, const char *sighex)
{
    unsigned char rs[64], xy[64];
    Datum r = {rs, 32}, s = {rs + 32, 32}, x = {xy, 32}, y = {xy + 32, 32}, data = {(unsigned char *)text, (unsigned)len}, sig = {0};
    bool good = false;
    if (!hex_bytes(sighex, rs, 64) || tls.encode(&sig, &r, &s) < 0) return false;
    for (size_t k = 0; k < sizeof kKeys / sizeof *kKeys && !good; k++) {
        void *key = NULL;
        if (strlen(kKeys[k]) != 128 || !hex_bytes(kKeys[k], xy, 64) || tls.init(&key) < 0) continue;
        good = tls.import(key, TLS_CURVE_P256, &x, &y) >= 0 && tls.verify(key, TLS_ECDSA_SHA256, 0, &data, &sig) >= 0;
        tls.deinit(key);
    }
    (*tls.free)(sig.data);
    return good;
}

static bool lower_hex(const char *s, int n)
{
    for (int i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
    return true;
}

static bool id_ok(const char *s, size_t n)
{
    if (n < 3 || n > 40 || s[0] == '-' || s[n - 1] == '-') return false;
    for (size_t i = 0; i < n; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-')) return false;
    return true;
}

/* The list's lines ("<id> <sha> <sha>\n" each) and its number. False if anything is off. */
static bool parse_signed(const char *t, size_t len, bool verify, unsigned long *seq, const char **lines, const char **end)
{
    static const char head[] = "livewall gallery 1\nseq ";
    const size_t hn = sizeof head - 1, tail = 5 + 128 + 1; /* "\nsig " hex "\n" */
    if (len < hn + 2 + tail || memcmp(t, head, hn) || t[len - 1] != '\n' || memchr(t, 0, len)) return false;
    const char *sig = t + len - 129;
    if (memcmp(sig - 5, "\nsig ", 5) || !lower_hex(sig, 128)) return false;
    *end = sig - 4; /* the signed part ends with the line before "sig" */
    if (verify && !signature_ok(t, (size_t)(*end - t), sig)) return false;
    char *p;
    if (t[hn] < '0' || t[hn] > '9') return false;
    *seq = strtoul(t + hn, &p, 10);
    if (*p != '\n' || *seq > 400000000) return false;
    *lines = p + 1;
    for (const char *l = *lines; l < *end; ) {
        const char *nl = memchr(l, '\n', (size_t)(*end - l)), *sp = memchr(l, ' ', (size_t)(*end - l));
        if (!nl || !sp || !id_ok(l, (size_t)(sp - l)) || nl - sp != 1 + 64 + 1 + 64 || sp[65] != ' ' ||
            !lower_hex(sp + 1, 64) || !lower_hex(sp + 66, 64)) return false;
        l = nl + 1;
    }
    return true;
}

/* The signed list, 0-ended, to free(). A list older than the last one this PC
   accepted is refused, so one that still had a wallpaper the maintainer has
   since taken off can't be served again. */
static char *signed_fetch(const char **lines, const char **end)
{
    char path[PATH_LEN + 16], dir[PATH_LEN];
    const char *a, *b;
    unsigned long seq, old_seq;
    size_t len;
    char *body = get("signed.txt", SIGNED_MAX, &len), *old = NULL;
    gsize old_len;
    if (!body || !parse_signed(body, len, true, &seq, lines, end) ||
        !user_dir("XDG_DATA_HOME", ".local/share", "livewall/gallery", dir, sizeof dir)) { free(body); return NULL; }
    snprintf(path, sizeof path, "%s/signed.txt", dir);
    if (g_file_get_contents(path, &old, &old_len, NULL) && parse_signed(old, old_len, false, &old_seq, &a, &b) && seq < old_seq) {
        free(body);
        body = NULL;
    } else g_file_set_contents(path, body, (gssize)len, NULL);
    g_free(old);
    return body;
}

static bool is_signed(const GalleryItem *it, const char *lines, const char *end)
{
    char want[200];
    size_t n = (size_t)snprintf(want, sizeof want, "%s %s %s\n", it->id, it->sha, it->psha);
    for (const char *l = lines; l < end; l = (const char *)memchr(l, '\n', (size_t)(end - l)) + 1)
        if ((size_t)(end - l) >= n && !memcmp(l, want, n)) return true;
    return false;
}

/* ---- index.json ---------------------------------------------------------- */

/* One wallpaper. False only if the JSON is broken; *valid: it follows the rules
   (a proper id, files exactly where the gallery puts them, a sensible size). */
static bool read_item(Json *j, GalleryItem *it, bool *valid)
{
    static const char *const exts[] = {".hlsl", ".mp4", ".gif", ".png", ".jpg"};
    char key[24], file[120] = "", preview[120] = "", want[120], sha[80] = "", psha[80] = "", num[32];
    memset(it, 0, sizeof *it);
    *valid = false;
    if (!j_open(j, '{')) return false;
    while (j_member(j, key, sizeof key)) {
        const struct { const char *key; char *out; size_t cap; } text[] = {
            {"id", it->id, sizeof it->id}, {"name", it->name, sizeof it->name}, {"author", it->author, sizeof it->author},
            {"file", file, sizeof file}, {"preview", preview, sizeof preview}, {"sha256", sha, sizeof sha}, {"preview_sha256", psha, sizeof psha}};
        bool done = false;
        for (size_t i = 0; i < sizeof text / sizeof *text && !done; i++)
            if (!strcmp(key, text[i].key)) { if (!j_string(j, text[i].out, text[i].cap)) return false; done = true; }
        if (!done && (!strcmp(key, "size") || !strcmp(key, "likes"))) {
            if (!j_raw(j, num, sizeof num)) return false;
            *(key[0] == 's' ? &it->size : &it->likes) = (unsigned)strtoul(num, NULL, 10);
        } else if (!done && !j_skip(j)) return false;
    }
    if (!id_ok(it->id, strlen(it->id)) || !it->name[0] || strlen(sha) != 64 || !lower_hex(sha, 64) || strlen(psha) != 64 ||
        !lower_hex(psha, 64) || !it->size || it->size > FILE_MAX) return true;
    memcpy(it->sha, sha, 65);
    memcpy(it->psha, psha, 65);
    for (size_t i = 0; i < sizeof exts / sizeof *exts; i++) {
        snprintf(want, sizeof want, "w/%s/wallpaper%s", it->id, exts[i]);
        if (!strcmp(file, want)) snprintf(it->ext, sizeof it->ext, "%s", exts[i]);
    }
    snprintf(want, sizeof want, "w/%s/preview.png", it->id);
    *valid = it->ext[0] && !strcmp(preview, want);
    return true;
}

static int by_likes(const void *a, const void *b, void *base)
{
    const GalleryItem *x = a, *y = b;
    (void)base;
    return x->likes == y->likes ? 0 : x->likes < y->likes ? 1 : -1;
}

int gallery_fetch(GalleryItem *items, int max)
{
    size_t len;
    const char *lines, *end;
    int n = 0;
    if (!tls_load()) return GALLERY_NO_CHECKER;
    char *body = get("index.json", INDEX_MAX, &len);
    if (!body) return GALLERY_UNREACHED;
    char *list = signed_fetch(&lines, &end);
    if (!list) { free(body); return GALLERY_BAD_SIGNATURE; }
    Json j = {body, body + len};
    bool ok = j_find(&j, "wallpapers") && j_open(&j, '[');
    while (ok && j_item(&j)) {
        GalleryItem it;
        bool valid;
        if (!read_item(&j, &it, &valid)) break;
        if (valid && n < max && is_signed(&it, lines, end)) items[n++] = it;
    }
    free(list);
    free(body);
    /* most liked first; equal ones keep the list's order (a stable sort) */
    if (n) g_qsort_with_data(items, n, sizeof *items, by_likes, NULL);
    return ok ? n : GALLERY_UNREACHED;
}

/* ---- files --------------------------------------------------------------- */

bool gallery_preview(const GalleryItem *it, char *path, size_t cap)
{
    char dir[PATH_LEN - 64], rel[96];
    if (!user_dir("XDG_CACHE_HOME", ".cache", "livewall/gallery", dir, sizeof dir)) return false;
    snprintf(path, cap, "%s/%s.png", dir, it->id);
    snprintf(rel, sizeof rel, "w/%s/preview.png", it->id);
    return download_to(rel, it->psha, path, PREVIEW_MAX);
}

/* The name the library shows comes from the file's name: the wallpaper's own,
   but only plain, safe characters of it. */
bool gallery_local_path(const GalleryItem *it, char *path, size_t cap)
{
    char name[44], sub[96], dir[PATH_LEN - 64];
    int n = 0;
    for (const char *s = it->name; *s && n < 40; s++)
        if (g_ascii_isalnum(*s) || *s == '-' || *s == '\'' || (*s == ' ' && n && name[n - 1] != ' ')) name[n++] = *s;
    while (n && name[n - 1] == ' ') n--;
    name[n] = 0;
    snprintf(sub, sizeof sub, "livewall/gallery/%s", it->id);
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(dir, sizeof dir, "%s/%s", x, sub); /* named only: nothing is created here */
    else snprintf(dir, sizeof dir, "%s/.local/share/%s", h ? h : ".", sub);
    return (size_t)snprintf(path, cap, "%s/%s%s", dir, n ? name : it->id, it->ext) < cap;
}

bool gallery_install(const GalleryItem *it)
{
    char path[PATH_LEN], sub[96], dir[PATH_LEN], rel[96];
    snprintf(sub, sizeof sub, "livewall/gallery/%s", it->id);
    if (!user_dir("XDG_DATA_HOME", ".local/share", sub, dir, sizeof dir) || !gallery_local_path(it, path, sizeof path)) return false;
    snprintf(rel, sizeof rel, "w/%s/wallpaper%s", it->id, it->ext);
    return download_to(rel, it->sha, path, FILE_MAX);
}
