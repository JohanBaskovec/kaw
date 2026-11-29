#!/usr/bin/env python3
"""Decompressor for King Arthur's World's compressed resources.

Reimplements the routine at 02:E108 (tree builder at 02:E68E, position decoder
at 02:E216). The format is an LZSS variant with a static Huffman tree stored
in each file's header and LZHUF-style match-position coding:

  +0      u16  uncompressed size (only the low 16 bits are used; 4 bytes reserved)
  +4      header, $1B1 bytes:
            +$00  tree shape bits, MSB-first in byte-swapped 16-bit words
                  (1 = internal node, 0 = leaf)
            +$4F  leaf symbol bit 8, MSB-first in byte-swapped 16-bit words
            +$77  leaf symbol bits 0-7, one byte per leaf (up to 314 leaves)
  +4+$1B1 code stream: 16-bit little-endian words consumed LSB-first

  Symbols 0-255 are literal bytes; 256-313 are matches of length (sym - 253).
  A match position is 8 bits looked up in two 256-entry tables (02:E28E =
  high bits << 6, 02:E48E = number of extra bits), then extra bits; the copy
  source is (r - pos - 1) in a 4096-byte ring buffer starting at r = $FC4.

usage: kawlz.py <snes-address-hex> [out-file]
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rom import Rom  # noqa: E402

POS_HIGH_TABLE = 0x02E28E   # 256 x u16
POS_BITS_TABLE = 0x02E48E   # 256 x u16
HEADER_LEN = 0x1B1


class _Src:
    def __init__(self, rom, addr):
        self.rom, self.addr = rom, addr

    def byte(self, off):
        # the 65816 code increments a 16-bit pointer, so data never crosses a bank
        return self.rom.read(self.addr + off)

    def word(self, off):
        return self.byte(off) | (self.byte(off + 1) << 8)


def _tables(rom):
    hi = [rom.read(POS_HIGH_TABLE + 2 * i) | rom.read(POS_HIGH_TABLE + 2 * i + 1) << 8 for i in range(256)]
    nb = [rom.read(POS_BITS_TABLE + 2 * i) | rom.read(POS_BITS_TABLE + 2 * i + 1) << 8 for i in range(256)]
    return hi, nb


def decompress(rom, addr, return_info=False):
    src = _Src(rom, addr)
    size = src.word(0)
    base = 4

    # ---- build the Huffman tree (02:E68E) ----
    son, leaf = {}, {}
    st = {"shape_off": 0, "shape_n": 0, "shape_w": 0,
          "hi_off": 0x4F, "hi_n": 0, "hi_w": 0, "lo_off": 0x77, "next": 0x4E4}

    def bit_msb(prefix):
        if st[prefix + "_n"] == 0:
            w = src.word(base + st[prefix + "_off"])
            st[prefix + "_w"] = ((w & 0xFF) << 8) | (w >> 8)   # xba
            st[prefix + "_off"] += 2
            st[prefix + "_n"] = 16
        st[prefix + "_n"] -= 1
        b = (st[prefix + "_w"] >> 15) & 1
        st[prefix + "_w"] = (st[prefix + "_w"] << 1) & 0xFFFF
        return b

    stack = [0x4E4]
    while stack:
        x = stack.pop()
        if bit_msb("shape"):
            st["next"] -= 4
            son[x] = st["next"]
            leaf[x] = False
            # left child first, then right (the 65816 recursion order)
            stack.append(st["next"] + 2)
            stack.append(st["next"])
        else:
            lo = src.byte(base + st["lo_off"])
            st["lo_off"] += 1
            sym = lo | (0x100 if bit_msb("hi") else 0)
            son[x] = sym
            leaf[x] = True

    # ---- decode (02:E14D) ----
    pos_hi, pos_bits = _tables(rom)
    p = base + HEADER_LEN
    bits = {"n": 0, "w": 0, "p": p}

    def getbit():
        if bits["n"] == 0:
            bits["w"] = src.word(bits["p"])
            bits["p"] += 2
            bits["n"] = 16
        bits["n"] -= 1
        b = bits["w"] & 1
        bits["w"] >>= 1
        return b

    ring = bytearray(0x1000)
    r = 0xFC4
    out = bytearray()
    while len(out) < size:
        y = 0x4E4
        while not leaf[y]:
            y = son[y] + 2 * getbit()
        c = son[y]
        if c < 0x100:
            out.append(c)
            ring[r] = c
            r = (r + 1) & 0xFFF
            continue
        length = c - 0xFD
        i = 0
        for _ in range(8):
            i = (i << 1) | getbit()
        hi = pos_hi[i]
        a = i
        for _ in range(pos_bits[i]):
            a = (a << 1) | getbit()
        pos = hi | (a & 0x3F)
        s = (r - pos - 1) & 0xFFF
        for _ in range(length):
            c = ring[s]
            ring[r] = c
            out.append(c)
            r = (r + 1) & 0xFFF
            s = (s + 1) & 0xFFF
    if return_info:
        return bytes(out), bits["p"]   # bits["p"] = compressed length in bytes
    return bytes(out)


def main():
    rom = Rom()
    addr = int(sys.argv[1], 16)
    data, clen = decompress(rom, addr, return_info=True)
    print("%06X: %d bytes compressed -> %d bytes" % (addr, clen, len(data)))
    if len(sys.argv) > 2:
        open(sys.argv[2], "wb").write(data)


if __name__ == "__main__":
    main()
