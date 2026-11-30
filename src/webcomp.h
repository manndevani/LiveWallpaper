/* webcomp.h - the web page helper's DirectComposition visual (webcomp.cpp). */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

void *webcomp_init(HWND wnd); /* the visual (an IUnknown) WebView2 draws into, or NULL */
void webcomp_scale(float scale);  /* stretch what the page draws by this much */
void webcomp_free(void);

#ifdef __cplusplus
}
#endif
