"""Check op65816 against MAME trace text (tracecollect .insn.tsv files)."""
import re, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from rom import Rom
from op65816 import decode, fmt

ACC = {"ina": "inc a", "dea": "dec a", "asla": "asl a", "lsra": "lsr a", "rola": "rol a", "rora": "ror a"}

def norm_mame(t):
    t = ACC.get(t, t)
    t = re.sub(r"^jml \((\$[0-9a-f]{4})\)$", r"jml [\1]", t)  # MAME prints jml [abs] as jml (abs)
    m = re.match(r"^(b\w\w|brl) ([0-9a-f]{6}) \(.*\)$", t)
    if m:
        t = "%s $%s" % (m.group(1), m.group(2)[2:])
    return t

def main(paths):
    r = Rom(); bad = n = 0
    for p in paths:
        for line in open(p):
            a, m, x, e, db, c, t = line.rstrip("\n").split("\t", 6); a = int(a, 16)
            if not r.is_rom(a):
                continue
            n += 1
            s = fmt(decode(r.read, a, int(m) or int(e), int(x) or int(e)), a)
            if s != norm_mame(t):
                bad += 1
                if bad < 20:
                    print("%06X M%s X%s E%s mine=%r mame=%r" % (a, m, x, e, s, t))
    print("checked", n, "mismatches", bad)
    return bad

if __name__ == "__main__":
    sys.exit(1 if main(sys.argv[1:]) else 0)
