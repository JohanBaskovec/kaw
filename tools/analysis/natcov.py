#!/usr/bin/env python3
"""Which translated code never ran: reads gcov data from a coverage build
(cmake -DCMAKE_C_FLAGS="--coverage -O1 -g" -DKAW_SDL=OFF, then run tests with
its binaries) and lists, per C function in src/game, the lines never
executed, with the nearest original address named in a comment above them
(a "/* C4E2 */"-style note or the function's header comment).

usage: natcov.py BUILD_DIR [--files a.c,b.c] [--min N] [--list] [--all]
  --all     also the new features' files (not translations: rts.c, editor.c...),
            left out by default
  --min N   only functions with at least N lines never run (default 1)
  --list    print the lines themselves, not just counts
Output has no ROM bytes."""
import gzip, json, os, re, subprocess, sys, tempfile, collections

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
args = sys.argv[1:]
if not args:
    print(__doc__); sys.exit(1)
build = os.path.abspath(args[0])
files, minimum, listing, every = None, 1, False, False
FEATURES = {"blood.c", "build.c", "editor.c", "home.c", "info.c", "level.c", "lz.c", "menus.c",
            "path.c", "rts.c", "sandbox.c", "save.c", "wide.c", "kaw_game.c"}
i = 1
while i < len(args):
    if args[i] == "--files": files = set(args[i + 1].split(",")); i += 2
    elif args[i] == "--min": minimum = int(args[i + 1]); i += 2
    elif args[i] == "--list": listing = True; i += 1
    elif args[i] == "--all": every = True; i += 1
    else: sys.exit("unknown option " + args[i])

objdir = os.path.join(build, "CMakeFiles", "kaw_game.dir", "src", "game")
srcdir = os.path.join(ROOT, "src", "game")
tmp = tempfile.mkdtemp()
total_lines = total_never = 0
report = []
for name in sorted(os.listdir(objdir)):
    if not name.endswith(".c.gcda"): continue
    c = name[:-len(".gcda")]
    if files and c not in files: continue
    if not files and not every and c in FEATURES: continue
    subprocess.run(["gcov", "--json-format", os.path.join(objdir, name)],
                   cwd=tmp, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    jf = os.path.join(tmp, c + ".gcov.json.gz")
    if not os.path.exists(jf): continue
    data = json.load(gzip.open(jf))
    for f in data["files"]:
        if not f["file"].endswith("/" + c) and f["file"] != c and not f["file"].endswith(c): continue
        src = open(os.path.join(srcdir, c)).read().split("\n")
        never = collections.defaultdict(list)
        counted = collections.Counter()
        for ln in f["lines"]:
            fn = ln.get("function_name", "?")
            counted[fn] += 1
            if ln["count"] == 0: never[fn].append(ln["line_number"])
        for fn, lines in never.items():
            total_never += len(lines)
            if len(lines) >= minimum: report.append((c, fn, len(lines), counted[fn], sorted(lines), src))
        total_lines += sum(counted.values())

addr_re = re.compile(r"\b([0-9A-F]{2}:)?([0-9A-F]{4})\b")
def near_addr(src, line):
    for k in range(line - 1, max(0, line - 40), -1):
        m = re.search(r"/\*[^*]*?\b((?:[0-9A-F]{2}:)?[0-9A-F]{4})\b", src[k])
        if m: return m.group(1)
    return "?"

report.sort(key=lambda t: -t[2])
print("translated C lines with code: %d, never run: %d (%.1f%%)" % (total_lines, total_never, 100.0 * total_never / max(1, total_lines)))
print("%-12s %-36s %6s %6s  first lines never run" % ("file", "function", "never", "lines"))
for c, fn, n, of, lines, src in report:
    first = ",".join(str(x) for x in lines[:6])
    print("%-12s %-36s %6d %6d  %s" % (c, fn[:36], n, of, first))
    if listing:
        for x in lines:
            print("    %5d [%s] %s" % (x, near_addr(src, x), src[x - 1].strip()[:110]))
