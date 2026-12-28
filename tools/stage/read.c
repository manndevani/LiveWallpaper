/* read.c - reads 3D models as livewall does (src/glbdec.c) and writes down what came out of them, to compare Windows
 * and Linux and to try damaged files:
 *     read <out folder or -> <model.glb>
 * A line about it, and in the folder its block (src/model.h) as <name>.block. To build it:
 *     cl /O2 /DLW_READ_TEST tools\stage\read.c src\glbdec.c ole32.lib windowscodecs.lib uuid.lib
 *     gcc -D_GNU_SOURCE -O2 tools/stage/read.c src/glbdec.c linux/modelread.c -lm -ldl -lpthread
 * and node tools/stage/blocks.js <a folder> <another> says how the blocks differ. */
#include "../../src/model.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <wincodec.h>
void *mem_alloc(SIZE_T n) { return calloc(1, n ? n : 1); }
void mem_free(void *p) { free(p); }
UINT64 parse_u64(const WCHAR **s) { (void)s; return 0; }
BOOL read_pictures(void); /* glbdec.c, LW_READ_TEST */
#else
void *nat_alloc(size_t n) { return calloc(1, n ? n : 1); }
void nat_free(void *p) { free(p); }
#endif

int main(int argc, char **argv)
{
    static ModelShare s;
    const char *name;
    BYTE *file, *out;
    long size;
    FILE *f;
    if (argc != 3 || !(f = fopen(argv[2], "rb")))
        return 2;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    rewind(f);
    file = malloc(size + 1);
    if (!file || fread(file, 1, size, f) != (size_t)size)
        return 2;
    fclose(f);
#ifdef _WIN32
    if (!read_pictures())
        return 2;
#endif
    for (name = argv[2] + strlen(argv[2]); name > argv[2] && name[-1] != '/' && name[-1] != '\\'; name--) {}
    s.side = MODEL_MAX_SIDE;
    if (!model_measure(&s, file, (UINT64)size)) {
        printf("%s: refused, %d\n", name, (int)s.why);
        return 1;
    }
    out = calloc(1, (size_t)s.size);
    if (!out || !model_fill(out)) {
        printf("%s: refused while reading\n", name);
        return 1;
    }
    printf("%s: %u parts, %u textures, %u corners, %u indices, %u bones, %u frames, %u shapes, %u deltas, %u KB\n", name,
           s.parts, s.textures, s.vertices, s.indices, s.bones, s.frames, s.shapes, s.deltas, (unsigned)(s.size >> 10));
    if (argv[1][0] != '-') {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s.block", argv[1], name);
        if (!(f = fopen(path, "wb")))
            return 2;
        fwrite(&s, sizeof s, 1, f);
        fwrite(out, 1, (size_t)s.size, f);
        fclose(f);
    }
    return 0;
}
