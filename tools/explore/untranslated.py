#!/usr/bin/env python3
"""What's left to translate, by function: the instructions that still ran as
original code with natives on (kaw-explore -u: DIR/untranslated.bin; any
kaw-headless -N on -p profile works), grouped by function entry
(work/dis/functions.tsv), with how many aren't in a baseline coverage.

usage: untranslated.py UNTRANSLATED.bin [more.bin ...] [-b baseline.bin] [--top N]
Output has no ROM bytes."""
import array, bisect, collections, os, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
args, base, top = [], None, 40
i = 1
while i < len(sys.argv):
    a = sys.argv[i]
    if a == "-b": base = sys.argv[i + 1]; i += 2; continue
    if a == "--top": top = int(sys.argv[i + 1]); i += 2; continue
    args.append(a); i += 1

def load(p):
    d = open(p, "rb").read()
    pr = array.array("I"); pr.frombytes(d[:len(d) // 4 * 4])
    return pr
seen = collections.Counter()
for p in args:
    for k, c in enumerate(load(p)):
        if c: seen[k] += c
basecov = open(base, "rb").read() if base else None
entries = collections.defaultdict(list)
for line in open(os.path.join(ROOT, "work", "dis", "functions.tsv")):
    if line.startswith("addr"): continue
    a = int(line.split("\t")[0], 16); entries[a >> 16].append(a & 0xFFFF)
for b in entries: entries[b] = sorted(set(entries[b]))
def func(off):
    bank, addr = off >> 15, 0x8000 | (off & 0x7FFF)
    e = entries.get(bank, [])
    j = bisect.bisect_right(e, addr) - 1
    return (bank, e[j]) if j >= 0 else (bank, 0x8000)
fn = collections.defaultdict(lambda: [0, 0, 0, None, None])   # instructions, not in baseline, executions, first, last
for off, c in seen.items():
    f = fn[func(off)]
    f[0] += 1; f[2] += c
    if basecov is not None and not basecov[off]: f[1] += 1
    a = 0x8000 | (off & 0x7FFF)
    f[3] = a if f[3] is None or a < f[3] else f[3]; f[4] = a if f[4] is None or a > f[4] else f[4]
print("%d instructions still original in %d functions" % (len(seen), len(fn)))
print("function  instrs  new  executions  range")
for (b, a), (n, new, c, lo, hi) in sorted(fn.items(), key=lambda kv: -kv[1][0])[:top]:
    print("%02X:%04X  %6d %4s %11d  %04X-%04X" % (b, a, n, new if basecov is not None else "", c, lo, hi))
