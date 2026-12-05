#!/usr/bin/env python3
"""Which registers and flags code reads before writing them (static, from
the ROM). Used to show that a native's exit state is dead: if no code that
can run next reads A (or a flag) before writing it, verify mode needn't
compare it (SNES_NATIVE_AXY_DEAD / _FLAGS_DEAD) and the native can be plain
C that doesn't keep it (docs/TRANSLATION.md, "Clean subsystems").

usage: liveness.py ROM [--m 0|1] [--x 0|1] [--defined A,X,Y,C,Z,N,V]
                       [--handlers FILE] [--writes] [--after] ADDR ...
  ADDR: 24-bit hex entry points (e.g. 0EA1F0). --handlers FILE adds the
  object handlers listed by kaw-headless -J (both kinds) and those the code
  sets with lda #imm ; sta $24,x / $1C,x. Registers in --defined are
  treated as set at entry (default X,Y: the handler dispatch sets them).
--after: for each ADDR (a routine), what the code after each call to it
reads (is the routine's exit state dead?): its callers are found by a byte
scan of the ROM for jsr (same bank) and jsl to it (data can match too, so
there may be extra callers: conservative), each return site is analysed
with nothing defined, and a site whose code returns (rts/rtl) with a
register not yet written is flagged: that register's liveness is then the
enclosing routine's callers' (check them). Tail jumps to ADDR (jmp / jml)
are listed, not followed; calls from translated C (nat_call_near) aren't
seen: check those by hand.
--writes also prints what each entry may leave changed at its return
(a register written on some path and not pulled back), e.g. whether a
callee keeps X. Prints, per entry, what it reads before writing (and where); calls are
followed (a callee's reads count, and what it writes on every path is
written after it). Paths end at rts/rtl/rti (returning from the entry),
indirect jumps (their targets are entries of their own) and stp/brk.
Pushes and pulls are save/restore: pha/phx/phy/php don't read, and the
matching pull gives back the register as it was at the push (plp: the
flags and widths too); a push pulled into another register counts as a
read at the push. An 8-bit write sets only the low byte of
A (conservative). Output has no ROM bytes."""
import os, re, sys
sys.path.insert(0, os.path.dirname(__file__))
from op65816 import OPS, decode

FLAGS = "CZNV"
REGS = ["AL", "AH", "X", "Y", "C", "Z", "N", "V"]

def lorom(rom, a):
    bank, off = a >> 16, a & 0xFFFF
    if off < 0x8000: return None
    return rom[(bank & 0x7F) * 0x8000 + (off - 0x8000)]

NZ = {"N", "Z"}
def effects(mn, mode, m, x):
    """(reads, writes) as sets of REGS names for one instruction."""
    A = {"AL"} if m else {"AL", "AH"}
    r, w = set(), set()
    idx = {"dpx": {"X"}, "absx": {"X"}, "abslx": {"X"}, "dpix": {"X"}, "absix": {"X"},
           "dpy": {"Y"}, "absy": {"Y"}, "dpiy": {"Y"}, "dpily": {"Y"}, "sriy": {"Y"}}.get(mode, set())
    r |= idx
    acc = mode == "acc"
    if mn == "lda": w |= A | NZ
    elif mn == "ldx": w |= {"X"} | NZ
    elif mn == "ldy": w |= {"Y"} | NZ
    elif mn == "sta": r |= A
    elif mn == "stx": r |= {"X"}
    elif mn == "sty": r |= {"Y"}
    elif mn == "stz": pass
    elif mn in ("ora", "and", "eor"): r |= A; w |= A | NZ
    elif mn in ("adc", "sbc"): r |= A | {"C"}; w |= A | NZ | {"C", "V"}
    elif mn == "cmp": r |= A; w |= NZ | {"C"}
    elif mn == "cpx": r |= {"X"}; w |= NZ | {"C"}
    elif mn == "cpy": r |= {"Y"}; w |= NZ | {"C"}
    elif mn == "bit":
        r |= A; w |= {"Z"} if mode == "immM" else {"Z", "N", "V"}
    elif mn in ("asl", "lsr"):
        if acc: r |= A; w |= A
        w |= NZ | {"C"}
    elif mn in ("rol", "ror"):
        r |= {"C"}
        if acc: r |= A; w |= A
        w |= NZ | {"C"}
    elif mn in ("inc", "dec"):
        if acc: r |= A; w |= A
        w |= NZ
    elif mn in ("inx", "dex"): r |= {"X"}; w |= {"X"} | NZ
    elif mn in ("iny", "dey"): r |= {"Y"}; w |= {"Y"} | NZ
    elif mn in ("tsb", "trb"): r |= A; w |= {"Z"}
    elif mn == "tax": r |= {"AL", "AH"} if not x else {"AL"}; w |= {"X"} | NZ
    elif mn == "tay": r |= {"AL", "AH"} if not x else {"AL"}; w |= {"Y"} | NZ
    elif mn == "txa": r |= {"X"}; w |= A | NZ
    elif mn == "tya": r |= {"Y"}; w |= A | NZ
    elif mn == "txy": r |= {"X"}; w |= {"Y"} | NZ
    elif mn == "tyx": r |= {"Y"}; w |= {"X"} | NZ
    elif mn == "tsx": w |= {"X"} | NZ
    elif mn == "txs": r |= {"X"}
    elif mn in ("tcd", "tcs"): r |= {"AL", "AH"}; w |= NZ if mn == "tcd" else set()
    elif mn in ("tdc", "tsc"): w |= {"AL", "AH"} | NZ
    elif mn == "xba": r |= {"AL", "AH"}; w |= {"AL", "AH"} | NZ
    elif mn in ("pha", "phx", "phy", "php", "pla", "plx", "ply", "plp"):
        pass                                    # (save/restore: handled by the caller)
    elif mn in ("clc", "sec"): w |= {"C"}
    elif mn == "clv": w |= {"V"}
    elif mn in ("bcc", "bcs"): r |= {"C"}
    elif mn in ("beq", "bne"): r |= {"Z"}
    elif mn in ("bmi", "bpl"): r |= {"N"}
    elif mn in ("bvc", "bvs"): r |= {"V"}
    elif mn in ("mvn", "mvp"): r |= {"AL", "AH", "X", "Y"}; w |= {"AL", "AH", "X", "Y"}
    elif mn == "rep" or mn == "sep": pass   # (P bits other than M/X: handled by caller)
    elif mn == "pld": w |= NZ
    elif mn == "plb": w |= NZ
    elif mn == "xce": r |= {"C"}; w |= {"C"}
    return r, w

# pushes and pulls are tracked as save/restore: a register pushed and pulled
# back isn't read by the push, and is as it was at the push after the pull
PUSH = {"pha": "A", "phx": "X", "phy": "Y", "php": "P"}
PULL = {"pla": "A", "plx": "X", "ply": "Y", "plp": "P", "plb": "B", "pld": "D"}
KIND = {"A": lambda m, x: frozenset({"AL"} if m else {"AL", "AH"}),
        "X": lambda m, x: frozenset({"X"}), "Y": lambda m, x: frozenset({"Y"}),
        "P": lambda m, x: frozenset(FLAGS), "B": lambda m, x: frozenset(),
        "D": lambda m, x: frozenset(), "o": lambda m, x: frozenset()}

def size(mn, m, x):
    if mn in ("pha", "pla"): return 1 if m else 2
    if mn in ("phx", "phy", "plx", "ply"): return 1 if x else 2
    return 2 if mn in ("phd", "pld", "pea", "pei", "per") else 1

class Analyzer:
    # a plp past the pushes seen: the flags as the code before pushed them.
    # For a routine's own exit state that is "not changed" (False); for the
    # code after a call (--after) it overwrites the callee's flags (True).
    pull_writes = False
    def __init__(self, rom):
        self.rom = rom
        self.memo = {}      # (addr, m, x, written) -> (reads: {reg: pc}, mustwrite set)

    def read(self, a): return lorom(self.rom, a)

    def may_all(self, entry, m, x, depth=0):
        """registers a routine may leave changed: written on some path to
        its return and not pulled back (a callee's changes count)"""
        key = (entry, m, x)
        self.cmemo = getattr(self, "cmemo", {})
        if key in self.cmemo: return self.cmemo[key]
        self.cmemo[key] = frozenset(REGS)           # (recursion: anything)
        ch_out, seen = set(), set()
        stack = [(entry, m, x, frozenset(), ())]
        while stack:
            pc, m_, x_, ch, ps = stack.pop()
            if (pc, m_, x_, ch, ps) in seen or len(seen) > 20000: continue
            seen.add((pc, m_, x_, ch, ps))
            if self.read(pc) is None: ch_out |= set(REGS); continue
            ins = decode(self.read, pc, m_, x_)
            mn, mode, n = ins["mn"], ins["mode"], ins["len"]
            nxt = (pc & 0xFF0000) | ((pc + n) & 0xFFFF)
            _, w = effects(mn, mode, m_, x_)
            ch = ch | w
            if mn in PUSH:
                k = PUSH[mn]; ps = ps + ((k, size(mn, m_, x_), ch & KIND[k](m_, x_), m_, x_),)
            elif mn in ("phb", "phd", "phk", "pea", "pei", "per"):
                ps = ps + (({"phb": "B", "phd": "D"}.get(mn, "o"), size(mn, m_, x_), frozenset(), m_, x_),)
            elif mn in PULL:
                k, n_ = PULL[mn], size(mn, m_, x_)
                if ps and ps[-1][0] == k and ps[-1][1] == n_:
                    _, _, was, pm, px = ps[-1]; ps = ps[:-1]
                    ch = (ch - KIND[k](m_, x_)) | was
                    if k == "P": m_, x_ = pm, px
                else:
                    while n_ > 0 and ps:
                        pn = ps[-1][1]; ps = ps[:-1]
                        if pn > n_: ps = ps + (("o", pn - n_, frozenset(), m_, x_),)
                        n_ -= pn
                    ch = ch | KIND[k](m_, x_) | NZ | (set(FLAGS) if k == "P" else set())
            if mn in ("rep", "sep"):
                v = ins["operand"]
                for bit, f in ((0x01, "C"), (0x02, "Z"), (0x40, "V"), (0x80, "N")):
                    if v & bit: ch = ch | {f}
                if v & 0x20: m_ = 1 if mn == "sep" else 0
                if v & 0x10: x_ = 1 if mn == "sep" else 0
            if mn in ("jsr", "jsl"):
                if mode in ("abs", "absl") and depth < 12:
                    tgt = ins["operand"] if mode == "absl" else (pc & 0xFF0000) | ins["operand"]
                    ch = ch | self.may_all(tgt, m_, x_, depth + 1)
                else:
                    ch = ch | set(REGS)
                stack.append((nxt, m_, x_, ch, ps)); continue
            if mn in ("rts", "rtl", "rti"): ch_out |= ch; continue
            if mn in ("stp", "brk", "cop", "wai"): continue
            if mn in ("jmp", "jml"):
                if mode == "abs": stack.append(((pc & 0xFF0000) | ins["operand"], m_, x_, ch, ps))
                elif mode == "absl": stack.append((ins["operand"], m_, x_, ch, ps))
                else: ch_out |= set(REGS)       # (an indirect jump: unknown)
                continue
            if mode in ("rel8", "rel16"):
                stack.append((ins["target"], m_, x_, ch, ps))
                if mn in ("bra", "brl"): continue
            stack.append((nxt, m_, x_, ch, ps))
        self.cmemo[key] = frozenset(ch_out)
        return self.cmemo[key]

    def run(self, entry, m, x, written, depth=0):
        key = (entry, m, x, frozenset(written))
        if key in self.memo: return self.memo[key]
        self.memo[key] = ({}, set(REGS))            # (recursion: assume nothing more)
        reads, outs = {}, []
        seen = set()
        stack = [(entry, m, x, frozenset(written), ())]
        while stack:
            pc, m_, x_, wr, ps = stack.pop()
            if (pc, m_, x_, wr, ps) in seen or len(seen) > 20000: continue
            seen.add((pc, m_, x_, wr, ps))
            if self.read(pc) is None: outs.append(wr); continue
            ins = decode(self.read, pc, m_, x_)
            mn, mode, n = ins["mn"], ins["mode"], ins["len"]
            nxt = (pc & 0xFF0000) | ((pc + n) & 0xFFFF)
            r, w = effects(mn, mode, m_, x_)
            for reg in r - wr:
                reads.setdefault(reg, pc)
            wr = wr | w
            if mn in PUSH or mn in ("phb", "phd", "phk", "pea", "pei", "per"):
                k = PUSH.get(mn, {"phb": "B", "phd": "D"}.get(mn, "o"))
                ps = ps + ((k, size(mn, m_, x_), wr & KIND[k](m_, x_), m_, x_, pc),)
            elif mn in PULL:
                k, n_ = PULL[mn], size(mn, m_, x_)
                if ps and ps[-1][0] == k and ps[-1][1] == n_:   # the matching push: as it was then
                    _, _, was, pm, px, _ = ps[-1]; ps = ps[:-1]
                    wr = (wr - KIND[k](m_, x_)) | was
                    if k == "P": m_, x_ = pm, px
                else:
                    while n_ > 0 and ps:        # other pushes pulled: they read their register
                        pk, pn, was, pm, px, ppc = ps[-1]; ps = ps[:-1]
                        for reg in KIND[pk](pm, px) - was: reads.setdefault(reg, ppc)
                        if pn > n_: ps = ps + (("o", pn - n_, frozenset(), pm, px, ppc),)
                        n_ -= pn
                    if k == "P": wr = wr - set(FLAGS) if n_ > 0 and not self.pull_writes else wr | set(FLAGS)
                    elif k in "AXY": wr = wr | KIND[k](m_, x_) | NZ
                    else: wr = wr | NZ
            if mn in ("rep", "sep"):
                v = ins["operand"]
                for bit, f in ((0x01, "C"), (0x02, "Z"), (0x40, "V"), (0x80, "N")):
                    if v & bit: wr = wr | {f}
                if v & 0x20: m_ = 1 if mn == "sep" else 0
                if v & 0x10: x_ = 1 if mn == "sep" else 0
            if mn in ("jsr", "jsl") and mode in ("abs", "absl"):
                tgt = ins["operand"] if mode == "absl" else (pc & 0xFF0000) | ins["operand"]
                if depth < 12:
                    cr, cw = self.run(tgt, m_, x_, wr, depth + 1)
                    for reg, at in cr.items():
                        if reg not in wr: reads.setdefault(reg, at)
                    wr = wr | cw
                else:
                    self.truncated = True
                stack.append((nxt, m_, x_, wr, ps)); continue
            if mn == "jsr":                                  # jsr (abs,x): an unknown callee
                self.unknown_calls = getattr(self, "unknown_calls", set()) | {pc}
                stack.append((nxt, m_, x_, wr, ps)); continue
            if mn in ("rts", "rtl", "rti"): outs.append(wr); continue
            if mn in ("stp", "brk", "cop", "wai"): continue
            if mn in ("jmp", "jml"):
                if mode == "abs": stack.append(((pc & 0xFF0000) | ins["operand"], m_, x_, wr, ps))
                elif mode == "absl": stack.append((ins["operand"], m_, x_, wr, ps))
                else: outs.append(("indirect", pc, wr))
                continue
            if mode in ("rel8", "rel16"):
                stack.append((ins["target"], m_, x_, wr, ps))
                if mn in ("bra", "brl"): continue
            stack.append((nxt, m_, x_, wr, ps))
        rets = [o for o in outs if not (isinstance(o, tuple) and o and o[0] == "indirect")]
        self.returns = getattr(self, "returns", {})
        self.returns[key] = bool(rets)
        must = set(REGS)
        for o in rets: must &= set(o)
        if not rets: must = set()
        res = (reads, must)
        self.memo[key] = res
        self.indirect = getattr(self, "indirect", {})
        self.indirect[entry] = [o[1] for o in outs if isinstance(o, tuple) and o and o[0] == "indirect"]
        return res

def main():
    args = sys.argv[1:]
    if not args: print(__doc__); sys.exit(1)
    rom = open(args[0], "rb").read()
    if len(rom) % 0x8000 == 0x200: rom = rom[0x200:]
    m = x = 0; defined = {"X", "Y"}; entries = []; i = 1; writes = False; after = False
    while i < len(args):
        a = args[i]
        if a == "--m": m = int(args[i + 1]); i += 2
        elif a == "--x": x = int(args[i + 1]); i += 2
        elif a == "--defined":
            defined = set()
            for t in args[i + 1].split(","):
                defined |= {"AL", "AH"} if t == "A" else {t}
            i += 2
        elif a == "--writes": writes = True; i += 1
        elif a == "--after": after = True; i += 1
        elif a == "--handlers":
            hs = set()
            for line in open(args[i + 1]):
                p = line.split()
                if len(p) >= 2: hs.add(0x0E0000 | int(p[1].split(":")[1], 16))
            seg = rom[0x0E * 0x8000:0x0F * 0x8000]
            for mm in re.finditer(rb'\xa9(..)(?:\x95\x24|\x9d\x24\x00|\x95\x1c|\x9d\x1c\x00)', seg, re.S):
                hs.add(0x0E0000 | int.from_bytes(mm.group(1), "little"))
            entries += sorted(h for h in hs if h & 0xFFFF >= 0x8000)
            i += 2
        else: entries.append(int(a, 16)); i += 1
    an = Analyzer(rom)
    if after:
        an.pull_writes = True
        for e in entries:
            after_calls(rom, an, e, m, x)
        return
    live = {}
    for e in entries:
        reads, _ = an.run(e, m, x, frozenset(defined))
        rs = {k: v for k, v in reads.items() if k not in defined}
        if writes:
            print("%06X may change %s" % (e, ", ".join(sorted(an.may_all(e, m, x)))))
        if rs:
            live[e] = rs
            print("%06X reads %s" % (e, ", ".join("%s (at %06X)" % (k, v) for k, v in sorted(rs.items()))))
    print("%d entries, %d read something before writing it" % (len(entries), len(live)))
    tot = {}
    for e, rs in live.items():
        for k in rs: tot[k] = tot.get(k, 0) + 1
    print("by register:", ", ".join("%s %d" % kv for kv in sorted(tot.items())))
    if getattr(an, "truncated", False):
        print("warning: calls nested more than 12 deep were not followed")
    if getattr(an, "unknown_calls", None):
        print("indirect calls not followed:", " ".join("%06X" % a for a in sorted(an.unknown_calls)))

def rom_addr(i):
    """LoROM address of file offset i"""
    return ((i // 0x8000) << 16) | 0x8000 | (i % 0x8000)

def scan_calls(rom):
    """every jsr abs / jsl / jmp abs / jml in the ROM (a byte scan: data can
    match): {target: [(kind, at, return site)]}"""
    calls = {}
    for i in range(len(rom) - 3):
        b = rom[i]
        if b not in (0x20, 0x4C, 0x22, 0x5C): continue
        a = rom_addr(i)
        if b in (0x20, 0x4C):
            tgt, n = (a & 0xFF0000) | rom[i + 1] | rom[i + 2] << 8, 3
        else:
            tgt, n = rom[i + 1] | rom[i + 2] << 8 | rom[i + 3] << 16, 4
        if tgt & 0xFFFF < 0x8000: continue
        kind = "call" if b in (0x20, 0x22) else "tail"
        calls.setdefault(tgt, []).append((kind, a, (a & 0xFF0000) | ((a + n) & 0xFFFF)))
    return calls

def reaches(an, entry, target, m, x, limit=4000):
    """does code from entry (branches and calls stepped over, not into)
    reach the instruction at target?"""
    seen, stack = set(), [(entry, m, x)]
    while stack and len(seen) < limit:
        pc, m_, x_ = stack.pop()
        if pc == target: return True
        if (pc, m_, x_) in seen or an.read(pc) is None: continue
        seen.add((pc, m_, x_))
        ins = decode(an.read, pc, m_, x_)
        mn, mode, n = ins["mn"], ins["mode"], ins["len"]
        nxt = (pc & 0xFF0000) | ((pc + n) & 0xFFFF)
        if mn in ("rep", "sep"):
            v = ins["operand"]
            if v & 0x20: m_ = 1 if mn == "sep" else 0
            if v & 0x10: x_ = 1 if mn == "sep" else 0
        if mn in ("rts", "rtl", "rti", "stp", "brk", "cop"): continue
        if mn in ("jmp", "jml"):
            if mode == "abs": stack.append(((pc & 0xFF0000) | ins["operand"], m_, x_))
            elif mode == "absl": stack.append((ins["operand"], m_, x_))
            continue
        if mode in ("rel8", "rel16"):
            stack.append((ins["target"], m_, x_))
            if mn in ("bra", "brl"): continue
        stack.append((nxt, m_, x_))
    return False

def enclosing(an, calls, at, m, x):
    """the routine (a jsr / jsl target) whose code reaches the call at `at`"""
    cands = sorted((e for e in calls if e >> 16 == at >> 16 and e <= at and at - e < 0x800
                    and any(k == "call" for k, _, _ in calls[e])), reverse=True)
    for e in cands:
        if reaches(an, e, at, m, x): return e
    return None

def live_after(rom, an, calls, e, m, x, regs, depth, out, seen):
    """what of `regs` code after the calls to e reads; prints the details"""
    pad = "  " * depth
    if (e, frozenset(regs)) in seen: return set()
    seen.add((e, frozenset(regs)))
    sites = [c for c in calls.get(e, []) if c[0] == "call"]
    live = set()
    out.append("%s%06X: %d calls (looking for %s)" % (pad, e, len(sites), ",".join(sorted(regs))))
    for kind, a, s in calls.get(e, []):
        if kind == "tail": out.append("%s  tail jump at %06X (not followed)" % (pad, a))
    for _, a, s in sites:
        key = (s, m, x, frozenset())
        reads, must = an.run(s, m, x, frozenset())
        rd = set(reads) & regs
        live |= rd
        msg = []
        if rd: msg.append("reads " + ", ".join("%s (at %06X)" % (k, reads[k]) for k in sorted(rd)))
        up = (regs - must - set(reads)) if an.returns.get(key) else set()
        if an.indirect.get(s): msg.append("indirect jumps at " + " ".join("%06X" % j for j in an.indirect[s]))
        if up:
            enc = enclosing(an, calls, a, m, x) if depth < 4 else None
            if enc is None:
                msg.append("returns with %s unwritten, enclosing routine not found: LIVE?" % ",".join(sorted(up)))
                live |= {r + "?" for r in up}
            else:
                msg.append("returns with %s unwritten: in %06X" % (",".join(sorted(up)), enc))
        if msg: out.append("%s  call at %06X: %s" % (pad, a, "; ".join(msg)))
        if up and enc is not None:
            live |= live_after(rom, an, calls, enc, m, x, up, depth + 2, out, seen)
    return live

def after_calls(rom, an, e, m, x):
    calls = getattr(an, "calls", None) or scan_calls(rom)
    an.calls = calls
    out = []
    live = live_after(rom, an, calls, e, m, x, set(REGS), 0, out, set())
    print("\n".join(out))
    print("%06X: read after some call: %s" % (e, ", ".join(sorted(live)) or "nothing"))

if __name__ == "__main__":
    main()
