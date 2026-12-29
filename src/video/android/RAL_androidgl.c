/* RAL: Install launcher-specific callbacks on the Android video device.
 * Delegate normal EGL operations to SDL, including its activity locking. */
#include "../../SDL_internal.h"

#if defined(SDL_VIDEO_DRIVER_ANDROID) && defined(SDL_VIDEO_OPENGL_EGL)
#include "RAL_androidgl.h"
#include "SDL_androidgl.h"
#include "SDL_log.h"
#include "RAL_renderer.h"
#include "SDL_androidwindow.h"
#include <android/native_window.h>
#include <dlfcn.h>
#include <stdbool.h>

/* Each game has its own process. Keep the handles alive for the lifetime of
 * the function pointers obtained from libmain and the selected GL library. */
static struct {
    void *library;
    bool (*initialized)(void);
    bool (*init)(ANativeWindow *);
    void (*swap)(void);
} bridge;

static SDL_bool LoadBridge(void)
{
    if (!bridge.library) {
        bridge.library = dlopen("libmain.so", RTLD_LAZY | RTLD_LOCAL);
        if (!bridge.library) {
            SDL_SetError("Failed to load OSMesa bridge: %s", dlerror());
            return SDL_FALSE;
        }
        bridge.initialized = (bool (*)(void))dlsym(bridge.library, "osm_renderer_is_initialized");
        bridge.init = (bool (*)(ANativeWindow *))dlsym(bridge.library, "osm_renderer_init");
        bridge.swap = (void (*)(void))dlsym(bridge.library, "osm_swap_buffers");
    }
    if (!bridge.initialized || !bridge.init) {
        SDL_SetError("Failed to load OSMesa bridge functions");
        return SDL_FALSE;
    }
    return SDL_TRUE;
}

static SDL_bool OSMesaReady(void)
{
    return RAL_OSMesaLibrary() && LoadBridge() && bridge.initialized() ? SDL_TRUE : SDL_FALSE;
}

static SDL_GLContext CreateContext(_THIS, SDL_Window *window)
{
    SDL_WindowData *data;
    SDL_GLContext context = NULL;
    if (!RAL_OSMesaLibrary()) {
        return Android_GLES_CreateContext(_this, window);
    }

    Android_ActivityMutex_Lock_Running();
    data = (SDL_WindowData *)window->driverdata;
    if (LoadBridge()) {
        if (bridge.initialized() || (data && data->native_window && bridge.init(data->native_window))) {
            /* SDL expects a non-null, already current context. The bridge owns it. */
            context = (SDL_GLContext)1;
        } else {
            SDL_SetError("OSMesa context initialization failed");
        }
    }
    Android_ActivityMutex_Unlock();
    return context;
}

static int MakeCurrent(_THIS, SDL_Window *window, SDL_GLContext context)
{
    if (window && context && OSMesaReady()) {
        return 0;
    }
    return Android_GLES_MakeCurrent(_this, window, context);
}

static void DeleteContext(_THIS, SDL_GLContext context)
{
    if (!OSMesaReady()) {
        SDL_EGL_DeleteContext(_this, context);
    }
}

static int SwapWindow(_THIS, SDL_Window *window)
{
    RAL_AndroidTrackFrame();
    if (RAL_OSMesaLibrary()) {
        Android_ActivityMutex_Lock();
        if (OSMesaReady() && bridge.swap) {
            bridge.swap();
            Android_ActivityMutex_Unlock();
            return 0;
        }
        Android_ActivityMutex_Unlock();
    }
    return Android_GLES_SwapWindow(_this, window);
}

static void GetDrawableSize(_THIS, SDL_Window *window, int *w, int *h)
{
    if (OSMesaReady()) {
        SDL_WindowData *data = (SDL_WindowData *)window->driverdata;
        ANativeWindow *native = data ? data->native_window : NULL;
        int width = native ? ANativeWindow_getWidth(native) : 0;
        int height = native ? ANativeWindow_getHeight(native) : 0;
        SDL_bool valid = width > 0 && height > 0;
        if (w) {
            *w = valid ? width : window->w;
        }
        if (h) {
            *h = valid ? height : window->h;
        }
    } else {
        SDL_GetWindowSizeInPixels(window, w, h);
    }
}

static void EnsureVulkanLoaded(void)
{
    const char *ptr = SDL_getenv("VULKAN_PTR");
    void *handle;
    if (ptr && *ptr) {
        return;
    }
    handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_NOLOAD | RTLD_GLOBAL);
    if (!handle) {
        handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_GLOBAL);
    }
    if (handle) {
        char value[64];
        SDL_snprintf(value, sizeof(value), "%p", handle);
        SDL_setenv("VULKAN_PTR", value, 1);
    } else {
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "Failed to load Vulkan: %s", dlerror());
    }
}

static int LoadLibrary(_THIS, const char *path)
{
    const char *renderer = Android_GetCurrentRenderer();
    const char *library = SDL_getenv("FNA3D_OPENGL_LIBRARY");
    if (renderer && SDL_strcmp(renderer, "native") && SDL_strcmp(renderer, "none")) {
        const char *driver = SDL_getenv("FNA3D_OPENGL_DRIVER");
        if (!SDL_strcmp(renderer, "zink") || SDL_strstr(renderer, "vulkan_zink") ||
            (driver && !SDL_strcasecmp(driver, "zink"))) {
            EnsureVulkanLoaded();
        }
        path = RAL_OSMesaLibrary() ? library : Android_GetCurrentRendererLibPath();
    } else if (library && *library) {
        path = library;
    }
    return Android_GLES_LoadLibrary(_this, path);
}

static void *OpenGLModule(const char *path)
{
    void *handle = dlopen(path, RTLD_LAZY | RTLD_NOLOAD);
    return handle ? handle : dlopen(path, RTLD_LAZY | RTLD_LOCAL);
}

static void *GetProcAddress(_THIS, const char *proc)
{
    static void *custom, *gles, *osmesa;
    static void *(*osmesa_proc)(const char *);
    const char *library = SDL_getenv("FNA3D_OPENGL_LIBRARY");
    void *result = NULL;

    if (RAL_OSMesaLibrary()) {
        /* Never resolve against the system GL implementation before OSMesa is ready. */
        if (!OSMesaReady()) {
            return NULL;
        }
        if (!osmesa) {
            osmesa = OpenGLModule(library);
            if (osmesa) {
                osmesa_proc = (void *(*)(const char *))dlsym(osmesa, "OSMesaGetProcAddress");
            }
        }
        if (osmesa_proc) {
            result = osmesa_proc(proc);
        }
    } else if (library && *library) {
        if (!custom) {
            custom = OpenGLModule(library);
        }
        if (custom) {
            result = dlsym(custom, proc);
        }
    }
    if (!result) {
        result = SDL_EGL_GetProcAddress(_this, proc);
    }
    /* Some Android EGL implementations only return extension functions. */
    if (!result) {
        if (!gles) {
            gles = OpenGLModule("libGLESv2.so");
        }
        if (gles) {
            result = dlsym(gles, proc);
        }
    }
    return result;
}

void RAL_InstallGLCallbacks(SDL_VideoDevice *device)
{
    device->GL_LoadLibrary = LoadLibrary;
    device->GL_GetProcAddress = GetProcAddress;
    device->GL_CreateContext = CreateContext;
    device->GL_MakeCurrent = MakeCurrent;
    device->GL_SwapWindow = SwapWindow;
    device->GL_DeleteContext = DeleteContext;
    device->GL_GetDrawableSize = GetDrawableSize;
}
#endif /* SDL_VIDEO_DRIVER_ANDROID && SDL_VIDEO_OPENGL_EGL */
