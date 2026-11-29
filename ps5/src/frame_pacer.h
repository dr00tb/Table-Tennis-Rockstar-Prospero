// Console counterpart of project/src/frame_pacer.h.
#pragma once
namespace tabletennis::pacing {
// Called on the guest render thread at the start of the game's swap function,
// before the frame is kicked to the GPU. Holds frames to a fixed 60 per
// second: the game's simulation advances 1/60 s per frame.
void BeforeSwap();
}  // namespace tabletennis::pacing
