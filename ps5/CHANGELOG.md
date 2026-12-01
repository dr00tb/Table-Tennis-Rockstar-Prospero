# PlayStation 5 build: changes

Versions of the PS5 port, newest first. The Windows project this is forked
from has its own history in the root `CHANGELOG.md`.

## Unreleased

- **A 3840x2160 match holds 60 frames per second.** It ran at about 56, so
  the TV repeated a frame every second or so. The GPU command thread was the
  limit: memory the game rewrites every frame was write-protected again after
  each upload, at about 150 protection changes and 75 write faults a frame.
  That memory is now compared with its last upload instead (write-watch
  hashing, `--write_watch_hash`, on by default), and the thread no longer
  zero-fills each recorded command or allocates per draw. Work per match
  frame went from about 17.5 ms to about 4.5 ms.
- Fewer frame-rate dips in a 4K match: the GPU command thread compares
  hashed memory with AVX2 and without the global lock, copies and uploads a
  hashed page in one pass, times itself with the CPU's tick counter instead
  of a system call, and looks up resolve targets among the few textures
  that can be one. It went from about 86% to 75% busy in a match.
- `--frame_stats=true` also logs, once a second, what slow GPU-thread
  frames did ("Slow GPU frames": draws, comparisons, uploads, protection
  changes, faults, texture loads, pipelines created, time waiting for the
  game).
- **Graphics pipelines are compiled once, not at every start.** The
  runtime's pipeline storage (`cache/shaders`) never grew past the first
  session on the console: its appends were dropped, because the file was
  written after being read without a seek in between. Every start compiled
  the same ~125 pipelines again, as hitches of 75-175 ms at character select,
  at the start of a match and at new effects. Now the second start builds
  them all during boot (about 0.5 s, under the splash) and compiles only the
  odd new one during play.
- The L3 + R3 + touch pad profiler works again: no file I/O in its signal
  handler (a match dropped to about 1 frame per second while it ran), and
  each build gets an id, so `read_profile.py` symbolizes against the right
  ELF or refuses.
- **FRAME RATE in PS5 OPTIONS: 60 or 120.** The game derives its time step
  from the refresh rate the system reports (it ran at 1/50 s on 50 Hz
  consoles), so reporting 120 makes it step 1/120 s; the frame pacer and the
  display mode follow the same setting. 30 fps movies are paced to stay at
  real speed at 120 (a native edit to the Bink player). Not yet useful in a
  match: the GPU command thread is still busy about 90% of a 60 Hz frame in
  a 4K match. The display offers 120 Hz only with VRR off for now.
- Fixed: opening PS5 OPTIONS overwrote SHARPENING / SCALING with the button
  icon choice, and leaving it saved Bilinear over a saved CAS or FSR.
- `--gpu_profile=true` now separates clears from transfers, counts resolve
  samples and times the presenter's pass to the screen.
- `--host_msaa_at_scale=false` draws the game's 4x MSAA passes with one sample
  at 1440p and 4K. Measured on a PS5: 0.45 ms less GPU time a frame and a
  flicker at the bottom of the net, so it stays off by default.

## 0.3.0

- **CAS and FSR output filters**, as SHARPENING / SCALING in PS5 OPTIONS
  (Bilinear stays the default). The runtime already carried the shaders; they
  were only switched off in this build.
- The home-screen icon is now the Windows project's (artwork by POOTERMAN,
  see `licenses/Icon`) on a square backdrop, and the title has a start-up splash and home-screen
  background (`ps5/sce_sys/background.png`, converted when packaging). The
  game dismisses the splash once it has presented its first frames.

## 0.2.0

- **3840x2160 rendering**, as a third choice under 3D RESOLUTION. It was left
  out of 0.1.0 because a match ran at about 43 frames per second. A GPU
  profiler added to the renderer (`--gpu_profile=true`) showed where the time
  went: 14 of 20 ms a frame were spent copying each finished pass through the
  scaled resolve buffer before the game could sample it. Those passes are now
  written straight into their texture (`resolve_to_texture`, on by default),
  and a 4K match frame costs about 8.4 ms of GPU time on a PS5.

## 0.1.0

First public version, based on the Windows project's v1.6.0 and ReXGlue SDK
v0.10.0. The release has a prebuilt package: unpack it, add the game data
from your own disc image with `add-game-data.py`, and copy the folder to the
console. No game data is distributed. Building it all yourself from the disc
image (`ps5/build.sh`) works as before.

What works, on a PS5 with a homebrew launcher:

- The game starts and plays with picture, sound and a DualSense (with
  rumble). Matches run at 60 frames per second.
- **PS5 OPTIONS** in the game's OPTIONS menu (main menu and pause menu): 3D
  resolution (1280x720 or 2560x1440), anti-aliasing (FXAA),
  button icons, intro skip. Saved between starts.
- PlayStation button icons in menus, the HUD and the tutorials.
- The offline main menu: no Xbox LIVE entry, and QUIT GAME returns to the
  home screen.
- Any controller button during the startup movies goes to the main menu.
- Everything the title writes is under `/data/tabletennis`, with at most
  three runtime logs kept.

Known problems:

- No 3840x2160 rendering: on a PS5 a match then runs at about 43 frames per
  second and plays in slow motion, so the settings page stops at 2560x1440,
  which runs at full speed.
- A new scene or effect can hitch briefly the first time it appears, while
  its graphics pipelines are compiled.
- Offline only. Not ported from the Windows build: photo mode, achievements,
  online play, the CAS and FSR output filters, ultrawide.
- Little beyond Training and the start of a tournament has been played.
  French, German, Spanish and Italian are built but untested.
