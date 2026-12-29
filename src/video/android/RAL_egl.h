/* RAL: Android EGL overrides for FNA3D's gl4es and Zink backends. */
#ifndef RAL_egl_h_
#define RAL_egl_h_

#include "RAL_androidgl.h"
#include "SDL_loadso.h"
#include "SDL_log.h"

/* Prefer Zink's entry points only after OSMesa has a current context. */
static void *RAL_EGL_GetOSMesaProcAddress(void *handle, const char *proc)
{
    void *(*get_current_context)(void);
    void *(*get_proc_address)(const char *);
    void *address;

    if (!handle || !RAL_OSMesaLibrary()) {
        return NULL;
    }
    get_current_context = (void *(*)(void))SDL_LoadFunction(handle, "OSMesaGetCurrentContext");
    if (!get_current_context || !get_current_context()) {
        return NULL;
    }
    get_proc_address = (void *(*)(const char *))SDL_LoadFunction(handle, "OSMesaGetProcAddress");
    address = get_proc_address ? get_proc_address(proc) : NULL;
    if (address) {
        SDL_Log("SDL_EGL: Using OSMesaGetProcAddress for %s (context ready)", proc);
    }
    return address;
}

/* Even OSMesa-backed Zink uses an ES context on the Android EGL side. */
static EGLint RAL_EGL_GetGLESVersion(void)
{
    const char *driver = SDL_getenv("FNA3D_OPENGL_DRIVER");
    EGLint version = 3;

    if (!driver) {
        return 0;
    }
    if (SDL_strcasecmp(driver, "gl4es") == 0) {
        const char *libgl_es = SDL_getenv("LIBGL_ES");
        if (libgl_es && SDL_strcmp(libgl_es, "2") == 0) {
            version = 2;
        }
    } else if (SDL_strcasecmp(driver, "zink") != 0 && SDL_strcasecmp(driver, "zink25") != 0) {
        return 0;
    }
    SDL_Log("SDL_EGL: Creating GLES %d context for %s (using ES API)", version, driver);
    return version;
}

#endif /* RAL_egl_h_ */
