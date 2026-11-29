/*
 * tracecollect: reduce a MAME 65816 trace log to unique instructions and
 * control-flow edges.
 *
 * MAME is started with:
 *   trace <fifo>,:maincpu,noloop,{tracelog "%02X%d%02X ",p,e,db}
 * so each instruction line looks like:
 *   "34100 00:8001: clc"   (P=$34, E=1, DB=$00, bank 00, address 8001)
 * Interrupts appear as:
 *   "   (interrupted at 0D:EC0D, IRQ 2)"
 *
 * Usage: tracecollect <trace-file-or-fifo> <out-prefix>
 * Writes <out-prefix>.insn.tsv (addr M X E DB count text) and
 * <out-prefix>.edge.tsv (from to kind count). Running it on
 * several traces and merging the TSVs (see tools/analysis) accumulates coverage.
 *
 * Output contains no ROM bytes, only addresses, flags and MAME's mnemonics.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

typedef struct { uint64_t key; uint64_t count; char *text; } Slot;
typedef struct { Slot *s; size_t cap, n; } Map;

static uint64_t hash64(uint64_t x) {
  x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL; x ^= x >> 33; return x;
}
static void map_init(Map *m, size_t cap) { m->s = calloc(cap, sizeof(Slot)); m->cap = cap; m->n = 0; }
static Slot *map_get(Map *m, uint64_t key, int *isnew);
static void map_grow(Map *m) {
  Map nm; map_init(&nm, m->cap * 2);
  for (size_t i = 0; i < m->cap; i++) if (m->s[i].key) {
    int dummy; Slot *d = map_get(&nm, m->s[i].key, &dummy); *d = m->s[i];
  }
  free(m->s); *m = nm;
}
/* key 0 is reserved for empty slots; callers add 1 */
static Slot *map_get(Map *m, uint64_t key, int *isnew) {
  if (m->n * 2 >= m->cap) map_grow(m);
  size_t i = hash64(key) & (m->cap - 1);
  while (m->s[i].key && m->s[i].key != key) i = (i + 1) & (m->cap - 1);
  *isnew = !m->s[i].key;
  if (*isnew) { m->s[i].key = key; m->n++; }
  return &m->s[i];
}

static int is_flow(const char *mn) {
  static const char *f[] = {"jmp","jml","jsr","jsl","rts","rtl","rti","brk","cop",
    "bra","brl","bcc","bcs","beq","bne","bmi","bpl","bvc","bvs",NULL};
  for (int i = 0; f[i]; i++) if (!strncmp(mn, f[i], 3)) return 1;
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: %s trace out-prefix\n", argv[0]); return 1; }
  FILE *in = strcmp(argv[1], "-") ? fopen(argv[1], "r") : stdin;
  if (!in) { perror(argv[1]); return 1; }
  Map insn, edge; map_init(&insn, 1 << 16); map_init(&edge, 1 << 14);
  char line[512];
  uint32_t prev = 0xFFFFFFFF; int prev_flow = 0; int pending_irq = 0;
  uint64_t lines = 0;
  while (fgets(line, sizeof line, in)) {
    lines++;
    char *p = line;
    while (*p == ' ') p++;
    if (*p == '(') {
      if (!strncmp(p, "(interrupted", 12)) { pending_irq = 1; }
      continue;
    }
    /* "PPE BB:AAAA: text" */
    unsigned pf, e, db, bank, addr;
    char *colon;
    if (strlen(p) < 14 || !isxdigit((unsigned char)p[0])) continue;
    if (sscanf(p, "%2x%1u%2x %2x:%4x:", &pf, &e, &db, &bank, &addr) != 5) continue;
    colon = strchr(p + 6, ':'); if (!colon) continue;
    colon = strchr(colon + 1, ':'); if (!colon) continue;
    char *text = colon + 1; while (*text == ' ') text++;
    text[strcspn(text, "\r\n")] = 0;
    uint32_t pc = (bank << 16) | addr;
    uint64_t k = ((uint64_t)pc << 12) | ((uint64_t)db << 4) | (((pf >> 4) & 3) << 1) | (e & 1);
    int isnew; Slot *s = map_get(&insn, k + 1, &isnew);
    if (isnew) s->text = strdup(text);
    s->count++;
    if (prev != 0xFFFFFFFF && (prev_flow || pending_irq)) {
      uint64_t ek = ((uint64_t)prev << 25) | ((uint64_t)pc << 1) | (pending_irq ? 1 : 0);
      Slot *es = map_get(&edge, ek + 1, &isnew);
      es->count++;
    }
    pending_irq = 0;
    prev = pc; prev_flow = is_flow(text);
  }
  char fn[1024];
  snprintf(fn, sizeof fn, "%s.insn.tsv", argv[2]);
  FILE *o = fopen(fn, "w");
  for (size_t i = 0; i < insn.cap; i++) if (insn.s[i].key) {
    uint64_t k = insn.s[i].key - 1;
    fprintf(o, "%06X\t%u\t%u\t%u\t%02X\t%llu\t%s\n", (unsigned)(k >> 12), (unsigned)((k >> 2) & 1),
      (unsigned)((k >> 1) & 1), (unsigned)(k & 1), (unsigned)((k >> 4) & 0xFF),
      (unsigned long long)insn.s[i].count, insn.s[i].text);
  }
  fclose(o);
  snprintf(fn, sizeof fn, "%s.edge.tsv", argv[2]);
  o = fopen(fn, "w");
  for (size_t i = 0; i < edge.cap; i++) if (edge.s[i].key) {
    uint64_t k = edge.s[i].key - 1;
    fprintf(o, "%06X\t%06X\t%s\t%llu\n", (unsigned)(k >> 25), (unsigned)((k >> 1) & 0xFFFFFF),
      (k & 1) ? "irq" : "flow", (unsigned long long)edge.s[i].count);
  }
  fclose(o);
  fprintf(stderr, "tracecollect: %llu lines, %zu unique insns, %zu edges\n",
    (unsigned long long)lines, insn.n, edge.n);
  return 0;
}
