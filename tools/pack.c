/* pack.c - a build tool (build.bat): joins the scene player's files into one
 * block and compresses it with LZMS (Windows' Compression API), for
 * livewall.exe's resources. The web helper unpacks it (web.c, scene mode).
 *
 *   pack <out.bin> <file>...    each file is stored under its own name (no folder)
 *
 * The block before compressing, per file: name length (2 bytes), the name
 * (ASCII), size (4 bytes), the bytes. Little-endian.
 *
 * In .js files, lines that are only a // comment are emptied (their line break
 * stays, so line numbers in error reports still match the source). About a
 * fifth of the player is such comments. A "// [COMBO]" line stays: in the
 * shaders inside base.js it is a setting with its default, not a comment
 * (until 2026-12-25 it went too, and lighting and fog lost their defaults). */
#include <windows.h>
#include <compressapi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "cabinet.lib")

/* Empties every line whose first characters after spaces are //, in place;
   returns the new size. The shaders in the player's multi-line strings have
   such lines too; only their [COMBO] ones mean something. */
static long drop_comment_lines(unsigned char *p, long size)
{
    long r = 0, w = 0;
    while (r < size) {
        long s = r, e;
        while (s < size && (p[s] == ' ' || p[s] == '\t'))
            s++;
        for (e = s; e < size && p[e] != '\n' && p[e] != '\r'; e++)
            ;
        if (!(e - s >= 2 && p[s] == '/' && p[s + 1] == '/') || (e - s >= 10 && !memcmp(p + s, "// [COMBO]", 10)))
            while (r < e)
                p[w++] = p[r++];
        for (; r + 9 <= e; r++)
            if (!memcmp(p + r, "[COMBO] {", 9)) { /* written another way: the build stops, rather than lose it */
                fprintf(stderr, "pack: a [COMBO] line would be lost: %.*s\n", (int)(e - s), (const char *)p + s);
                exit(1);
            }
        r = e;
        if (r < size) { /* the line's own break */
            int crlf = p[r] == '\r' && r + 1 < size && p[r + 1] == '\n';
            p[w++] = p[r++];
            if (crlf)
                p[w++] = p[r++];
        }
    }
    return w;
}

/* The player's files share one global scope, so a top-level function with the
   same name in two files silently replaces the first (2026-12-14: a cover-colour
   hsvToRgb returning 0..255 replaced the particles' one). Fails the build on that. */
static char g_fn[4096][64];
static int g_fn_file[4096], g_fn_count;

static int check_functions(const unsigned char *p, long size, int file, const char *name)
{
    long r = 0;
    while (r < size) {
        long s = r, e;
        for (e = s; e < size && p[e] != '\n'; e++)
            ;
        if (e - s > 6 && !memcmp(p + s, "async ", 6))
            s += 6;
        if (e - s > 9 && !memcmp(p + s, "function ", 9)) {
            char fn[64];
            int k = 0, j;
            for (s += 9; s < e && k < 63 && (isalnum(p[s]) || p[s] == '_' || p[s] == '$'); s++)
                fn[k++] = (char)p[s];
            fn[k] = 0;
            for (j = 0; j < g_fn_count; j++)
                if (!strcmp(g_fn[j], fn) && g_fn_file[j] != file) {
                    fprintf(stderr, "pack: function %s in %s is already defined in another player file\n", fn, name);
                    return 0;
                }
            if (k && g_fn_count < 4096) {
                strcpy(g_fn[g_fn_count], fn);
                g_fn_file[g_fn_count++] = file;
            }
        }
        r = e + 1;
    }
    return 1;
}

int main(int argc, char **argv)
{
    size_t cap = 1 << 20, used = 0, out_size = 0;
    DWORD block = 1 << 20;
    unsigned char *raw = malloc(cap), *out;
    COMPRESSOR_HANDLE c;
    FILE *f;
    int i;

    if (argc < 3) {
        fprintf(stderr, "pack <out.bin> <file>...\n");
        return 1;
    }
    for (i = 2; i < argc; i++) {
        const char *name = strrchr(argv[i], '\\');
        unsigned short n;
        long size;
        name = name ? name + 1 : argv[i];
        n = (unsigned short)strlen(name);
        if (!(f = fopen(argv[i], "rb"))) {
            fprintf(stderr, "pack: can't read %s\n", argv[i]);
            return 1;
        }
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        while (used + 6 + n + (size_t)size > cap)
            raw = realloc(raw, cap *= 2);
        memcpy(raw + used, &n, 2);
        memcpy(raw + used + 2, name, n);
        memcpy(raw + used + 2 + n, &size, 4);
        fread(raw + used + 6 + n, 1, (size_t)size, f);
        fclose(f);
        if (n > 3 && !strcmp(name + n - 3, ".js")) {
            if (!check_functions(raw + used + 6 + n, size, i, name))
                return 1;
            size = drop_comment_lines(raw + used + 6 + n, size);
        }
        memcpy(raw + used + 2 + n, &size, 4);
        used += 6 + n + (size_t)size;
    }
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, NULL, &c)) {
        fprintf(stderr, "pack: no LZMS compressor\n");
        return 1;
    }
    /* What is alike in a block is stored once. Bigger blocks than Windows picks by itself: 622 KB became 566. */
    SetCompressorInformation(c, COMPRESS_INFORMATION_CLASS_BLOCK_SIZE, &block, sizeof block);
    Compress(c, raw, used, NULL, 0, &out_size); /* asks for the size */
    out = malloc(out_size);
    if (!Compress(c, raw, used, out, out_size, &out_size)) {
        fprintf(stderr, "pack: compressing failed (%lu)\n", GetLastError());
        return 1;
    }
    CloseCompressor(c);
    if (!(f = fopen(argv[1], "wb"))) {
        fprintf(stderr, "pack: can't write %s\n", argv[1]);
        return 1;
    }
    fwrite(out, 1, out_size, f);
    fclose(f);
    printf("Packed %d files, %zu -> %zu bytes\n", argc - 2, used, out_size);
    return 0;
}
