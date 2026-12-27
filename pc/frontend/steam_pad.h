#pragma once

#include <SDL.h>

// The Steam Controller of 2026, by cable, Bluetooth or its receivers. SDL 2 doesn't know it: its reports are read here, and it is one of
// SDL's virtual controllers to the rest of the program. (SDL 2 has a driver for the one of 2015, which only has to be asked for.)
namespace steampad
{

// Before SDL_Init.
void AskSdl();
// From SDL's start on, before its events are asked for; it reads what has come in, and now and then looks for new controllers.
void Poll();
void Stop();

enum class Kind { None, First, Second };    // of 2015, of 2026
Kind KindOf(SDL_GameController* pad);

}
