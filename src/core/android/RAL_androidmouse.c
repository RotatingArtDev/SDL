/* RAL: Virtual controls use SDLActivity's JNI names without changing SDL's
 * native registration table or the physical mouse's button history. */
#include "../../SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_ANDROID
#include "SDL_android.h"
#include "SDL_events.h"
#include "../../events/SDL_mouse_c.h"
#include "../../video/android/SDL_androidmouse.h"
#include "../../video/android/SDL_androidwindow.h"

JNIEXPORT void JNICALL Java_org_libsdl_app_SDLActivity_onNativeMouseDirect(
    JNIEnv *env, jclass cls, jint button, jint action, jfloat x, jfloat y, jboolean relative)
{
    Android_ActivityMutex_Lock();
    Android_OnMouseDirect(Android_Window, button, action, x, y, relative ? SDL_TRUE : SDL_FALSE);
    Android_ActivityMutex_Unlock();
}

static void SendButton(jint button, jint pressed, SDL_bool move, jfloat x, jfloat y)
{
    Android_ActivityMutex_Lock();
    if (Android_Window) {
        if (move) {
            SDL_SendMouseMotion(Android_Window, 0, SDL_FALSE, (int)x, (int)y);
        }
        SDL_SendMouseButton(Android_Window, 0, pressed ? SDL_PRESSED : SDL_RELEASED, (Uint8)button);
    }
    Android_ActivityMutex_Unlock();
}

JNIEXPORT void JNICALL Java_org_libsdl_app_SDLActivity_onNativeMouseButton(
    JNIEnv *env, jclass cls, jint button, jint pressed, jfloat x, jfloat y)
{
    SendButton(button, pressed, SDL_TRUE, x, y);
}

JNIEXPORT void JNICALL Java_org_libsdl_app_SDLActivity_onNativeMouseButtonOnly(
    JNIEnv *env, jclass cls, jint button, jint pressed)
{
    SendButton(button, pressed, SDL_FALSE, 0, 0);
}

JNIEXPORT jint JNICALL Java_org_libsdl_app_SDLActivity_nativeGetMouseStateX(JNIEnv *env, jclass cls)
{
    int x = 0;
    SDL_GetMouseState(&x, NULL);
    return x;
}

JNIEXPORT jint JNICALL Java_org_libsdl_app_SDLActivity_nativeGetMouseStateY(JNIEnv *env, jclass cls)
{
    int y = 0;
    SDL_GetMouseState(NULL, &y);
    return y;
}
#endif /* SDL_VIDEO_DRIVER_ANDROID */
