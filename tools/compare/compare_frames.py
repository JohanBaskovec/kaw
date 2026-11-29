#!/usr/bin/env python3
"""Compare kaw-headless screenshots with MAME snapshots.
MAME snapshots are 512x225 (pixels doubled horizontally, one extra line);
they're reduced to 256x224 at the best vertical alignment.
usage: compare_frames.py ours.png mame.png [diff.png]"""
import sys
from PIL import Image, ImageChops

def load_mame(path):
    im = Image.open(path).convert("RGB")
    w, h = im.size
    if w == 512:
        im = im.resize((256, h), Image.NEAREST)
    return im

def main():
    ours = Image.open(sys.argv[1]).convert("RGB")
    mame = load_mame(sys.argv[2])
    best = None
    for dy in range(0, mame.size[1] - 224 + 1):
        crop = mame.crop((0, dy, 256, dy + 224))
        diff = ImageChops.difference(ours, crop)
        bad = sum(1 for p in diff.convert("L").point(lambda v: 255 if v > 8 else 0).tobytes() if p)
        if best is None or bad < best[0]:
            best = (bad, dy, diff)
    bad, dy, diff = best
    print("%s vs %s: %d of %d pixels differ (%.2f%%), mame row offset %d" % (
        sys.argv[1], sys.argv[2], bad, 256 * 224, 100.0 * bad / (256 * 224), dy))
    if len(sys.argv) > 3:
        diff.point(lambda v: 255 if v > 24 else 0).save(sys.argv[3])
    return bad

if __name__ == "__main__":
    sys.exit(0 if main() == 0 else 1)
