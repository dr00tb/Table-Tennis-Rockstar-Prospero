#!/usr/bin/env python3
"""PS5-specific adjustment of the generated game code.

    ps5/tools/patch_generated_ps5.py [GENERATED_DIR]

Run after project/tools/patch_native.py. The generated header decides at
compile time whether guest addresses from 0xE0000000 up sit 0x1000 bytes
further along in host memory, and only knows Windows and Apple Silicon as
platforms where they do. The runtime decides the same thing from the host's
allocation granularity, which on the PS5 (64 KiB) says they do. Without this
the game and the runtime disagree about where that range lives: the first
symptom was the game waiting forever on a kernel-owned lock it read as held.
"""
from pathlib import Path
import sys

OLD = '#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && REX_ARCH_ARM64)\n#define REX_PHYS_HOST_OFFSET(addr)'
NEW = '#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && REX_ARCH_ARM64) || REX_PLATFORM_PS5\n#define REX_PHYS_HOST_OFFSET(addr)'


def patch(folder):
    header = Path(folder) / 'tabletennis_pch.h'
    text = header.read_text(encoding='utf-8')
    if NEW in text:
        print('Generated header already selects the PS5 physical-range offset.')
        return
    if text.count(OLD) != 1:
        raise ValueError('Generated header differs from the supported SDK output: REX_PHYS_HOST_OFFSET')
    header.write_text(text.replace(OLD, NEW), encoding='utf-8', newline='\n')
    print('Generated header now selects the PS5 physical-range offset.')


if __name__ == '__main__':
    default = Path(__file__).resolve().parents[2] / 'project/generated/default'
    try:
        patch(sys.argv[1] if len(sys.argv) > 1 else default)
    except (OSError, ValueError) as error:
        print(f'ERROR: {error}', file=sys.stderr)
        sys.exit(1)
