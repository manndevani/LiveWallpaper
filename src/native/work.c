/* work.c - see work.h. A few threads that take jobs off a list, and end with work_close. */
#include "native.h"
#include "work.h"

enum { MOST = 8 }; /* threads: more gave nothing (docs/FINDINGS.md, 2026-12-26) */
enum { WAITING = 1, RUNNING, DONE };

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE Thread;
typedef SRWLOCK Lock;
typedef CONDITION_VARIABLE Bell;
#define LOCK(l) AcquireSRWLockExclusive(l)
#define UNLOCK(l) ReleaseSRWLockExclusive(l)
#define WAIT(b, l) SleepConditionVariableSRW(b, l, INFINITE, 0)
#define RING(b) WakeConditionVariable(b)
#define RING_ALL(b) WakeAllConditionVariable(b)
#define THREAD(name) static DWORD WINAPI name(void *with)
static int cores(void)
{
    SYSTEM_INFO i;
    GetSystemInfo(&i);
    return (int)i.dwNumberOfProcessors;
}
static uint64_t memory(void)
{
    MEMORYSTATUSEX m = { sizeof m };
    return GlobalMemoryStatusEx(&m) ? m.ullTotalPhys : 0;
}
static int begin(Thread *t, LPTHREAD_START_ROUTINE run, void *with) { return (*t = CreateThread(NULL, 0, run, with, 0, NULL)) != NULL; }
static void finish(Thread t)
{
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}
#else
#include <pthread.h>
#include <unistd.h>
typedef pthread_t Thread;
typedef pthread_mutex_t Lock;
typedef pthread_cond_t Bell;
#define LOCK(l) pthread_mutex_lock(l)
#define UNLOCK(l) pthread_mutex_unlock(l)
#define WAIT(b, l) pthread_cond_wait(b, l)
#define RING(b) pthread_cond_signal(b)
#define RING_ALL(b) pthread_cond_broadcast(b)
#define THREAD(name) static void *name(void *with)
static int cores(void) { return (int)sysconf(_SC_NPROCESSORS_ONLN); }
static uint64_t memory(void) { return (uint64_t)sysconf(_SC_PHYS_PAGES) * (uint64_t)sysconf(_SC_PAGESIZE); }
static int begin(Thread *t, void *(*run)(void *), void *with) { return !pthread_create(t, NULL, run, with); }
static void finish(Thread t) { pthread_join(t, NULL); }
#endif

struct Work {
    Lock lock;
    Bell more, done;     /* a job was added; one was done */
    Job *first, *last;
    Thread thread[MOST];
    int threads, most, idle, quit;
};

/* Both with the lock held; do_it lets go of it meanwhile. */
static Job *take(Work *w)
{
    Job *j = w->first;
    w->first = j->next;
    if (!w->first)
        w->last = NULL;
    return j;
}

static void do_it(Work *w, Job *j)
{
    j->state = RUNNING;
    UNLOCK(&w->lock);
    j->run(j);
    LOCK(&w->lock);
    j->state = DONE;
    RING_ALL(&w->done);
}

THREAD(worker)
{
    Work *w = with;
    LOCK(&w->lock);
    while (!w->quit)
        if (w->first) {
            do_it(w, take(w));
        } else {
            w->idle++;
            WAIT(&w->more, &w->lock);
            w->idle--;
        }
    UNLOCK(&w->lock);
    return 0;
}

size_t work_room(void)
{
    uint64_t n = memory() / 8;
    return (size_t)(n < 256u << 20 ? 256u << 20 : n > 1u << 30 ? 1u << 30 : n);
}

Work *work_open(void)
{
    int n = cores() - 1; /* this thread works too */
    Work *w = n > 0 ? nat_alloc(sizeof *w) : NULL;
    if (!w)
        return NULL;
    w->most = n < MOST ? n : MOST;
#ifndef _WIN32 /* on Windows, zeros are ready for use */
    pthread_mutex_init(&w->lock, NULL);
    pthread_cond_init(&w->more, NULL);
    pthread_cond_init(&w->done, NULL);
#endif
    return w;
}

void work_add(Work *w, Job *j)
{
    LOCK(&w->lock);
    j->next = NULL;
    j->state = WAITING;
    if (w->last)
        w->last->next = j;
    else
        w->first = j;
    w->last = j;
    if (w->idle)
        RING(&w->more);
    else if (w->threads < w->most && begin(&w->thread[w->threads], worker, w))
        w->threads++;
    UNLOCK(&w->lock);
}

void work_wait(Work *w, Job *j)
{
    LOCK(&w->lock);
    if (j->state == WAITING) {
        Job *b = NULL, *k = w->first;
        while (k && k != j) {
            b = k;
            k = k->next;
        }
        if (k) {
            if (b)
                b->next = j->next;
            else
                w->first = j->next;
            if (w->last == j)
                w->last = b;
            do_it(w, j);
        }
    }
    while (j->state == RUNNING)
        WAIT(&w->done, &w->lock);
    UNLOCK(&w->lock);
}

void work_close(Work *w)
{
    int i;
    if (!w)
        return;
    LOCK(&w->lock);
    w->quit = 1;
    RING_ALL(&w->more);
    UNLOCK(&w->lock);
    for (i = 0; i < w->threads; i++)
        finish(w->thread[i]);
#ifndef _WIN32
    pthread_cond_destroy(&w->more);
    pthread_cond_destroy(&w->done);
    pthread_mutex_destroy(&w->lock);
#endif
    nat_free(w);
}
