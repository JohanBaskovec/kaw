/*
 * Native function dispatch and verification (see snes.h, "Native game code").
 *
 * Verify mode, at each call of a native function:
 *   1. snapshot the whole machine (S0)
 *   2. run the original routine with the interpreter until it returns, with
 *      line events and NMIs held back (the routine runs uninterrupted, as
 *      native code does) -> state A
 *   3. restore S0, run the native function -> state B
 *   4. compare A and B; report differences
 *   5. continue from A (the original's result), so verifying never changes how
 *      the game plays. Time spent by the original is kept, and the held-back
 *      line events / NMIs are processed afterwards.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snes_internal.h"

#define MAX_VERIFY_DEPTH 6

typedef struct {
  uint32_t addr;
  SnesNativeFn fn;
  const char *name;
  unsigned flags;
  uint64_t calls, verified, mismatches;
  uint32_t exits[4]; int nexits;  /* jump-entered code: where it leaves (else returns) */
} Native;

typedef struct {
  uint32_t addr;
  SnesExecHook fn;
  void *user;
} ExecHook;

struct NativeTable {
  uint8_t *bits;                  /* one bit per 24-bit address: something is hooked here */
  Native *nat; int nnat, capnat;
  ExecHook *hooks; int nhooks, caphooks;
  SnesReportFn report; void *report_user;
  /* verify buffers, one set per nesting level (a native called, through
   * interpreted code, from another native's run is verified on its own) */
  Snes *snap0[MAX_VERIFY_DEPTH], *snapA[MAX_VERIFY_DEPTH];
  struct DspState *dsp0[MAX_VERIFY_DEPTH], *dspA[MAX_VERIFY_DEPTH];
  int depth;
  int reported;                   /* limit the amount of report text */
};

static struct NativeTable *table(Snes *s) {
  if (!s->natives) {
    s->natives = calloc(1, sizeof(struct NativeTable));
    s->natives->bits = calloc(1 << 21, 1);
  }
  return s->natives;
}

void native_free(Snes *s) {
  struct NativeTable *t = s->natives;
  if (!t) return;
  free(t->bits); free(t->nat); free(t->hooks);
  for (int i = 0; i < MAX_VERIFY_DEPTH; i++) { free(t->snap0[i]); free(t->snapA[i]); free(t->dsp0[i]); free(t->dspA[i]); }
  free(t);
  s->natives = NULL;
}

static inline bool bit(struct NativeTable *t, uint32_t a) { return t->bits[a >> 3] & (1 << (a & 7)); }
static inline void setbit(struct NativeTable *t, uint32_t a) { t->bits[a >> 3] |= 1 << (a & 7); }

void snes_set_native(Snes *s, uint32_t addr, SnesNativeFn fn, const char *name, unsigned flags) {
  struct NativeTable *t = table(s);
  addr &= 0xFFFFFF;
  for (int i = 0; i < t->nnat; i++) {
    if (t->nat[i].addr == addr) { t->nat[i].fn = fn; t->nat[i].name = name; t->nat[i].flags = flags; return; }
  }
  if (t->nnat == t->capnat) {
    t->capnat = t->capnat ? t->capnat * 2 : 64;
    t->nat = realloc(t->nat, t->capnat * sizeof(Native));
  }
  t->nat[t->nnat++] = (Native){ addr, fn, name, flags, 0, 0, 0, {0}, 0 };
  setbit(t, addr);
}

void snes_set_native_jump(Snes *s, uint32_t addr, SnesNativeFn fn, const char *name, unsigned flags,
                          const uint32_t *exits, int nexits) {
  snes_set_native(s, addr, fn, name, flags);
  struct NativeTable *t = s->natives;
  for (int i = 0; i < t->nnat; i++) {
    if (t->nat[i].addr != (addr & 0xFFFFFF)) continue;
    if (nexits > 4) nexits = 4;
    for (int j = 0; j < nexits; j++) t->nat[i].exits[j] = exits[j] & 0xFFFFFF;
    t->nat[i].nexits = nexits;
  }
}

void snes_set_exec_hook(Snes *s, uint32_t addr, SnesExecHook fn, void *user) {
  struct NativeTable *t = table(s);
  if (t->nhooks == t->caphooks) {
    t->caphooks = t->caphooks ? t->caphooks * 2 : 16;
    t->hooks = realloc(t->hooks, t->caphooks * sizeof(ExecHook));
  }
  t->hooks[t->nhooks++] = (ExecHook){ addr & 0xFFFFFF, fn, user };
  setbit(t, addr & 0xFFFFFF);
}

void snes_set_native_mode(Snes *s, SnesNativeMode mode) { s->native_mode = mode; }
SnesNativeMode snes_native_mode(const Snes *s) { return s->native_mode; }
void snes_set_native_report(Snes *s, SnesReportFn fn, void *user) {
  struct NativeTable *t = table(s);
  t->report = fn; t->report_user = user;
}

int snes_native_stats(Snes *s, SnesNativeStat *out, int max) {
  struct NativeTable *t = s->natives;
  if (!t) return 0;
  int n = 0;
  for (int i = 0; i < t->nnat && n < max; i++, n++)
    out[n] = (SnesNativeStat){ t->nat[i].addr, t->nat[i].name, t->nat[i].calls, t->nat[i].verified, t->nat[i].mismatches };
  return n;
}

static void report(struct NativeTable *t, const char *fmt, ...) {
  if (!t->report) return;
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  t->report(t->report_user, buf);
}

/* ---- machine snapshots ---- */
static void save(Snes *s, Snes *dst, struct DspState *dsp_dst) {
  memcpy(dst, s, sizeof *s);
  memcpy(dsp_dst, s->apu.dsp, dsp_state_size());
}
static void load(Snes *s, const Snes *src, const struct DspState *dsp_src) {
  struct DspState *dsp = s->apu.dsp;
  memcpy(s, src, sizeof *s);
  s->apu.dsp = dsp;
  memcpy(dsp, dsp_src, dsp_state_size());
}

/* Runs jump-entered original code until it jumps to one of its exits. */
static bool run_original_jump(Snes *s, const Native *n) {
  Cpu *c = &s->cpu;
  uint16_t sp = c->s;
  s->in_shadow = true;
  for (long k = 0; k < 200000000L; k++) {
    cpu_step(s);
    if (c->s != sp) continue;
    uint32_t pc24 = ((uint32_t)c->pb << 16) | c->pc;
    for (int i = 0; i < n->nexits; i++)
      if (pc24 == n->exits[i]) { s->in_shadow = false; return true; }
  }
  s->in_shadow = false;
  return false;
}

/* Runs the original routine from the current state until it returns. */
static bool run_original(Snes *s, unsigned flags) {
  Cpu *c = &s->cpu;
  bool rts = flags & SNES_NATIVE_RTS;
  uint16_t sp = c->s;
  /* return address pushed by the call */
  uint16_t lo = bus_read_a(s, (uint16_t)(sp + 1), false);
  uint16_t hi = bus_read_a(s, (uint16_t)(sp + 2), false);
  uint8_t bank = rts ? c->pb : bus_read_a(s, (uint16_t)(sp + 3), false);
  uint16_t ret_pc = (uint16_t)((lo | (hi << 8)) + 1);
  uint16_t ret_sp = (uint16_t)(sp + (rts ? 2 : 3));
  s->in_shadow = true;
  for (long n = 0; n < 200000000L; n++) {
    cpu_step(s);
    if (c->pc == ret_pc && c->pb == bank && c->s == ret_sp) { s->in_shadow = false; return true; }
  }
  s->in_shadow = false;
  return false;
}

/* Compares the original's result (a) with the native result (b). */
static int compare(struct NativeTable *t, const Native *n, const Snes *a, const Snes *b) {
  int diffs = 0;
  char line[256];
  const int max_lines = 12;
#define DIFF(...) do { if (diffs < max_lines && t->reported < 400) { snprintf(line, sizeof line, __VA_ARGS__); \
    report(t, "  %s", line); t->reported++; } diffs++; } while (0)
  const Cpu *ca = &a->cpu, *cb = &b->cpu;
  bool axy_dead = n->flags & SNES_NATIVE_AXY_DEAD;
  uint8_t pmask = (n->flags & (SNES_NATIVE_FLAGS_DEAD | SNES_NATIVE_AXY_DEAD)) ? (FLAG_M | FLAG_X | FLAG_I | FLAG_D) : 0xFF;
  if (!axy_dead) {
    if (ca->a != cb->a) DIFF("A: original %04X, native %04X", ca->a, cb->a);
    if (ca->x != cb->x) DIFF("X: original %04X, native %04X", ca->x, cb->x);
    if (ca->y != cb->y) DIFF("Y: original %04X, native %04X", ca->y, cb->y);
  }
  if (ca->s != cb->s) DIFF("S: original %04X, native %04X", ca->s, cb->s);
  if (ca->d != cb->d) DIFF("D: original %04X, native %04X", ca->d, cb->d);
  if (ca->db != cb->db) DIFF("DB: original %02X, native %02X", ca->db, cb->db);
  if (ca->pb != cb->pb || ca->pc != cb->pc) DIFF("PC: original %02X:%04X, native %02X:%04X", ca->pb, ca->pc, cb->pb, cb->pc);
  if ((ca->p & pmask) != (cb->p & pmask)) DIFF("P: original %02X, native %02X", ca->p, cb->p);
  if (ca->e != cb->e) DIFF("E: original %d, native %d", ca->e, cb->e);
  /* Memory below the final stack pointer is dead (old pushes, return
   * addresses); the original leaves stale bytes there that nothing reads again,
   * so it isn't compared. */
  uint32_t sp = ca->s;
  for (uint32_t i = 0; i < sizeof a->wram; i++) {
    if (i < 0x2000 && i <= sp && i + 0x800 > sp) continue;
    if (a->wram[i] != b->wram[i]) DIFF("WRAM %02X:%04X: original %02X, native %02X", 0x7E + (i >> 16), i & 0xFFFF, a->wram[i], b->wram[i]);
  }
  for (uint32_t i = 0; i < 0x8000; i++)
    if (a->ppu.vram[i] != b->ppu.vram[i]) DIFF("VRAM word %04X: original %04X, native %04X", i, a->ppu.vram[i], b->ppu.vram[i]);
  for (int i = 0; i < 256; i++)
    if (a->ppu.cgram[i] != b->ppu.cgram[i]) DIFF("CGRAM %02X: original %04X, native %04X", i, a->ppu.cgram[i], b->ppu.cgram[i]);
  for (int i = 0; i < 544; i++)
    if (a->ppu.oam[i] != b->ppu.oam[i]) DIFF("OAM %03X: original %02X, native %02X", i, a->ppu.oam[i], b->ppu.oam[i]);
  if (a->wram_addr != b->wram_addr) DIFF("WRAM port address: original %05X, native %05X", a->wram_addr, b->wram_addr);
  if (a->ppu.vmaddr != b->ppu.vmaddr) DIFF("VRAM address: original %04X, native %04X", a->ppu.vmaddr, b->ppu.vmaddr);
  if (memcmp(a->apu.in_ports, b->apu.in_ports, 4)) DIFF("APU ports differ");
  if (memcmp(a->dma, b->dma, sizeof a->dma)) DIFF("DMA registers differ");
  if (a->nmitimen != b->nmitimen || a->hdmaen != b->hdmaen || a->memsel != b->memsel) DIFF("CPU I/O registers differ");
  if (diffs > max_lines && t->reported < 400) report(t, "  ... %d differences in total", diffs);
#undef DIFF
  return diffs;
}

static void verify(Snes *s, Native *n) {
  struct NativeTable *t = s->natives;
  int d0 = t->depth;
  if (d0 >= MAX_VERIFY_DEPTH) { n->fn(s); return; }       /* too deep: just run it */
  if (!t->snap0[d0]) {
    t->snap0[d0] = malloc(sizeof(Snes)); t->snapA[d0] = malloc(sizeof(Snes));
    t->dsp0[d0] = malloc(dsp_state_size()); t->dspA[d0] = malloc(dsp_state_size());
  }
  Snes *snap0 = t->snap0[d0], *snapA = t->snapA[d0];
  struct DspState *dsp0 = t->dsp0[d0], *dspA = t->dspA[d0];
  bool nmi = s->cpu.nmi_pending;
  s->cpu.nmi_pending = false;
  save(s, snap0, dsp0);

  bool ok = n->nexits ? run_original_jump(s, n) : run_original(s, n->flags);
  save(s, snapA, dspA);
  if (!ok) {
    report(t, "%s (%06X): the original didn't return; native result not checked", n->name, n->addr);
  } else {
    load(s, snap0, dsp0);
    /* natives reached from this one (through original code it calls) are
     * verified too, each on its own; their originals' results are what this
     * one continues from, so a difference is reported where it starts */
    t->depth++;
    n->fn(s);
    t->depth--;
    /* compare native state (s) with the original's (snapA); time isn't compared */
    int d = compare(t, n, snapA, s);
    n->verified++;
    if (d) {
      n->mismatches++;
      report(t, "%s (%06X) call %llu: %d difference(s) from the original (listed above)",
             n->name, n->addr, (unsigned long long)n->calls, d);
    }
  }
  /* continue from the original's result */
  load(s, snapA, dspA);
  s->cpu.nmi_pending = s->cpu.nmi_pending || nmi;
}

bool native_dispatch(Snes *s, uint32_t pc24) {
  struct NativeTable *t = s->natives;
  if (!bit(t, pc24)) return false;
  for (int i = 0; i < t->nhooks; i++)
    if (t->hooks[i].addr == pc24) t->hooks[i].fn(s, t->hooks[i].user);
  if (s->native_mode == SNES_NATIVE_OFF || s->in_shadow) return false;
  for (int i = 0; i < t->nnat; i++) {
    Native *n = &t->nat[i];
    if (n->addr != pc24) continue;
    n->calls++;
    if (s->native_mode == SNES_NATIVE_VERIFY) verify(s, n);
    else n->fn(s);
    return true;
  }
  return false;
}

/* Calls an original (interpreted) routine from native code, like JSL/JSR: the
 * return address pushed points back at the native function's entry, and the
 * interpreter runs until the routine returns to it. Line events and NMIs are
 * held back meanwhile, so the native function stays uninterrupted. */
static void call_original(Snes *s, uint32_t addr, bool jsl) {
  Cpu *c = &s->cpu;
  uint8_t pb = c->pb;
  uint16_t pc = c->pc, ret = (uint16_t)(pc - 1);
  if (jsl) { bus_write_a(s, c->s, pb); c->s--; }
  bus_write_a(s, c->s, ret >> 8); c->s--;
  bus_write_a(s, c->s, ret & 0xFF); c->s--;
  uint16_t sp_after = (uint16_t)(c->s + (jsl ? 3 : 2));
  c->pb = jsl ? (uint8_t)(addr >> 16) : pb;
  c->pc = (uint16_t)addr;
  bool nmi = c->nmi_pending;
  c->nmi_pending = false;
  while (!(c->pc == pc && c->pb == pb && c->s == sp_after)) cpu_step(s);
  c->nmi_pending = c->nmi_pending || nmi;
}
void nat_call_long(Snes *s, uint32_t addr) { call_original(s, addr, true); }
void nat_call_near(Snes *s, uint16_t addr) { call_original(s, addr, false); }

/* Runs original code from its current PC until it reaches pb:pc (for code
 * that "returns" by jumping to a fixed address). Line events and NMIs are held
 * back meanwhile, as for nat_call_long. */
void nat_run_until(Snes *s, uint8_t pb, uint16_t pc) {
  Cpu *c = &s->cpu;
  bool nmi = c->nmi_pending;
  c->nmi_pending = false;
  while (!(c->pc == pc && c->pb == pb)) cpu_step(s);
  c->nmi_pending = c->nmi_pending || nmi;
}
