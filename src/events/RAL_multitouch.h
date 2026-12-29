/* RAL: Internal multi-finger touch-to-mouse policy. */
#ifndef RAL_multitouch_h_
#define RAL_multitouch_h_

#include "../SDL_internal.h"
#include "SDL_touch.h"
#include "SDL_video.h"

typedef struct
{
    SDL_TouchID touch;
    SDL_FingerID finger;
} RAL_Contact;

extern SDL_bool RAL_MultitouchEnabled(void);
extern const RAL_Contact *RAL_MultitouchButton(SDL_Window *window, SDL_TouchID id, SDL_FingerID fingerid,
                                               SDL_bool down, float x, float y, const SDL_Finger *finger);
extern const RAL_Contact *RAL_RemoveTouchDevice(SDL_TouchID id);

#endif
