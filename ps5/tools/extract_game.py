#!/usr/bin/env python3
"""Extract every file of the user's verified retail disc image for the PS5 title.

    ps5/tools/extract_game.py --iso PATH [--output DIR]

The PS5 build reads the game from a plain directory (the title's `game` folder)
rather than from the disc image. The image is opened read-only and checked to
be the supported release first, with the same test the Windows build uses.
Extracted files are original game material: they stay on your machine and your
console, and the output directory is ignored by Git.
"""
import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'project/tools'))
from disc_image import DiscImage, validate  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SECTOR = 2048
CHUNK = 8 * 1024 * 1024


def entries(disc, sector, size):
    """Yield (name, sector, size, attributes) for one directory table."""
    if not size:
        return
    if size > 64 * 1024 * 1024:
        raise ValueError('Invalid disc directory size')
    data = disc.read(disc.base + sector * SECTOR, size)
    pending, visited = [0], set()
    while pending:
        offset = pending.pop()
        if offset in visited or offset + 14 > len(data):
            continue
        visited.add(offset)
        left, right, entry_sector, entry_size, attributes, length = struct.unpack_from('<HHIIBB', data, offset)
        if left == 0xFFFF or not length or offset + 14 + length > len(data):
            continue  # padding at the end of a table sector
        name = data[offset + 14:offset + 14 + length].decode('ascii')
        if '/' in name or '\\' in name or name in ('.', '..') or '\0' in name:
            raise ValueError('Unsafe filename on disc')
        yield name, entry_sector, entry_size, attributes
        for child in (left, right):
            if child:
                pending.append(child * 4)


def walk(disc, sector, size, prefix=()):
    for name, entry_sector, entry_size, attributes in entries(disc, sector, size):
        if attributes & 0x10:
            yield from walk(disc, entry_sector, entry_size, prefix + (name,))
        else:
            yield prefix + (name,), entry_sector, entry_size


def copy_file(disc, sector, size, target):
    start = disc.base + sector * SECTOR
    if start + size > disc.size:
        raise ValueError('Disc entry is outside the ISO')
    target.parent.mkdir(parents=True, exist_ok=True)
    temp = target.with_name(target.name + '.tmp')
    disc.stream.seek(start)
    remaining = size
    with temp.open('wb') as output:
        while remaining:
            block = disc.stream.read(min(CHUNK, remaining))
            if not block:
                raise ValueError('Truncated ISO')
            output.write(block)
            remaining -= len(block)
    temp.replace(target)
    target.chmod(0o644)  # readable on the console whatever the local umask is


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--iso', type=Path, required=True)
    parser.add_argument('--output', type=Path, help='Default: the staged title folder, dist/ps5/<TITLE_ID>/game')
    parser.add_argument('--list', action='store_true', help='List the files without extracting')
    args = parser.parse_args()
    iso = args.iso.resolve(strict=True)
    validate(iso)
    output = args.output
    if not output:
        import json
        title_id = json.loads((ROOT / 'ps5/sce_sys/param.json').read_text())['titleId']
        output = ROOT / 'dist/ps5' / title_id / 'game'
    output = output.resolve()
    count = total = 0
    with DiscImage(iso) as disc:
        files = sorted(walk(disc, *disc.root))
        for parts, sector, size in files:
            count += 1
            total += size
            if args.list:
                print(f'{size:>12}  {"/".join(parts)}')
                continue
            target = output.joinpath(*parts)
            if not target.resolve().is_relative_to(output):
                raise ValueError('Unsafe path on disc')
            if target.is_file() and target.stat().st_size == size:
                continue  # already extracted
            copy_file(disc, sector, size, target)
    verb = 'listed' if args.list else f'extracted to {output}'
    print(f'{count} files, {total / 1024 ** 3:.2f} GiB {verb}. The disc image is unchanged.')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as error:
        print(f'ERROR: {error}', file=sys.stderr)
        sys.exit(1)
