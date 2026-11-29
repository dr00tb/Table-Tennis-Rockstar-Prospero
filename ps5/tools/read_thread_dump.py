#!/usr/bin/env python3
"""Read the PS5 title's hang diagnostics (--ps5_thread_dump_seconds=N).

    ps5/tools/read_thread_dump.py DUMP_DIR [--elf build/ps5/package/llvm-pie.elf]

Each file holds one thread: the interrupted rip/rsp/rbp and its raw stack. The
stack is scanned for values that point into the executable; those are return
addresses (and a few stale ones), printed innermost first with their function.
The title is always loaded at 0x400000.
"""
import argparse
from pathlib import Path
import struct
import subprocess

LOAD_BASE = 0x400000
MAGIC = 0x3130504D55445454


def text_range(elf):
    out = subprocess.check_output(['llvm-readelf', '-lW', str(elf)], text=True)
    for line in out.splitlines():
        parts = line.split()
        if parts[:1] == ['LOAD'] and 'E' in parts[6:8]:
            return int(parts[2], 16), int(parts[2], 16) + int(parts[5], 16)
    raise SystemExit('no executable segment found in ' + str(elf))


def symbolize(elf, addresses):
    if not addresses:
        return []
    out = subprocess.check_output(
        ['llvm-symbolizer', '--obj=' + str(elf), '-f', '-C', '-s'] + [hex(a) for a in addresses], text=True)
    return [block.splitlines()[0] for block in out.strip().split('\n\n')]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('directory', type=Path)
    parser.add_argument('--elf', type=Path,
                        default=Path(__file__).resolve().parents[2] / 'build/ps5/package/llvm-pie.elf')
    parser.add_argument('--frames', type=int, default=28)
    args = parser.parse_args()
    low, high = text_range(args.elf)
    for path in sorted(args.directory.glob('*.bin')):
        data = path.read_bytes()
        if len(data) < 40 or struct.unpack_from('<Q', data)[0] != MAGIC:
            print(f'{path.name}: no dump (thread did not answer)')
            continue
        _, thread_id, rip, rsp, rbp = struct.unpack_from('<5Q', data)
        stack = data[40:]
        words = struct.unpack_from(f'<{len(stack) // 8}Q', stack)
        candidates = [rip - LOAD_BASE] if low <= rip - LOAD_BASE < high else []
        for word in words:
            if max(low, 16) <= word - LOAD_BASE < high:
                candidates.append(word - LOAD_BASE - 1)  # inside the call instruction
            if len(candidates) >= args.frames:
                break
        names = symbolize(args.elf, candidates)
        where = 'in the executable' if candidates and candidates[0] == rip - LOAD_BASE else 'in a system library'
        print(f'\n{path.name}: thread t{thread_id}, rip {rip:#x} ({where}), {len(stack)} stack bytes')
        previous = None
        for name in names:
            if name != previous:
                print('   ', name[:150])
            previous = name


if __name__ == '__main__':
    main()
