/*
 * Helpers shared by the translated game code: register state of a translated
 * routine, direct page, object fields ($nn,x), DB-relative and long memory,
 * and calls to original routines that hand registers over like the real call.
 */
#ifndef KAW_UTIL_H
#define KAW_UTIL_H
#include "kaw_game.h"

typedef struct {
  Snes *s;
  uint16_t d;           /* direct page register at entry */
  uint16_t a, x, y;     /* the routine's registers, mirrored */
} Regs;

static inline Regs regs_enter(Snes *s) { Regs r = { s, s->cpu.d, s->cpu.a, s->cpu.x, s->cpu.y }; return r; }
static inline void regs_leave(Regs *r) { r->s->cpu.a = r->a; r->s->cpu.x = r->x; r->s->cpu.y = r->y; }

static inline uint16_t rd_dp(Regs *r, uint16_t off) { return nat_r16(r->s, (uint16_t)(r->d + off)); }
static inline void wr_dp(Regs *r, uint16_t off, uint16_t v) {
  nat_w8(r->s, (uint16_t)(r->d + off), v & 0xFF);
  nat_w8(r->s, (uint16_t)(r->d + off + 1), v >> 8);
}
/* $off,x with X = object pointer */
static inline uint16_t rd_f(Regs *r, uint16_t obj, uint16_t off) { return rd_dp(r, (uint16_t)(off + obj)); }
static inline void wr_f(Regs *r, uint16_t obj, uint16_t off, uint16_t v) { wr_dp(r, (uint16_t)(off + obj), v); }
/* absolute (DB-relative, read live: a called routine may change DB) */
static inline uint32_t db_addr(Regs *r, uint16_t a, uint16_t idx) { return (((uint32_t)r->s->cpu.db << 16) + a + idx) & 0xFFFFFF; }
static inline uint16_t rd_abs(Regs *r, uint16_t a, uint16_t idx) { return nat_r16(r->s, db_addr(r, a, idx)); }
static inline void wr_abs(Regs *r, uint16_t a, uint16_t idx, uint16_t v) { nat_w16(r->s, db_addr(r, a, idx), v); }
/* long, abs-long indexed */
/* lda long,x: the operand's bank byte is the last byte fetched before the
 * data, so it's what an open-bus read returns (an index past the table) */
static inline uint16_t rd_long(Regs *r, uint32_t a, uint16_t idx) {
  r->s->mdr = (uint8_t)(a >> 16);
  return nat_r16(r->s, (a + idx) & 0xFFFFFF);
}

/* jsr addr into original code with the mirrored registers (N/Z from A, as
 * after a load; C and V as currently in P), then mirror what it leaves. */
static inline void call_near(Regs *r, uint16_t addr) {
  r->s->cpu.a = r->a; r->s->cpu.x = r->x; r->s->cpu.y = r->y;
  nat_nz16(r->s, r->a);
  nat_call_near(r->s, addr);
  r->a = r->s->cpu.a; r->x = r->s->cpu.x; r->y = r->s->cpu.y;
}
static inline bool carry(Regs *r) { return r->s->cpu.p & FLAG_C; }

/* jsr / jsl into original code, flags passed on unchanged (as when the call
 * follows another instruction directly) */
static inline void jsr_keep(Regs *r, uint16_t addr) {
  r->s->cpu.a = r->a; r->s->cpu.x = r->x; r->s->cpu.y = r->y;
  nat_call_near(r->s, addr);
  r->a = r->s->cpu.a; r->x = r->s->cpu.x; r->y = r->s->cpu.y;
}
static inline void jsl_keep(Regs *r, uint32_t addr) {
  r->s->cpu.a = r->a; r->s->cpu.x = r->x; r->s->cpu.y = r->y;
  nat_call_long(r->s, addr);
  r->a = r->s->cpu.a; r->x = r->s->cpu.x; r->y = r->s->cpu.y;
}

/* 16-bit 65816 operations on the mirrored registers, setting the flags the
 * real instructions set, for translations that must leave exact flags. */
static inline bool f_z(Regs *r) { return r->s->cpu.p & FLAG_Z; }
static inline bool f_n(Regs *r) { return r->s->cpu.p & FLAG_N; }
static inline bool f_c(Regs *r) { return r->s->cpu.p & FLAG_C; }
static inline void op_clc(Regs *r) { nat_setp(r->s, FLAG_C, false); }
static inline void op_sec(Regs *r) { nat_setp(r->s, FLAG_C, true); }
static inline uint16_t op_lda(Regs *r, uint16_t v) { r->a = v; nat_nz16(r->s, v); return v; }
static inline uint16_t op_ldx(Regs *r, uint16_t v) { r->x = v; nat_nz16(r->s, v); return v; }
static inline uint16_t op_ldy(Regs *r, uint16_t v) { r->y = v; nat_nz16(r->s, v); return v; }
static inline void op_tax(Regs *r) { op_ldx(r, r->a); }
static inline void op_tay(Regs *r) { op_ldy(r, r->a); }
static inline void op_txa(Regs *r) { op_lda(r, r->x); }
static inline uint16_t op_and(Regs *r, uint16_t v) { return op_lda(r, r->a & v); }
static inline uint16_t op_ora(Regs *r, uint16_t v) { return op_lda(r, r->a | v); }
static inline uint16_t op_eor(Regs *r, uint16_t v) { return op_lda(r, r->a ^ v); }
static inline uint16_t op_adc(Regs *r, uint16_t v) { return r->a = nat_adc16(r->s, r->a, v, f_c(r)); }
static inline uint16_t op_sbc(Regs *r, uint16_t v) { return r->a = nat_adc16(r->s, r->a, (uint16_t)~v, f_c(r)); }
static inline void op_bit_imm(Regs *r, uint16_t v) { nat_setp(r->s, FLAG_Z, (r->a & v) == 0); }   /* bit #imm: Z only */
static inline uint16_t op_lsr(Regs *r) { nat_setp(r->s, FLAG_C, r->a & 1); return op_lda(r, r->a >> 1); }
static inline uint16_t op_asl(Regs *r) { nat_setp(r->s, FLAG_C, r->a & 0x8000); return op_lda(r, (uint16_t)(r->a << 1)); }
static inline void op_cmp_v(Regs *r, uint16_t reg, uint16_t v) {      /* cmp / cpx / cpy */
  nat_nz16(r->s, (uint16_t)(reg - v)); nat_setp(r->s, FLAG_C, reg >= v);
}
static inline void op_cmp(Regs *r, uint16_t v) { op_cmp_v(r, r->a, v); }
static inline void op_inc(Regs *r) { r->a = (uint16_t)(r->a + 1); nat_nz16(r->s, r->a); }   /* inc a */
static inline void op_inc_dp(Regs *r, uint16_t off) {                 /* inc $dp */
  uint16_t v = (uint16_t)(rd_dp(r, off) + 1); wr_dp(r, off, v); nat_nz16(r->s, v);
}
static inline void op_push16(Regs *r, uint16_t v) { nat_push8(r->s, v >> 8); nat_push8(r->s, v & 0xFF); }
static inline uint16_t op_pull16(Regs *r) {                           /* plx / ply / pla: sets N, Z */
  uint16_t lo = nat_pull8(r->s), v = (uint16_t)(lo | (nat_pull8(r->s) << 8));
  nat_nz16(r->s, v); return v;
}

/* combat.c: runs a translated collision pair handler (see collide.c) */
bool kaw_pair_run(Snes *s, uint16_t h);

/* For clean C (no register mirror) that must still leave A and the flags
 * as the original: A = v with N/Z from it (lda); sbc / adc with the carry
 * as it is (N, V, Z, C); cmp's flags (N, Z, C) */
static inline uint16_t a_set(Snes *s, uint16_t v) { s->cpu.a = v; nat_nz16(s, v); return v; }
static inline uint16_t sbc_carry(Snes *s, uint16_t a, uint16_t b) { return nat_adc16(s, a, (uint16_t)~b, s->cpu.p & FLAG_C); }
static inline uint16_t adc_carry(Snes *s, uint16_t a, uint16_t b) { return nat_adc16(s, a, b, s->cpu.p & FLAG_C); }
static inline void cmp_flags(Snes *s, uint16_t a, uint16_t b) { nat_setp(s, FLAG_C, a >= b); nat_nz16(s, (uint16_t)(a - b)); }
/* DB-relative words (abs addressing: lda $0114 ...) */
static inline uint16_t db_get(Snes *s, uint16_t a) { return nat_r16(s, ((uint32_t)s->cpu.db << 16) | a); }
static inline void db_set(Snes *s, uint16_t a, uint16_t v) { nat_w16(s, ((uint32_t)s->cpu.db << 16) | a, v); }
/* 0E:9379 (keeps X and Y): a new random number in A (its adc takes the
 * carry from its own index test, so the caller's carry doesn't matter) */
static inline uint16_t random16(Snes *s) { nat_call_near(s, CODE_RANDOM & 0xFFFF); return s->cpu.a; }

#endif
