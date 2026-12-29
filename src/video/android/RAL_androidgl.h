/* RAL: Android renderer policy shared by window creation, EGL and the GL driver. */
#ifndef RAL_androidgl_h_
#define RAL_androidgl_h_

#include "../SDL_sysvideo.h"

static SDL_INLINE const char *RAL_OSMesaLibrary(void)
{
    const char *path = SDL_getenv("FNA3D_OPENGL_LIBRARY");
    return path && SDL_strcasestr(path, "osmesa") ? path : NULL;
}

extern void RAL_AndroidTrackFrame(void);
extern void RAL_InstallGLCallbacks(SDL_VideoDevice *device);

#endif /* RAL_androidgl_h_ */
