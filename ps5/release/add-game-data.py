#!/usr/bin/env python3
"""Add your own copy of the game to the prebuilt PS5 title.

    python3 add-game-data.py --iso /path/to/TableTennis.iso

Run it from the unpacked release folder, with Python 3.9 or newer (nothing
else to install). It reads your USA/Europe retail Xbox 360 disc image, checks
that it is the supported release, and writes the game data into
PPSA99911/game, including the console's menu, which is made from the menu on
your disc. The disc image is opened read-only and is not changed.

Afterwards copy the PPSA99911 folder to /data/homebrew/ on the console.
"""
import argparse
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
TOOLS = HERE / 'tools' / 'ps5' / 'tools'


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--iso', type=Path, required=True, help='your retail disc image')
    args = parser.parse_args()
    if sys.version_info < (3, 9):
        raise SystemExit('Python 3.9 or newer is needed')
    iso = args.iso.expanduser().resolve()
    if not iso.is_file():
        raise SystemExit(f'{iso} not found')
    title = HERE / 'PPSA99911'
    if not (title / 'eboot.bin').is_file():
        raise SystemExit(f'{title} is incomplete: unpack the whole release archive first')
    game = title / 'game'
    for step in ([TOOLS / 'extract_game.py', '--iso', iso, '--output', game],
                 [TOOLS / 'patch_menu_ps5.py', game]):
        result = subprocess.run([sys.executable, *map(str, step)])
        if result.returncode:
            raise SystemExit(result.returncode)
    print(f'\nDone. Copy {title} to /data/homebrew/ on the console.')


if __name__ == '__main__':
    main()
