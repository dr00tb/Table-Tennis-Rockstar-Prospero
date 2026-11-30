# Table Tennis Recompiled — PlayStation 5

A native PlayStation 5 homebrew build of Rockstar's Xbox 360 Table Tennis,
statically recompiled. It is a fork of
[davidptrssvea/Table-Tennis-Rockstar-PC](https://github.com/davidptrssvea/Table-Tennis-Rockstar-PC),
the Windows recompilation, with the game's runtime ported to the console.

> **Unofficial fork, not meant to be merged upstream.** Please do not report
> problems with the PS5 build to the Windows project. For the Windows game,
> its installer and its features, use that project and its README.

**No game data is included**, here or in the releases: you add it from your
own Xbox 360 disc image. The source in this repository contains nothing of the
game. The prebuilt program on the releases page is built from the game's
executable, as any recompilation is, and is useless without the disc's data.

## Status

It runs on a PS5 with a homebrew launcher:

- picture, sound and controller, with matches at 60 frames per second
- a settings page in the game's OPTIONS menu: 3D resolution up to 3840x2160,
  anti-aliasing, CAS and FSR output filters, button icons
- PlayStation button icons in menus and tutorials
- the offline main menu (no Xbox LIVE entry) with QUIT GAME
- any button skips the startup movies

It is offline only, and it is early: little beyond Training and the start of
a tournament has been played. Known problems and what is not ported from the
Windows build (photo mode, achievements, online play) are listed in [ps5/README.md](ps5/README.md).

## Install

With your own USA/Europe retail disc image and Python 3.9 or newer, on any
computer:

1. Download `TableTennisRecompiled-PS5-<version>.zip` from the
   [releases page](https://github.com/dr00tb/Table-Tennis-Rockstar-Prospero/releases)
   and unpack it.
2. In the unpacked folder, run
   `python3 add-game-data.py --iso /path/to/TableTennis.iso`. It checks the
   image and writes the game data (about 7 GB) into `PPSA99911/game`.
3. Copy the `PPSA99911` folder to `/data/homebrew/` on the console and start
   it from a homebrew launcher.

## Build it yourself

On Linux x86_64, from the same disc image:

```sh
git clone -b prospero https://github.com/dr00tb/Table-Tennis-Rockstar-Prospero
cd Table-Tennis-Rockstar-Prospero
git clone -b prospero https://github.com/Nazky/UnleashedRecomp-Prospero research/UnleashedRecomp-Prospero
ps5/build.sh --iso /path/to/TableTennis.iso
```

The second clone supplies the console toolchain (SDK, graphics driver, signer),
which is GPL-3.0 and is not copied into this repository. The result is
`dist/ps5/PPSA99911/`; copy it to `/data/homebrew/PPSA99911` on the console and
start it from a homebrew launcher.

Tool requirements, the individual build steps, runtime options, where the logs
are, and how the port works: [ps5/README.md](ps5/README.md).

## How this fork is organized

- `main` mirrors upstream's `main`. Nothing is committed to it.
- `prospero` is this branch: upstream plus the port. Everything for the PS5 is
  under [`ps5/`](ps5), and apart from this README no upstream file is changed,
  so upstream releases merge without conflicts.
- `ps5/tools/sync-upstream.sh` brings in a new upstream release and lists what
  the console build has to follow by hand.

## Credits and licenses

This repository is MIT-licensed like the project it is forked from; see
[LICENSE](LICENSE) and [licenses/](licenses).

- [davidptrssvea](https://github.com/davidptrssvea/Table-Tennis-Rockstar-PC):
  the Windows recompilation this is built on.
- [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) and Xenia: the runtime.
- [ThisIsAkill/Table-Tennis-Linux](https://github.com/ThisIsAkill/Table-Tennis-Linux):
  runtime fixes used here.
- mihawk-99 (PS5 SDK fork, Mesa and Vulkan for PS5), John Törnblom
  (ps5-payload-sdk), BlackBearReloaded, and
  [Nazky](https://github.com/Nazky/UnleashedRecomp-Prospero): the PS5 platform
  work this depends on.

Table Tennis is a trademark of its owner. This project is not affiliated with
or endorsed by Rockstar Games, Take-Two Interactive, Microsoft or Sony.
