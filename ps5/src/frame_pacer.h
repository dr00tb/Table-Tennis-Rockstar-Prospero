// Console counterpart of project/src/frame_pacer.h.
#pragma once
namespace tabletennis::pacing {
// Called on the guest render thread at the start of the game's swap function,
// before the frame is kicked to the GPU. Holds frames to the rate the game
// steps at, video_mode_refresh_rate (60, or 120 from PS5 OPTIONS): the game's
// simulation advances 1/rate s per frame, so any other rate changes its speed.
void BeforeSwap();
}  // namespace tabletennis::pacing
