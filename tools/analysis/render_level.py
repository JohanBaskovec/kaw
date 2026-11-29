#!/usr/bin/env python3
"""Render a level map (table 03:F48C) with its tiles (03:F08C) and palette (03:F38C).
usage: render_level.py <level-id ($FE value)> <width-in-tiles> <out.png>
Output goes to work/ (it's built from ROM data and must not be committed)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rom import Rom
from kawlz import decompress
from PIL import Image

def ptr(rom, table, level):
    o = rom.offset(table + (level - 1) * 2); lo = rom.data[o] | rom.data[o + 1] << 8
    o = rom.offset(table + 0x40 + (level - 1) * 2); return lo | rom.data[o] << 16

def palette(rom, a):
    o = rom.offset(a); cols = []
    for i in range(256):
        v = rom.data[o + 2 * i] | rom.data[o + 2 * i + 1] << 8
        cols.append(((v & 31) << 3, ((v >> 5) & 31) << 3, ((v >> 10) & 31) << 3))
    return cols

def tile4(data, n):
    t = data[n * 32:(n + 1) * 32]
    if len(t) < 32: return [[0] * 8 for _ in range(8)]
    px = []
    for y in range(8):
        b0, b1, b2, b3 = t[y * 2], t[y * 2 + 1], t[16 + y * 2], t[16 + y * 2 + 1]
        px.append([((b0 >> (7 - x)) & 1) | ((b1 >> (7 - x)) & 1) << 1 |
                   ((b2 >> (7 - x)) & 1) << 2 | ((b3 >> (7 - x)) & 1) << 3 for x in range(8)])
    return px

def main():
    level, width, out = int(sys.argv[1], 0), int(sys.argv[2]), sys.argv[3]
    rom = Rom()
    m = decompress(rom, ptr(rom, 0x03F48C, level))
    tiles = decompress(rom, ptr(rom, 0x03F08C, level))
    pal = palette(rom, ptr(rom, 0x03F38C, level))
    words = [m[i] | m[i + 1] << 8 for i in range(0, len(m), 2)]
    height = len(words) // width
    img = Image.new("RGB", (width * 8, height * 8))
    pix = img.load(); cache = {}
    for i, wv in enumerate(words):
        tx, ty = (i % width) * 8, (i // width) * 8
        t, p, hf, vf = wv & 0x3FF, (wv >> 10) & 7, wv & 0x4000, wv & 0x8000
        if t not in cache: cache[t] = tile4(tiles, t)
        tp = cache[t]
        for y in range(8):
            row = tp[7 - y if vf else y]
            for x in range(8):
                c = row[7 - x if hf else x]
                pix[tx + x, ty + y] = pal[p * 16 + c] if c else (0, 0, 0)
    img.save(out)
    print("rendered %d x %d tiles -> %s" % (width, height, out))

main()
