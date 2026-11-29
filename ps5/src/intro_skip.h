// Console counterpart of project/src/intro_skip.h: the entry points the
// edited game code calls (project/tools/native_edits.json).
#pragma once
#include <cstdint>
struct PPCContext;
namespace tabletennis::intro {
bool MainMenuReached();
bool SkipMovies();
void AdvanceIntroMovie(PPCContext& ctx, uint8_t* base);
bool AdvanceFrontendMovie(PPCContext& ctx, uint8_t* base);
bool FrontendReady(PPCContext& ctx, uint8_t* base, uint32_t movie);
void FilterInput(PPCContext& ctx, uint8_t* base, uint32_t user, uint32_t state);
void ObserveFrontend(PPCContext& ctx, uint8_t* base);
}  // namespace tabletennis::intro
