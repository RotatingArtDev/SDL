/* RAL: Legacy ndk-build clients supply the managed entry point via SetMain. */
#define SDL_MAIN_HANDLED
#include "../../SDL_internal.h"

typedef void (*Main)(void);
Main CurrentMain;

__attribute__((visibility("default"))) void SetMain(Main mainFunction)
{
    CurrentMain = mainFunction;
}

__attribute__((visibility("default"))) int SDL_main(int argc, char *argv[])
{
    CurrentMain();
    return 0;
}
