/* RAL: Load Android renderer backends for the launcher. */
/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2024 Sam Lantinga <slouken@libsdl.org>
*/

#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_ANDROID

#include "RAL_renderer.h"
#include "SDL_hints.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <unistd.h>
#include <android/log.h>

#define LOG_TAG "SDL_Renderer"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/**
 * 渲染器后端信息
 */
typedef struct {
    const char *name;           /* 渲染器名称 (native, gl4es, angle, etc.) */
    const char *egl_library;    /* EGL 库路径 (NULL = 系统默认) */
    const char *gles_library;   /* GLES 库路径 (NULL = 系统默认) */
} RAL_RendererBackend;

/* 渲染器后端配置表 */
static const RAL_RendererBackend RENDERER_BACKENDS[] = {
    /* 系统原生 EGL/GLES (默认) */
    {
        .name = "native",
        .egl_library = NULL,
        .gles_library = NULL
    },

    /* gl4es (OpenGL 2.1 翻译到 GLES 2.0) */
    {
        .name = "gl4es",
        .egl_library = "libEGL_gl4es.so",
        .gles_library = "libGL_gl4es.so"
    },

    /* ANGLE (OpenGL ES over Vulkan) */
    {
        .name = "angle",
        .egl_library = "libEGL_angle.so",
        .gles_library = "libGLESv2_angle.so"
    },

    /* MobileGlues */
    {
        .name = "mobileglues",
        .egl_library = "libmobileglues.so",
        .gles_library = "libmobileglues.so"
    },

    /* Zink (OpenGL over Vulkan via OSMesa) */
    {
        .name = "zink",
        .egl_library = "libOSMesa.so",
        .gles_library = "libOSMesa.so"
    },

    /* DXVK (D3D11 over Vulkan) - FNA3D 使用 D3D11 驱动 + DXVK */
    {
        .name = "dxvk",
        .egl_library = NULL,
        .gles_library = NULL
    },

    /* 结束标记 */
    {NULL, NULL, NULL}
};

static const RAL_RendererBackend *current_renderer;

/**
 * 从环境变量获取渲染器名称
 */
static const char* GetRendererFromEnv(void)
{
    const char *ralcore_renderer = SDL_getenv("RALCORE_RENDERER");
    const char *ralcore_egl = SDL_getenv("RALCORE_EGL");

    if (ralcore_renderer != NULL) {
        /* 映射 RALCORE_RENDERER 值到渲染器名称 */
        if (SDL_strcmp(ralcore_renderer, "gl4es") == 0) {
            return "gl4es";
        } else if (SDL_strcmp(ralcore_renderer, "vulkan_zink") == 0) {
            return "zink";
        } else if (SDL_strcmp(ralcore_renderer, "gallium_virgl") == 0) {
            return "virgl";
        } else if (SDL_strcmp(ralcore_renderer, "gallium_freedreno") == 0) {
            return "freedreno";
        } else if (SDL_strcmp(ralcore_renderer, "dxvk") == 0) {
            return "dxvk";
        }
    }

    if (ralcore_egl != NULL && SDL_strstr(ralcore_egl, "angle") != NULL) {
        return "angle";
    }

    return NULL; /* 使用默认 native 渲染器 */
}

/* Resolve dependencies in the native library directory before trying the
 * Android linker search path. Keep the modules resident for the game. */
static SDL_bool Preload(const char *library)
{
    const char *dir = SDL_getenv("RALCORE_NATIVEDIR");
    void *handle = NULL;
    if (dir) {
        char path[512];
        SDL_snprintf(path, sizeof(path), "%s/%s", dir, library);
        if (access(path, F_OK) == 0) {
            handle = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
        }
    }
    if (!handle) {
        handle = dlopen(library, RTLD_NOW | RTLD_GLOBAL);
    }
    if (!handle) {
        LOGE("Failed to load %s: %s", library, dlerror());
        return SDL_FALSE;
    }
    return SDL_TRUE;
}

static const RAL_RendererBackend *SelectRenderer(void)
{
    const char *name = GetRendererFromEnv();
    int i;
    if (!name || !*name) {
        name = SDL_getenv("SDL_RENDERER");
    }
    if (!name || !*name) {
        name = SDL_getenv("FNA3D_OPENGL_DRIVER");
    }
    if (name && *name) {
        for (i = 0; RENDERER_BACKENDS[i].name; ++i) {
            if (SDL_strcasecmp(RENDERER_BACKENDS[i].name, name) == 0) {
                return &RENDERER_BACKENDS[i];
            }
        }
        LOGE("Unknown renderer '%s', falling back to native", name);
    }
    return &RENDERER_BACKENDS[0];
}

void RAL_LoadRenderer(void)
{
    const RAL_RendererBackend *backend = SelectRenderer();
    if (backend == current_renderer) {
        return;
    }
    if (SDL_strcmp(backend->name, "dxvk") == 0) {
        SDL_SetHint("FNA3D_FORCE_DRIVER", "D3D11");
        setenv("DXVK_WSI_DRIVER", "SDL2", 1);
    } else if (backend->egl_library) {
        /* Some EGL wrappers depend on symbols exported by the GLES module. */
        if ((backend->gles_library && SDL_strcmp(backend->gles_library, backend->egl_library) != 0 &&
             !Preload(backend->gles_library)) || !Preload(backend->egl_library)) {
            LOGE("Failed to load '%s', falling back to native", backend->name);
            current_renderer = &RENDERER_BACKENDS[0];
            return;
        }
        setenv("LD_PRELOAD", backend->egl_library, 1);
        setenv("SDL_VIDEO_GL_DRIVER", backend->egl_library, 1);
        setenv("FNA3D_OPENGL_DRIVER", backend->name, 1);
        if (SDL_strcmp(backend->name, "gl4es") == 0) {
            /* Explicit launcher settings take precedence over these defaults. */
            setenv("LIBGL_ES", "3", 0);
            setenv("LIBGL_MIPMAP", "3", 0);
            setenv("LIBGL_NPOT", "1", 0);
            setenv("LIBGL_SHRINKPOP", "0", 0);
        }
    }
    current_renderer = backend;
    LOGI("Renderer initialized: %s", backend->name);
}

/**
 * 获取当前渲染器名称
 */
const char* Android_GetCurrentRenderer(void)
{
    return current_renderer ? current_renderer->name : "none";
}

/**
 * 获取当前渲染器的EGL库路径
 */
const char* Android_GetCurrentRendererLibPath(void)
{
    return current_renderer ? current_renderer->egl_library : NULL;
}

#endif /* SDL_VIDEO_DRIVER_ANDROID */
