/* RAL: Declare the Android renderer selection API. */
/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2024 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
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

#ifndef RAL_renderer_h_
#define RAL_renderer_h_

#include "../../SDL_internal.h"

extern void RAL_LoadRenderer(void);

/**
 * 获取当前加载的渲染器名称
 */
extern const char* Android_GetCurrentRenderer(void);

/**
 * 获取当前渲染器的EGL库路径
 */
extern const char* Android_GetCurrentRendererLibPath(void);

#endif /* RAL_renderer_h_ */
