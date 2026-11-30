#!/usr/bin/env python3
"""Summarise kaw-headless CPU profiles by function.

usage: profile.py <profile.bin> [more.bin ...] [--top N]
Function boundaries come from work/dis/functions.tsv (tools/analysis/kawdis.py):
each ROM offset is credited to the nearest function entry at or before it in
the same bank. Translated (native) functions don't appear: native code isn't
profiled, so with -N on the profile shows what's left to translate.
Output contains no ROM bytes (addresses and percentages only)."""
import array, bisect, collections, os, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
args = [a for a in sys.argv[1:] if not a.startswith("--")]
top = 30
if "--top" in sys.argv:
    top = int(sys.argv[sys.argv.index("--top") + 1]); args = [a for a in args if a != str(top)]

entries = collections.defaultdict(list)   # bank -> sorted addresses
for line in open(os.path.join(ROOT, "work", "dis", "functions.tsv")):
    if line.startswith("addr"): continue
    a = int(line.split("\t")[0], 16)
    entries[a >> 16].append(a & 0xFFFF)
# also jump-table targets (labelled tbl_ in the listings), e.g. per-object handlers
import glob as _g, re as _re
for f in _g.glob(os.path.join(ROOT, "work", "dis", "bank_*.asm")):
    for line in open(f):
        m = _re.match(r"tbl_([0-9A-F]{6}):", line)
        if m:
            a = int(m.group(1), 16)
            entries[a >> 16].append(a & 0xFFFF)
for b in entries: entries[b] = sorted(set(entries[b]))

# VBlank wait loops ("lda $aa ; [cmp ...] ; bcc/beq back") and the joypad
# auto-read wait ("lda $4212 ; and #1 ; bne back") are idle time, not work:
# find them in the listings and report them separately.
import glob, re
listing = {}
for f in glob.glob(os.path.join(ROOT, "work", "dis", "bank_*.asm")):
    for line in open(f):
        m = re.match(r"  ([0-9A-F]{6}) ([0-9A-F ]{12}) (.{24})", line)
        if m: listing[int(m.group(1), 16)] = (len(m.group(2).split()), m.group(3).strip())
wait = set()
for a, (n, text) in listing.items():
    if text not in ("lda $aa", "lda $4212"): continue
    seq, b = [a], a + n
    for _ in range(2):
        if b not in listing: break
        bn, bt = listing[b]
        seq.append(b)
        m = re.match(r"(bcc|bcs|beq|bne|bpl|bmi) \$([0-9a-f]{4})$", bt)
        if m and (a & 0xFF0000) | int(m.group(2), 16) == a:
            wait.update(seq); break
        b += bn

def rom_off(a): return ((a >> 16) & 0x7F) << 15 | (a & 0x7FFF)
wait_offs = {rom_off(a) for a in wait}
# DMA transfers stall the CPU. It can't be reduced by translating, so it's
# reported apart: newer profiles end with the DMA cycles (counted by the core,
# whether interpreted or native code started the DMA); in older ones the time
# is charged to the store that starts them (sta $420b).
dma_offs = {rom_off(a) for a, (n, text) in listing.items() if re.match(r"st[axyz] \$420b$", text)}

total = collections.Counter()
idle = dma = 0
for path in args:
    data = open(path, "rb").read()
    prof = array.array("I"); prof.frombytes(data[:len(data) // 4 * 4])
    if len(data) % (4 * 1024) == 8:              # appended uint64: DMA cycles
        dma += int.from_bytes(data[-8:], "little")
        prof = prof[:-2]
    for off, cyc in enumerate(prof):
        if not cyc: continue
        if off in wait_offs:
            idle += cyc
            continue
        if off in dma_offs:
            dma += cyc
            continue
        bank, addr = off >> 15, 0x8000 | (off & 0x7FFF)
        lst = entries.get(bank, [])
        i = bisect.bisect_right(lst, addr) - 1
        fn = (bank << 16) | lst[i] if i >= 0 else (bank << 16) | addr
        total[fn] += cyc
s = sum(total.values())
print("CPU time: %.1f s working, %.1f s in DMA transfers, %.1f s idle in VBlank wait loops (%d loops found)" % (
    s / 21477272, dma / 21477272, idle / 21477272, len([a for a in wait if listing[a][1] == "lda $aa"])))
print("shares below are of working time (not counting DMA)")
print("%-8s %7s %7s" % ("function", "share", "cumul"))
cum = 0
for fn, c in total.most_common(top):
    cum += c
    print("%02X:%04X %6.2f%% %6.2f%%" % (fn >> 16, fn & 0xFFFF, 100.0 * c / s, 100.0 * cum / s))
