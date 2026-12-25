/* egl.c - OpenGL ES, for every livewall program that draws (helper.h). */
#include "helper.h"
#include <stdio.h>

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

EGLDisplay g_egl_dpy;
EGLContext g_egl_ctx;
EGLConfig g_egl_cfg;
char g_card[256];

bool egl_setup(EGLenum platform, void *native)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_dpy =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    g_egl_dpy = get_dpy && platform ? get_dpy(platform, native, NULL) : eglGetDisplay((EGLNativeDisplayType)native);
    if (g_egl_dpy == EGL_NO_DISPLAY || !eglInitialize(g_egl_dpy, NULL, NULL)) {
        lw_log("EGL: no display");
        return false;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint want[] = {
        EGL_SURFACE_TYPE, platform == EGL_PLATFORM_SURFACELESS_MESA ? EGL_PBUFFER_BIT : EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0,
        EGL_NONE,
    };
    EGLint n = 0;
    if (!eglChooseConfig(g_egl_dpy, want, &g_egl_cfg, 1, &n) || n < 1) {
        want[1] = 0; /* surfaceless drivers may list no pbuffer configs */
        if (!eglChooseConfig(g_egl_dpy, want, &g_egl_cfg, 1, &n) || n < 1) {
            lw_log("EGL: no suitable config");
            return false;
        }
    }
    EGLint es3[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE}, es2[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    g_egl_ctx = eglCreateContext(g_egl_dpy, g_egl_cfg, EGL_NO_CONTEXT, es3);
    if (g_egl_ctx == EGL_NO_CONTEXT) g_egl_ctx = eglCreateContext(g_egl_dpy, g_egl_cfg, EGL_NO_CONTEXT, es2);
    if (g_egl_ctx == EGL_NO_CONTEXT) { lw_log("EGL: can't create an OpenGL ES context"); return false; }
    eglMakeCurrent(g_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_egl_ctx);
    snprintf(g_card, sizeof g_card, "%s (%s)", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    lw_log("GPU: %s", g_card);
    return true;
}
bool egl_offscreen(void)
{
    return egl_setup(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY) || egl_setup(0, EGL_DEFAULT_DISPLAY);
}
