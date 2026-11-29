#!/usr/bin/env python3
"""Summarize the PS5 title's sampling profile (L3 + R3 + touch pad in game).

    ps5/tools/read_profile.py PROFILE_DIR [--elf build/ps5/package/llvm-pie.elf]

Each file holds one thread's samples: the interrupted rip and the top of its
stack. For every thread that was mostly busy, prints which functions the
samples were in: "self" is the innermost function of the executable on the
stack, "anywhere" counts a function once per sample it appears in at all.
The title is always loaded at 0x400000.
"""
import argparse
from collections import Counter
from pathlib import Path
import struct
import subprocess

LOAD_BASE = 0x400000
MAGIC = 0x3130464F52505454
IDLE = ('condition_variable', 'PosixConditionBase::Wait', 'rex::thread::Sleep', 'sem_', 'nanosleep',
        'this_thread::sleep', 'BeforeSwap')


def text_range(elf):
    out = subprocess.check_output(['llvm-readelf', '-lW', str(elf)], text=True)
    for line in out.splitlines():
        parts = line.split()
        if parts[:1] == ['LOAD'] and 'E' in parts[6:8]:
            return int(parts[2], 16), int(parts[2], 16) + int(parts[5], 16)
    raise SystemExit('no executable segment found in ' + str(elf))


def symbolize(elf, addresses):
    names = {}
    todo = sorted(addresses)
    for start in range(0, len(todo), 2000):
        chunk = todo[start:start + 2000]
        out = subprocess.check_output(
            ['llvm-symbolizer', '--obj=' + str(elf), '-f', '-C', '-s'] + [hex(a) for a in chunk], text=True)
        for address, block in zip(chunk, out.strip().split('\n\n')):
            names[address] = block.splitlines()[0]
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('directory', type=Path)
    parser.add_argument('--elf', type=Path,
                        default=Path(__file__).resolve().parents[2] / 'build/ps5/package/llvm-pie.elf')
    parser.add_argument('--top', type=int, default=18)
    parser.add_argument('--depth', type=int, default=12, help='stack candidates considered per sample')
    args = parser.parse_args()
    low, high = text_range(args.elf)
    threads = {}
    wanted = set()
    for path in sorted(args.directory.glob('slot*.bin')):
        data = path.read_bytes()
        offset, samples = 0, []
        while offset + 40 <= len(data):
            magic, thread_id, rip, rsp, count = struct.unpack_from('<5Q', data, offset)
            if magic != MAGIC or count > 4096:
                break
            stack = data[offset + 40:offset + 40 + count]
            offset += 40 + count
            frames = []
            if low <= rip - LOAD_BASE < high:
                frames.append(rip - LOAD_BASE)
            for (word,) in struct.iter_unpack('<Q', stack[:len(stack) // 8 * 8]):
                if max(low, 16) <= word - LOAD_BASE < high:
                    frames.append(word - LOAD_BASE - 1)
                    if len(frames) >= args.depth:
                        break
            samples.append((thread_id, low <= rip - LOAD_BASE < high, frames))
            wanted.update(frames)
        if samples:
            threads[path.name] = samples
    names = symbolize(args.elf, wanted)
    for name, samples in threads.items():
        self_count, anywhere, idle = Counter(), Counter(), 0
        for _, _, frames in samples:
            symbols = [names[f] for f in frames]
            if any(marker in symbol for symbol in symbols[:4] for marker in IDLE):
                idle += 1
                continue
            if symbols:
                self_count[symbols[0]] += 1
            for symbol in set(symbols):
                anywhere[symbol] += 1
        busy = len(samples) - idle
        print(f'\n{name}: thread t{samples[0][0]}, {len(samples)} samples, {100 * busy // len(samples)}% busy')
        if busy * 10 < len(samples):
            continue
        print('  innermost function in the executable:')
        for symbol, count in self_count.most_common(args.top):
            print(f'    {100 * count / len(samples):5.1f}%  {symbol[:120]}')
        print('  on the stack anywhere:')
        for symbol, count in anywhere.most_common(args.top):
            print(f'    {100 * count / len(samples):5.1f}%  {symbol[:120]}')


if __name__ == '__main__':
    main()
