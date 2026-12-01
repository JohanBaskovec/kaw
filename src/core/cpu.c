/*
 * 65816 interpreter.
 *
 * Every memory access goes through bus_read/bus_write (which charge master
 * cycles by region) and internal operations through bus_idle, so instruction
 * timing follows the real cycle counts closely enough for VBlank waits and the
 * APU handshake.
 */
#include <stdio.h>
#include "snes_internal.h"

#define CPU (&s->cpu)

static inline bool m8(Snes *s) { return CPU->e || (CPU->p & FLAG_M); }
static inline bool x8(Snes *s) { return CPU->e || (CPU->p & FLAG_X); }

static inline uint8_t rd(Snes *s, uint32_t a) { return bus_read(s, a & 0xFFFFFF); }
static inline void wr(Snes *s, uint32_t a, uint8_t v) { bus_write(s, a & 0xFFFFFF, v); }
static inline void idle(Snes *s) { bus_idle(s); }

static inline uint8_t fetch8(Snes *s) {
  uint8_t v = rd(s, ((uint32_t)CPU->pb << 16) | CPU->pc);
  CPU->pc++;
  return v;
}
static inline uint16_t fetch16(Snes *s) { uint16_t lo = fetch8(s); return lo | (fetch8(s) << 8); }
static inline uint32_t fetch24(Snes *s) { uint32_t lo = fetch16(s); return lo | ((uint32_t)fetch8(s) << 16); }

/* ---- flags ---- */
static inline void set_flag(Snes *s, uint8_t f, bool on) {
  if (on) CPU->p |= f; else CPU->p &= ~f;
}
static inline void nz8(Snes *s, uint8_t v) { set_flag(s, FLAG_Z, v == 0); set_flag(s, FLAG_N, v & 0x80); }
static inline void nz16(Snes *s, uint16_t v) { set_flag(s, FLAG_Z, v == 0); set_flag(s, FLAG_N, v & 0x8000); }

static void fix_widths(Snes *s) {
  if (CPU->e) { CPU->p |= FLAG_M | FLAG_X; CPU->s = 0x0100 | (CPU->s & 0xFF); }
  if (x8(s)) { CPU->x &= 0xFF; CPU->y &= 0xFF; }
}

/* ---- stack ---- */
static inline void push8(Snes *s, uint8_t v) {
  wr(s, CPU->s, v);
  CPU->s = CPU->e ? (0x0100 | ((CPU->s - 1) & 0xFF)) : (uint16_t)(CPU->s - 1);
  if (CPU->s < s->sp_low) s->sp_low = CPU->s;
}
static inline uint8_t pull8(Snes *s) {
  CPU->s = CPU->e ? (0x0100 | ((CPU->s + 1) & 0xFF)) : (uint16_t)(CPU->s + 1);
  return rd(s, CPU->s);
}
static inline void push16(Snes *s, uint16_t v) { push8(s, v >> 8); push8(s, v & 0xFF); }
static inline uint16_t pull16(Snes *s) { uint16_t lo = pull8(s); return lo | (pull8(s) << 8); }
/* "new" 65816 stack instructions don't wrap inside page 1 in emulation mode */
static inline void push8n(Snes *s, uint8_t v) { wr(s, CPU->s, v); CPU->s--; if (CPU->s < s->sp_low) s->sp_low = CPU->s; }
static inline uint8_t pull8n(Snes *s) { CPU->s++; return rd(s, CPU->s); }
static inline void push16n(Snes *s, uint16_t v) { push8n(s, v >> 8); push8n(s, v & 0xFF); }
static inline uint16_t pull16n(Snes *s) { uint16_t lo = pull8n(s); return lo | (pull8n(s) << 8); }
static inline void fix_s_after_new(Snes *s) { if (CPU->e) CPU->s = 0x0100 | (CPU->s & 0xFF); }

/* ---- addressing ----
 * An effective address plus how a 16-bit access wraps: within bank 0 for
 * direct page / stack modes, across the full 24-bit space otherwise. */
typedef struct { uint32_t a; bool bank0; } Ea;

static inline uint16_t dpa(Snes *s, uint16_t off) {
  if (CPU->e && (CPU->d & 0xFF) == 0) return (CPU->d & 0xFF00) | (off & 0xFF);
  return (uint16_t)(CPU->d + off);
}
static inline void dp_penalty(Snes *s) { if (CPU->d & 0xFF) idle(s); }

static Ea ea_dp(Snes *s) { uint8_t o = fetch8(s); dp_penalty(s); return (Ea){ dpa(s, o), true }; }
static Ea ea_dpx(Snes *s) { uint8_t o = fetch8(s); dp_penalty(s); idle(s); return (Ea){ dpa(s, o + CPU->x), true }; }
static Ea ea_dpy(Snes *s) { uint8_t o = fetch8(s); dp_penalty(s); idle(s); return (Ea){ dpa(s, o + CPU->y), true }; }
static uint16_t dp_ptr16(Snes *s, uint16_t o) { uint16_t lo = rd(s, dpa(s, o)); return lo | (rd(s, dpa(s, o + 1)) << 8); }
static uint32_t dp_ptr24(Snes *s, uint8_t o) {
  uint16_t base = (uint16_t)(CPU->d + o);
  uint32_t v = rd(s, base);
  v |= rd(s, (uint16_t)(base + 1)) << 8;
  v |= (uint32_t)rd(s, (uint16_t)(base + 2)) << 16;
  return v;
}
static Ea ea_dpi(Snes *s) {   /* (dp) */
  uint8_t o = fetch8(s); dp_penalty(s);
  return (Ea){ ((uint32_t)CPU->db << 16) | dp_ptr16(s, o), false };
}
static Ea ea_dpix(Snes *s) {  /* (dp,X) */
  uint8_t o = fetch8(s); dp_penalty(s); idle(s);
  return (Ea){ ((uint32_t)CPU->db << 16) | dp_ptr16(s, o + CPU->x), false };
}
static Ea ea_dpiy(Snes *s, bool write) {  /* (dp),Y */
  uint8_t o = fetch8(s); dp_penalty(s);
  uint16_t p = dp_ptr16(s, o);
  if (write || !x8(s) || ((p & 0xFF00) != ((p + CPU->y) & 0xFF00))) idle(s);
  return (Ea){ ((((uint32_t)CPU->db << 16) | p) + CPU->y) & 0xFFFFFF, false };
}
static Ea ea_dpil(Snes *s) { uint8_t o = fetch8(s); dp_penalty(s); return (Ea){ dp_ptr24(s, o), false }; }
static Ea ea_dpily(Snes *s) {
  uint8_t o = fetch8(s); dp_penalty(s);
  return (Ea){ (dp_ptr24(s, o) + CPU->y) & 0xFFFFFF, false };
}
static Ea ea_abs(Snes *s) { return (Ea){ ((uint32_t)CPU->db << 16) | fetch16(s), false }; }
static Ea ea_absx(Snes *s, bool write) {
  uint16_t o = fetch16(s);
  if (write || !x8(s) || ((o & 0xFF00) != ((o + CPU->x) & 0xFF00))) idle(s);
  return (Ea){ ((((uint32_t)CPU->db << 16) | o) + CPU->x) & 0xFFFFFF, false };
}
static Ea ea_absy(Snes *s, bool write) {
  uint16_t o = fetch16(s);
  if (write || !x8(s) || ((o & 0xFF00) != ((o + CPU->y) & 0xFF00))) idle(s);
  return (Ea){ ((((uint32_t)CPU->db << 16) | o) + CPU->y) & 0xFFFFFF, false };
}
static Ea ea_absl(Snes *s) { return (Ea){ fetch24(s), false }; }
static Ea ea_abslx(Snes *s) { return (Ea){ (fetch24(s) + CPU->x) & 0xFFFFFF, false }; }
static Ea ea_sr(Snes *s) { uint8_t o = fetch8(s); idle(s); return (Ea){ (uint16_t)(CPU->s + o), true }; }
static Ea ea_sriy(Snes *s) {
  uint8_t o = fetch8(s); idle(s);
  uint16_t base = (uint16_t)(CPU->s + o);
  uint16_t p = rd(s, base) | (rd(s, (uint16_t)(base + 1)) << 8);
  idle(s);
  return (Ea){ ((((uint32_t)CPU->db << 16) | p) + CPU->y) & 0xFFFFFF, false };
}

static inline uint32_t ea_next(Ea e) { return e.bank0 ? ((e.a & 0xFF0000) | ((e.a + 1) & 0xFFFF)) : ((e.a + 1) & 0xFFFFFF); }
static uint16_t read_w(Snes *s, Ea e, bool byte) {
  uint16_t v = rd(s, e.a);
  if (!byte) v |= rd(s, ea_next(e)) << 8;
  return v;
}
static void write_w(Snes *s, Ea e, uint16_t v, bool byte) {
  wr(s, e.a, v & 0xFF);
  if (!byte) wr(s, ea_next(e), v >> 8);
}

/* ---- ALU ---- */
static void op_adc(Snes *s, uint16_t v) {
  uint32_t c = CPU->p & FLAG_C;
  if (m8(s)) {
    uint32_t a = CPU->a & 0xFF, r;
    v &= 0xFF;
    if (CPU->p & FLAG_D) {
      r = (a & 0x0F) + (v & 0x0F) + c;
      if (r > 0x09) r += 0x06;
      c = r > 0x0F;
      r = (a & 0xF0) + (v & 0xF0) + (c << 4) + (r & 0x0F);
    } else {
      r = a + v + c;
    }
    set_flag(s, FLAG_V, ~(a ^ v) & (a ^ r) & 0x80);
    if ((CPU->p & FLAG_D) && r > 0x9F) r += 0x60;
    set_flag(s, FLAG_C, r > 0xFF);
    CPU->a = (CPU->a & 0xFF00) | (r & 0xFF);
    nz8(s, r & 0xFF);
  } else {
    uint32_t a = CPU->a, r;
    if (CPU->p & FLAG_D) {
      r = (a & 0x000F) + (v & 0x000F) + c;
      if (r > 0x0009) r += 0x0006;
      c = r > 0x000F;
      r = (a & 0x00F0) + (v & 0x00F0) + (c << 4) + (r & 0x000F);
      if (r > 0x009F) r += 0x0060;
      c = r > 0x00FF;
      r = (a & 0x0F00) + (v & 0x0F00) + (c << 8) + (r & 0x00FF);
      if (r > 0x09FF) r += 0x0600;
      c = r > 0x0FFF;
      r = (a & 0xF000) + (v & 0xF000) + (c << 12) + (r & 0x0FFF);
    } else {
      r = a + v + c;
    }
    set_flag(s, FLAG_V, ~(a ^ v) & (a ^ r) & 0x8000);
    if ((CPU->p & FLAG_D) && r > 0x9FFF) r += 0x6000;
    set_flag(s, FLAG_C, r > 0xFFFF);
    CPU->a = r & 0xFFFF;
    nz16(s, CPU->a);
  }
}

static void op_sbc(Snes *s, uint16_t v) {
  if (!(CPU->p & FLAG_D)) { op_adc(s, ~v); return; }
  uint32_t c = CPU->p & FLAG_C;
  if (m8(s)) {
    uint32_t a = CPU->a & 0xFF, r;
    v = ~v & 0xFF;
    r = (a & 0x0F) + (v & 0x0F) + c;
    if (r <= 0x0F) r -= 0x06;
    c = r > 0x0F;
    r = (a & 0xF0) + (v & 0xF0) + (c << 4) + (r & 0x0F);
    set_flag(s, FLAG_V, ~(a ^ v) & (a ^ r) & 0x80);
    if (r <= 0xFF) r -= 0x60;
    set_flag(s, FLAG_C, r > 0xFF);
    CPU->a = (CPU->a & 0xFF00) | (r & 0xFF);
    nz8(s, r & 0xFF);
  } else {
    uint32_t a = CPU->a, r;
    v = ~v & 0xFFFF;
    r = (a & 0x000F) + (v & 0x000F) + c;
    if (r <= 0x000F) r -= 0x0006;
    c = r > 0x000F;
    r = (a & 0x00F0) + (v & 0x00F0) + (c << 4) + (r & 0x000F);
    if (r <= 0x00FF) r -= 0x0060;
    c = r > 0x00FF;
    r = (a & 0x0F00) + (v & 0x0F00) + (c << 8) + (r & 0x00FF);
    if (r <= 0x0FFF) r -= 0x0600;
    c = r > 0x0FFF;
    r = (a & 0xF000) + (v & 0xF000) + (c << 12) + (r & 0x0FFF);
    set_flag(s, FLAG_V, ~(a ^ v) & (a ^ r) & 0x8000);
    if (r <= 0xFFFF) r -= 0x6000;
    set_flag(s, FLAG_C, r > 0xFFFF);
    CPU->a = r & 0xFFFF;
    nz16(s, CPU->a);
  }
}

static void op_cmp(Snes *s, uint16_t reg, uint16_t v, bool byte) {
  if (byte) {
    uint16_t r = (reg & 0xFF) - (v & 0xFF);
    set_flag(s, FLAG_C, (reg & 0xFF) >= (v & 0xFF)); nz8(s, r & 0xFF);
  } else {
    uint16_t r = reg - v;
    set_flag(s, FLAG_C, reg >= v); nz16(s, r);
  }
}

static void op_bit(Snes *s, uint16_t v, bool imm) {
  if (m8(s)) {
    set_flag(s, FLAG_Z, ((CPU->a & v) & 0xFF) == 0);
    if (!imm) { set_flag(s, FLAG_N, v & 0x80); set_flag(s, FLAG_V, v & 0x40); }
  } else {
    set_flag(s, FLAG_Z, (CPU->a & v) == 0);
    if (!imm) { set_flag(s, FLAG_N, v & 0x8000); set_flag(s, FLAG_V, v & 0x4000); }
  }
}

static inline void set_a(Snes *s, uint16_t v) {
  if (m8(s)) { CPU->a = (CPU->a & 0xFF00) | (v & 0xFF); nz8(s, v); }
  else { CPU->a = v; nz16(s, v); }
}
static inline void set_x(Snes *s, uint16_t *reg, uint16_t v) {
  if (x8(s)) { *reg = v & 0xFF; nz8(s, v); } else { *reg = v; nz16(s, v); }
}

/* read-modify-write ops on a value of the given width */
enum { RMW_ASL, RMW_LSR, RMW_ROL, RMW_ROR, RMW_INC, RMW_DEC, RMW_TSB, RMW_TRB };
static uint16_t rmw_op(Snes *s, int op, uint16_t v, bool byte) {
  uint16_t msb = byte ? 0x80 : 0x8000, mask = byte ? 0xFF : 0xFFFF;
  uint16_t c = CPU->p & FLAG_C, r = v;
  switch (op) {
  case RMW_ASL: set_flag(s, FLAG_C, v & msb); r = (v << 1) & mask; break;
  case RMW_LSR: set_flag(s, FLAG_C, v & 1); r = (v & mask) >> 1; break;
  case RMW_ROL: set_flag(s, FLAG_C, v & msb); r = ((v << 1) | c) & mask; break;
  case RMW_ROR: set_flag(s, FLAG_C, v & 1); r = ((v & mask) >> 1) | (c ? msb : 0); break;
  case RMW_INC: r = (v + 1) & mask; break;
  case RMW_DEC: r = (v - 1) & mask; break;
  case RMW_TSB: set_flag(s, FLAG_Z, ((CPU->a & v) & mask) == 0); return (v | CPU->a) & mask;
  case RMW_TRB: set_flag(s, FLAG_Z, ((CPU->a & v) & mask) == 0); return (v & ~CPU->a) & mask;
  }
  if (byte) nz8(s, r); else nz16(s, r);
  return r;
}
static void rmw_mem(Snes *s, Ea e, int op) {
  bool b = m8(s);
  uint16_t v = read_w(s, e, b);
  idle(s);
  v = rmw_op(s, op, v, b);
  if (!b) wr(s, ea_next(e), v >> 8);
  wr(s, e.a, v & 0xFF);
}
static void rmw_acc(Snes *s, int op) {
  idle(s);
  bool b = m8(s);
  uint16_t v = rmw_op(s, op, b ? (CPU->a & 0xFF) : CPU->a, b);
  if (b) CPU->a = (CPU->a & 0xFF00) | v; else CPU->a = v;
}

static void branch(Snes *s, bool cond) {
  int8_t off = (int8_t)fetch8(s);
  if (cond) {
    uint16_t t = CPU->pc + off;
    idle(s);
    if (CPU->e && ((t & 0xFF00) != (CPU->pc & 0xFF00))) idle(s);
    CPU->pc = t;
  }
}

static void interrupt(Snes *s, uint16_t native_vec, uint16_t emu_vec, bool brk) {
  if (!brk) { idle(s); idle(s); }
  if (!CPU->e) push8(s, CPU->pb);
  push16(s, CPU->pc);
  uint8_t p = CPU->p;
  if (CPU->e) p = brk ? (p | 0x10) : (p & ~0x10);
  push8(s, p);
  CPU->p |= FLAG_I;
  CPU->p &= ~FLAG_D;
  CPU->pb = 0;
  uint16_t v = CPU->e ? emu_vec : native_vec;
  CPU->pc = rd(s, v) | (rd(s, v + 1) << 8);
}

void cpu_reset(Snes *s) {
  CPU->e = true;
  CPU->p = FLAG_M | FLAG_X | FLAG_I;
  CPU->d = 0; CPU->db = 0; CPU->pb = 0;
  CPU->s = 0x01FF;
  CPU->x &= 0xFF; CPU->y &= 0xFF;
  CPU->waiting = CPU->stopped = false;
  CPU->nmi_pending = false;
  CPU->pc = rd(s, 0xFFFC) | (rd(s, 0xFFFD) << 8);
}

void cpu_trace_line(Snes *s, char *buf, size_t n) {
  /* same prefix as the MAME tracelog used by tools/compare */
  snprintf(buf, n, "%02X%d%02X A=%04X X=%04X Y=%04X S=%04X D=%04X %02X:%04X",
           CPU->p, CPU->e ? 1 : 0, CPU->db, CPU->a, CPU->x, CPU->y, CPU->s, CPU->d,
           CPU->pb, CPU->pc);
}

/* operand helpers for the big switch */
#define READ_A(EA)  do { Ea e_ = (EA); uint16_t v_ = read_w(s, e_, m8(s)); OPA(v_); } while (0)
#define RMW(EA, OP) rmw_mem(s, (EA), (OP))

static void exec_alu(Snes *s, int group, uint16_t v) {
  switch (group) {
  case 0: set_a(s, CPU->a | v); break;                          /* ORA */
  case 1: set_a(s, CPU->a & v); break;                          /* AND */
  case 2: set_a(s, CPU->a ^ v); break;                          /* EOR */
  case 3: op_adc(s, v); break;                                  /* ADC */
  case 5: set_a(s, v); break;                                   /* LDA */
  case 6: op_cmp(s, CPU->a, v, m8(s)); break;                   /* CMP */
  case 7: op_sbc(s, v); break;                                  /* SBC */
  }
}

/* The eight ALU ops share the addressing layout of opcodes x1/x3/x5/x7/x9/xD/xF,
 * with group = opcode >> 5 (STA = group 4). */
static void alu_mode(Snes *s, uint8_t op) {
  int group = op >> 5;
  Ea e;
  bool imm = false;
  uint16_t v = 0;
  switch (op & 0x1F) {
  case 0x01: e = ea_dpix(s); break;
  case 0x03: e = ea_sr(s); break;
  case 0x05: e = ea_dp(s); break;
  case 0x07: e = ea_dpil(s); break;
  case 0x09: imm = true; v = m8(s) ? fetch8(s) : fetch16(s); break;
  case 0x0D: e = ea_abs(s); break;
  case 0x0F: e = ea_absl(s); break;
  case 0x11: e = ea_dpiy(s, group == 4); break;
  case 0x12: e = ea_dpi(s); break;
  case 0x13: e = ea_sriy(s); break;
  case 0x15: e = ea_dpx(s); break;
  case 0x17: e = ea_dpily(s); break;
  case 0x19: e = ea_absy(s, group == 4); break;
  case 0x1D: e = ea_absx(s, group == 4); break;
  case 0x1F: e = ea_abslx(s); break;
  default: return;
  }
  if (group == 4) { write_w(s, e, CPU->a, m8(s)); return; }    /* STA */
  if (!imm) v = read_w(s, e, m8(s));
  exec_alu(s, group, v);
}

static void cpu_step_inner(Snes *s);

/* With profiling on, each instruction is charged its own master cycles only:
 * time spent in instructions run from inside it (a native function calling
 * original code) is charged to those instructions instead. */
void cpu_step(Snes *s) {
  if (!s->profile) { cpu_step_inner(s); return; }
  uint32_t pc = CPU->pc, off = (((uint32_t)CPU->pb & 0x7F) << 15) | (pc & 0x7FFF);
  uint64_t m0 = s->master, outer_nested = s->profile_nested;
  s->profile_nested = 0;
  cpu_step_inner(s);
  uint64_t total = s->master - m0, self = total - s->profile_nested;
  if (pc >= 0x8000 && off < s->profile_len) s->profile[off] += (uint32_t)self;
  s->profile_nested = outer_nested + total;
}

static void cpu_step_inner(Snes *s) {
  if (CPU->stopped) { idle(s); return; }
  if (CPU->nmi_pending) {
    CPU->nmi_pending = false;
    CPU->waiting = false;
    interrupt(s, 0xFFEA, 0xFFFA, false);
    return;
  }
  if (CPU->irq_line && !(CPU->p & FLAG_I)) {
    CPU->waiting = false;
    interrupt(s, 0xFFEE, 0xFFFE, false);
    return;
  }
  if (CPU->waiting) {
    if (CPU->irq_line) CPU->waiting = false;   /* IRQ with I set: resume */
    else { idle(s); return; }
  }
  if (s->natives && native_dispatch(s, ((uint32_t)CPU->pb << 16) | CPU->pc)) return;
  if (s->trace) {
    char buf[96];
    cpu_trace_line(s, buf, sizeof buf);
    s->trace(s->trace_user, buf);
  }

  uint8_t op = fetch8(s);
  Ea e;
  switch (op) {
  /* ---- ALU group (ORA AND EOR ADC STA LDA CMP SBC) ---- */
  case 0x01: case 0x03: case 0x05: case 0x07: case 0x09: case 0x0D: case 0x0F:
  case 0x11: case 0x12: case 0x13: case 0x15: case 0x17: case 0x19: case 0x1D: case 0x1F:
  case 0x21: case 0x23: case 0x25: case 0x27: case 0x29: case 0x2D: case 0x2F:
  case 0x31: case 0x32: case 0x33: case 0x35: case 0x37: case 0x39: case 0x3D: case 0x3F:
  case 0x41: case 0x43: case 0x45: case 0x47: case 0x49: case 0x4D: case 0x4F:
  case 0x51: case 0x52: case 0x53: case 0x55: case 0x57: case 0x59: case 0x5D: case 0x5F:
  case 0x61: case 0x63: case 0x65: case 0x67: case 0x69: case 0x6D: case 0x6F:
  case 0x71: case 0x72: case 0x73: case 0x75: case 0x77: case 0x79: case 0x7D: case 0x7F:
  case 0x81: case 0x83: case 0x85: case 0x87: case 0x8D: case 0x8F:
  case 0x91: case 0x92: case 0x93: case 0x95: case 0x97: case 0x99: case 0x9D: case 0x9F:
  case 0xA1: case 0xA3: case 0xA5: case 0xA7: case 0xA9: case 0xAD: case 0xAF:
  case 0xB1: case 0xB2: case 0xB3: case 0xB5: case 0xB7: case 0xB9: case 0xBD: case 0xBF:
  case 0xC1: case 0xC3: case 0xC5: case 0xC7: case 0xC9: case 0xCD: case 0xCF:
  case 0xD1: case 0xD2: case 0xD3: case 0xD5: case 0xD7: case 0xD9: case 0xDD: case 0xDF:
  case 0xE1: case 0xE3: case 0xE5: case 0xE7: case 0xE9: case 0xED: case 0xEF:
  case 0xF1: case 0xF2: case 0xF3: case 0xF5: case 0xF7: case 0xF9: case 0xFD: case 0xFF:
    alu_mode(s, op);
    break;

  /* ---- shifts / inc / dec ---- */
  case 0x06: RMW(ea_dp(s), RMW_ASL); break;
  case 0x0E: RMW(ea_abs(s), RMW_ASL); break;
  case 0x16: RMW(ea_dpx(s), RMW_ASL); break;
  case 0x1E: RMW(ea_absx(s, true), RMW_ASL); break;
  case 0x0A: rmw_acc(s, RMW_ASL); break;
  case 0x46: RMW(ea_dp(s), RMW_LSR); break;
  case 0x4E: RMW(ea_abs(s), RMW_LSR); break;
  case 0x56: RMW(ea_dpx(s), RMW_LSR); break;
  case 0x5E: RMW(ea_absx(s, true), RMW_LSR); break;
  case 0x4A: rmw_acc(s, RMW_LSR); break;
  case 0x26: RMW(ea_dp(s), RMW_ROL); break;
  case 0x2E: RMW(ea_abs(s), RMW_ROL); break;
  case 0x36: RMW(ea_dpx(s), RMW_ROL); break;
  case 0x3E: RMW(ea_absx(s, true), RMW_ROL); break;
  case 0x2A: rmw_acc(s, RMW_ROL); break;
  case 0x66: RMW(ea_dp(s), RMW_ROR); break;
  case 0x6E: RMW(ea_abs(s), RMW_ROR); break;
  case 0x76: RMW(ea_dpx(s), RMW_ROR); break;
  case 0x7E: RMW(ea_absx(s, true), RMW_ROR); break;
  case 0x6A: rmw_acc(s, RMW_ROR); break;
  case 0xE6: RMW(ea_dp(s), RMW_INC); break;
  case 0xEE: RMW(ea_abs(s), RMW_INC); break;
  case 0xF6: RMW(ea_dpx(s), RMW_INC); break;
  case 0xFE: RMW(ea_absx(s, true), RMW_INC); break;
  case 0x1A: rmw_acc(s, RMW_INC); break;
  case 0xC6: RMW(ea_dp(s), RMW_DEC); break;
  case 0xCE: RMW(ea_abs(s), RMW_DEC); break;
  case 0xD6: RMW(ea_dpx(s), RMW_DEC); break;
  case 0xDE: RMW(ea_absx(s, true), RMW_DEC); break;
  case 0x3A: rmw_acc(s, RMW_DEC); break;
  case 0x04: RMW(ea_dp(s), RMW_TSB); break;
  case 0x0C: RMW(ea_abs(s), RMW_TSB); break;
  case 0x14: RMW(ea_dp(s), RMW_TRB); break;
  case 0x1C: RMW(ea_abs(s), RMW_TRB); break;

  /* ---- BIT ---- */
  case 0x24: e = ea_dp(s); op_bit(s, read_w(s, e, m8(s)), false); break;
  case 0x2C: e = ea_abs(s); op_bit(s, read_w(s, e, m8(s)), false); break;
  case 0x34: e = ea_dpx(s); op_bit(s, read_w(s, e, m8(s)), false); break;
  case 0x3C: e = ea_absx(s, false); op_bit(s, read_w(s, e, m8(s)), false); break;
  case 0x89: op_bit(s, m8(s) ? fetch8(s) : fetch16(s), true); break;

  /* ---- index register loads / stores / compares ---- */
  case 0xA2: set_x(s, &CPU->x, x8(s) ? fetch8(s) : fetch16(s)); break;
  case 0xA6: e = ea_dp(s); set_x(s, &CPU->x, read_w(s, e, x8(s))); break;
  case 0xAE: e = ea_abs(s); set_x(s, &CPU->x, read_w(s, e, x8(s))); break;
  case 0xB6: e = ea_dpy(s); set_x(s, &CPU->x, read_w(s, e, x8(s))); break;
  case 0xBE: e = ea_absy(s, false); set_x(s, &CPU->x, read_w(s, e, x8(s))); break;
  case 0xA0: set_x(s, &CPU->y, x8(s) ? fetch8(s) : fetch16(s)); break;
  case 0xA4: e = ea_dp(s); set_x(s, &CPU->y, read_w(s, e, x8(s))); break;
  case 0xAC: e = ea_abs(s); set_x(s, &CPU->y, read_w(s, e, x8(s))); break;
  case 0xB4: e = ea_dpx(s); set_x(s, &CPU->y, read_w(s, e, x8(s))); break;
  case 0xBC: e = ea_absx(s, false); set_x(s, &CPU->y, read_w(s, e, x8(s))); break;
  case 0x86: write_w(s, ea_dp(s), CPU->x, x8(s)); break;
  case 0x8E: write_w(s, ea_abs(s), CPU->x, x8(s)); break;
  case 0x96: write_w(s, ea_dpy(s), CPU->x, x8(s)); break;
  case 0x84: write_w(s, ea_dp(s), CPU->y, x8(s)); break;
  case 0x8C: write_w(s, ea_abs(s), CPU->y, x8(s)); break;
  case 0x94: write_w(s, ea_dpx(s), CPU->y, x8(s)); break;
  case 0x64: write_w(s, ea_dp(s), 0, m8(s)); break;
  case 0x74: write_w(s, ea_dpx(s), 0, m8(s)); break;
  case 0x9C: write_w(s, ea_abs(s), 0, m8(s)); break;
  case 0x9E: write_w(s, ea_absx(s, true), 0, m8(s)); break;
  case 0xE0: op_cmp(s, CPU->x, x8(s) ? fetch8(s) : fetch16(s), x8(s)); break;
  case 0xE4: e = ea_dp(s); op_cmp(s, CPU->x, read_w(s, e, x8(s)), x8(s)); break;
  case 0xEC: e = ea_abs(s); op_cmp(s, CPU->x, read_w(s, e, x8(s)), x8(s)); break;
  case 0xC0: op_cmp(s, CPU->y, x8(s) ? fetch8(s) : fetch16(s), x8(s)); break;
  case 0xC4: e = ea_dp(s); op_cmp(s, CPU->y, read_w(s, e, x8(s)), x8(s)); break;
  case 0xCC: e = ea_abs(s); op_cmp(s, CPU->y, read_w(s, e, x8(s)), x8(s)); break;

  /* ---- register increments ---- */
  case 0xE8: idle(s); set_x(s, &CPU->x, CPU->x + 1); break;
  case 0xC8: idle(s); set_x(s, &CPU->y, CPU->y + 1); break;
  case 0xCA: idle(s); set_x(s, &CPU->x, CPU->x - 1); break;
  case 0x88: idle(s); set_x(s, &CPU->y, CPU->y - 1); break;

  /* ---- transfers ---- */
  case 0xAA: idle(s); set_x(s, &CPU->x, CPU->a); break;                 /* TAX */
  case 0xA8: idle(s); set_x(s, &CPU->y, CPU->a); break;                 /* TAY */
  case 0x8A: idle(s); set_a(s, CPU->x); break;                          /* TXA */
  case 0x98: idle(s); set_a(s, CPU->y); break;                          /* TYA */
  case 0x9B: idle(s); set_x(s, &CPU->y, CPU->x); break;                 /* TXY */
  case 0xBB: idle(s); set_x(s, &CPU->x, CPU->y); break;                 /* TYX */
  case 0xBA: idle(s); set_x(s, &CPU->x, CPU->s); break;                 /* TSX */
  case 0x9A: idle(s); CPU->s = CPU->e ? (0x0100 | (CPU->x & 0xFF)) : CPU->x; break; /* TXS */
  case 0x5B: idle(s); CPU->d = CPU->a; nz16(s, CPU->d); break;          /* TCD */
  case 0x7B: idle(s); CPU->a = CPU->d; nz16(s, CPU->a); break;          /* TDC */
  case 0x1B: idle(s); CPU->s = CPU->e ? (0x0100 | (CPU->a & 0xFF)) : CPU->a; break; /* TCS */
  case 0x3B: idle(s); CPU->a = CPU->s; nz16(s, CPU->a); break;          /* TSC */
  case 0xEB: idle(s); idle(s);                                          /* XBA */
    CPU->a = (CPU->a >> 8) | (CPU->a << 8); nz8(s, CPU->a & 0xFF); break;

  /* ---- stack ---- */
  case 0x48: idle(s); if (m8(s)) push8(s, CPU->a); else push16(s, CPU->a); break;     /* PHA */
  case 0xDA: idle(s); if (x8(s)) push8(s, CPU->x); else push16(s, CPU->x); break;     /* PHX */
  case 0x5A: idle(s); if (x8(s)) push8(s, CPU->y); else push16(s, CPU->y); break;     /* PHY */
  case 0x68: idle(s); idle(s); set_a(s, m8(s) ? pull8(s) : pull16(s)); break;         /* PLA */
  case 0xFA: idle(s); idle(s); set_x(s, &CPU->x, x8(s) ? pull8(s) : pull16(s)); break; /* PLX */
  case 0x7A: idle(s); idle(s); set_x(s, &CPU->y, x8(s) ? pull8(s) : pull16(s)); break; /* PLY */
  case 0x08: idle(s); push8(s, CPU->p); break;                                        /* PHP */
  case 0x28: idle(s); idle(s); CPU->p = pull8(s); fix_widths(s); break;               /* PLP */
  case 0x8B: idle(s); push8(s, CPU->db); break;                                       /* PHB */
  case 0xAB: idle(s); idle(s); CPU->db = pull8n(s); fix_s_after_new(s); nz8(s, CPU->db); break; /* PLB */
  case 0x4B: idle(s); push8(s, CPU->pb); break;                                       /* PHK */
  case 0x0B: idle(s); push16n(s, CPU->d); fix_s_after_new(s); break;                  /* PHD */
  case 0x2B: idle(s); idle(s); CPU->d = pull16n(s); fix_s_after_new(s); nz16(s, CPU->d); break; /* PLD */
  case 0xF4: { uint16_t v = fetch16(s); push16n(s, v); fix_s_after_new(s); break; }   /* PEA */
  case 0xD4: { uint8_t o = fetch8(s); dp_penalty(s);                                  /* PEI */
    uint16_t base = (uint16_t)(CPU->d + o);
    uint16_t v = rd(s, base) | (rd(s, (uint16_t)(base + 1)) << 8);
    push16n(s, v); fix_s_after_new(s); break; }
  case 0x62: { uint16_t o = fetch16(s); idle(s); push16n(s, CPU->pc + o); fix_s_after_new(s); break; } /* PER */

  /* ---- flags ---- */
  case 0x18: idle(s); CPU->p &= ~FLAG_C; break;
  case 0x38: idle(s); CPU->p |= FLAG_C; break;
  case 0x58: idle(s); CPU->p &= ~FLAG_I; break;
  case 0x78: idle(s); CPU->p |= FLAG_I; break;
  case 0xB8: idle(s); CPU->p &= ~FLAG_V; break;
  case 0xD8: idle(s); CPU->p &= ~FLAG_D; break;
  case 0xF8: idle(s); CPU->p |= FLAG_D; break;
  case 0xC2: { uint8_t v = fetch8(s); idle(s); CPU->p &= ~v; fix_widths(s); break; }   /* REP */
  case 0xE2: { uint8_t v = fetch8(s); idle(s); CPU->p |= v; fix_widths(s); break; }    /* SEP */
  case 0xFB: {                                                                         /* XCE */
    idle(s);
    bool c = CPU->p & FLAG_C;
    set_flag(s, FLAG_C, CPU->e);
    CPU->e = c;
    fix_widths(s);
    break;
  }

  /* ---- branches ---- */
  case 0x10: branch(s, !(CPU->p & FLAG_N)); break;
  case 0x30: branch(s, CPU->p & FLAG_N); break;
  case 0x50: branch(s, !(CPU->p & FLAG_V)); break;
  case 0x70: branch(s, CPU->p & FLAG_V); break;
  case 0x90: branch(s, !(CPU->p & FLAG_C)); break;
  case 0xB0: branch(s, CPU->p & FLAG_C); break;
  case 0xD0: branch(s, !(CPU->p & FLAG_Z)); break;
  case 0xF0: branch(s, CPU->p & FLAG_Z); break;
  case 0x80: branch(s, true); break;
  case 0x82: { uint16_t o = fetch16(s); idle(s); CPU->pc += o; break; }               /* BRL */

  /* ---- jumps and calls ---- */
  case 0x4C: CPU->pc = fetch16(s); break;                                              /* JMP abs */
  case 0x5C: { uint32_t t = fetch24(s); CPU->pc = t & 0xFFFF; CPU->pb = t >> 16; break; } /* JML long */
  case 0x6C: { uint16_t p = fetch16(s);                                                /* JMP (abs) */
    CPU->pc = rd(s, p) | (rd(s, (uint16_t)(p + 1)) << 8); break; }
  case 0x7C: { uint16_t p = fetch16(s) + CPU->x; idle(s);                             /* JMP (abs,X) */
    uint32_t b = (uint32_t)CPU->pb << 16;
    CPU->pc = rd(s, b | p) | (rd(s, b | (uint16_t)(p + 1)) << 8); break; }
  case 0xDC: { uint16_t p = fetch16(s);                                                /* JML [abs] */
    uint16_t lo = rd(s, p) | (rd(s, (uint16_t)(p + 1)) << 8);
    CPU->pb = rd(s, (uint16_t)(p + 2)); CPU->pc = lo; break; }
  case 0x20: { uint16_t t = fetch16(s); idle(s); push16(s, CPU->pc - 1); CPU->pc = t; break; } /* JSR */
  case 0xFC: { uint16_t lo = fetch8(s); push16n(s, CPU->pc);                          /* JSR (abs,X) */
    uint16_t p = (lo | (fetch8(s) << 8)) + CPU->x; idle(s);
    uint32_t b = (uint32_t)CPU->pb << 16;
    CPU->pc = rd(s, b | p) | (rd(s, b | (uint16_t)(p + 1)) << 8);
    fix_s_after_new(s); break; }
  case 0x22: { uint16_t t = fetch16(s); push8n(s, CPU->pb); idle(s);                  /* JSL */
    uint8_t bank = fetch8(s); push16n(s, CPU->pc - 1);
    CPU->pc = t; CPU->pb = bank; fix_s_after_new(s); break; }
  case 0x60: idle(s); idle(s); CPU->pc = pull16(s) + 1; idle(s); break;               /* RTS */
  case 0x6B: idle(s); idle(s); CPU->pc = pull16n(s) + 1; CPU->pb = pull8n(s);        /* RTL */
    fix_s_after_new(s); break;
  case 0x40:                                                                           /* RTI */
    idle(s); idle(s);
    CPU->p = pull8(s); fix_widths(s);
    CPU->pc = pull16(s);
    if (!CPU->e) CPU->pb = pull8(s);
    break;

  /* ---- interrupts / misc ---- */
  case 0x00: fetch8(s); interrupt(s, 0xFFE6, 0xFFFE, true); break;                    /* BRK */
  case 0x02: fetch8(s); interrupt(s, 0xFFE4, 0xFFF4, true); break;                    /* COP */
  case 0xCB: idle(s); idle(s); CPU->waiting = true; break;                            /* WAI */
  case 0xDB: idle(s); idle(s); CPU->stopped = true; break;                            /* STP */
  case 0xEA: idle(s); break;                                                          /* NOP */
  case 0x42: fetch8(s); break;                                                        /* WDM */

  /* ---- block moves ---- */
  case 0x54: case 0x44: {                                                              /* MVN / MVP */
    uint8_t dst = fetch8(s), src = fetch8(s);
    CPU->db = dst;
    uint8_t v = rd(s, ((uint32_t)src << 16) | CPU->x);
    wr(s, ((uint32_t)dst << 16) | CPU->y, v);
    idle(s); idle(s);
    int step = (op == 0x54) ? 1 : -1;
    CPU->x += step; CPU->y += step;
    if (x8(s)) { CPU->x &= 0xFF; CPU->y &= 0xFF; }
    CPU->a--;
    if (CPU->a != 0xFFFF) CPU->pc -= 3;
    break;
  }
  }
}
