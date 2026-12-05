#!/usr/bin/env python3
"""Merge coverage: profiles (kaw-headless -N off -p) and coverage.bin files
(kaw-explore) into one coverage.bin (one byte per ROM offset: 1 = an
instruction started there), and say how much is covered, per bank.

usage: covmerge.py OUT.bin IN [IN...]      (IN: *.bin profiles or coverage files)
       covmerge.py -c A.bin B.bin          (compare: what B covers that A doesn't)
Output has no ROM bytes."""
import array, sys

def load(path):
    d = open(path, "rb").read()
    if len(d) % 4096 == 0 and len(d) < 4 * 1024 * 1024 and path.endswith("coverage.bin") or len(d) in (0x80000, 0x100000, 0x200000, 0x400000):
        return bytearray(1 if b else 0 for b in d)
    prof = array.array("I"); prof.frombytes(d[:len(d) // 4 * 4])
    if len(d) % 4096 == 8: prof = prof[:-2]             # (the DMA total appended)
    return bytearray(1 if c else 0 for c in prof)

def banks(cov):
    out = {}
    for i, c in enumerate(cov):
        if c: out[i >> 15] = out.get(i >> 15, 0) + 1
    return out

if sys.argv[1] == "-c":
    a, b = load(sys.argv[2]), load(sys.argv[3])
    new = [i for i in range(min(len(a), len(b))) if b[i] and not a[i]]
    print("A: %d instructions, B: %d, B and not A: %d" % (sum(a), sum(b), len(new)))
    bn = {}
    for i in new: bn[i >> 15] = bn.get(i >> 15, 0) + 1
    for k in sorted(bn): print("  bank %02X: %d" % (k, bn[k]))
    sys.exit(0)

out = None
for p in sys.argv[2:]:
    c = load(p)
    if out is None: out = c
    else:
        for i, v in enumerate(c):
            if v: out[i] = 1
open(sys.argv[1], "wb").write(bytes(out))
print("%d instructions covered" % sum(out))
for k, n in sorted(banks(out).items()): print("  bank %02X: %d" % (k, n))
