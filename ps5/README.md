# Table Tennis — PlayStation 5 build (work in progress)

A native PS5 homebrew build of the recompiled game, for a console that can run
unsigned titles. **Status: it runs on a console.** On a PS5 with a homebrew launcher the game
starts with picture, sound and controller, and a Training match plays at
60 frames per second. Little beyond that has been played; see "Known
problems".

> **Unofficial fork, not meant to be merged upstream.** This is an independent
> PS5 port kept alongside
> [davidptrssvea/Table-Tennis-Rockstar-PC](https://github.com/davidptrssvea/Table-Tennis-Rockstar-PC).
> Please do not report problems with it to that project.

Nothing of the game is in this repository: the game code is generated from
your own disc image, and the game data is extracted from it into the title
folder. The releases page also has a prebuilt package (the program, without
any game data) for those who do not want to build; see "Release package".

## How it is built

This repository's game runs on the **ReXGlue SDK v0.10.0** runtime (kernel
emulation, Xenos GPU emulation, XMA audio). The PS5 build is that same runtime
ported to the console, using its Vulkan backend on a statically linked RADV
driver:

| Piece | PS5 implementation |
|---|---|
| Guest memory | one direct-memory object mapped as several views in a reserved range (`src/core/memory_ps5.cpp`) |
| Faults, write watches | `SIGSEGV`/`SIGBUS` handlers on the console's FreeBSD signal context |
| Threads | the runtime's POSIX layer, `SIGUSR1`/`SIGUSR2` for suspend and callbacks |
| Video | `VK_KHR_display` surface on static RADV, no window system |
| Audio | `sceAudioOut`, 48 kHz stereo |
| Input | `scePad` (one DualSense as controller 1, with motor rumble) |
| GPU backend | linked in statically instead of loaded as a plugin |
| Entry point | arguments from `/app0/rex_args.txt`, everything written under `/data/tabletennis` |

The runtime changes are in `sdk-patches/`, applied to the pinned SDK source.
`src/` is the console host application, `cmake/ps5-toolchain.cmake` the cross
toolchain, `tools/` the link/package and game-data scripts.

The console toolchain itself (SDK fork with its platform layer, the RADV port,
the link recipe, the FSELF signer and the `libc.prx` builder) comes from the
PS5 homebrew projects that
[UnleashedRecomp-Prospero](https://github.com/Nazky/UnleashedRecomp-Prospero)
packages. Those are GPL-3.0 and are **not copied here**: the scripts read them
from a checkout, `research/UnleashedRecomp-Prospero` by default
(`PS5_TOOLING_ROOT` to override).

## Build

Linux x86_64 with clang 19+, cmake, ninja, meson, git, python3 (with `mako`,
`ply` and `yaml` for the Mesa build), `glslangValidator`, `rsync`, `wget`,
`unzip`, `llvm-config`, bison and flex.

```sh
git clone -b prospero https://github.com/Nazky/UnleashedRecomp-Prospero research/UnleashedRecomp-Prospero
ps5/build.sh --iso /path/to/TableTennis.iso
```

The first build downloads and builds the SDK fork and Mesa, which takes a
while; later builds reuse them. The result is `dist/ps5/PPSA99911/`:

```text
dist/ps5/PPSA99911/
├── eboot.bin            signed executable
├── sce_module/libc.prx  runtime module
├── sce_sys/param.json   title metadata
├── sce_sys/icon0.png    home-screen icon (launchers refuse a title without one)
├── sce_sys/pic0.dds     start-up splash, made from ps5/sce_sys/background.png
├── sce_sys/pic1.dds     home-screen background, the same picture
└── game/                your extracted disc (about 3.3 GiB)
```

Individual steps: `cmake --build build/ps5 --target tabletennis_ps5`,
`ps5/tools/link-package.sh`, `ps5/tools/extract_game.py --iso PATH`.

## Release package

`.github/workflows/ps5-release.yml` builds the package on the releases page
when a `ps5-vX.Y.Z` tag is pushed:

    ps5/tools/ci-setup-ubuntu.sh                  # build tools, Ubuntu 24.04
    ps5/build.sh --xex /input/default.xex         # the program alone, no game data
    ps5/tools/package-release.sh X.Y.Z            # TableTennisRecompiled-PS5-X.Y.Z.zip

The archive holds the title folder without `game`, `add-game-data.py` with
the disc and menu scripts it runs (`ps5/release/`, `ps5/tools/`,
`project/tools/`), the license texts and `SOURCES.txt`, which names the exact
commits the program was built from. The packaging step fails if anything from
the disc is in the tree.

The build needs the disc's `default.xex`, which is not on GitHub: the job
runs on the maintainer's own runner (label `table-tennis-ps5`), where the
file is mounted read-only. A fork cannot run the workflow as it is; point
`runs-on` at a runner of your own that has your `default.xex` at
`/input/default.xex`, or build with `ps5/build.sh --iso`.

## Run

Copy `dist/ps5/PPSA99911` to `/data/homebrew/PPSA99911` on the console (FTP)
and start it from a homebrew launcher. Close the game before replacing
`eboot.bin`: the console refuses the upload while it runs.

Everything the title writes is in one folder, `/data/tabletennis`, so deleting
that folder removes all of it:

| Path | What |
|---|---|
| `settings.ini` | the PS5 OPTIONS choices |
| the profile folder, `cache/` | saves and the shader cache |
| `logs/tabletennis.log` | the runtime's log of the current start; the two starts before it are kept as `tabletennis.1.log` and `tabletennis.2.log` |
| `logs/stdio.log` | what the graphics driver and the C library print, replaced at every start |
| `diagnostics/` | only when a diagnostic below is used |

The graphics driver also keeps a shader cache, `radv-shader-cache`, in the
title folder beside `eboot.bin`.

When reporting a problem, the two files in `logs/` are what is needed, plus
the console's crash block if there is one (addresses in it are symbolized
against `build/ps5/package/llvm-pie.elf` after subtracting the load base
`0x400000`).

Optional `rex_args.txt` beside `eboot.bin` holds one runtime argument per line,
for example:

```text
--log_level=debug
--ps5_display_width=1920
--ps5_display_height=1080
```

### Settings

OPTIONS in the main menu and in the pause menu has a **PS5 OPTIONS** entry
(the menu archive is patched from your disc's own by
`tools/patch_menu_ps5.py`, which `build.sh` runs). Its choices are saved to
`/data/tabletennis/settings.ini`; a flag in `rex_args.txt` wins over the file.

| Setting | Choices | Notes |
|---|---|---|
| 3D resolution | 1280x720, 2560x1440, 3840x2160 | after a restart. All three hold 60 FPS in a match on a PS5 (measured at 3840x2160, with brief dips in a few heavier moments) |
| Anti-aliasing | off, FXAA, FXAA Extreme | after a restart |
| Sharpening / scaling | Bilinear, CAS, FSR | after a restart. How the picture is scaled to the screen: FSR 1 for 720p and 1440p, CAS to sharpen at any size |
| Frame rate | 60, 120 | after a restart. At 120 the game steps 1/120 s a frame, as it stepped 1/50 s on a 50 Hz console. Needs 120 Hz output on the console and the TV (with VRR off for now), and a match does not hold 120 yet: see the changelog |
| Button icons | PlayStation, Xbox | at once |
| Skip intro with any button | on, off | at once |

### Diagnostics

| Option | What it gives |
|---|---|
| `--frame_stats=true` | every five seconds in the log: frames per second, time per frame, memory-protection changes and write faults per frame. Also, at most once a second, a `Slow GPU frames` line when the GPU emulation thread took more than 16.7 ms of work for a frame (`--gpu_slow_frame_ms` changes that): what those frames did, next to the average of all frames (draws, resolves, compared and uploaded memory, protections, faults, texture loads, new pipelines, time waiting for the game) |
| `--watch_experiment=true` | with the above: a different write-watch setting in each window, to re-tune `src/main.cpp` |
| `--gpu_profile=true` | every 120 frames in the log: the GPU time of a frame by kind of work (draws, render target transfers, clears, resolves, texture loads, swap), and the presenter's own pass to the screen |
| `--host_msaa_at_scale=false` | at 2560x1440 and 3840x2160, draws the game's 4x MSAA passes with one sample instead of four: less GPU time, edges less smooth. An experiment to compare with `--gpu_profile=true` |
| `--write_watch_hash=false` | turns off write-watch hashing, which is on by default: memory the game writes on most frames is compared with its last upload, when it is next read and at each frame start, instead of being write-protected. Off, a 4K match runs at about 56 fps. With `--frame_stats=true`, a second line reports what hashing did; `--write_watch_hash_max_mb` (16) bounds the memory it compares |
| L3 + R3 + touch pad click | a ten-second sampling profile of every runtime thread in `diagnostics/profile`. Fetch it after the log says `Profile: done`, and read it with `tools/read_profile.py DIR`, which finds the matching ELF by build id in `dist/ps5/elf` (`link-package.sh` keeps the last ten) |
| `--ps5_thread_dump_seconds=N` | every N seconds, each thread's stack in `diagnostics/threads`, for a hang; read with `tools/read_thread_dump.py` |
| `-DTT_PS5_HEAP_DEBUG=ON` (cmake) | red zones and a quarantine on every allocation, reported in `diagnostics/heap_debug.log` |

## Keeping up with upstream

The fork is laid out like other console forks of recompilation projects:
`main` mirrors upstream's `main` and is never committed to, and the port lives
on the `prospero` branch. Every PS5 file is under `ps5/`. The only upstream
file changed is the root `README.md`, which is this fork's own and is kept
on merges (`.gitattributes`), so merging upstream does not conflict.

```sh
ps5/tools/sync-upstream.sh --check   # what upstream has that this branch doesn't
ps5/tools/sync-upstream.sh           # update main, merge into prospero
```

The script lists the upstream changes the console build has to follow by
hand: new native edits that call host functions (`ps5/src` must define them),
a new SDK version (`sdk-patches/` apply to one SDK commit), and the PC host
features ported into `src/game_hooks.cpp`. Upstream's release audit
(`project/tools/package_source.py --audit-index`) reports `ps5/` as files
outside its allowlist on this branch; that is expected.

## What has been checked

- The whole pipeline on Linux: SDK fork, RADV, patched runtime, code
  generation from the disc, cross-compile, link, FSELF signing, staging.
- On a console (PS5, homebrew launcher, 4K display): start, intro, menus,
  controller, sound, and a Training match at 60 frames per second.
- The same patched runtime, console host sources (`src/main.cpp`,
  `src/game_hooks.cpp`) and edited game code built **for Linux** boot the game
  from the extracted `game` folder on Vulkan and reach the main menu, which
  is a quick check of everything the two builds share.

## Known problems

- Pipelines are compiled when first needed (`async_shader_compilation` is
  off, see `src/main.cpp`), which can hitch briefly the first time a scene or
  effect appears. They are kept in `cache/shaders` and built during boot at
  the next start, so this happens once per scene, not at every start. With it on, a turquoise box covers the top of the picture
  as a match starts.
- 3840x2160 depends on `resolve_to_texture` (on by default): each finished
  pass is written straight into the texture the game samples next. If
  something else reads the memory copy that was skipped, that texture goes
  back to the slow path and a "Direct resolve" line is logged; none has been
  seen in a match. `--resolve_to_texture=false` in `rex_args.txt` turns it
  off, and 4K then plays in slow motion.
- Little beyond Training and the start of a tournament has been played;
  long sessions and languages other than English are untested.

## Not there yet

- Most of the PC host's additions: photo mode, achievements UI, ultrawide,
  online play, updater. Ported: the offline main menu with QUIT GAME, the
  intro skip, PlayStation button icons, the CAS and FSR output filters, and
  a settings page (below).
- 120 FPS in a match. FRAME RATE 120 runs the game at the right speed,
  but a 4K match frame still needs more than 8.3 ms of the GPU emulation
  thread, and 120 Hz output works only with VRR off. The console host has
  the game's required edits (offline sign-in answers, tolerated null calls)
  and the intro skip; `--intro_skip=false` and `--game_language=fr` (`de`,
  `es`, `it`) are available in `rex_args.txt`.
- The rest of the Linux port's SDK patches (async submission, larger EDRAM,
  integer scaling, texture packs, networking). Only its small runtime fixes
  are included; see `sdk-patches/README.md`.
- Surround output, DualSense haptics, home-screen music (`snd0.at9`).

## Credits

ReXGlue SDK (BSD 3-Clause) and Xenia, on which it is built. The PS5 platform
work this depends on: mihawk-99 (PS5_PayloadSDK fork, PS5_Mesa, PS5_Vulkan),
John Törnblom (ps5-payload-sdk), BlackBearReloaded (native app boilerplate,
`libc.prx`), and Nazky (UnleashedRecomp-Prospero, the reference for how a
recompiled Xbox 360 title is brought up on the console).
