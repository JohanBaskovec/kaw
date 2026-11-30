#!/usr/bin/env python3
"""How much of the code that runs is translated, by instructions (not time).

usage: coverage.py OFF.bin[,OFF2.bin...] ON.bin[,ON2.bin...]
OFF profiles come from kaw-headless -N off, ON profiles from -N on with the
same inputs. Every instruction address that ran in the OFF runs is code the
game uses; those that still ran as original code in the ON runs are not
translated (or are handed back to the original). Prints the share of used
instructions that ran natively, and the bytes of code involved. Runs with
natives on and off drift apart in timing, so use several runs and read the
result as an estimate. Output has no ROM bytes."""
import array, sys

def executed(paths):
    seen = set()
    for p in paths.split(","):
        d = open(p, "rb").read()
        prof = array.array("I"); prof.frombytes(d[:len(d) // 4 * 4])
        if len(d) % 4096 == 8: prof = prof[:-2]
        seen.update(i for i, c in enumerate(prof) if c)
    return seen

off, on = executed(sys.argv[1]), executed(sys.argv[2])
still = off & on
print("instructions used (natives off): %d" % len(off))
print("still run as original code:      %d" % len(still))
print("translated:                      %.1f%%" % (100.0 * (1 - len(still) / max(1, len(off)))))
