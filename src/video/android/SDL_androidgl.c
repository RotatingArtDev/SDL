/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty. In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

#include "SDL_internal.h"

#if defined(SDL_VIDEO_DRIVER_ANDROID) && defined(SDL_VIDEO_OPENGL_EGL)

#include "../SDL_egl_c.h"
#include "SDL_androidevents.h"
#include "SDL_androidgl.h"
#include "SDL_androidrenderer.h"
#include "SDL_androidvideo.h"
#include "SDL_androidwindow.h"
#include "../../core/android/SDL_android.h"

#include <android/log.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>

#define FPS_SAMPLE_COUNT 5
#define FPS_UPDATE_INTERVAL_NS 100000000LL

static Uint64 frame_times[FPS_SAMPLE_COUNT];
static int frame_index;
static int frame_count;
static Uint64 last_update_ns;
static float fps_current;
static float fps_smoothed;
static float frame_time_ms;
static char fps_env_buffer[64];
static bool fps_initialized;

typedef bool (*OSMesaIsAvailableFn)(void);
typedef bool (*OSMesaIsInitializedFn)(void);
typedef bool (*OSMesaInitFn)(ANativeWindow *);
typedef void (*OSMesaSwapBuffersFn)(void);
typedef SDL_FunctionPointer (*OSMesaGetProcAddressFn)(const char *);

static bool Android_IsOSMesaRequested(void)
{
    const char *fna3d_gl_lib = SDL_getenv("FNA3D_OPENGL_LIBRARY");
    const char *gl_driver = SDL_getenv("SDL_VIDEO_GL_DRIVER");
    const char *current_renderer = Android_GetCurrentRenderer();

    return ((fna3d_gl_lib != NULL) && (SDL_strcasestr(fna3d_gl_lib, "osmesa") != NULL)) ||
           ((gl_driver != NULL) && (SDL_strcasestr(gl_driver, "osmesa") != NULL)) ||
           ((current_renderer != NULL) && (SDL_strcmp(current_renderer, "zink") == 0 ||
                                           SDL_strcmp(current_renderer, "virgl") == 0 ||
                                           SDL_strcmp(current_renderer, "freedreno") == 0));
}

static void *Android_GetMainLibrary(void)
{
    static bool lookup_attempted;
    static void *main_lib;

    if (!lookup_attempted) {
        lookup_attempted = true;
        main_lib = dlopen("libmain.so", RTLD_LAZY | RTLD_LOCAL);
    }

    return main_lib;
}

static bool Android_IsOSMesaInitialized(void)
{
    static bool lookup_attempted;
    static OSMesaIsInitializedFn osm_is_initialized;

    if (!Android_IsOSMesaRequested()) {
        return false;
    }

    if (!lookup_attempted) {
        void *main_lib = Android_GetMainLibrary();
        lookup_attempted = true;
        if (main_lib) {
            osm_is_initialized = (OSMesaIsInitializedFn)dlsym(main_lib, "osm_renderer_is_initialized");
        }
    }

    return osm_is_initialized ? osm_is_initialized() : false;
}

static Uint64 Android_GetTimeNS(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (Uint64)ts.tv_sec * 1000000000ULL + (Uint64)ts.tv_nsec;
}

static void Android_InitFPSTracking(void)
{
    if (fps_initialized) {
        return;
    }

    fps_initialized = true;
    SDL_zeroa(frame_times);
    frame_index = 0;
    frame_count = 0;
    last_update_ns = Android_GetTimeNS();
    fps_current = 0.0f;
    fps_smoothed = 0.0f;
    frame_time_ms = 0.0f;
    SDL_setenv_unsafe("RAL_FPS", "0", 1);
    SDL_setenv_unsafe("RAL_FRAME_TIME", "0", 1);
}

static void Android_UpdateFPS(void)
{
    Uint64 current_ns = Android_GetTimeNS();
    Uint64 elapsed_ns;

    frame_times[frame_index] = current_ns;
    frame_index = (frame_index + 1) % FPS_SAMPLE_COUNT;
    if (frame_count < FPS_SAMPLE_COUNT) {
        ++frame_count;
    }

    elapsed_ns = current_ns - last_update_ns;
    if (elapsed_ns < FPS_UPDATE_INTERVAL_NS) {
        return;
    }
    last_update_ns = current_ns;

    if (frame_count >= 2) {
        int oldest_index = (frame_index - frame_count + FPS_SAMPLE_COUNT) % FPS_SAMPLE_COUNT;
        int newest_index = (frame_index - 1 + FPS_SAMPLE_COUNT) % FPS_SAMPLE_COUNT;
        Uint64 oldest_time = frame_times[oldest_index];
        Uint64 newest_time = frame_times[newest_index];

        if (newest_time > oldest_time) {
            Uint64 window_duration_ns = newest_time - oldest_time;
            int frame_intervals = frame_count - 1;

            fps_current = (float)frame_intervals * 1000000000.0f / (float)window_duration_ns;
            frame_time_ms = (float)window_duration_ns / (float)frame_intervals / 1000000.0f;
            fps_smoothed = (fps_smoothed <= 0.0f) ? fps_current : (fps_smoothed * 0.5f + fps_current * 0.5f);
        }
    }

    SDL_snprintf(fps_env_buffer, sizeof(fps_env_buffer), "%.1f", fps_smoothed);
    SDL_setenv_unsafe("RAL_FPS", fps_env_buffer, 1);
    SDL_snprintf(fps_env_buffer, sizeof(fps_env_buffer), "%.2f", frame_time_ms);
    SDL_setenv_unsafe("RAL_FRAME_TIME", fps_env_buffer, 1);
}

static bool Android_InitOSMesaContext(SDL_Window *window)
{
    void *main_lib = Android_GetMainLibrary();
    OSMesaIsAvailableFn osm_is_available;
    OSMesaIsInitializedFn osm_is_initialized;
    OSMesaInitFn osm_init;
    SDL_WindowData *data;
    ANativeWindow *native_window;

    if (!main_lib) {
        return SDL_SetError("Failed to load OSMesa bridge library");
    }

    osm_is_available = (OSMesaIsAvailableFn)dlsym(main_lib, "osm_renderer_is_available");
    osm_is_initialized = (OSMesaIsInitializedFn)dlsym(main_lib, "osm_renderer_is_initialized");
    osm_init = (OSMesaInitFn)dlsym(main_lib, "osm_renderer_init");

    if (!osm_is_available || !osm_is_initialized || !osm_init) {
        return SDL_SetError("Failed to load OSMesa bridge functions");
    }

    if (osm_is_initialized()) {
        return true;
    }

    if (!osm_is_available()) {
        return SDL_SetError("OSMesa bridge is not available");
    }

    data = window ? window->internal : NULL;
    native_window = data ? data->native_window : NULL;
    if (!native_window) {
        return SDL_SetError("Native window is NULL, cannot initialize OSMesa");
    }

    if (!osm_init(native_window)) {
        return SDL_SetError("OSMesa context initialization failed");
    }

    return true;
}

bool Android_GLES_MakeCurrent(SDL_VideoDevice *_this, SDL_Window *window, SDL_GLContext context)
{
    if (window && context && Android_IsOSMesaInitialized()) {
        return true;
    }

    return SDL_EGL_MakeCurrent(_this,
                               window ? window->internal->egl_surface : EGL_NO_SURFACE,
                               context);
}

SDL_GLContext Android_GLES_CreateContext(SDL_VideoDevice *_this, SDL_Window *window)
{
    SDL_GLContext result;

    if (!Android_WaitActiveAndLockActivity()) {
        return NULL;
    }

    if (Android_IsOSMesaRequested()) {
        if (!Android_InitOSMesaContext(window)) {
            Android_UnlockActivityMutex();
            return NULL;
        }
        Android_UnlockActivityMutex();
        return (SDL_GLContext)(void *)1;
    }

    if (!window || !window->internal) {
        SDL_SetError("Missing Android window data");
        Android_UnlockActivityMutex();
        return NULL;
    }

    result = SDL_EGL_CreateContext(_this, window->internal->egl_surface);

    Android_UnlockActivityMutex();

    return result;
}

bool Android_GLES_SwapWindow(SDL_VideoDevice *_this, SDL_Window *window)
{
    bool result;

    Android_InitFPSTracking();
    Android_UpdateFPS();

    Android_LockActivityMutex();

    if (Android_IsOSMesaInitialized()) {
        static bool lookup_attempted;
        static OSMesaSwapBuffersFn osm_swap_buffers;

        if (!lookup_attempted) {
            void *main_lib = Android_GetMainLibrary();
            lookup_attempted = true;
            if (main_lib) {
                osm_swap_buffers = (OSMesaSwapBuffersFn)dlsym(main_lib, "osm_swap_buffers");
            }
        }

        if (osm_swap_buffers) {
            osm_swap_buffers();
            Android_UnlockActivityMutex();
            return true;
        }
    }

    result = SDL_EGL_SwapBuffers(_this, window->internal->egl_surface);

    Android_UnlockActivityMutex();

    return result;
}

bool Android_GLES_LoadLibrary(SDL_VideoDevice *_this, const char *path)
{
    const char *current_renderer = Android_GetCurrentRenderer();
    const char *egl_lib_path = Android_GetCurrentRendererLibPath();
    const char *custom_egl_path;

    if (current_renderer && SDL_strcmp(current_renderer, "native") != 0 && SDL_strcmp(current_renderer, "none") != 0) {
        const char *fna3d_ogl_lib = SDL_getenv("FNA3D_OPENGL_LIBRARY");
        const char *fna3d_driver = SDL_getenv("FNA3D_OPENGL_DRIVER");
        const char *gl_driver = SDL_getenv("SDL_VIDEO_GL_DRIVER");
        const char *osmesa_gl_lib = NULL;
        bool is_zink = (SDL_strcmp(current_renderer, "zink") == 0 ||
                        SDL_strcmp(current_renderer, "virgl") == 0 ||
                        SDL_strcmp(current_renderer, "freedreno") == 0 ||
                        ((fna3d_driver != NULL) && (SDL_strcasecmp(fna3d_driver, "zink") == 0 ||
                                                    SDL_strcasecmp(fna3d_driver, "zink25") == 0)));
        bool is_osmesa = ((fna3d_ogl_lib != NULL) && (SDL_strcasestr(fna3d_ogl_lib, "osmesa") != NULL)) ||
                         ((egl_lib_path != NULL) && (SDL_strcasestr(egl_lib_path, "osmesa") != NULL));

        if ((fna3d_ogl_lib != NULL) && (SDL_strcasestr(fna3d_ogl_lib, "osmesa") != NULL)) {
            osmesa_gl_lib = fna3d_ogl_lib;
        } else if ((gl_driver != NULL) && (SDL_strcasestr(gl_driver, "osmesa") != NULL)) {
            osmesa_gl_lib = gl_driver;
        } else if ((egl_lib_path != NULL) && (SDL_strcasestr(egl_lib_path, "osmesa") != NULL)) {
            osmesa_gl_lib = egl_lib_path;
        }

        if (is_zink) {
            const char *vulkan_ptr = SDL_getenv("VULKAN_PTR");

            if (!vulkan_ptr || !*vulkan_ptr) {
                void *vulkan_handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_NOLOAD | RTLD_GLOBAL);
                if (!vulkan_handle) {
                    vulkan_handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_GLOBAL);
                }
                if (vulkan_handle) {
                    char envval[64];
                    SDL_snprintf(envval, sizeof(envval), "%p", vulkan_handle);
                    SDL_setenv_unsafe("VULKAN_PTR", envval, 1);
                }
            }
        }

        if (is_osmesa) {
            return SDL_EGL_LoadLibrary(_this, osmesa_gl_lib, (NativeDisplayType)0, 0);
        }

        return SDL_EGL_LoadLibrary(_this, egl_lib_path ? egl_lib_path : path, (NativeDisplayType)0, 0);
    }

    custom_egl_path = SDL_getenv("FNA3D_OPENGL_LIBRARY");
    if (custom_egl_path && *custom_egl_path) {
        return SDL_EGL_LoadLibrary(_this, custom_egl_path, (NativeDisplayType)0, 0);
    }

    return SDL_EGL_LoadLibrary(_this, path, (NativeDisplayType)0, 0);
}

SDL_FunctionPointer Android_GLES_GetProcAddress(SDL_VideoDevice *_this, const char *proc)
{
    SDL_FunctionPointer retval;

    if (Android_IsOSMesaRequested()) {
        const char *fna3d_gl_lib = SDL_getenv("FNA3D_OPENGL_LIBRARY");
        const char *gl_driver = SDL_getenv("SDL_VIDEO_GL_DRIVER");
        const char *osmesa_gl_lib = NULL;

        if ((fna3d_gl_lib != NULL) && (SDL_strcasestr(fna3d_gl_lib, "osmesa") != NULL)) {
            osmesa_gl_lib = fna3d_gl_lib;
        } else if ((gl_driver != NULL) && (SDL_strcasestr(gl_driver, "osmesa") != NULL)) {
            osmesa_gl_lib = gl_driver;
        }

        if (!Android_IsOSMesaInitialized()) {
            return NULL;
        }

        if (osmesa_gl_lib && *osmesa_gl_lib) {
            static bool lookup_attempted;
            static OSMesaGetProcAddressFn osmesa_get_proc_address;

            if (!lookup_attempted) {
                void *osmesa_lib = dlopen(osmesa_gl_lib, RTLD_LAZY | RTLD_LOCAL);
                lookup_attempted = true;
                if (osmesa_lib) {
                    osmesa_get_proc_address = (OSMesaGetProcAddressFn)dlsym(osmesa_lib, "OSMesaGetProcAddress");
                }
            }

            if (osmesa_get_proc_address) {
                retval = osmesa_get_proc_address(proc);
                if (retval) {
                    return retval;
                }
            }
        }
    }

    {
        const char *fna3d_gl_lib = SDL_getenv("FNA3D_OPENGL_LIBRARY");
        bool is_osmesa = (fna3d_gl_lib != NULL) && (SDL_strcasestr(fna3d_gl_lib, "osmesa") != NULL);

        if (fna3d_gl_lib && !is_osmesa) {
            static bool custom_gl_init_attempted;
            static void *custom_gl_lib;

            if (!custom_gl_init_attempted) {
                custom_gl_init_attempted = true;
                custom_gl_lib = dlopen(fna3d_gl_lib, RTLD_LAZY | RTLD_NOLOAD);
                if (!custom_gl_lib) {
                    custom_gl_lib = dlopen(fna3d_gl_lib, RTLD_LAZY | RTLD_LOCAL);
                }
            }

            if (custom_gl_lib) {
                retval = (SDL_FunctionPointer)dlsym(custom_gl_lib, proc);
                if (retval) {
                    return retval;
                }
            }
        }
    }

    retval = SDL_EGL_GetProcAddressInternal(_this, proc);

    if (!retval) {
        static bool gles2_init_attempted;
        static void *gles2_lib;

        if (!gles2_init_attempted) {
            gles2_init_attempted = true;
            gles2_lib = dlopen("libGLESv2.so", RTLD_LAZY | RTLD_NOLOAD);
            if (!gles2_lib) {
                gles2_lib = dlopen("libGLESv2.so", RTLD_LAZY | RTLD_LOCAL);
            }
        }

        if (gles2_lib) {
            retval = (SDL_FunctionPointer)dlsym(gles2_lib, proc);
        }
    }

    return retval;
}

void Android_GLES_UnloadLibrary(SDL_VideoDevice *_this)
{
    SDL_EGL_UnloadLibrary(_this);
}

bool Android_GLES_SetSwapInterval(SDL_VideoDevice *_this, int interval)
{
    return SDL_EGL_SetSwapInterval(_this, interval);
}

bool Android_GLES_GetSwapInterval(SDL_VideoDevice *_this, int *interval)
{
    return SDL_EGL_GetSwapInterval(_this, interval);
}

bool Android_GLES_DestroyContext(SDL_VideoDevice *_this, SDL_GLContext context)
{
    if (Android_IsOSMesaInitialized()) {
        return true;
    }

    return SDL_EGL_DestroyContext(_this, context);
}

#endif // SDL_VIDEO_DRIVER_ANDROID
