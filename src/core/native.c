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
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snes_internal.h"

#define MAX_VERIFY_DEPTH 12
#define MAX_NATIVE_NESTING 32

typedef struct {
  uint32_t addr;
  SnesNativeFn fn;
  const char *name;
  unsigned flags;
  uint64_t calls, verified, mismatches, escapes;
  uint32_t exits[4]; int nexits;  /* jump-entered code: where it leaves (else returns) */
  int steps;                      /* or: it leaves after this many instructions (verify) */
  int frame;                      /* jump-entered: the stack pointer at its exits minus at entry;
                                     else: bytes pushed above the return address at entry */
  SnesNativeGuard guard;          /* optional: false = run the original this time */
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
  Snes *snapF[MAX_VERIFY_DEPTH]; struct DspState *dspF[MAX_VERIFY_DEPTH];   /* the call run as the interpreter runs it */
  int depth;
  int unsched;                    /* > 0: running without the scheduler (verify's other runs, native code's calls) */
  /* natives running now, innermost last: where to go if original code they
   * call unwinds past their frame (see call_original) */
  jmp_buf escape[MAX_NATIVE_NESTING];
  int nrunning;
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
  for (int i = 0; i < MAX_VERIFY_DEPTH; i++) { free(t->snapF[i]); free(t->dspF[i]); }
  free(t);
  s->natives = NULL;
}

static inline bool bit(struct NativeTable *t, uint32_t a) { return t->bits[a >> 3] & (1 << (a & 7)); }
static inline void setbit(struct NativeTable *t, uint32_t a) { t->bits[a >> 3] |= 1 << (a & 7); }

void snes_set_native(Snes *s, uint32_t addr, SnesNativeFn fn, const char *name, unsigned flags) {
  struct NativeTable *t = table(s);
  addr &= 0xFFFFFF;
  for (int i = 0; i < t->nnat; i++) {
    if (t->nat[i].addr == addr) {   /* (a native registered again: its exits and frame go too) */
      t->nat[i].fn = fn; t->nat[i].name = name; t->nat[i].flags = flags; t->nat[i].nexits = 0; t->nat[i].frame = 0;
      return;
    }
  }
  if (t->nnat == t->capnat) {
    t->capnat = t->capnat ? t->capnat * 2 : 64;
    t->nat = realloc(t->nat, t->capnat * sizeof(Native));
  }
  t->nat[t->nnat++] = (Native){ addr, fn, name, flags, 0, 0, 0, 0, {0}, 0, 0, 0, NULL };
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

void snes_set_native_steps(Snes *s, uint32_t addr, SnesNativeFn fn, const char *name, unsigned flags, int steps) {
  snes_set_native(s, addr, fn, name, flags);
  struct NativeTable *t = s->natives;
  for (int i = 0; i < t->nnat; i++)
    if (t->nat[i].addr == (addr & 0xFFFFFF)) t->nat[i].steps = steps;
}

void snes_set_native_frame(Snes *s, uint32_t addr, int frame) {
  struct NativeTable *t = table(s);
  for (int i = 0; i < t->nnat; i++)
    if (t->nat[i].addr == (addr & 0xFFFFFF)) t->nat[i].frame = frame;
}

void snes_set_native_guard(Snes *s, uint32_t addr, SnesNativeGuard guard) {
  struct NativeTable *t = table(s);
  for (int i = 0; i < t->nnat; i++)
    if (t->nat[i].addr == (addr & 0xFFFFFF)) t->nat[i].guard = guard;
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

void snes_remove_exec_hooks(Snes *s, uint32_t addr) {
  struct NativeTable *t = table(s);
  int n = 0;
  for (int i = 0; i < t->nhooks; i++)
    if (t->hooks[i].addr != (addr & 0xFFFFFF)) t->hooks[n++] = t->hooks[i];
  t->nhooks = n;                     /* (the address's bit stays: a lookup then finds nothing) */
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
  if (!out) return t->nnat;   /* how many there are */
  int n = 0;
  for (int i = 0; i < t->nnat && n < max; i++, n++)
    out[n] = (SnesNativeStat){ t->nat[i].addr, t->nat[i].name, t->nat[i].calls, t->nat[i].verified, t->nat[i].mismatches, t->nat[i].escapes };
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

/* ---- machine snapshots ----
 * Without the frame buffers (most of the machine's size): only the scheduler
 * draws lines, and of the runs verify makes only the one it continues from
 * has the scheduler, so the pictures it draws are the ones to keep. */
#define FB_FROM offsetof(Snes, ppu.front_height)
#define FB_TO (offsetof(Snes, ppu.front) + sizeof ((Snes *)0)->ppu.front)
static void copy_machine(Snes *dst, const Snes *src) {
  memcpy(dst, src, FB_FROM);
  memcpy((char *)dst + FB_TO, (const char *)src + FB_TO, sizeof *dst - FB_TO);
}
static void save(Snes *s, Snes *dst, struct DspState *dsp_dst) {
  copy_machine(dst, s);
  memcpy(dsp_dst, s->apu.dsp, dsp_state_size());
}
static void load(Snes *s, const Snes *src, const struct DspState *dsp_src) {
  struct DspState *dsp = s->apu.dsp;
  copy_machine(s, src);
  s->apu.dsp = dsp;
  memcpy(dsp, dsp_src, dsp_state_size());
}

/* Where a call ends: the return of a JSL/JSR (address and stack pointer
 * taken at entry), or for jump-entered code one of its exits. */
typedef struct { uint8_t bank; uint16_t pc, sp; const Native *jump; } CallEnd;

static CallEnd call_end(Snes *s, const Native *n) {
  Cpu *c = &s->cpu;
  CallEnd e = { 0, 0, (uint16_t)(c->s + (n->nexits ? n->frame : 0)), n->nexits ? n : NULL };
  if (e.jump) return e;
  bool rts = n->flags & SNES_NATIVE_RTS;
  uint16_t sp = (uint16_t)(c->s + n->frame);
  uint16_t lo = bus_read_a(s, (uint16_t)(sp + 1), false);
  uint16_t hi = bus_read_a(s, (uint16_t)(sp + 2), false);
  e.bank = rts ? c->pb : bus_read_a(s, (uint16_t)(sp + 3), false);
  e.pc = (uint16_t)((lo | (hi << 8)) + 1);
  e.sp = (uint16_t)(sp + (rts ? 2 : 3));
  return e;
}
static bool at_end(const Snes *s, const CallEnd *e) {
  const Cpu *c = &s->cpu;
  if (c->s != e->sp) return false;
  if (!e->jump) return c->pc == e->pc && c->pb == e->bank;
  uint32_t pc24 = ((uint32_t)c->pb << 16) | c->pc;
  for (int i = 0; i < e->jump->nexits; i++)
    if (pc24 == e->jump->exits[i]) return true;
  return false;
}
/* Interprets until the call has ended (bounded). */
static bool run_to_end(Snes *s, const CallEnd *e) {
  for (long k = 0; k < 200000000L; k++) {
    if (at_end(s, e)) return true;
    cpu_step(s);
  }
  return false;
}

/* Interprets the call as snes_run_frame would, with the scheduler between
 * instructions (line events, HDMA, VBlank, the joypad's auto-read) and
 * interrupts taken when they come. An interrupt's handler isn't part of the
 * call: it runs as in play, its translated routines run and are verified
 * (they'd go unchecked otherwise, as most VBlanks come during some
 * verified call), and for a call verified by instruction count its
 * instructions don't count. */
static bool faithful_step(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t pb = c->pb; uint16_t pc = c->pc, sp = c->s;
  bool irq = !c->stopped && (c->nmi_pending || (c->irq_line && !(c->p & FLAG_I)));
  snes_step(s);
  if (!irq || (c->pb == pb && c->pc == pc && c->s == sp)) return true;
  bool shadow = s->in_shadow;
  s->in_shadow = false;
  for (long g = 0; !(c->s == sp && c->pb == pb && c->pc == pc); g++) {
    if (g == 200000000L) { s->in_shadow = shadow; return false; }
    snes_step(s);
  }
  s->in_shadow = shadow;
  return true;
}
static bool run_faithful(Snes *s, const Native *n, const CallEnd *e) {
  if (!faithful_step(s)) return false;     /* the first instruction (at the entry, not dispatched) */
  if (n->steps) {
    for (int k = 1; k < n->steps; k++) if (!faithful_step(s)) return false;
    return true;
  }
  for (long k = 0; k < 200000000L; k++) {
    if (at_end(s, e)) return true;
    if (!faithful_step(s)) return false;
  }
  return false;
}

/* Compares the original's result (a) with the native result (b). */
static int compare(struct NativeTable *t, const Native *n, const Snes *a, const Snes *b, uint16_t sp_low) {
  int diffs = 0;
  char line[256];
  const int max_lines = 12;
#define DIFF(...) do { if (diffs < max_lines && t->reported < 400) { snprintf(line, sizeof line, __VA_ARGS__); \
    report(t, "  %s", line); t->reported++; } diffs++; } while (0)
  const Cpu *ca = &a->cpu, *cb = &b->cpu;
  bool c_only = n->flags & SNES_NATIVE_C_ONLY;
  bool axy_dead = c_only || (n->flags & SNES_NATIVE_AXY_DEAD), a_dead = axy_dead || (n->flags & SNES_NATIVE_A_DEAD);
  uint8_t pmask = (c_only || (n->flags & SNES_NATIVE_NZV_DEAD)) ? (FLAG_M | FLAG_X | FLAG_I | FLAG_D | FLAG_C)
                : (n->flags & (SNES_NATIVE_FLAGS_DEAD | SNES_NATIVE_AXY_DEAD)) ? (FLAG_M | FLAG_X | FLAG_I | FLAG_D)
                : (n->flags & SNES_NATIVE_CV_DEAD) ? (uint8_t)~(FLAG_C | FLAG_V) : 0xFF;
  if (!a_dead && ca->a != cb->a) DIFF("A: original %04X, native %04X", ca->a, cb->a);
  if (!axy_dead) {
    if (ca->x != cb->x) DIFF("X: original %04X, native %04X", ca->x, cb->x);
    if (ca->y != cb->y) DIFF("Y: original %04X, native %04X", ca->y, cb->y);
  }
  if (ca->s != cb->s) DIFF("S: original %04X, native %04X", ca->s, cb->s);
  if (ca->d != cb->d) DIFF("D: original %04X, native %04X", ca->d, cb->d);
  if (ca->db != cb->db) DIFF("DB: original %02X, native %02X", ca->db, cb->db);
  if (ca->pb != cb->pb || ca->pc != cb->pc) DIFF("PC: original %02X:%04X, native %02X:%04X", ca->pb, ca->pc, cb->pb, cb->pc);
  if ((ca->p & pmask) != (cb->p & pmask)) DIFF("P: original %02X, native %02X", ca->p, cb->p);
  if (ca->e != cb->e) DIFF("E: original %d, native %d", ca->e, cb->e);
  /* Stack bytes pushed during the call, below the final stack pointer, are
   * dead (old pushes, return addresses): the original leaves stale bytes
   * there that nothing reads again, so they aren't compared. Only those: from
   * the lowest stack pointer either run reached up to the final one. */
  uint32_t sp = ca->s;
  for (uint32_t i = 0; i < sizeof a->wram; i++) {
    if (i < 0x2000 && i > sp_low && i <= sp) continue;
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

/* Runs a native function. If original code it calls returns past the
 * native's own frame (pops the return address it was called with, as the
 * original's stack tricks can), the native is abandoned and the interpreter
 * carries on from there, as the original would. */
static void run_native(Snes *s, Native *n) {
  struct NativeTable *t = s->natives;
  if (t->nrunning >= MAX_NATIVE_NESTING) { n->fn(s); return; }
  int unsched = t->unsched;
  if (setjmp(t->escape[t->nrunning++])) {
    t->unsched = unsched;
    n->escapes++;
    return;                                   /* nrunning already dropped */
  }
  n->fn(s);
  t->nrunning--;
}

static void verify(Snes *s, Native *n) {
  struct NativeTable *t = s->natives;
  int d0 = t->depth;
  if (d0 >= MAX_VERIFY_DEPTH) { run_native(s, n); return; }   /* too deep: just run it */
  if (!t->snap0[d0]) {
    t->snap0[d0] = malloc(sizeof(Snes)); t->snapA[d0] = malloc(sizeof(Snes));
    t->dsp0[d0] = malloc(dsp_state_size()); t->dspA[d0] = malloc(dsp_state_size());
  }
  Snes *snap0 = t->snap0[d0], *snapA = t->snapA[d0];
  struct DspState *dsp0 = t->dsp0[d0], *dspA = t->dspA[d0];
  save(s, snap0, dsp0);
  uint16_t outer_low = s->sp_low, sp0 = s->cpu.s;
  CallEnd end = call_end(s, n);

  /* Outside native code, the run continues from the call as the interpreter
   * runs it (with the scheduler and interrupts, as in -N off), so a verified
   * run keeps the original's timing frame for frame. The original is then run
   * again without them (line events and NMIs held back, as native code holds
   * them) for the comparison, which is what the native can match. Inside
   * native code or another verified call's other runs (reached through
   * original code a native calls or ends with), there's no scheduler, and
   * that run is both. */
  bool faithful = t->unsched == 0 && t->nrunning == 0;
  uint16_t low_f = sp0;
  if (faithful) {
    if (!t->snapF[d0]) { t->snapF[d0] = malloc(sizeof(Snes)); t->dspF[d0] = malloc(dsp_state_size()); }
    s->sp_low = sp0;
    s->in_shadow = true;
    t->depth++;                             /* (calls verified in interrupt handlers: the next buffers) */
    if (!run_faithful(s, n, &end))
      report(t, "%s (%06X): the original didn't return (with interrupts)", n->name, n->addr);
    t->depth--;
    s->in_shadow = false;
    low_f = s->sp_low;
    save(s, t->snapF[d0], t->dspF[d0]);
    load(s, snap0, dsp0);
  }
  t->unsched++;
  bool nmi = s->cpu.nmi_pending;
  s->cpu.nmi_pending = false;
  s->sp_low = sp0;
  s->in_shadow = true;
  cpu_step(s);                              /* the first instruction (at the entry, not dispatched) */
  bool ok = true;
  if (n->steps) for (int k = 1; k < n->steps; k++) cpu_step(s);
  else ok = run_to_end(s, &end);
  s->in_shadow = false;
  uint16_t low = s->sp_low;
  save(s, snapA, dspA);
  if (!ok) {
    report(t, "%s (%06X) call %llu: the original didn't return (at %02X:%04X: does it wait for a frame?); native result not checked",
           n->name, n->addr, (unsigned long long)n->calls, s->cpu.pb, s->cpu.pc);
  } else {
    load(s, snap0, dsp0);
    s->sp_low = sp0;
    /* natives reached from this one (through original code it calls) are
     * verified too, each on its own; their originals' results are what this
     * one continues from, so a difference is reported where it starts */
    t->depth++;
    run_native(s, n);
    /* a native may end by jumping into original code that finishes the call
     * (with the original's stack frames); run that too */
    bool done = n->steps ? true : run_to_end(s, &end);
    t->depth--;
    if (!done) report(t, "%s (%06X): the native version didn't finish", n->name, n->addr);
    /* compare native state (s) with the original's (snapA); time isn't compared */
    if (s->sp_low < low) low = s->sp_low;
    int d = compare(t, n, snapA, s, low);
    n->verified++;
    if (d) {
      n->mismatches++;
      report(t, "%s (%06X) call %llu: %d difference(s) from the original (listed above)",
             n->name, n->addr, (unsigned long long)n->calls, d);
    }
  }
  /* continue from the original's result; an outer verified call's range
   * includes this one's pushes */
  t->unsched--;
  if (faithful) {
    load(s, t->snapF[d0], t->dspF[d0]);
    if (low_f < low) low = low_f;
  } else {
    load(s, snapA, dspA);
    s->cpu.nmi_pending = s->cpu.nmi_pending || nmi;
  }
  s->sp_low = low < outer_low ? low : outer_low;
}

void nat_exec_hooks(Snes *s, uint32_t addr) {
  struct NativeTable *t = s->natives;
  if (!t || !bit(t, addr & 0xFFFFFF)) return;
  for (int i = 0; i < t->nhooks; i++)
    if (t->hooks[i].addr == (addr & 0xFFFFFF)) t->hooks[i].fn(s, t->hooks[i].user);
}

bool native_dispatch(Snes *s, uint32_t pc24) {
  struct NativeTable *t = s->natives;
  if (!bit(t, pc24)) return false;
  for (int i = 0; i < t->nhooks; i++)
    if (t->hooks[i].addr == pc24) t->hooks[i].fn(s, t->hooks[i].user);
  /* a hook that moved the PC: the native here isn't run, and the new PC is
   * dispatched in its turn */
  if ((((uint32_t)s->cpu.pb << 16) | s->cpu.pc) != pc24) return true;
  bool translations = s->native_mode != SNES_NATIVE_OFF && !s->in_shadow;
  for (int i = 0; i < t->nnat; i++) {
    Native *n = &t->nat[i];
    if (n->addr != pc24) continue;
    if (n->flags & SNES_NATIVE_ALWAYS) { n->calls++; run_native(s, n); return true; }
    if (!translations) return false;
    if (n->guard && !n->guard(s)) return false;  /* this time the original runs (not verified) */
    n->calls++;
    if (s->native_mode == SNES_NATIVE_VERIFY) verify(s, n);
    else run_native(s, n);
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
  s->natives->unsched++;
  uint64_t steps = 0;
  while (!(c->pc == pc && c->pb == pb && c->s == sp_after)) {
    cpu_step(s);
    if (++steps == 50000000ull)          /* (VBlank is held here: original code that waits for it never ends) */
      report(s->natives, "native code's call to %06X has run 50M instructions, now at %02X:%04X: does it wait for a frame?",
             addr & 0xFFFFFF, c->pb, c->pc);
    if (c->s > sp_after && s->natives->nrunning > 0) {
      /* the original code unwound past the caller's frame: abandon the
       * native function (it can't continue) and let the interpreter go on */
      c->nmi_pending = c->nmi_pending || nmi;
      s->natives->unsched--;
      longjmp(s->natives->escape[--s->natives->nrunning], 1);
    }
  }
  s->natives->unsched--;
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
  s->natives->unsched++;
  while (!(c->pc == pc && c->pb == pb)) cpu_step(s);
  s->natives->unsched--;
  c->nmi_pending = c->nmi_pending || nmi;
}
