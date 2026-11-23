/* memuse.h - how much memory the running wallpaper costs, for the settings
 * window's status bar: the engine and every process it started (the video
 * helper, the web helper and its browser processes). Settings only: it
 * loads pdh.dll, which the engine never does. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    UINT ram_kb; /* private working set, as Task Manager's "Memory" column shows it */
    UINT gpu_kb; /* graphics memory: dedicated plus shared, as Task Manager shows it */
    UINT procs;  /* processes counted */
} MemUse;

/* engine_pid: the engine's process id. FALSE if it can't be measured. */
BOOL memuse_measure(DWORD engine_pid, MemUse *out);
void memuse_close(void);

#ifdef __cplusplus
}
#endif
