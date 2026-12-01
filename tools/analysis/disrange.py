#!/usr/bin/env python3
"""Disassemble a range of the ROM linearly, for code the trace-seeded
analyser never saw (it lists it as data).

  disrange.py BB:AAAA [COUNT] [m=0|1] [x=0|1]

Starts with the given M / X flags (default 0, 0: 16-bit) and follows rep /
sep. Prints to stdout only (work/ for anything kept: it shows ROM bytes)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rom import Rom  # noqa: E402
from op65816 import decode, fmt  # noqa: E402


def main():
    a = sys.argv[1]
    bank, addr = a.split(':')
    pc = (int(bank, 16) << 16) | int(addr, 16)
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 40
    m = x = 0
    for arg in sys.argv[3:]:
        k, v = arg.split('=')
        if k == 'm':
            m = int(v)
        elif k == 'x':
            x = int(v)
    rom = Rom()
    for _ in range(count):
        ins = decode(rom.read, pc, m, x)
        raw = ' '.join('%02X' % rom.read((pc & 0xFF0000) | ((pc + i) & 0xFFFF)) for i in range(ins['len']))
        print('  %06X %-12s %-24s ; M%dX%d' % (pc, raw, fmt(ins, pc), m, x))
        if ins['mn'] == 'rep' and ins['operand'] is not None:
            m = 0 if ins['operand'] & 0x20 else m
            x = 0 if ins['operand'] & 0x10 else x
        elif ins['mn'] == 'sep' and ins['operand'] is not None:
            m = 1 if ins['operand'] & 0x20 else m
            x = 1 if ins['operand'] & 0x10 else x
        pc = (pc & 0xFF0000) | ((pc + ins['len']) & 0xFFFF)


if __name__ == '__main__':
    main()
