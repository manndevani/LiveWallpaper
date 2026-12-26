/* work.h - what opening a scene does on several processor cores at once: opening pictures, preparing shaders (work.c). */
#pragma once
#include <stddef.h>

typedef struct Job {
    struct Job *next;
    void (*run)(struct Job *j); /* on any thread, so it may only touch what is its own */
    int state;
} Job;
typedef struct Work Work;

size_t work_room(void);          /* bytes that jobs may hold together: an eighth of this PC's memory, 256 MB to 1 GB */

Work *work_open(void);           /* its threads start with the first jobs. NULL: only one core here, or no memory */
void work_add(Work *w, Job *j);  /* j stays its owner's, and must stay where it is until it is done */
void work_wait(Work *w, Job *j); /* until j is done; if no thread has begun it, it is done here */
void work_close(Work *w);        /* jobs nobody began are never done */
