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

#ifdef SDL_VIDEO_DRIVER_ANDROID

#include "SDL_androidgl.h"
#include "SDL_androidrenderer.h"

#include <android/log.h>
#include <dlfcn.h>
#include <unistd.h>

#define LOG_TAG "SDL_Renderer"
#define RAL_LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define RAL_LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define RAL_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static const SDL_AndroidRendererBackend renderer_backends[] = {
    { "native", NULL, NULL, false },
    { "gl4es", "libEGL_gl4es.so", "libGL_gl4es.so", true },
    { "angle", "libEGL_angle.so", "libGLESv2_angle.so", true },
    { "mobileglues", "libmobileglues.so", "libmobileglues.so", true },
    { "zink", "libOSMesa.so", "libOSMesa.so", true },
    { "virgl", "libOSMesa.so", "libOSMesa.so", true },
    { "freedreno", "libOSMesa.so", "libOSMesa.so", true },
    { "dxvk", NULL, NULL, true },
    { NULL, NULL, NULL, false }
};

static const SDL_AndroidRendererBackend *current_renderer;
static void *renderer_handle;
static void *gles_handle;

static const SDL_AndroidRendererBackend *Android_FindRendererBackend(const char *name)
{
    if (!name || !*name) {
        return &renderer_backends[0];
    }

    for (int i = 0; renderer_backends[i].name; ++i) {
        if (SDL_strcasecmp(renderer_backends[i].name, name) == 0) {
            return &renderer_backends[i];
        }
    }

    RAL_LOGW("Unknown renderer '%s', falling back to native", name);
    return &renderer_backends[0];
}

static const char *Android_GetRendererFromEnv(void)
{
    const char *ralcore_renderer = SDL_getenv("RALCORE_RENDERER");
    const char *ralcore_egl = SDL_getenv("RALCORE_EGL");

    if (ralcore_renderer && *ralcore_renderer) {
        if (SDL_strcasecmp(ralcore_renderer, "gl4es") == 0) {
            return "gl4es";
        } else if (SDL_strcasecmp(ralcore_renderer, "vulkan_zink") == 0 ||
                   SDL_strcasecmp(ralcore_renderer, "zink") == 0 ||
                   SDL_strcasecmp(ralcore_renderer, "zink25") == 0) {
            return "zink";
        } else if (SDL_strcasecmp(ralcore_renderer, "gallium_virgl") == 0 ||
                   SDL_strcasecmp(ralcore_renderer, "virgl") == 0) {
            return "virgl";
        } else if (SDL_strcasecmp(ralcore_renderer, "gallium_freedreno") == 0 ||
                   SDL_strcasecmp(ralcore_renderer, "freedreno") == 0) {
            return "freedreno";
        } else if (SDL_strcasecmp(ralcore_renderer, "dxvk") == 0) {
            return "dxvk";
        } else if (SDL_strcasecmp(ralcore_renderer, "angle") == 0) {
            return "angle";
        } else if (SDL_strcasecmp(ralcore_renderer, "mobileglues") == 0) {
            return "mobileglues";
        }
    }

    if (ralcore_egl && SDL_strcasestr(ralcore_egl, "angle")) {
        return "angle";
    }

    return NULL;
}

static void *Android_DlopenRendererLibrary(const char *library)
{
    const char *native_dir = SDL_getenv("RALCORE_NATIVEDIR");
    char full_path[512];
    void *handle = NULL;

    if (!library || !*library) {
        return NULL;
    }

    if (native_dir && *native_dir) {
        SDL_snprintf(full_path, sizeof(full_path), "%s/%s", native_dir, library);
        if (access(full_path, F_OK) == 0) {
            handle = dlopen(full_path, RTLD_NOW | RTLD_GLOBAL);
            if (handle) {
                RAL_LOGI("Loaded %s from native lib dir", library);
                return handle;
            }
            RAL_LOGW("dlopen(%s) failed: %s", full_path, dlerror());
        }
    }

    handle = dlopen(library, RTLD_NOW | RTLD_GLOBAL);
    if (!handle) {
        RAL_LOGW("dlopen(%s) failed: %s", library, dlerror());
    }
    return handle;
}

static void Android_SetGl4esEnvironment(void)
{
    if (!SDL_getenv("LIBGL_ES")) {
        SDL_setenv_unsafe("LIBGL_ES", "3", 1);
    }

    SDL_setenv_unsafe("LIBGL_MIPMAP", "3", 0);
    SDL_setenv_unsafe("LIBGL_NPOT", "1", 0);
    SDL_setenv_unsafe("LIBGL_SHRINKPOP", "0", 0);
}

bool Android_LoadRenderer(const char *renderer_name)
{
    const SDL_AndroidRendererBackend *backend;
    const char *env_renderer = Android_GetRendererFromEnv();

    if (env_renderer && *env_renderer) {
        renderer_name = env_renderer;
    }
    if (!renderer_name || !*renderer_name) {
        renderer_name = "native";
    }

    backend = Android_FindRendererBackend(renderer_name);
    current_renderer = backend;

    RAL_LOGI("Selected renderer: %s", backend->name);

    if (!backend->need_preload) {
        return true;
    }

    if (SDL_strcasecmp(backend->name, "dxvk") == 0) {
        SDL_SetHint("FNA3D_FORCE_DRIVER", "D3D11");
        SDL_setenv_unsafe("DXVK_WSI_DRIVER", "SDL2", 1);
        return true;
    }

    if (!backend->egl_library) {
        RAL_LOGE("Renderer %s has no EGL library", backend->name);
        current_renderer = &renderer_backends[0];
        return false;
    }

    if (backend->gles_library && SDL_strcmp(backend->gles_library, backend->egl_library) != 0 && !gles_handle) {
        gles_handle = Android_DlopenRendererLibrary(backend->gles_library);
        if (!gles_handle) {
            current_renderer = &renderer_backends[0];
            return false;
        }
    }

    if (!renderer_handle) {
        renderer_handle = Android_DlopenRendererLibrary(backend->egl_library);
        if (!renderer_handle) {
            current_renderer = &renderer_backends[0];
            return false;
        }
    }

    SDL_setenv_unsafe("LD_PRELOAD", backend->egl_library, 1);
    SDL_setenv_unsafe("SDL_VIDEO_GL_DRIVER", backend->egl_library, 1);
    SDL_setenv_unsafe("FNA3D_OPENGL_DRIVER", backend->name, 1);

    if (SDL_strcasecmp(backend->name, "gl4es") == 0) {
        Android_SetGl4esEnvironment();
    }

    return true;
}

bool Android_SetupGLFunctions(SDL_VideoDevice *device)
{
    if (!device) {
        return false;
    }

#ifdef SDL_VIDEO_OPENGL_EGL
    device->GL_LoadLibrary = Android_GLES_LoadLibrary;
    device->GL_GetProcAddress = Android_GLES_GetProcAddress;
    device->GL_UnloadLibrary = Android_GLES_UnloadLibrary;
    device->GL_CreateContext = Android_GLES_CreateContext;
    device->GL_MakeCurrent = Android_GLES_MakeCurrent;
    device->GL_SetSwapInterval = Android_GLES_SetSwapInterval;
    device->GL_GetSwapInterval = Android_GLES_GetSwapInterval;
    device->GL_SwapWindow = Android_GLES_SwapWindow;
    device->GL_DestroyContext = Android_GLES_DestroyContext;

    return true;
#else
    return SDL_SetError("Android EGL support is not available");
#endif
}

const char *Android_GetCurrentRenderer(void)
{
    return current_renderer ? current_renderer->name : "none";
}

const char *Android_GetCurrentRendererLibPath(void)
{
    return current_renderer ? current_renderer->egl_library : NULL;
}

#endif // SDL_VIDEO_DRIVER_ANDROID
