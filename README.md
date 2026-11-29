# Table Tennis Recompiled — PlayStation 5

<img src="ps5/sce_sys/icon0.png" width="200" align="right" alt="Icon: a table tennis ball badge with crossed bats">

A native PlayStation 5 homebrew build of Rockstar's Xbox 360 Table Tennis,
statically recompiled. It is a fork of
[davidptrssvea/Table-Tennis-Rockstar-PC](https://github.com/davidptrssvea/Table-Tennis-Rockstar-PC),
the Windows recompilation, with the game's runtime ported to the console.

> **Unofficial fork, not meant to be merged upstream.** Please do not report
> problems with the PS5 build to the Windows project. For the Windows game,
> its installer and its features, use that project and its README.

**No game files are included.** The game code is generated on your machine
from your own Xbox 360 disc image, and the game data is extracted from it.

## Status

It runs on a console with a homebrew launcher: picture, sound, controller,
PlayStation button icons, and matches at 60 frames per second. Little beyond
Training and the start of a tournament has been played so far. Known problems
and what is not ported yet (the PC settings menu, photo mode, achievements,
online play) are listed in [ps5/README.md](ps5/README.md).

## Build

On Linux x86_64, with your own USA/Europe retail disc image:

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
