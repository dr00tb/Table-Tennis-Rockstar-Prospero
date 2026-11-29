// Console counterpart of project/src/pc_features.h. The console presents a
// 16:9 picture, so the ultrawide camera and menu corrections are identities.
#pragma once
#include <cstdint>
struct PPCContext;
namespace tabletennis::pc {
void SetGameplay(bool active);
double CameraAspect(double original);
double VideoAspect(double original);
void FixUi(PPCContext& ctx, uint8_t* base, uint32_t matrix, double width);
void EndUi(PPCContext& ctx, uint8_t* base);
void Scissor(PPCContext& ctx);
void CheckQuit(PPCContext& ctx, uint8_t* base, uint32_t movie);
}  // namespace tabletennis::pc
