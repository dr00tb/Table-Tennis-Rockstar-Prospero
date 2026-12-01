#!/usr/bin/env python3
"""Summarize the PS5 title's sampling profile (L3 + R3 + touch pad in game).

    ps5/tools/read_profile.py PROFILE_DIR [--elf FILE]

PROFILE_DIR is a copy of /data/tabletennis/diagnostics/profile. A finished
run holds `started`, `samples.bin`, `run.txt` and `done`; all four name the
build the run came from. The ELF to symbolize with is found by that build id:
link-package.sh keeps a copy of every link as dist/ps5/elf/llvm-pie-<id>.elf.
A capture that is unfinished, mixes runs, or comes from another build than
the ELF is refused, because its function names would be wrong.

For every thread (by thread id) that was mostly busy, prints which functions
the samples were in: "self" is the innermost function of the executable on
the stack, "anywhere" counts a function once per sample it appears in at all.
Samples whose rip is outside the executable (system libraries, mostly system
calls: the thread was blocked or in the kernel) are counted separately. The
title is always loaded at 0x400000.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import re
import struct
import subprocess
import sys

REPO = Path(__file__).resolve().parents[2]
LOAD_BASE = 0x400000
IDLE = ('condition_variable', 'PosixConditionBase::Wait', 'rex::thread::Sleep', 'sem_', 'nanosleep',
        'this_thread::sleep', 'BeforeSwap',
        # The command processor's spin while the ring buffer is empty.
        'MaybeYield')

# samples.bin: header, then fixed-size records (src/core/thread_dump_ps5.cpp).
FILE_MAGIC = 0x3252444852505454  # "TTPRHDR2"
FILE_HEADER = struct.Struct('<Q32sQQQ6I')
SAMPLE_MAGIC = 0x3230464F52505454  # "TTPROF02"
SAMPLE_HEADER = struct.Struct('<6Q2I')
# Older builds: one slot*.bin per thread slot, no build id, no time.
LEGACY_MAGIC = 0x3130464F52505454  # "TTPROF01"
BUILD_ID = re.compile(rb'TTBUILD1([0-9a-f]{32})')


class Refused(Exception):
    pass


def read_fields(path):
    """`key value` lines of a marker file."""
    fields = {}
    for line in path.read_text(errors='replace').splitlines():
        key, _, value = line.partition(' ')
        fields[key] = value.strip()
    return fields


def elf_build_id(elf):
    """The id link-package.sh linked into the ELF, or None."""
    ids = set(BUILD_ID.findall(elf.read_bytes()))
    if len(ids) > 1:
        raise Refused(f'{elf} contains {len(ids)} different build ids')
    return ids.pop().decode() if ids else None


def load_segments(elf):
    out = subprocess.check_output(['llvm-readelf', '-lW', str(elf)], text=True)
    segments = []
    for line in out.splitlines():
        parts = line.split()
        if parts[:1] == ['LOAD']:
            segments.append((int(parts[1], 16), int(parts[2], 16), int(parts[4], 16),
                             int(parts[5], 16), 'E' in parts[6:8]))
    text = [s for s in segments if s[4]]
    if not text:
        raise SystemExit('no executable segment found in ' + str(elf))
    return segments, (text[0][1], text[0][1] + text[0][3])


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


def read_capture(directory):
    """(build id, summary dict, samples [(tid, time_ns, rip, rsp, stack bytes)])."""
    started, done, samples = (directory / name for name in ('started', 'done', 'samples.bin'))
    if not started.exists() and not samples.exists():
        raise Refused(f'no profile run in {directory} (an old-format capture? see --legacy)')
    if not done.exists():
        raise Refused('no `done`: the run was still going (or was interrupted) when the folder was fetched. '
                      'Wait about 15 s after the chord, until the log says "Profile: done", and fetch again.')
    if not samples.exists() or not started.exists():
        raise Refused('`done` without `started` and `samples.bin`: files from different runs')
    ids = {name: read_fields(directory / name).get('build') for name in ('started', 'done')}
    data = samples.read_bytes()
    if len(data) < FILE_HEADER.size:
        raise Refused('samples.bin is truncated')
    (magic, build, start_ns, end_ns, start_realtime_ns, rounds, record_count, record_size,
     threads_signalled, threads_unresponsive, flags) = FILE_HEADER.unpack_from(data, 0)
    if magic != FILE_MAGIC:
        raise Refused('samples.bin is not a profile (wrong magic)')
    ids['samples.bin'] = build.decode(errors='replace').strip()
    if len(set(ids.values())) != 1:
        raise Refused('files of different runs: ' + ', '.join(f'{k} {v}' for k, v in ids.items()))
    if len(data) != FILE_HEADER.size + record_count * record_size:
        raise Refused(f'samples.bin holds {len(data) - FILE_HEADER.size} bytes of records, '
                      f'expected {record_count} x {record_size}: truncated fetch?')
    out = []
    for index in range(record_count):
        offset = FILE_HEADER.size + index * record_size
        smagic, tid, time_ns, rip, rsp, _rbp, _round, stack_bytes = SAMPLE_HEADER.unpack_from(data, offset)
        if smagic != SAMPLE_MAGIC:
            raise Refused(f'record {index} has a wrong magic')
        stack_at = offset + SAMPLE_HEADER.size
        out.append((tid, time_ns - start_ns, rip, rsp, data[stack_at:stack_at + stack_bytes]))
    summary = dict(seconds=(end_ns - start_ns) / 1e9, rounds=rounds, samples=record_count,
                   threads=threads_signalled, unresponsive=threads_unresponsive, pool_full=bool(flags & 1),
                   start_realtime=start_realtime_ns / 1e9)
    run = directory / 'run.txt'
    if run.exists():
        # "unresponsive N: id id ..."
        summary['unresponsive_ids'] = read_fields(run).get('unresponsive', '').partition(':')[2].strip()
    return ids['done'], summary, out


def read_legacy(directory):
    """slot*.bin of builds before samples.bin: no build id, no times."""
    out = []
    for path in sorted(directory.glob('slot*.bin')):
        data = path.read_bytes()
        offset = 0
        while offset + 40 <= len(data):
            magic, tid, rip, rsp, count = struct.unpack_from('<5Q', data, offset)
            if magic != LEGACY_MAGIC or count > 4096:
                break
            out.append((tid, None, rip, rsp, data[offset + 40:offset + 40 + count]))
            offset += 40 + count
    if not out:
        raise Refused(f'no samples in {directory}')
    return out


def find_elf(build, explicit):
    if explicit:
        return explicit
    candidate = REPO / 'dist/ps5/elf' / f'llvm-pie-{build}.elf'
    if candidate.exists():
        return candidate
    return REPO / 'build/ps5/package/llvm-pie.elf'


def frames_of(samples, low, high, depth, load_base):
    """Per sample: (tid, time, rip in executable?, [executable addresses, innermost first])."""
    result = []
    for tid, time_ns, rip, _rsp, stack in samples:
        frames = []
        in_exe = low <= rip - load_base < high
        if in_exe:
            frames.append(rip - load_base)
        for (word,) in struct.iter_unpack('<Q', stack[:len(stack) // 8 * 8]):
            if max(low, 16) <= word - load_base < high:
                frames.append(word - load_base - 1)
                if len(frames) >= depth:
                    break
        result.append((tid, time_ns, in_exe, rip, frames))
    return result


def call_ratio(elf, segments, sampled):
    """Share of stack words in the text range that follow a call instruction:
    high for the matching ELF, near zero for another build."""
    data = elf.read_bytes()

    def bytes_at(address, count):
        for offset, vaddr, filesz, _memsz, _exe in segments:
            if vaddr <= address and address + count <= vaddr + filesz:
                return data[offset + address - vaddr:offset + address - vaddr + count]
        return b''

    def after_call(ret):
        before = bytes_at(ret - 7, 7)
        if len(before) != 7:
            return False
        if before[2] == 0xE8:  # call rel32
            return True
        # call r/m (FF /2) of 2, 3, 4, 6 or 7 bytes, with or without a REX prefix.
        return any(before[7 - k] == 0xFF and (before[8 - k] >> 3) & 7 == 2 for k in (2, 3, 4, 6, 7))

    calls = total = 0
    for _tid, _time, in_exe, _rip, frames in sampled:
        for frame in frames[1:] if in_exe else frames:
            total += 1
            calls += after_call(frame + 1)
    return calls, total


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('directory', type=Path)
    parser.add_argument('--elf', type=Path, help='ELF to symbolize with (default: found by the build id)')
    parser.add_argument('--top', type=int, default=18)
    parser.add_argument('--depth', type=int, default=12, help='stack candidates considered per sample')
    parser.add_argument('--thread', type=int, action='append', help='only this thread id (repeatable)')
    parser.add_argument('--load-base', type=lambda s: int(s, 0), default=LOAD_BASE, help=argparse.SUPPRESS)
    parser.add_argument('--allow-mismatch', action='store_true',
                        help='symbolize even if the ELF is not the build the capture came from')
    parser.add_argument('--legacy', action='store_true',
                        help='read an old-format capture (slot*.bin, no build id): names may be wrong')
    args = parser.parse_args()

    try:
        if args.legacy:
            build, summary, samples = None, None, read_legacy(args.directory)
        else:
            build, summary, samples = read_capture(args.directory)
        elf = find_elf(build, args.elf)
        if not elf.exists():
            raise Refused(f'ELF not found: {elf}' + (f' (no dist/ps5/elf/llvm-pie-{build}.elf)' if build else ''))
        elf_id = elf_build_id(elf)
        if build is None or build.startswith('unknown') or elf_id != build:
            message = f'capture is from build {build}, {elf} is build {elf_id}'
            if not args.allow_mismatch:
                raise Refused(message + ': function names would be wrong (use the ELF of that build, '
                              'or --allow-mismatch)')
            print('WARNING: ' + message)
    except Refused as error:
        print(f'refused: {error}', file=sys.stderr)
        return 2

    segments, (low, high) = load_segments(elf)
    sampled = frames_of(samples, low, high, args.depth, args.load_base)
    calls, total = call_ratio(elf, segments, sampled)
    print(f'capture: {args.directory}  build {build}  ELF {elf}')
    if args.legacy:
        print('WARNING: --legacy: in old captures a late answer could land in another '
              "thread's file; grouped by the thread id in each sample.")
    if summary:
        print(f'run: {summary["seconds"]:.1f} s, {summary["rounds"]} rounds, {summary["samples"]} samples of '
              f'{summary["threads"]} threads, {summary["unresponsive"]} left out as unresponsive'
              + (f' ({summary["unresponsive_ids"]})' if summary.get('unresponsive_ids') else '')
              + (', stopped early: sample pool full' if summary['pool_full'] else ''))
    if total:
        print(f'return addresses after a call: {100 * calls / total:.0f}% of {total}'
              + ('  <- low: ELF probably not the build that ran' if calls * 4 < total else ''))

    names = symbolize(elf, {f for *_, frames in sampled for f in frames})
    by_thread = defaultdict(list)
    for entry in sampled:
        by_thread[entry[0]].append(entry)
    rounds = summary['rounds'] if summary else None
    for tid in sorted(by_thread, key=lambda t: -len(by_thread[t])):
        if args.thread and tid not in args.thread:
            continue
        entries = by_thread[tid]
        self_count, anywhere, outside, idle = Counter(), Counter(), Counter(), 0
        for _tid, _time, in_exe, rip, frames in entries:
            symbols = [names[f] for f in frames]
            if any(marker in symbol for symbol in symbols[:4] for marker in IDLE):
                idle += 1
                continue
            if not in_exe:
                outside[rip] += 1
            if symbols:
                self_count[('[outside] ' if not in_exe else '') + symbols[0]] += 1
            for symbol in set(symbols):
                anywhere[symbol] += 1
        n = len(entries)
        busy = n - idle
        span = ''
        times = [t for _, t, *_ in entries if t is not None]
        if times:
            span = f', {min(times) / 1e9:.2f}-{max(times) / 1e9:.2f} s'
        # Fewer than one per round: the thread started or ended during the
        # run, or did not answer (left out after three misses in a row).
        missed = f' (in {n} of {rounds} rounds)' if rounds and n < rounds else ''
        print(f'\nthread t{tid}: {n} samples{missed}{span}, {100 * busy // n}% busy, '
              f'{100 * sum(outside.values()) // n}% with rip outside the executable')
        if busy * 10 < n:
            continue
        if outside:
            print('  rip outside the executable (system library):')
            for rip, count in outside.most_common(4):
                print(f'    {100 * count / n:5.1f}%  {rip:#x}')
        print('  innermost function in the executable ([outside]: the caller of a system call):')
        for symbol, count in self_count.most_common(args.top):
            print(f'    {100 * count / n:5.1f}%  {symbol[:120]}')
        print('  on the stack anywhere:')
        for symbol, count in anywhere.most_common(args.top):
            print(f'    {100 * count / n:5.1f}%  {symbol[:120]}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
