/* scenefold.c - a scene kept as loose files in its folder, as Wallpaper
 * Engine's editor leaves it (and as its own sample scenes are), handed to the
 * scene helper as one package in memory: the helper can't open files itself.
 * The Linux twin of Windows' scenefold.c; the package's layout is in
 * ../src/native/pkg.c. */
#include "lw.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define DEEPEST 12           /* folders in folders */
#define MOST_FILES 8192
#define MOST_BYTES (1u << 30) /* places in a package are 32 bits; the largest scene seen has 130 MB */

typedef struct { char *name; uint32_t size; } One;
typedef struct { One *list; uint32_t files, cap; uint64_t names, bytes; } Folder;

/* Takes dir. Links are left out: a scene comes from strangers. False: too much for a scene. */
static bool walk(Folder *f, int dir, const char *before, int depth)
{
    DIR *d = fdopendir(dir);
    bool ok = true;
    if (!d) { close(dir); return true; }
    for (struct dirent *e; ok && (e = readdir(d)); ) {
        char name[PATH_LEN];
        struct stat st;
        if (e->d_name[0] == '.' || fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
            (size_t)snprintf(name, sizeof name, "%s%s%s", before, *before ? "/" : "", e->d_name) >= sizeof name) continue;
        if (S_ISDIR(st.st_mode) && depth < DEEPEST) {
            int sub = openat(dirfd(d), e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            ok = sub < 0 || walk(f, sub, name, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            if (f->files == MOST_FILES || st.st_size > MOST_BYTES || f->bytes + (uint64_t)st.st_size > MOST_BYTES) { ok = false; break; }
            if (f->files == f->cap) {
                One *more = realloc(f->list, (f->cap = f->cap * 2 + 64) * sizeof *more);
                if (!more) { ok = false; break; }
                f->list = more;
            }
            One *o = &f->list[f->files];
            if (!(o->name = strdup(name))) { ok = false; break; }
            o->size = (uint32_t)st.st_size;
            f->files++;
            f->names += strlen(name);
            f->bytes += o->size;
        }
    }
    closedir(d);
    return ok;
}

/* The folder of that project.json, opened, and what is in it. */
static int look(Folder *f, const char *project)
{
    char dir[PATH_LEN];
    snprintf(dir, sizeof dir, "%s", project);
    char *slash = strrchr(dir, '/');
    if (!slash) return -1;
    *slash = 0;
    int root = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC), again = root < 0 ? -1 : dup(root);
    if (again >= 0 && walk(f, again, "", 0) && f->files) return root;
    if (root >= 0) close(root);
    return -1;
}

static void forget(Folder *f)
{
    for (uint32_t i = 0; i < f->files; i++) free(f->list[i].name);
    free(f->list);
}

static uint8_t *put(uint8_t *to, uint32_t v) { memcpy(to, &v, 4); return to + 4; }

int scenefold_pack(const char *project)
{
    Folder f = {0};
    int root = look(&f, project), out = -1;
    size_t size = 16 + f.files * 12ull + f.names + f.bytes;
    uint8_t *p = MAP_FAILED;
    if (root >= 0 && (out = memfd_create("livewall-scene", MFD_CLOEXEC)) >= 0 && !ftruncate(out, (off_t)size))
        p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, out, 0);
    if (p != MAP_FAILED) {
        uint8_t *t = put(p, 8), *data = p + size - f.bytes;
        uint32_t place = 0;
        memcpy(t, "PKGV0000", 8);
        t = put(t + 8, f.files);
        for (uint32_t i = 0; i < f.files; i++) {
            const One *o = &f.list[i];
            uint32_t n = (uint32_t)strlen(o->name), got = 0;
            int fd = openat(root, o->name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
            t = put(t, n);
            memcpy(t, o->name, n);
            t = put(put(t + n, place), o->size);
            for (ssize_t r; fd >= 0 && got < o->size && (r = pread(fd, data + place + got, o->size - got, got)) > 0; ) got += (uint32_t)r; /* one that got shorter leaves zeros */
            if (fd >= 0) close(fd);
            place += o->size;
        }
        munmap(p, size);
    } else if (out >= 0) { close(out); out = -1; }
    if (root >= 0) close(root);
    forget(&f);
    return out;
}
