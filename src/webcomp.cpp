/* webcomp.cpp - the web page helper's DirectComposition visual.

   For a page drawn below the screen's resolution, WebView2 is hosted
   through a visual instead of a child window: the page draws into a
   smaller area, and the visual is scaled up, so Windows' compositor
   stretches it (as it does for half-resolution shaders). dcomp.dll is
   loaded only here, in the web helper; DirectComposition's header has no C
   interfaces, hence C++. Same rules as settings.cpp: no exceptions, no
   RTTI, no STL, no global constructors. */
#include "common.h"
#include "webcomp.h"
#include <dcomp.h>

typedef HRESULT(WINAPI *CreateDevice2Fn)(IUnknown *, REFIID, void **);

static HMODULE g_dll;
static IDCompositionDesktopDevice *g_dev;
static IDCompositionTarget *g_target;
static IDCompositionVisual2 *g_visual;

extern "C" void *webcomp_init(HWND wnd)
{
    WCHAR path[MAX_PATH];
    CreateDevice2Fn create;
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (!n || n > MAX_PATH - 16)
        return NULL;
    str_cat(path, L"\\dcomp.dll", MAX_PATH);
    g_dll = LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    create = g_dll ? (CreateDevice2Fn)(void *)GetProcAddress(g_dll, "DCompositionCreateDevice2") : NULL;
    if (!create || FAILED(create(NULL, __uuidof(IDCompositionDesktopDevice), (void **)&g_dev)) ||
        FAILED(g_dev->CreateTargetForHwnd(wnd, TRUE, &g_target)) || FAILED(g_dev->CreateVisual(&g_visual)) ||
        FAILED(g_target->SetRoot(g_visual))) {
        webcomp_free();
        return NULL;
    }
    g_visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR);
    g_dev->Commit();
    return g_visual;
}

extern "C" void webcomp_scale(float scale)
{
    D2D_MATRIX_3X2_F m = {{{scale, 0, 0, scale, 0, 0}}};
    if (!g_visual)
        return;
    g_visual->SetTransform(m);
    g_dev->Commit();
}

extern "C" void webcomp_free(void)
{
    RELEASE(g_visual);
    RELEASE(g_target);
    RELEASE(g_dev);
    if (g_dll)
        FreeLibrary(g_dll);
    g_dll = NULL;
}
