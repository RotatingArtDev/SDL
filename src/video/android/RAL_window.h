/* RAL: Android window and renderer policy for RotatingArt Launcher. */
#ifndef RAL_window_h_
#define RAL_window_h_

#include "../../SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_ANDROID
#include "../SDL_sysvideo.h"

extern void RAL_ConfigureWindowDriver(SDL_VideoDevice *device);
extern void RAL_AddWindowDisplayModes(SDL_VideoDisplay *display, const SDL_DisplayMode *native_mode);
#endif

#endif /* RAL_window_h_ */
