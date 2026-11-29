"""Merge tracecollect outputs. usage: merge.py <out-prefix> <a.insn.tsv> [b.insn.tsv ...]
Edge files are found next to the insn files. Inputs may include a previous merge."""
import collections, sys
out, files = sys.argv[1], sys.argv[2:]
insn, text, edge = collections.Counter(), {}, collections.Counter()
for f in files:
    for line in open(f):
        a, m, x, e, db, c, t = line.rstrip("\n").split("\t", 6)
        k = (a, m, x, e, db); insn[k] += int(c); text.setdefault(k, t)
    try:
        for line in open(f[:-9] + ".edge.tsv"):
            a, b, kind, c = line.rstrip("\n").split("\t"); edge[(a, b, kind)] += int(c)
    except FileNotFoundError:
        pass
with open(out + ".insn.tsv", "w") as o:
    for k in sorted(insn):
        o.write("\t".join(k) + "\t%d\t%s\n" % (insn[k], text[k]))
with open(out + ".edge.tsv", "w") as o:
    for k in sorted(edge):
        o.write("\t".join(k) + "\t%d\n" % edge[k])
print("merged %d files: %d insns, %d edges -> %s" % (len(files), len(insn), len(edge), out))
