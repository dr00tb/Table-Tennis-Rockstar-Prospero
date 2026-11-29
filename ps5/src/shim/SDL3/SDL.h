// Stand-in for <SDL3/SDL.h> on PS5, which has no SDL.
//
// Only for building project/src/button_prompts.cpp unchanged: that file asks
// SDL which kind of controller is in use for its "auto" setting. Here no
// gamepad is ever listed, so "auto" finds nothing and the console host
// chooses the style itself (see OnPostSetup in main.cpp).
#pragma once

#include <cstdint>
#include <cstdlib>

using SDL_JoystickID = uint32_t;
struct SDL_Gamepad;

enum SDL_GamepadType {
  SDL_GAMEPAD_TYPE_UNKNOWN,
  SDL_GAMEPAD_TYPE_PS3,
  SDL_GAMEPAD_TYPE_PS4,
  SDL_GAMEPAD_TYPE_PS5,
};
enum SDL_GamepadButton { SDL_GAMEPAD_BUTTON_COUNT = 0 };
enum SDL_GamepadAxis { SDL_GAMEPAD_AXIS_LEFTX = 0, SDL_GAMEPAD_AXIS_COUNT = 0 };

inline SDL_JoystickID* SDL_GetGamepads(int* count) {
  if (count) {
    *count = 0;
  }
  return nullptr;
}
inline SDL_Gamepad* SDL_GetGamepadFromID(SDL_JoystickID) { return nullptr; }
inline SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad*) { return SDL_GAMEPAD_TYPE_UNKNOWN; }
inline bool SDL_GetGamepadButton(SDL_Gamepad*, SDL_GamepadButton) { return false; }
inline int16_t SDL_GetGamepadAxis(SDL_Gamepad*, SDL_GamepadAxis) { return 0; }
inline void SDL_free(void* memory) { std::free(memory); }
