/*
 * API for native (translated) game code. Translated functions keep the game's
 * state in emulated memory and registers, exactly where the original code keeps
 * it, so native and interpreted code can call each other freely.
 *
 * Memory helpers go through the bus without charging time, with all side
 * effects (hardware registers, the WRAM port, ...). ROM/WRAM fast paths are
 * fine for reading data the original reads.
 */
#ifndef KAW_SNES_NATIVE_H
#define KAW_SNES_NATIVE_H
#include "snes_internal.h"

static inline Cpu *nat_cpu(Snes *s) { return &s->cpu; }
/* memory as the CPU sees it (no timing); the data bus keeps the value, as
 * on the console (open bus reads, e.g. a DMA from unmapped memory, return
 * it) */
static inline uint8_t nat_r8(Snes *s, uint32_t a) { return s->mdr = bus_read_a(s, a & 0xFFFFFF, true); }
static inline void nat_w8(Snes *s, uint32_t a, uint8_t v) { s->mdr = v; bus_write_a(s, a & 0xFFFFFF, v); }
/* 16-bit, little endian, address +1 within the 24-bit space */
static inline uint16_t nat_r16(Snes *s, uint32_t a) { return nat_r8(s, a) | (nat_r8(s, a + 1) << 8); }
static inline void nat_w16(Snes *s, uint32_t a, uint16_t v) { nat_w8(s, a, v & 0xFF); nat_w8(s, a + 1, v >> 8); }
/* WRAM: bank 7E/7F offset 0x00000-0x1FFFF (bank 00-3F $0000-$1FFF mirrors 7E:0000) */
static inline uint8_t *nat_wram(Snes *s) { return s->wram; }
static inline uint16_t nat_wram16(Snes *s, uint32_t off) { return s->wram[off & 0x1FFFF] | (s->wram[(off + 1) & 0x1FFFF] << 8); }
static inline void nat_set_wram16(Snes *s, uint32_t off, uint16_t v) { s->wram[off & 0x1FFFF] = v & 0xFF; s->wram[(off + 1) & 0x1FFFF] = v >> 8; }
/* direct page (bank 0, D-relative) */
static inline uint16_t nat_dp16(Snes *s, uint8_t off) { return nat_r16(s, (uint16_t)(s->cpu.d + off)); }
static inline void nat_set_dp16(Snes *s, uint8_t off, uint16_t v) {
  nat_w8(s, (uint16_t)(s->cpu.d + off), v & 0xFF); nat_w8(s, (uint16_t)(s->cpu.d + off + 1), v >> 8);
}
/* ROM byte at a 24-bit address (no side effects) */
static inline uint8_t nat_rom8(Snes *s, uint32_t a) { return bus_read_a(s, a & 0xFFFFFF, false); }

/* Returns like RTL / RTS: pops the return address the call pushed. */
static inline void nat_rtl(Snes *s) {
  Cpu *c = &s->cpu;
  c->s++; uint16_t lo = nat_r8(s, c->s);
  c->s++; uint16_t hi = nat_r8(s, c->s);
  c->s++; c->pb = nat_r8(s, c->s);
  c->pc = (uint16_t)((lo | (hi << 8)) + 1);
}
static inline void nat_rts(Snes *s) {
  Cpu *c = &s->cpu;
  c->s++; uint16_t lo = nat_r8(s, c->s);
  c->s++; uint16_t hi = nat_r8(s, c->s);
  c->pc = (uint16_t)((lo | (hi << 8)) + 1);
}
/* Calls an original routine (JSL to a 24-bit address / JSR within the current
 * bank) from native code; returns when it does. Registers and flags are
 * whatever the routine leaves, as after a real call. Translated callees are
 * run natively when native mode is on. */
void nat_call_long(Snes *s, uint32_t addr);
void nat_call_near(Snes *s, uint16_t addr);
/* Runs original code from the current PC until it reaches pb:pc. */
void nat_run_until(Snes *s, uint8_t pb, uint16_t pc);
/* Runs the exec hooks registered at addr (snes_set_exec_hook), for native
 * code that replaces the instruction they watch, at the same point. */
void nat_exec_hooks(Snes *s, uint32_t addr);
/* Pushes / pulls one byte on the 65816 stack (native mode). */
static inline void nat_push8(Snes *s, uint8_t v) { bus_write_a(s, s->cpu.s, v); s->cpu.s--; if (s->cpu.s < s->sp_low) s->sp_low = s->cpu.s; }
static inline uint8_t nat_pull8(Snes *s) { s->cpu.s++; return bus_read_a(s, s->cpu.s, false); }

/* Charges CPU time (master cycles) for work done natively, optional. */
static inline void nat_charge(Snes *s, uint32_t master_cycles) { bus_advance(s, master_cycles); }

/* P flag helpers */
static inline void nat_setp(Snes *s, uint8_t flag, bool on) { if (on) s->cpu.p |= flag; else s->cpu.p &= ~flag; }
static inline void nat_nz16(Snes *s, uint16_t v) { nat_setp(s, FLAG_Z, v == 0); nat_setp(s, FLAG_N, v & 0x8000); }
static inline void nat_nz8(Snes *s, uint8_t v) { nat_setp(s, FLAG_Z, v == 0); nat_setp(s, FLAG_N, v & 0x80); }

/* 16-bit ADC (binary mode) as the 65816 does it: sets N, V, Z, C. */
static inline uint16_t nat_adc16(Snes *s, uint16_t a, uint16_t b, bool carry) {
  uint32_t r = (uint32_t)a + b + carry;
  nat_setp(s, FLAG_V, ~(a ^ b) & (a ^ r) & 0x8000);
  nat_setp(s, FLAG_C, r > 0xFFFF);
  nat_nz16(s, (uint16_t)r);
  return (uint16_t)r;
}

#endif
