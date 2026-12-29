/* RAL: Let each finger click while one contact controls SDL's mouse cursor. */
#include "../SDL_internal.h"
#include "SDL_events_c.h"
#include "SDL_hints.h"
#include "RAL_multitouch.h"

/* Keep press order: the newest press takes control, but when it lifts the
   oldest remaining contact resumes control. SDL already stores positions. */
static RAL_Contact *contacts;
static int capacity;
static int count;
static int active;

SDL_bool RAL_MultitouchEnabled(void)
{
    const char *hint = SDL_GetHint(SDL_HINT_TOUCH_MOUSE_MULTITOUCH);
    return (hint && SDL_strcmp(hint, "1") == 0) ? SDL_TRUE : SDL_FALSE;
}

static void RemoveContact(int index)
{
    if (index == active) {
        active = 0;
    } else if (index < active) {
        --active;
    }
    --count;
    SDL_memmove(&contacts[index], &contacts[index + 1], (count - index) * sizeof(contacts[0]));
}

const RAL_Contact *RAL_RemoveTouchDevice(SDL_TouchID id)
{
    int i;
    for (i = count - 1; i >= 0; --i) {
        if (contacts[i].touch == id) {
            RemoveContact(i);
        }
    }
    if (!count) {
        SDL_free(contacts);
        contacts = NULL;
        capacity = 0;
        return NULL;
    }
    return &contacts[active];
}

const RAL_Contact *RAL_MultitouchButton(SDL_Window *window, SDL_TouchID id, SDL_FingerID fingerid,
                                        SDL_bool down, float x, float y, const SDL_Finger *finger)
{
    int i;
    SDL_bool send = SDL_FALSE;

    if (down) {
        if (window && count == capacity) {
            RAL_Contact *grown = (RAL_Contact *)SDL_realloc(contacts, (capacity + 10) * sizeof(*contacts));
            if (!grown) {
                SDL_OutOfMemory();
                return count ? &contacts[active] : NULL;
            }
            contacts = grown;
            capacity += 10;
        }
        if (window) {
            active = count++;
            contacts[active].touch = id;
            contacts[active].finger = fingerid;
            send = SDL_TRUE;
        }
    } else {
        for (i = 0; i < count; ++i) {
            if (contacts[i].touch == id && contacts[i].finger == fingerid) {
                RemoveContact(i);
                /* Like SDL_FINGERUP, use the last known position, not the up coordinates. */
                if (window && finger) {
                    x = finger->x;
                    y = finger->y;
                    send = SDL_TRUE;
                }
                break;
            }
        }
    }
    if (send) {
        int px = SDL_clamp((int)(x * (float)window->w), 0, window->w - 1);
        int py = SDL_clamp((int)(y * (float)window->h), 0, window->h - 1);
        SDL_SendMouseMotion(window, SDL_TOUCH_MOUSEID, 0, px, py);
        SDL_SendMouseButton(window, SDL_TOUCH_MOUSEID, down ? SDL_PRESSED : SDL_RELEASED, SDL_BUTTON_LEFT);
    }
    return count ? &contacts[active] : NULL;
}
