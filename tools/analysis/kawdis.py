#!/usr/bin/env python3
"""Trace-seeded recursive-descent disassembler for King Arthur's World.

Seeds:
  * CPU vectors in the ROM header
  * every instruction seen in MAME traces (with its M/X/E flags and DB)
  * indirect control-flow edges seen in traces (jump tables, RTS tricks, etc.)

From the seeds it follows static control flow, tracking M/X through REP/SEP,
so code that wasn't executed in a trace is still found when it's reachable.

Outputs (into work/, which is git-ignored because it contains ROM bytes):
  work/dis/bank_XX.asm   listing per bank
  work/dis/codemap.bin   one byte per ROM byte: 0 unknown, 1 code(static), 2 code(traced), 3 operand
  work/dis/summary.txt   coverage and statistics
  work/dis/functions.tsv subroutine entry points and callers

usage: kawdis.py <trace prefix or .insn.tsv> ...
"""
import collections
import glob
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rom import Rom  # noqa: E402
from op65816 import decode, fmt, STOPS, BRANCHES  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "work", "dis")

HW_REGS = {
    0x2100: "INIDISP", 0x2101: "OBSEL", 0x2102: "OAMADDL", 0x2103: "OAMADDH", 0x2104: "OAMDATA",
    0x2105: "BGMODE", 0x2106: "MOSAIC", 0x2107: "BG1SC", 0x2108: "BG2SC", 0x2109: "BG3SC",
    0x210A: "BG4SC", 0x210B: "BG12NBA", 0x210C: "BG34NBA", 0x210D: "BG1HOFS", 0x210E: "BG1VOFS",
    0x210F: "BG2HOFS", 0x2110: "BG2VOFS", 0x2111: "BG3HOFS", 0x2112: "BG3VOFS", 0x2113: "BG4HOFS",
    0x2114: "BG4VOFS", 0x2115: "VMAIN", 0x2116: "VMADDL", 0x2117: "VMADDH", 0x2118: "VMDATAL",
    0x2119: "VMDATAH", 0x211A: "M7SEL", 0x211B: "M7A", 0x211C: "M7B", 0x211D: "M7C", 0x211E: "M7D",
    0x211F: "M7X", 0x2120: "M7Y", 0x2121: "CGADD", 0x2122: "CGDATA", 0x2123: "W12SEL",
    0x2124: "W34SEL", 0x2125: "WOBJSEL", 0x2126: "WH0", 0x2127: "WH1", 0x2128: "WH2", 0x2129: "WH3",
    0x212A: "WBGLOG", 0x212B: "WOBJLOG", 0x212C: "TM", 0x212D: "TS", 0x212E: "TMW", 0x212F: "TSW",
    0x2130: "CGWSEL", 0x2131: "CGADSUB", 0x2132: "COLDATA", 0x2133: "SETINI", 0x2134: "MPYL",
    0x2135: "MPYM", 0x2136: "MPYH", 0x2137: "SLHV", 0x2138: "OAMDATAREAD", 0x2139: "VMDATALREAD",
    0x213A: "VMDATAHREAD", 0x213B: "CGDATAREAD", 0x213C: "OPHCT", 0x213D: "OPVCT", 0x213E: "STAT77",
    0x213F: "STAT78", 0x2140: "APUIO0", 0x2141: "APUIO1", 0x2142: "APUIO2", 0x2143: "APUIO3",
    0x2180: "WMDATA", 0x2181: "WMADDL", 0x2182: "WMADDM", 0x2183: "WMADDH",
    0x4016: "JOYSER0", 0x4017: "JOYSER1", 0x4200: "NMITIMEN", 0x4201: "WRIO", 0x4202: "WRMPYA",
    0x4203: "WRMPYB", 0x4204: "WRDIVL", 0x4205: "WRDIVH", 0x4206: "WRDIVB", 0x4207: "HTIMEL",
    0x4208: "HTIMEH", 0x4209: "VTIMEL", 0x420A: "VTIMEH", 0x420B: "MDMAEN", 0x420C: "HDMAEN",
    0x420D: "MEMSEL", 0x4210: "RDNMI", 0x4211: "TIMEUP", 0x4212: "HVBJOY", 0x4213: "RDIO",
    0x4214: "RDDIVL", 0x4215: "RDDIVH", 0x4216: "RDMPYL", 0x4217: "RDMPYH", 0x4218: "JOY1L",
    0x4219: "JOY1H", 0x421A: "JOY2L", 0x421B: "JOY2H", 0x421C: "JOY3L", 0x421D: "JOY3H",
    0x421E: "JOY4L", 0x421F: "JOY4H",
}
for ch in range(8):
    for i, n in enumerate(["DMAP", "BBAD", "A1TL", "A1TH", "A1B", "DASL", "DASH", "DASB",
                           "A2AL", "A2AH", "NTRL"]):
        HW_REGS[0x4300 + ch * 16 + i] = "%s%d" % (n, ch)


def load_traces(args):
    insn = {}        # addr -> {(m,x,e): count}
    dbs = collections.defaultdict(set)
    edges = collections.defaultdict(set)   # from -> {to}
    irq_entries = set()
    files = []
    for a in args:
        if a.endswith(".insn.tsv"):
            files.append(a[:-9])
        else:
            files.extend(p[:-9] for p in glob.glob(a + "*.insn.tsv"))
    for pre in files:
        for line in open(pre + ".insn.tsv"):
            a, m, x, e, db, c, t = line.rstrip("\n").split("\t", 6)
            a = int(a, 16)
            k = (int(m) or int(e), int(x) or int(e), int(e))
            insn.setdefault(a, collections.Counter())[k] += int(c)
            dbs[a].add(int(db, 16))
        if os.path.exists(pre + ".edge.tsv"):
            for line in open(pre + ".edge.tsv"):
                f, t, kind, c = line.split("\t")
                f, t = int(f, 16), int(t, 16)
                if kind == "irq":
                    irq_entries.add(t)
                else:
                    edges[f].add(t)
    return insn, dbs, edges, irq_entries, files


class Analyzer:
    def __init__(self, rom, insn, dbs, edges, irq_entries):
        self.rom = rom
        self.tr_insn, self.tr_db, self.tr_edges, self.irq_entries = insn, dbs, edges, irq_entries
        self.code = {}        # addr -> (m, x, decoded)
        self.byte_owner = {}  # rom offset -> instruction addr
        self.conflicts = []
        self.labels = {}      # addr -> kind ('sub','long','jmp','br','vec','irq','ind')
        self.callers = collections.defaultdict(set)
        self.unresolved = []  # indirect jumps with no trace targets
        self.data_refs = collections.defaultdict(set)  # rom data addr -> {insn addr}

    def flags_for(self, addr, m, x):
        """Prefer traced flags when known."""
        t = self.tr_insn.get(addr)
        if t:
            return [(k[0], k[1]) for k in t]
        return [(m, x)]

    def run(self, seeds):
        work = list(seeds)
        seen = set()
        while work:
            addr, m, x = work.pop()
            if (addr, m, x) in seen:
                continue
            seen.add((addr, m, x))
            self.walk(addr, m, x, work)

    def walk(self, addr, m, x, work):
        while True:
            if not self.rom.is_rom(addr):
                return
            if addr in self.code:
                pm, px, _ = self.code[addr]
                if (pm, px) == (m, x):
                    return
                try:
                    ins = decode(self.rom.read, addr, m, x)
                except KeyError:
                    return
                if ins["len"] != self.code[addr][2]["len"]:
                    self.conflicts.append((addr, (pm, px), (m, x)))
                    return
            try:
                ins = decode(self.rom.read, addr, m, x)
            except KeyError:   # runs off the end of the bank
                self.conflicts.append((addr, "bank-end", (m, x)))
                return
            off = self.rom.offset(addr)
            overlap = any(self.byte_owner.get(off + i, addr) != addr for i in range(ins["len"]))
            if overlap:
                self.conflicts.append((addr, "overlap", (m, x)))
                return
            self.code.setdefault(addr, (m, x, ins))
            for i in range(ins["len"]):
                self.byte_owner[off + i] = addr
            mn, mode = ins["mn"], ins["mode"]
            # data references into ROM
            if mode in ("absl", "abslx") and mn not in ("jml", "jsl"):
                if self.rom.is_rom(ins["operand"]):
                    self.data_refs[ins["operand"]].add(addr)
            nm, nx = m, x
            if mn == "rep":
                nm = 0 if ins["operand"] & 0x20 else m
                nx = 0 if ins["operand"] & 0x10 else x
            elif mn == "sep":
                nm = 1 if ins["operand"] & 0x20 else m
                nx = 1 if ins["operand"] & 0x10 else x
            nxt = (addr & 0xFF0000) | ((addr + ins["len"]) & 0xFFFF)
            tgt = ins["target"]
            if tgt is not None:
                kind = {"jsr": "sub", "jsl": "long", "jmp": "jmp", "jml": "jmp"}.get(mn, "br")
                if kind in ("sub", "long"):
                    self.callers[tgt].add(addr)
                if self.labels.get(tgt) not in ("sub", "long", "vec", "irq"):
                    self.labels[tgt] = kind
                for fm, fx in self.flags_for(tgt, nm, nx):
                    work.append((tgt, fm, fx))
            indirect = mode in ("absi", "absix", "absil") or mn in ("rts", "rtl", "rti")
            if indirect or (mn in ("jmp", "jml", "jsr") and tgt is None):
                for t in self.tr_edges.get(addr, ()):
                    if mn == "rti":
                        pass  # interrupt returns land on arbitrary instructions
                    elif mn in ("rts", "rtl"):
                        # returns normally land after a call; only label unusual ones
                        if not self._is_after_call(t):
                            self.labels.setdefault(t, "ind")
                    else:
                        self.labels.setdefault(t, "ind")
                    for fm, fx in self.flags_for(t, nm, nx):
                        work.append((t, fm, fx))
                if mode in ("absi", "absix", "absil") and not self.tr_edges.get(addr):
                    self.unresolved.append(addr)
            if mn in STOPS:
                return
            if mn == "plp" or mn == "xce" or mn == "rti":
                tf = self.tr_insn.get(nxt)
                if tf:
                    for fm, fx in self.flags_for(nxt, nm, nx):
                        work.append((nxt, fm, fx))
                    return
                # unknown flags after PLP: assume unchanged (common pattern), mark it
            addr, m, x = nxt, nm, nx

    def _is_after_call(self, t):
        for back in (3, 4):
            a = (t & 0xFF0000) | ((t - back) & 0xFFFF)
            if a in self.code and self.code[a][2]["mn"] in ("jsr", "jsl"):
                return True
        return False


def vectors(rom):
    names = {0xFFE4: "COP", 0xFFE6: "BRK", 0xFFE8: "ABORT", 0xFFEA: "NMI", 0xFFEE: "IRQ",
             0xFFF4: "COP_E", 0xFFFC: "RESET", 0xFFFE: "IRQ_E", 0xFFFA: "NMI_E"}
    out = []
    for va, n in names.items():
        t = rom.read(va) | rom.read(va + 1) << 8
        out.append((n, t))
    return out


def label_name(a, kind):
    pre = {"sub": "sub", "long": "fn", "jmp": "loc", "br": ".l", "vec": "vec", "irq": "irq",
           "ind": "tbl"}.get(kind, "loc")
    return "%s_%06X" % (pre, a)


def write_outputs(an, rom, vecs, files):
    os.makedirs(OUT, exist_ok=True)
    traced = set(an.tr_insn)
    cmap = bytearray(len(rom.data))
    for a, (m, x, ins) in an.code.items():
        o = rom.offset(a)
        cmap[o] = 2 if a in traced else 1
        for i in range(1, ins["len"]):
            cmap[o + i] = 3
    open(os.path.join(OUT, "codemap.bin"), "wb").write(cmap)

    vec_by_addr = {t: n for n, t in vecs}
    for bank in range(len(rom.data) // 0x8000):
        lines = []
        a = (bank << 16) | 0x8000
        end = (bank << 16) + 0x10000
        data_run = []

        def flush():
            if data_run:
                for i in range(0, len(data_run), 16):
                    chunk = data_run[i:i + 16]
                    lines.append("        db " + ",".join("$%02X" % b for _, b in chunk) +
                                 "   ; %06X" % chunk[0][0])
                data_run.clear()
        while a < end:
            if a in an.code:
                flush()
                m, x, ins = an.code[a]
                if a in vec_by_addr:
                    lines.append("\n; ===== vector %s =====" % vec_by_addr[a])
                kind = an.labels.get(a)
                if kind == "ind" and an._is_after_call(a):
                    kind = None
                if kind in ("sub", "long", "irq", "ind") or a in vec_by_addr:
                    callers = an.callers.get(a)
                    lines.append("")
                    lines.append("%s:%s" % (label_name(a, kind or "vec"),
                                            "   ; %d caller(s)" % len(callers) if callers else ""))
                elif kind:
                    lines.append("%s:" % label_name(a, kind))
                text = fmt(ins, a)
                cm = ""
                op = ins["operand"]
                if ins["mode"] in ("abs", "absx", "absy") and op in HW_REGS:
                    cm = HW_REGS[op]
                tcount = sum(an.tr_insn.get(a, {}).values())
                flag = "M%dX%d" % (m, x)
                hexb = " ".join("%02X" % rom.read(a + i) if rom.is_rom(a + i) else "??"
                                for i in range(ins["len"]))
                lines.append("  %06X %-12s %-24s ; %s %s%s" % (
                    a, hexb, text, flag, "T" if tcount else " ", (" " + cm) if cm else ""))
                a += ins["len"]
            else:
                data_run.append((a, rom.read(a)))
                a += 1
        flush()
        open(os.path.join(OUT, "bank_%02X.asm" % bank), "w").write("\n".join(lines) + "\n")

    with open(os.path.join(OUT, "functions.tsv"), "w") as f:
        f.write("addr\tkind\tcallers\ttraced\n")
        for a in sorted(set(an.callers) | {t for _, t in vecs}):
            f.write("%06X\t%s\t%d\t%s\n" % (a, an.labels.get(a, "vec"), len(an.callers.get(a, ())),
                                           "y" if a in traced else "n"))

    total = len(rom.data)
    s = []
    s.append("Traces: %d (%s)" % (len(files), ", ".join(os.path.basename(f) for f in files)))
    s.append("Vectors: " + ", ".join("%s=%04X" % v for v in vecs))
    s.append("Instructions found: %d (traced %d, static only %d)" % (
        len(an.code), len(traced & set(an.code)), len(set(an.code) - traced)))
    s.append("Subroutines (JSR/JSL targets): %d" % len(an.callers))
    nc = sum(1 for b in cmap if b)
    s.append("ROM bytes classified as code: %d / %d (%.1f%%)" % (nc, total, 100.0 * nc / total))
    s.append("Flag/overlap conflicts: %d" % len(an.conflicts))
    s.append("Indirect jumps without trace targets: %d" % len(set(an.unresolved)))
    s.append("Traced instructions outside ROM (RAM code): %d" %
             sum(1 for a in an.tr_insn if not rom.is_rom(a)))
    s.append("")
    s.append("bank  code%   traced-insn  static-insn")
    for bank in range(total // 0x8000):
        seg = cmap[bank * 0x8000:(bank + 1) * 0x8000]
        c = sum(1 for b in seg if b)
        ti = sum(1 for b in seg if b == 2)
        si = sum(1 for b in seg if b == 1)
        s.append("  %02X  %5.1f%%  %6d       %6d" % (bank, 100.0 * c / 0x8000, ti, si))
    s.append("")
    s.append("Conflicts (first 40):")
    for c in an.conflicts[:40]:
        s.append("  %06X %s %s" % (c[0], c[1], c[2]))
    s.append("Unresolved indirect jumps:")
    for u in sorted(set(an.unresolved)):
        s.append("  %06X %s" % (u, fmt(an.code[u][2], u)))
    open(os.path.join(OUT, "summary.txt"), "w").write("\n".join(s) + "\n")
    return "\n".join(s[:12])


# Jump tables found by hand: (table address, entries, target bank, M, X, note)
KNOWN_TABLES = [
    (0x008572, 12, 0x0E, 0, 0, "game state after a level, used by jmp ($00e0) at 0E:809E"),
]


def main():
    rom = Rom()
    insn, dbs, edges, irq_entries, files = load_traces(sys.argv[1:])
    an = Analyzer(rom, insn, dbs, edges, irq_entries)
    vecs = vectors(rom)
    seeds = []
    for n, t in vecs:
        if t == 0 or t == 0xFFFF:
            continue
        an.labels[t] = "vec"
        e = n.endswith("_E") or n == "RESET"
        seeds.append((t, 1, 1) if e else (t, 1, 1))
    for a, ks in insn.items():
        for (m, x, e) in ks:
            seeds.append((a, m, x))
    for t in irq_entries:
        an.labels.setdefault(t, "irq")
    for ta, n, bank, m, x, _ in KNOWN_TABLES:
        for i in range(n):
            t = (bank << 16) | rom.read(ta + 2 * i) | rom.read(ta + 2 * i + 1) << 8
            an.labels.setdefault(t, "ind")
            seeds.append((t, m, x))
    an.run(seeds)
    # Follow handler pointers stored as constants, until nothing new is found.
    for _ in range(20):
        new = harvest_handlers(an, rom)
        if not new:
            break
        an.run(new)
    print(write_outputs(an, rom, vecs, files))


def plausible_code(an, rom, addr, m, x, limit=48):
    """Dry-run decode: reject entry points that run into data-looking opcodes
    or overlap existing instructions before reaching a natural stop."""
    a = addr
    for _ in range(limit):
        if not rom.is_rom(a):
            return False
        if a in an.code:
            return True
        try:
            ins = decode(rom.read, a, m, x)
        except KeyError:
            return False
        off = rom.offset(a)
        if any(off + i in an.byte_owner for i in range(ins["len"])):
            return False
        if ins["mn"] in ("brk", "cop", "wdm", "stp"):
            return False
        if ins["mn"] == "rep":
            m = 0 if ins["operand"] & 0x20 else m
            x = 0 if ins["operand"] & 0x10 else x
        elif ins["mn"] == "sep":
            m = 1 if ins["operand"] & 0x20 else m
            x = 1 if ins["operand"] & 0x10 else x
        if ins["mn"] in STOPS:
            return True
        a = (a & 0xFF0000) | ((a + ins["len"]) & 0xFFFF)
    return True


def harvest_handlers(an, rom):
    """Find 'lda #imm16 ; sta F' where F is later used by 'jmp (F)' / 'jmp (F,x)'."""
    # indirect-jump pointer locations -> (bank of target, flags at the jump)
    slots = {}
    for a, (m, x, ins) in an.code.items():
        if ins["mn"] in ("jmp", "jsr") and ins["mode"] in ("absi", "absix"):
            slots.setdefault((ins["mode"], ins["operand"]), []).append((a & 0xFF0000, m, x))
    new = []
    for a, (m, x, ins) in list(an.code.items()):
        if not (ins["mn"] == "lda" and ins["mode"] == "immM" and not m):
            continue
        nxt = (a & 0xFF0000) | ((a + ins["len"]) & 0xFFFF)
        st = an.code.get(nxt)
        if not st or st[2]["mn"] != "sta":
            continue
        mode, op = st[2]["mode"], st[2]["operand"]
        keys = []
        if mode in ("dp", "abs"):
            keys.append(("absi", op))
        if mode in ("dpx", "absx"):
            keys.append(("absix", op))
        val = ins["operand"]
        for k in keys:
            for bank, jm, jx in slots.get(k, ()):
                t = bank | val
                if val >= 0x8000 and t not in an.code and plausible_code(an, rom, t, jm, jx):
                    an.labels.setdefault(t, "ind")
                    new.append((t, jm, jx))
    return new


if __name__ == "__main__":
    main()
