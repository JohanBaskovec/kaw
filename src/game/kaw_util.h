/*
 * Helpers shared by the translated game code: setting A, X and the flags as
 * the original's instructions leave them (for natives whose exit state is
 * live), DB-relative memory, the random number.
 */
#ifndef KAW_UTIL_H
#define KAW_UTIL_H
#include "kaw_game.h"

/* combat.c: runs a translated collision pair handler (see collide.c) */
bool kaw_pair_run(Snes *s, uint16_t h);

/* For clean C (no register mirror) that must still leave A and the flags
 * as the original: A = v with N/Z from it (lda); sbc / adc with the carry
 * as it is (N, V, Z, C); cmp's flags (N, Z, C) */
static inline uint16_t a_set(Snes *s, uint16_t v) { s->cpu.a = v; nat_nz16(s, v); return v; }
static inline uint16_t x_set(Snes *s, uint16_t v) { s->cpu.x = v; nat_nz16(s, v); return v; }   /* ldx / tax */
static inline uint16_t sbc_carry(Snes *s, uint16_t a, uint16_t b) { return nat_adc16(s, a, (uint16_t)~b, s->cpu.p & FLAG_C); }
static inline uint16_t adc_carry(Snes *s, uint16_t a, uint16_t b) { return nat_adc16(s, a, b, s->cpu.p & FLAG_C); }
static inline void cmp_flags(Snes *s, uint16_t a, uint16_t b) { nat_setp(s, FLAG_C, a >= b); nat_nz16(s, (uint16_t)(a - b)); }
/* DB-relative words (abs addressing: lda $0114 ...) */
/* abs,x / abs,y through DB (the index may carry into the next bank) */
static inline uint32_t db_at(Snes *s, uint16_t a, uint16_t idx) { return (((uint32_t)s->cpu.db << 16) + a + idx) & 0xFFFFFF; }
static inline uint16_t dbx_get(Snes *s, uint16_t a, uint16_t idx) { return nat_r16(s, db_at(s, a, idx)); }
static inline void dbx_set(Snes *s, uint16_t a, uint16_t idx, uint16_t v) { nat_w16(s, db_at(s, a, idx), v); }
static inline uint16_t db_get(Snes *s, uint16_t a) { return nat_r16(s, ((uint32_t)s->cpu.db << 16) | a); }
static inline void db_set(Snes *s, uint16_t a, uint16_t v) { nat_w16(s, ((uint32_t)s->cpu.db << 16) | a, v); }
/* 0E:9379 (keeps X and Y): a new random number in A (its adc takes the
 * carry from its own index test, so the caller's carry doesn't matter) */
static inline uint16_t random16(Snes *s) { nat_call_near(s, CODE_RANDOM & 0xFFFF); return s->cpu.a; }

#endif
