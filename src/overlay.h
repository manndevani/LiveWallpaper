/* overlay.h - a see-through picture in a child window under the icons, for
 * the clock. Layered windows don't show there (FINDINGS.md "The desktop
 * clock"), so it goes through DirectComposition. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OVERLAY_STYLE WS_EX_NOREDIRECTIONBITMAP /* what the window has to be made with */
BOOL overlay_open(HWND wnd);
/* Premultiplied BGRA, w * h. Windows keeps showing it. */
BOOL overlay_draw(const void *px, int w, int h);
void overlay_close(void);

#ifdef __cplusplus
}
#endif
