// Console counterpart of project/src/pc_features.h. The console presents a
// 16:9 picture, so the ultrawide camera and menu corrections are identities.
#pragma once
#include <cstdint>
#include <functional>
struct PPCContext;
namespace tabletennis::pc {
void SetGameplay(bool active);
double CameraAspect(double original);
double VideoAspect(double original);
void FixUi(PPCContext& ctx, uint8_t* base, uint32_t matrix, double width);
void EndUi(PPCContext& ctx, uint8_t* base);
void Scissor(PPCContext& ctx);
// Called for the main menu's movie every frame: opens PS5 OPTIONS when its
// entry was chosen, and closes the title when QUIT GAME was.
void CheckQuit(PPCContext& ctx, uint8_t* base, uint32_t movie);
// What closing the title means is the host's business (main.cpp).
void SetQuitCallback(std::function<void()> callback);
void RequestQuit();
}  // namespace tabletennis::pc
