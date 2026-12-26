/* pack.c - a build tool (build.bat): joins livewall's own scene files into one
 * block and compresses it with LZMS (Windows' Compression API), for
 * livewall.exe's resources. The scene helper unpacks it (scenepack.c).
 *
 *   pack <out.bin> <file>...    each file is stored under its own name (no folder)
 *
 * The block before compressing, per file: name length (2 bytes), the name
 * (ASCII), size (4 bytes), the bytes. Little-endian. */
#include <windows.h>
#include <compressapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "cabinet.lib")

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
