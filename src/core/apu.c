/*
 * APU: SPC700 CPU, timers, I/O ports, and the boot-time upload protocol.
 *
 * The SNES's SPC700 normally boots from a 64-byte mask ROM (the "IPL") that
 * receives the sound driver from the main CPU. That ROM is Nintendo's code, so
 * this core doesn't contain it: while the IPL would be running (PC at
 * $FFC0-$FFFF with the IPL enabled), ipl_step() performs the same documented
 * protocol in C:
 *   1. clear $0001-$00EF, SP = $EF, write $AA/$BB to ports 0/1
 *   2. wait for $CC on port 0 ("kick"); then for each block: address from ports
 *      2-3, command in port 1 (0 = jump to address, else transfer), echo port 0
 *   3. transfer: byte n arrives in port 1 with index n in port 0; echo the index;
 *      an index that jumps ahead (signed difference < 0) starts the next block
 */
#include <string.h>
#include "snes_internal.h"

#define A_ (&s->apu)

enum { PSW_C = 0x01, PSW_Z = 0x02, PSW_I = 0x04, PSW_H = 0x08,
       PSW_B = 0x10, PSW_P = 0x20, PSW_V = 0x40, PSW_N = 0x80 };

/* SPC700 clock vs master clock: 1.024 MHz vs 21.477272 MHz */
#define APU_NUM 1024000ULL
#define MASTER_HZ 21477272ULL

static const uint8_t cycle_table[256] = {
  2,8,4,5,3,4,3,6,2,6,5,4,5,4,6,8,  2,8,4,5,4,5,5,6,5,5,6,5,2,2,4,6,
  2,8,4,5,3,4,3,6,2,6,5,4,5,4,5,4,  2,8,4,5,4,5,5,6,5,5,6,5,2,2,3,8,
  2,8,4,5,3,4,3,6,2,6,4,4,5,4,6,6,  2,8,4,5,4,5,5,6,5,5,4,5,2,2,4,3,
  2,8,4,5,3,4,3,6,2,6,4,4,5,4,5,5,  2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,6,
  2,8,4,5,3,4,3,6,2,6,5,4,5,2,4,5,  2,8,4,5,4,5,5,6,5,5,5,5,2,2,12,5,
  3,8,4,5,3,4,3,6,2,6,4,4,5,2,4,4,  2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,4,
  3,8,4,5,4,5,4,7,2,5,6,4,5,2,4,9,  2,8,4,5,5,6,6,7,4,5,5,5,2,2,6,3,
  2,8,4,5,3,4,3,6,2,4,5,3,4,3,4,3,  2,8,4,5,4,5,5,6,3,4,5,4,2,2,4,3,
};

enum { IPL_BOOT, IPL_BOOT_PORTS, IPL_WAIT_KICK, IPL_BLOCK_PRE, IPL_BLOCK, IPL_WAIT_ZERO, IPL_DATA, IPL_DATA_ACK };

void apu_reset(Apu *a) {
  memset(a->ram, 0, sizeof a->ram);
  a->a = a->x = a->y = 0;
  a->sp = 0xEF;
  a->psw = 0x02;
  a->pc = 0xFFC0;
  a->stopped = false;
  memset(a->in_ports, 0, 4);
  memset(a->out_ports, 0, 4);
  a->control = 0x80;
  a->dsp_addr = 0;
  for (int i = 0; i < 3; i++) {
    a->timer_target[i] = 0; a->timer_div[i] = 0; a->timer_out[i] = 0;
    a->timer_enabled[i] = false;
  }
  a->ipl_enabled = true;
  a->ipl_state = IPL_BOOT;
  a->ipl_index = 0;
  a->ipl_addr = 0;
  a->cycles = 0;
}

/* ---- memory ---- */
static uint8_t spc_read(Snes *s, uint16_t addr) {
  Apu *a = A_;
  if (addr >= 0xF0 && addr <= 0xFF) {
    switch (addr) {
    case 0xF2: return a->dsp_addr;
    case 0xF3: return dsp_read(a->dsp, a->dsp_addr & 0x7F);
    case 0xF4: case 0xF5: case 0xF6: case 0xF7: return a->in_ports[addr - 0xF4];
    case 0xF8: case 0xF9: return a->ram[addr];
    case 0xFD: case 0xFE: case 0xFF: {
      uint8_t v = a->timer_out[addr - 0xFD] & 0x0F;
      a->timer_out[addr - 0xFD] = 0;
      return v;
    }
    default: return 0;     /* $F0, $F1, $FA-$FC are write-only */
    }
  }
  if (addr >= 0xFFC0 && a->ipl_enabled) {
    /* the IPL ROM area: only the reset vector is meaningful to software */
    if (addr == 0xFFFE) return 0xC0;
    if (addr == 0xFFFF) return 0xFF;
    return 0x00;
  }
  return a->ram[addr];
}

static void spc_write(Snes *s, uint16_t addr, uint8_t v) {
  Apu *a = A_;
  if (addr >= 0xF0 && addr <= 0xFF) {
    switch (addr) {
    case 0xF1:
      for (int i = 0; i < 3; i++) {
        bool en = v & (1 << i);
        if (en && !a->timer_enabled[i]) { a->timer_div[i] = 0; a->timer_out[i] = 0; }
        a->timer_enabled[i] = en;
      }
      if (v & 0x10) { a->in_ports[0] = 0; a->in_ports[1] = 0; }
      if (v & 0x20) { a->in_ports[2] = 0; a->in_ports[3] = 0; }
      a->ipl_enabled = v & 0x80;
      a->control = v;
      break;
    case 0xF2: a->dsp_addr = v; break;
    case 0xF3: if (a->dsp_addr < 0x80) dsp_write(a->dsp, a->dsp_addr, v); break;
    case 0xF4: case 0xF5: case 0xF6: case 0xF7: a->out_ports[addr - 0xF4] = v; break;
    case 0xFA: case 0xFB: case 0xFC: a->timer_target[addr - 0xFA] = v; break;
    default: break;
    }
  }
  a->ram[addr] = v;   /* writes always reach RAM, even under the IPL area */
}

/* ---- timers / DSP clock ---- */
static void tick_timer(Apu *a, int i) {
  if (!a->timer_enabled[i]) return;
  a->timer_div[i]++;
  if (a->timer_div[i] == a->timer_target[i]) {   /* target 0 means 256: wraps at 8 bits */
    a->timer_div[i] = 0;
    a->timer_out[i] = (a->timer_out[i] + 1) & 0x0F;
  }
}

static void apu_clock(Snes *s, int cycles) {
  Apu *a = A_;
  for (int c = 0; c < cycles; c++) {
    a->cycles++;
    if ((a->cycles & 15) == 0) {
      tick_timer(a, 2);
      if ((a->cycles & 127) == 0) { tick_timer(a, 0); tick_timer(a, 1); }
    }
    if ((a->cycles & 31) == 0) {
      int16_t l, r;
      dsp_sample(a->dsp, a->ram, &l, &r);
      audio_push(s, l, r);
    }
  }
}

/* ---- IPL protocol (see top of file) ---- */
#define IPL_STATE   (A_->ipl_state)
#define IPL_INDEX   (A_->ipl_index)
#define IPL_ADDR    (A_->ipl_addr)

/* Each state returns the SPC700 cycles it takes, matching the real boot loop's
 * cost (polls, the delay between seeing data and acknowledging it, the RAM
 * clear), so uploads take as long as on hardware: the game's boot timing
 * depends on it. Visible port writes happen at the start of a state, so states
 * that model "work before the write" are split in two. */
static int ipl_step(Snes *s) {
  Apu *a = A_;
  switch (IPL_STATE) {
  case IPL_BOOT:                  /* clear $01-$EF: ~10 cycles per byte */
    for (int i = 0x01; i <= 0xEF; i++) a->ram[i] = 0;
    a->sp = 0xEF;
    a->a = 0; a->x = 0;
    IPL_STATE = IPL_BOOT_PORTS;
    return 2400;
  case IPL_BOOT_PORTS:
    a->out_ports[0] = 0xAA;
    a->out_ports[1] = 0xBB;
    IPL_STATE = IPL_WAIT_KICK;
    return 10;
  case IPL_WAIT_KICK:             /* poll port 0 for $CC: 9 cycles per poll */
    if (a->in_ports[0] == 0xCC) IPL_STATE = IPL_BLOCK_PRE;
    return 9;
  case IPL_BLOCK_PRE:             /* read address/command before acknowledging */
    IPL_STATE = IPL_BLOCK;
    return 19;
  case IPL_BLOCK: {
    IPL_ADDR = a->in_ports[2] | (a->in_ports[3] << 8);
    a->ram[0x00] = IPL_ADDR & 0xFF;
    a->ram[0x01] = IPL_ADDR >> 8;
    uint8_t idx = a->in_ports[0], cmd = a->in_ports[1];
    a->out_ports[0] = idx;
    if (cmd == 0) {
      /* jump: registers as the IPL leaves them */
      a->a = idx; a->y = 0; a->x = 0;
      a->pc = (uint16_t)IPL_ADDR;
      IPL_STATE = IPL_BOOT;
      return 14;
    }
    IPL_STATE = IPL_WAIT_ZERO;
    return 8;
  }
  case IPL_WAIT_ZERO:             /* wait for index 0: 7 cycles per poll */
    if (a->in_ports[0] == 0) { IPL_INDEX = 0; IPL_STATE = IPL_DATA; }
    return 7;
  case IPL_DATA: {                /* poll for the next index: 11 cycles per poll */
    uint8_t idx = IPL_INDEX, port = a->in_ports[0];
    if (port == idx) { IPL_STATE = IPL_DATA_ACK; return 8; }
    if ((int8_t)(idx - port) < 0) { IPL_STATE = IPL_BLOCK_PRE; return 11; }  /* next block */
    return 11;
  }
  case IPL_DATA_ACK: {            /* acknowledge, store, advance: 17 cycles */
    uint8_t idx = IPL_INDEX;
    a->out_ports[0] = idx;
    a->ram[(uint16_t)(IPL_ADDR + idx)] = a->in_ports[1];
    idx++;
    if (idx == 0) IPL_ADDR += 0x100;
    IPL_INDEX = idx;
    IPL_STATE = IPL_DATA;
    return 17;
  }
  }
  return 4;
}

/* ---- SPC700 instruction helpers ---- */
static inline uint8_t fetch(Snes *s) { return spc_read(s, A_->pc++); }
static inline uint16_t fetchw(Snes *s) { uint16_t lo = fetch(s); return lo | (fetch(s) << 8); }
static inline uint16_t dp(Snes *s, uint8_t off) { return ((A_->psw & PSW_P) ? 0x100 : 0) | off; }
static inline uint8_t rd_dp(Snes *s, uint8_t off) { return spc_read(s, dp(s, off)); }
static inline void wr_dp(Snes *s, uint8_t off, uint8_t v) { spc_write(s, dp(s, off), v); }
static inline uint16_t rd_dpw(Snes *s, uint8_t off) {
  return rd_dp(s, off) | (rd_dp(s, (uint8_t)(off + 1)) << 8);
}
static inline void wr_dpw(Snes *s, uint8_t off, uint16_t v) {
  wr_dp(s, off, v & 0xFF); wr_dp(s, (uint8_t)(off + 1), v >> 8);
}
static inline void push(Snes *s, uint8_t v) { spc_write(s, 0x100 | A_->sp, v); A_->sp--; }
static inline uint8_t pop(Snes *s) { A_->sp++; return spc_read(s, 0x100 | A_->sp); }

static inline void setf(Snes *s, uint8_t f, bool on) { if (on) A_->psw |= f; else A_->psw &= ~f; }
static inline uint8_t nz(Snes *s, uint8_t v) { setf(s, PSW_N, v & 0x80); setf(s, PSW_Z, v == 0); return v; }

static uint8_t adc(Snes *s, uint8_t x, uint8_t y) {
  int r = x + y + (A_->psw & PSW_C);
  setf(s, PSW_V, ~(x ^ y) & (x ^ r) & 0x80);
  setf(s, PSW_H, (x ^ y ^ r) & 0x10);
  setf(s, PSW_C, r > 0xFF);
  return nz(s, (uint8_t)r);
}
static uint8_t sbc(Snes *s, uint8_t x, uint8_t y) { return adc(s, x, ~y); }
static void cmp(Snes *s, uint8_t x, uint8_t y) {
  int r = x - y;
  setf(s, PSW_C, r >= 0);
  nz(s, (uint8_t)r);
}

/* addressing for the regular ALU columns (x4..x8 and x9) */
static uint16_t ea_col(Snes *s, int col) {
  switch (col) {
  case 0x4: return dp(s, fetch(s));                                   /* d */
  case 0x5: return fetchw(s);                                          /* !a */
  case 0x6: return dp(s, A_->x);                                       /* (X) */
  case 0x7: { uint8_t d = fetch(s); return rd_dpw(s, (uint8_t)(d + A_->x)); }  /* [d+X] */
  case 0x14: return dp(s, (uint8_t)(fetch(s) + A_->x));               /* d+X */
  case 0x15: return (uint16_t)(fetchw(s) + A_->x);                    /* !a+X */
  case 0x16: return (uint16_t)(fetchw(s) + A_->y);                    /* !a+Y */
  case 0x17: { uint8_t d = fetch(s); return (uint16_t)(rd_dpw(s, d) + A_->y); } /* [d]+Y */
  }
  return 0;
}

static uint8_t alu(Snes *s, int op, uint8_t x, uint8_t y) {
  switch (op) {
  case 0: return nz(s, x | y);
  case 1: return nz(s, x & y);
  case 2: return nz(s, x ^ y);
  case 3: cmp(s, x, y); return x;
  case 4: return adc(s, x, y);
  case 5: return sbc(s, x, y);
  }
  return x;
}

static uint8_t shift(Snes *s, int op, uint8_t v) {
  uint8_t c = A_->psw & PSW_C;
  switch (op) {
  case 0: setf(s, PSW_C, v & 0x80); v <<= 1; break;                       /* ASL */
  case 1: setf(s, PSW_C, v & 0x80); v = (v << 1) | c; break;               /* ROL */
  case 2: setf(s, PSW_C, v & 1); v >>= 1; break;                           /* LSR */
  case 3: setf(s, PSW_C, v & 1); v = (v >> 1) | (c ? 0x80 : 0); break;     /* ROR */
  case 4: v--; break;                                                      /* DEC */
  case 5: v++; break;                                                      /* INC */
  }
  return nz(s, v);
}

static int branch_rel(Snes *s, bool cond) {
  int8_t r = (int8_t)fetch(s);
  if (cond) { A_->pc += r; return 2; }
  return 0;
}

static int spc_step(Snes *s) {
  Apu *a = A_;
  if (a->ipl_enabled && a->pc >= 0xFFC0) return ipl_step(s);
  if (a->stopped) return 2;

  uint8_t op = fetch(s);
  int cyc = cycle_table[op];
  uint8_t lo = op & 0x0F, hi = op >> 4;

  /* ---- regular ALU block: OR AND EOR CMP ADC SBC on A (rows 0-B, cols 4-9) ---- */
  if (lo >= 4 && lo <= 9 && hi <= 0xB) {
    int aop = hi >> 1;   /* 0 OR, 1 AND, 2 EOR, 3 CMP, 4 ADC, 5 SBC */
    bool odd = hi & 1;
    if (lo <= 7 || (lo == 8 && !odd)) {
      uint16_t ea; uint8_t v;
      if (lo == 8) v = fetch(s);
      else { ea = ea_col(s, odd ? (0x10 | lo) : lo); v = spc_read(s, ea); }
      a->a = alu(s, aop, a->a, v);
      return cyc;
    }
    if (lo == 8 && odd) {            /* op d,#imm */
      uint8_t imm = fetch(s), d = fetch(s);
      uint8_t r = alu(s, aop, rd_dp(s, d), imm);
      if (aop != 3) wr_dp(s, d, r);
      return cyc;
    }
    if (lo == 9 && !odd) {           /* op dd,ds */
      uint8_t src = fetch(s), dst = fetch(s);
      uint8_t r = alu(s, aop, rd_dp(s, dst), rd_dp(s, src));
      if (aop != 3) wr_dp(s, dst, r);
      return cyc;
    }
    if (lo == 9 && odd) {            /* op (X),(Y) */
      uint8_t r = alu(s, aop, rd_dp(s, a->x), rd_dp(s, a->y));
      if (aop != 3) wr_dp(s, a->x, r);
      return cyc;
    }
  }

  /* ---- columns shared by all rows ---- */
  if (lo == 0x1) {                   /* TCALL n */
    push(s, a->pc >> 8); push(s, a->pc & 0xFF);
    uint16_t v = 0xFFDE - 2 * hi;
    a->pc = spc_read(s, v) | (spc_read(s, v + 1) << 8);
    return cyc;
  }
  if (lo == 0x2) {                   /* SET1 / CLR1 d.bit */
    uint8_t d = fetch(s), bit = 1 << (hi >> 1);
    uint8_t v = rd_dp(s, d);
    wr_dp(s, d, (hi & 1) ? (v & ~bit) : (v | bit));
    return cyc;
  }
  if (lo == 0x3) {                   /* BBS / BBC d.bit,rel */
    uint8_t d = fetch(s), bit = 1 << (hi >> 1);
    bool set = rd_dp(s, d) & bit;
    return cyc + branch_rel(s, (hi & 1) ? !set : set);
  }

  switch (op) {
  case 0x00: break;                                                       /* NOP */
  case 0xEF: case 0xFF: a->stopped = true; break;                        /* SLEEP / STOP */

  /* branches */
  case 0x10: cyc += branch_rel(s, !(a->psw & PSW_N)); break;
  case 0x30: cyc += branch_rel(s, a->psw & PSW_N); break;
  case 0x50: cyc += branch_rel(s, !(a->psw & PSW_V)); break;
  case 0x70: cyc += branch_rel(s, a->psw & PSW_V); break;
  case 0x90: cyc += branch_rel(s, !(a->psw & PSW_C)); break;
  case 0xB0: cyc += branch_rel(s, a->psw & PSW_C); break;
  case 0xD0: cyc += branch_rel(s, !(a->psw & PSW_Z)); break;
  case 0xF0: cyc += branch_rel(s, a->psw & PSW_Z); break;
  case 0x2F: cyc += branch_rel(s, true); break;                          /* BRA */
  case 0x2E: { uint8_t d = fetch(s); cyc += branch_rel(s, a->a != rd_dp(s, d)); break; }  /* CBNE d */
  case 0xDE: { uint8_t d = fetch(s); cyc += branch_rel(s, a->a != rd_dp(s, (uint8_t)(d + a->x))); break; }
  case 0x6E: { uint8_t d = fetch(s); uint8_t v = rd_dp(s, d) - 1; wr_dp(s, d, v); cyc += branch_rel(s, v != 0); break; } /* DBNZ d */
  case 0xFE: a->y--; cyc += branch_rel(s, a->y != 0); break;             /* DBNZ Y */

  /* flags */
  case 0x20: a->psw &= ~PSW_P; break;
  case 0x40: a->psw |= PSW_P; break;
  case 0x60: a->psw &= ~PSW_C; break;
  case 0x80: a->psw |= PSW_C; break;
  case 0xA0: a->psw |= PSW_I; break;
  case 0xC0: a->psw &= ~PSW_I; break;
  case 0xE0: a->psw &= ~(PSW_V | PSW_H); break;
  case 0xED: a->psw ^= PSW_C; break;

  /* shifts / inc / dec on memory and registers */
  case 0x0B: case 0x2B: case 0x4B: case 0x6B: case 0x8B: case 0xAB: {     /* op d */
    static const int map[] = {0, 1, 2, 3, 4, 5};
    uint8_t d = fetch(s);
    wr_dp(s, d, shift(s, map[hi >> 1], rd_dp(s, d)));
    break;
  }
  case 0x1B: case 0x3B: case 0x5B: case 0x7B: case 0x9B: case 0xBB: {     /* op d+X */
    uint8_t d = (uint8_t)(fetch(s) + a->x);
    wr_dp(s, d, shift(s, hi >> 1, rd_dp(s, d)));
    break;
  }
  case 0x0C: case 0x2C: case 0x4C: case 0x6C: case 0x8C: case 0xAC: {     /* op !a */
    uint16_t ad = fetchw(s);
    spc_write(s, ad, shift(s, hi >> 1, spc_read(s, ad)));
    break;
  }
  case 0x1C: a->a = shift(s, 0, a->a); break;
  case 0x3C: a->a = shift(s, 1, a->a); break;
  case 0x5C: a->a = shift(s, 2, a->a); break;
  case 0x7C: a->a = shift(s, 3, a->a); break;
  case 0x9C: a->a = shift(s, 4, a->a); break;
  case 0xBC: a->a = shift(s, 5, a->a); break;
  case 0x1D: a->x = nz(s, a->x - 1); break;
  case 0x3D: a->x = nz(s, a->x + 1); break;
  case 0xDC: a->y = nz(s, a->y - 1); break;
  case 0xFC: a->y = nz(s, a->y + 1); break;

  /* compares on X / Y */
  case 0x1E: cmp(s, a->x, spc_read(s, fetchw(s))); break;
  case 0x3E: cmp(s, a->x, rd_dp(s, fetch(s))); break;
  case 0xC8: cmp(s, a->x, fetch(s)); break;
  case 0x5E: cmp(s, a->y, spc_read(s, fetchw(s))); break;
  case 0x7E: cmp(s, a->y, rd_dp(s, fetch(s))); break;
  case 0xAD: cmp(s, a->y, fetch(s)); break;

  /* 16-bit */
  case 0x1A: case 0x3A: {                                                 /* DECW / INCW d */
    uint8_t d = fetch(s);
    uint16_t v = rd_dpw(s, d) + (op == 0x3A ? 1 : -1);
    wr_dpw(s, d, v);
    setf(s, PSW_N, v & 0x8000); setf(s, PSW_Z, v == 0);
    break;
  }
  case 0x5A: {                                                            /* CMPW YA,d */
    uint16_t ya = (a->y << 8) | a->a, v = rd_dpw(s, fetch(s));
    int r = ya - v;
    setf(s, PSW_C, r >= 0); setf(s, PSW_N, r & 0x8000); setf(s, PSW_Z, (r & 0xFFFF) == 0);
    break;
  }
  case 0x7A: case 0x9A: {                                                 /* ADDW / SUBW YA,d */
    uint16_t ya = (a->y << 8) | a->a, v = rd_dpw(s, fetch(s));
    if (op == 0x9A) v = ~v;
    int c = (op == 0x9A) ? 1 : 0;
    int r = ya + v + c;
    setf(s, PSW_C, r > 0xFFFF);
    setf(s, PSW_V, ~(ya ^ v) & (ya ^ r) & 0x8000);
    setf(s, PSW_H, (ya ^ v ^ r) & 0x1000);
    setf(s, PSW_N, r & 0x8000); setf(s, PSW_Z, (r & 0xFFFF) == 0);
    a->a = r & 0xFF; a->y = (r >> 8) & 0xFF;
    break;
  }
  case 0xBA: {                                                            /* MOVW YA,d */
    uint16_t v = rd_dpw(s, fetch(s));
    a->a = v & 0xFF; a->y = v >> 8;
    setf(s, PSW_N, v & 0x8000); setf(s, PSW_Z, v == 0);
    break;
  }
  case 0xDA: wr_dpw(s, fetch(s), (a->y << 8) | a->a); break;            /* MOVW d,YA */
  case 0xCF: {                                                            /* MUL YA */
    uint16_t r = a->y * a->a;
    a->a = r & 0xFF; a->y = r >> 8;
    nz(s, a->y);
    break;
  }
  case 0x9E: {                                                            /* DIV YA,X */
    uint16_t ya = (a->y << 8) | a->a;
    setf(s, PSW_H, (a->x & 0x0F) <= (a->y & 0x0F));
    setf(s, PSW_V, a->y >= a->x);
    if (a->y < (a->x << 1)) {
      a->a = ya / a->x; a->y = ya % a->x;
    } else {
      a->a = 255 - (ya - (a->x << 9)) / (256 - a->x);
      a->y = a->x + (ya - (a->x << 9)) % (256 - a->x);
    }
    nz(s, a->a);
    break;
  }
  case 0xDF:                                                              /* DAA */
    if ((a->psw & PSW_C) || a->a > 0x99) { a->a += 0x60; a->psw |= PSW_C; }
    if ((a->psw & PSW_H) || (a->a & 0x0F) > 9) a->a += 6;
    nz(s, a->a);
    break;
  case 0xBE:                                                              /* DAS */
    if (!(a->psw & PSW_C) || a->a > 0x99) { a->a -= 0x60; a->psw &= ~PSW_C; }
    if (!(a->psw & PSW_H) || (a->a & 0x0F) > 9) a->a -= 6;
    nz(s, a->a);
    break;
  case 0x9F: a->a = nz(s, (a->a >> 4) | (a->a << 4)); break;            /* XCN */

  /* bit operations on m.b */
  case 0x0A: case 0x2A: case 0x4A: case 0x6A: case 0x8A: case 0xAA:
  case 0xCA: case 0xEA: {
    uint16_t w = fetchw(s), ad = w & 0x1FFF;
    uint8_t bit = 1 << (w >> 13);
    bool m = spc_read(s, ad) & bit, c = a->psw & PSW_C;
    switch (op) {
    case 0x0A: setf(s, PSW_C, c || m); break;          /* OR1 C,m.b */
    case 0x2A: setf(s, PSW_C, c || !m); break;         /* OR1 C,/m.b */
    case 0x4A: setf(s, PSW_C, c && m); break;          /* AND1 C,m.b */
    case 0x6A: setf(s, PSW_C, c && !m); break;         /* AND1 C,/m.b */
    case 0x8A: setf(s, PSW_C, c != m); break;          /* EOR1 C,m.b */
    case 0xAA: setf(s, PSW_C, m); break;               /* MOV1 C,m.b */
    case 0xCA: {                                       /* MOV1 m.b,C */
      uint8_t v = spc_read(s, ad);
      spc_write(s, ad, c ? (v | bit) : (v & ~bit));
      break;
    }
    case 0xEA: spc_write(s, ad, spc_read(s, ad) ^ bit); break;  /* NOT1 m.b */
    }
    break;
  }
  case 0x0E: case 0x4E: {                                                 /* TSET1 / TCLR1 !a */
    uint16_t ad = fetchw(s);
    uint8_t v = spc_read(s, ad);
    nz(s, a->a - v);
    spc_write(s, ad, op == 0x0E ? (v | a->a) : (v & ~a->a));
    break;
  }

  /* stack, calls */
  case 0x0D: push(s, a->psw); break;
  case 0x2D: push(s, a->a); break;
  case 0x4D: push(s, a->x); break;
  case 0x6D: push(s, a->y); break;
  case 0x8E: a->psw = pop(s); break;
  case 0xAE: a->a = pop(s); break;
  case 0xCE: a->x = pop(s); break;
  case 0xEE: a->y = pop(s); break;
  case 0x3F: { uint16_t t = fetchw(s); push(s, a->pc >> 8); push(s, a->pc & 0xFF); a->pc = t; break; } /* CALL */
  case 0x4F: { uint8_t u = fetch(s); push(s, a->pc >> 8); push(s, a->pc & 0xFF); a->pc = 0xFF00 | u; break; } /* PCALL */
  case 0x6F: { uint16_t l = pop(s); a->pc = l | (pop(s) << 8); break; }                       /* RET */
  case 0x7F: { a->psw = pop(s); uint16_t l = pop(s); a->pc = l | (pop(s) << 8); break; }     /* RETI */
  case 0x0F:                                                                                 /* BRK */
    push(s, a->pc >> 8); push(s, a->pc & 0xFF); push(s, a->psw);
    a->psw = (a->psw | PSW_B) & ~PSW_I;
    a->pc = spc_read(s, 0xFFDE) | (spc_read(s, 0xFFDF) << 8);
    break;
  case 0x5F: a->pc = fetchw(s); break;                                                      /* JMP !a */
  case 0x1F: { uint16_t ad = fetchw(s) + a->x;                                              /* JMP [!a+X] */
    a->pc = spc_read(s, ad) | (spc_read(s, (uint16_t)(ad + 1)) << 8); break; }

  /* moves */
  case 0x5D: a->x = nz(s, a->a); break;            /* MOV X,A */
  case 0x7D: a->a = nz(s, a->x); break;            /* MOV A,X */
  case 0xDD: a->a = nz(s, a->y); break;            /* MOV A,Y */
  case 0xFD: a->y = nz(s, a->a); break;            /* MOV Y,A */
  case 0x9D: a->x = nz(s, a->sp); break;           /* MOV X,SP */
  case 0xBD: a->sp = a->x; break;                  /* MOV SP,X */
  case 0x8D: a->y = nz(s, fetch(s)); break;        /* MOV Y,#i */
  case 0xCD: a->x = nz(s, fetch(s)); break;        /* MOV X,#i */
  case 0xE8: a->a = nz(s, fetch(s)); break;        /* MOV A,#i */
  case 0x8F: { uint8_t imm = fetch(s), d = fetch(s); wr_dp(s, d, imm); break; }   /* MOV d,#i */
  case 0xFA: { uint8_t src = fetch(s), dst = fetch(s); wr_dp(s, dst, rd_dp(s, src)); break; } /* MOV dd,ds */
  case 0xAF: wr_dp(s, a->x, a->a); a->x++; break;                                   /* MOV (X)+,A */
  case 0xBF: a->a = nz(s, rd_dp(s, a->x)); a->x++; break;                           /* MOV A,(X)+ */
  /* MOV A,<mem> */
  case 0xE4: case 0xE5: case 0xE6: case 0xE7: case 0xF4: case 0xF5: case 0xF6: case 0xF7:
    a->a = nz(s, spc_read(s, ea_col(s, (hi == 0xF ? 0x10 : 0) | lo)));
    break;
  /* MOV <mem>,A */
  case 0xC4: case 0xC5: case 0xC6: case 0xC7: case 0xD4: case 0xD5: case 0xD6: case 0xD7:
    spc_write(s, ea_col(s, (hi == 0xD ? 0x10 : 0) | lo), a->a);
    break;
  case 0xE9: a->x = nz(s, spc_read(s, fetchw(s))); break;                        /* MOV X,!a */
  case 0xF8: a->x = nz(s, rd_dp(s, fetch(s))); break;                            /* MOV X,d */
  case 0xF9: a->x = nz(s, rd_dp(s, (uint8_t)(fetch(s) + a->y))); break;          /* MOV X,d+Y */
  case 0xEB: a->y = nz(s, rd_dp(s, fetch(s))); break;                            /* MOV Y,d */
  case 0xEC: a->y = nz(s, spc_read(s, fetchw(s))); break;                        /* MOV Y,!a */
  case 0xFB: a->y = nz(s, rd_dp(s, (uint8_t)(fetch(s) + a->x))); break;          /* MOV Y,d+X */
  case 0xC9: spc_write(s, fetchw(s), a->x); break;                               /* MOV !a,X */
  case 0xD8: wr_dp(s, fetch(s), a->x); break;                                    /* MOV d,X */
  case 0xD9: wr_dp(s, (uint8_t)(fetch(s) + a->y), a->x); break;                  /* MOV d+Y,X */
  case 0xCB: wr_dp(s, fetch(s), a->y); break;                                    /* MOV d,Y */
  case 0xCC: spc_write(s, fetchw(s), a->y); break;                               /* MOV !a,Y */
  case 0xDB: wr_dp(s, (uint8_t)(fetch(s) + a->x), a->y); break;                  /* MOV d+X,Y */
  default: break;
  }
  return cyc;
}

/* ---- clocking ---- */

bool apu_is_decoupled(Snes *s) { return s->apu_decoupled && s->apu_coupled_frames == 0; }

void apu_run_until(Snes *s, uint64_t master) {
  if (apu_is_decoupled(s)) return;        /* driven by real time instead */
  if (master <= s->apu_master) return;
  uint64_t target = s->apu_base_cycles + (master - s->apu_base_master) * APU_NUM / MASTER_HZ;
  while (A_->cycles < target) apu_clock(s, spc_step(s));
  s->apu_master = master;
}

#define QUEUE_LEN (sizeof s->apu_queue / sizeof s->apu_queue[0])
enum { WRITE_GAP = 16, BATCH_GAP = 2048 };  /* SPC700 cycles: ~16 us / ~2 ms */

static void deliver_queued(Snes *s, bool all) {
  while (s->apu_q_head != s->apu_q_tail) {
    uint32_t i = s->apu_q_head % QUEUE_LEN;
    if (!all && A_->cycles < s->apu_next_write) return;
    A_->in_ports[s->apu_queue[i].port] = s->apu_queue[i].value;
    s->apu_q_head++;
    uint32_t n = s->apu_q_head % QUEUE_LEN;
    bool next_batch = s->apu_q_head != s->apu_q_tail && s->apu_queue[n].batch_start;
    s->apu_next_write = A_->cycles + (next_batch ? BATCH_GAP : WRITE_GAP);
  }
}

/* Locks the APU to the CPU clock again (from now), delivering queued writes. */
void apu_recouple(Snes *s) {
  deliver_queued(s, true);
  s->apu_base_master = s->master;
  s->apu_base_cycles = A_->cycles;
  s->apu_master = s->master;
}

/* Runs the APU for a number of its own cycles (decoupled mode). */
void apu_run_cycles(Snes *s, uint64_t cycles) {
  uint64_t end = A_->cycles + cycles;
  while (A_->cycles < end) {
    deliver_queued(s, false);
    apu_clock(s, spc_step(s));
  }
}

uint8_t apu_cpu_read(Snes *s, uint8_t port) {
  if (apu_is_decoupled(s)) apu_recouple(s);
  if (s->apu_decoupled) s->apu_coupled_frames = 2;   /* the game is talking to the APU */
  apu_run_until(s, s->master);
  return A_->out_ports[port & 3];
}

void apu_cpu_write(Snes *s, uint8_t port, uint8_t v) {
  if (apu_is_decoupled(s)) {
    if (s->apu_q_tail - s->apu_q_head >= QUEUE_LEN) s->apu_q_head++;   /* overflow: drop oldest */
    uint32_t i = s->apu_q_tail % QUEUE_LEN;
    s->apu_queue[i].port = port & 3;
    s->apu_queue[i].value = v;
    s->apu_queue[i].batch_start = s->apu_new_batch;
    s->apu_new_batch = false;
    s->apu_q_tail++;
    return;
  }
  apu_run_until(s, s->master);
  A_->in_ports[port & 3] = v;
}
