#!/usr/bin/env python3
"""Create the console's menu archive from the extracted disc's own.

    ps5/tools/patch_menu_ps5.py GAME_DIR

GAME_DIR is the extracted disc (dist/ps5/PPSA99911/game). The work is the
Windows project's (project/tools/patch_menu.py, used as it is): the Xbox LIVE
row leaves the main menu, a quit row is added at the end, the startup movie
stops waiting on fixed frame counts, and OPTIONS gains a settings entry in
the main menu and the pause menu. Nothing is bundled: every change is applied
to your own archive, which is checked by hash before and after.

On top of that the two added labels are renamed for the console, in the same
byte slots: "PC SETTINGS" becomes "PS5 OPTIONS" and "QUIT TO DESKTOP" becomes
"QUIT GAME". The French, German, Spanish and Italian archives the Windows
tool writes beside it (flash/fr, ...) keep its translated labels.

The retail archive is kept as flash.rpf.retail so this can be run again.
"""
import hashlib
from pathlib import Path
import shutil
import struct
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'project' / 'tools'))
import patch_menu  # noqa: E402

LABELS = {b'PC SETTINGS': b'PS5 OPTIONS', b'QUIT TO DESKTOP': b'QUIT GAME'}


def relabel(path):
    archive = bytearray(path.read_bytes())
    changed = 0
    for name, (movie, entry, offset, limit) in patch_menu._movies(archive).items():
        for old, new in LABELS.items():
            slot = old + b'\0'
            count = movie.count(slot)
            if count == 0:
                continue
            if count != 1 or len(new) > len(old):
                raise ValueError(f'Unexpected label layout for {old.decode()} in {name.decode()}')
            movie[:] = movie.replace(slot, new.ljust(len(old), b' ') + b'\0')
            changed += 1
        compressor = zlib.compressobj(9, zlib.DEFLATED, -15)
        packed = compressor.compress(movie) + compressor.flush()
        if offset + len(packed) > limit:
            raise ValueError('Relabelled movie exceeds its archive slot')
        archive[offset:limit] = packed + bytes(limit - offset - len(packed))
        struct.pack_into('<I', archive, entry + 8, len(packed))
    # Read the written archive back before accepting it.
    for name, (movie, *_rest) in patch_menu._movies(archive).items():
        for old in LABELS:
            if movie.count(old + b'\0'):
                raise ValueError('Relabelled archive verification failed')
    if changed != 3:  # both labels in the main menu, the settings one in the pause menu
        raise ValueError(f'Expected 3 labels to rename, found {changed}')
    temporary = path.with_suffix('.ps5.tmp')
    temporary.write_bytes(archive)
    temporary.replace(path)


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    archive = Path(sys.argv[1]) / 'assets' / 'resource' / 'flash' / 'flash.rpf'
    retail = archive.with_name('flash.rpf.retail')
    if not archive.is_file() and not retail.is_file():
        raise SystemExit(f'{archive} not found: extract the disc first (ps5/tools/extract_game.py)')
    if not retail.is_file():
        if hashlib.sha256(archive.read_bytes()).hexdigest() != patch_menu.ORIGINAL_ARCHIVE:
            raise SystemExit(f'{archive} is not the retail menu archive and no flash.rpf.retail is kept; '
                             'extract the disc again')
        shutil.copyfile(archive, retail)
        retail.chmod(0o644)
    if hashlib.sha256(retail.read_bytes()).hexdigest() != patch_menu.ORIGINAL_ARCHIVE:
        raise SystemExit(f'{retail} is not the retail menu archive')
    working = archive.with_name('flash.rpf.working')
    shutil.copyfile(retail, working)
    try:
        # Writes the four language archives into flash/<code>/ beside `working`.
        patch_menu.patch(working, online=False)
        relabel(working)
        working.replace(archive)
    finally:
        working.unlink(missing_ok=True)
    archive.chmod(0o644)
    for code in ('fr', 'de', 'es', 'it'):
        localized = archive.parent / code / working.name
        if localized.is_file():
            localized.replace(localized.with_name('flash.rpf'))
            localized.with_name('flash.rpf').chmod(0o644)
            localized.parent.chmod(0o755)
    print(f'Console menu archive written: {archive}')


if __name__ == '__main__':
    main()
