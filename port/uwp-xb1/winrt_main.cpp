#define SDL_MAIN_HANDLED
#include <windows.h>
#include <SDL3/SDL_main.h>

extern "C" int SDL_main(int argc, char *argv[]);

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    return SDL_RunApp(0, nullptr, SDL_main, nullptr);
}
