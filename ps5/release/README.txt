Table Tennis Recompiled for PlayStation 5 - version @VERSION@
==============================================================

An unofficial homebrew build of Rockstar's Xbox 360 Table Tennis for a PS5
that can run homebrew. This package has the program but none of the game's
data: you add that from your own disc image, once.

You need
--------
- A PS5 with a homebrew launcher that starts titles from /data/homebrew.
- Your own USA/Europe retail Xbox 360 disc image (.iso) of the game.
- A computer with Python 3.9 or newer (Windows, macOS or Linux).

Steps
-----
1. Unpack this archive.
2. In the unpacked folder, run:

       python3 add-game-data.py --iso /path/to/TableTennis.iso

   (On Windows: py add-game-data.py --iso C:\path\to\TableTennis.iso)
   It checks the disc image, then writes about 7 GB into PPSA99911/game.
3. Copy the whole PPSA99911 folder to /data/homebrew/ on the console, for
   example over FTP, and make sure eboot.bin is executable (chmod 777).
4. Start "Table Tennis Recompiled" from your homebrew launcher.

Settings (resolution, anti-aliasing, button icons, intro skip) are in the
game under OPTIONS > PS5 OPTIONS. Saves, settings and logs are kept in
/data/tabletennis on the console.

Known problems, options and the source code:
@REPOSITORY@

Problems with this build belong there, not with the Windows project it is
forked from.

Licenses
--------
The port's own source is MIT-licensed. The program in this package is built
from it (@REPOSITORY@, tag @TAG@) together with the
third-party work listed in SOURCES.txt, some of it under GPL-3.0; see the
licenses folder. The game itself belongs to its owners. Table Tennis is a
trademark of its owner; this project is not affiliated with or endorsed by
Rockstar Games, Take-Two Interactive, Microsoft or Sony.
