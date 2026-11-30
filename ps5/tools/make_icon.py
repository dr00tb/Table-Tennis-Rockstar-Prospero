#!/usr/bin/env python3
"""Make the title's 512x512 home-screen icon (ps5/sce_sys/icon0.png).

    ps5/tools/make_icon.py

The console shows icons as full squares, so the Windows project's round badge
(project/assets/tabletennis.ico, artwork by POOTERMAN, see licenses/Icon) is
placed, unaltered, on a square backdrop: a blurred, darkened piece of the
title's background picture. Needs Pillow. The PNG is committed, so this only
has to run when either source changes.
"""
from pathlib import Path

from PIL import Image, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parents[2]
SIZE = 512
BADGE = 468  # leaves a margin, so the badge's ring is not cut by rounded corners


def main():
    backdrop = Image.open(ROOT / 'ps5/sce_sys/background.png').convert('RGB')
    # The table and the red floor, centred on the net.
    side = 760
    left, top = 560, 300
    backdrop = backdrop.crop((left, top, left + side, top + side)).resize((SIZE, SIZE), Image.LANCZOS)
    backdrop = backdrop.filter(ImageFilter.GaussianBlur(9))
    backdrop = ImageEnhance.Brightness(backdrop).enhance(0.62).convert('RGBA')

    ico = Image.open(ROOT / 'project/assets/tabletennis.ico')
    ico.size = max(ico.info['sizes'])
    badge = ico.convert('RGBA').resize((BADGE, BADGE), Image.LANCZOS)
    offset = (SIZE - BADGE) // 2

    shadow = Image.new('RGBA', (SIZE, SIZE), (0, 0, 0, 0))
    silhouette = Image.new('RGBA', badge.size, (0, 0, 0, 170))
    shadow.paste(silhouette, (offset, offset + 6), badge.getchannel('A'))
    backdrop.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(10)))
    backdrop.alpha_composite(badge, (offset, offset))
    backdrop.convert('RGB').save(ROOT / 'ps5/sce_sys/icon0.png', optimize=True)


if __name__ == '__main__':
    main()
