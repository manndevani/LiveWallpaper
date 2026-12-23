/* gallery.h - the community gallery (https://github.com/manndevani/livewall-gallery),
 * the same rules as the Windows version's src/gallery.h: only wallpapers in the
 * maintainer's signed list are shown, every file is checked against the SHA-256
 * in that list before it is used, and it is saved under a name livewall makes
 * itself. Used only by the Settings window, from worker threads: every call
 * waits for the network. */
#pragma once
#include "lw.h"

#define GALLERY_SHARE_URL "https://github.com/manndevani/livewall-gallery/blob/main/SHARING.md"
#define GALLERY_MAX 64

typedef struct {
    char id[44], name[64], author[64];
    char ext[8];                /* ".hlsl", ".mp4", ".gif", ".png", ".jpg" */
    char sha[65], psha[65];     /* of the wallpaper file and of its preview picture */
    unsigned size, likes;
} GalleryItem;

enum { GALLERY_UNREACHED = -1, GALLERY_BAD_SIGNATURE = -2, GALLERY_NO_CHECKER = -3 };
int gallery_fetch(GalleryItem *items, int max);     /* how many, or one of the above */
bool gallery_preview(const GalleryItem *it, char *path, size_t cap);    /* the checked picture, downloaded if needed */
bool gallery_local_path(const GalleryItem *it, char *path, size_t cap); /* where it is once installed */
bool gallery_install(const GalleryItem *it);        /* downloaded, checked and saved there */
