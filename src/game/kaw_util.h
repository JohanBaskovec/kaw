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
static inline uint16_t rd_long(Regs *r, uint32_t a, uint16_t idx) { return nat_r16(r->s, (a + idx) & 0xFFFFFF); }

/* jsr addr into original code with the mirrored registers (N/Z from A, as
 * after a load; C and V as currently in P), then mirror what it leaves. */
static inline void call_near(Regs *r, uint16_t addr) {
  r->s->cpu.a = r->a; r->s->cpu.x = r->x; r->s->cpu.y = r->y;
  nat_nz16(r->s, r->a);
  nat_call_near(r->s, addr);
  r->a = r->s->cpu.a; r->x = r->s->cpu.x; r->y = r->s->cpu.y;
}
static inline bool carry(Regs *r) { return r->s->cpu.p & FLAG_C; }

#endif
