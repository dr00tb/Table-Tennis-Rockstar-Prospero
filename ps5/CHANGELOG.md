# PlayStation 5 build: changes

Versions of the PS5 port, newest first. The Windows project this is forked
from has its own history in the root `CHANGELOG.md`.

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
