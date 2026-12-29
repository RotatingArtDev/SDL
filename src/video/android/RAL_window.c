/* RAL: Android window and renderer policy for RotatingArt Launcher. */
#include "../../SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_ANDROID

#include "RAL_window.h"
#include "RAL_androidgl.h"
#include "RAL_renderer.h"
#include "SDL_androidvideo.h"
#include "SDL_androidwindow.h"

static void Android_SetWindowSize(_THIS, SDL_Window *window)
{
    SDL_LockMutex(Android_ActivityMutex);
    if (window == Android_Window) {
        window->x = 0;
        window->y = 0;
        window->w = Android_SurfaceWidth;
        window->h = Android_SurfaceHeight;
    }
    SDL_UnlockMutex(Android_ActivityMutex);
}

static void Android_SetWindowPosition(_THIS, SDL_Window *window)
{
    SDL_LockMutex(Android_ActivityMutex);
    if (window == Android_Window) {
        window->x = 0;
        window->y = 0;
    }
    SDL_UnlockMutex(Android_ActivityMutex);
}

void RAL_ConfigureWindowDriver(SDL_VideoDevice *device)
{
    RAL_LoadRenderer();
#ifdef SDL_VIDEO_OPENGL_EGL
    RAL_InstallGLCallbacks(device);
#endif
    device->SetWindowSize = Android_SetWindowSize;
    device->SetWindowPosition = Android_SetWindowPosition;
}

void RAL_AddWindowDisplayModes(SDL_VideoDisplay *display, const SDL_DisplayMode *native_mode)
{
    static const int heights[] = {
        480, 600, 720, 768, 800, 960, 1024, 1080, 1152, 1280, 1440, 1536, 1600, 1792, 1920
    };
    size_t i;
    for (i = 0; i < SDL_arraysize(heights); ++i) {
        if (heights[i] < native_mode->h) {
            SDL_DisplayMode mode = *native_mode;
            mode.h = heights[i];
            mode.w = (mode.h * native_mode->w) / native_mode->h;
            SDL_AddDisplayMode(display, &mode);
        }
    }
}

#endif /* SDL_VIDEO_DRIVER_ANDROID */
