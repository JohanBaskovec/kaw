/*
 * Input mode (bank 04), as plain C.
 */
#include "kaw_game.h"

#define W_MOUSE_SEEN W7F(0x65FB)   /* frames the SNES Mouse signature has been seen (to 5) */

/* 04:C111 (jsl, each frame): whether the SNES Mouse drives the pointer
 * (W_POINTER_MODE = 1). Mode 2 is left alone. The mouse counts once its
 * signature (low nibble of the port = 1, dp $F6) has been seen 5 frames in a
 * row; otherwise the count and the mode go back to 0, and the mouse pointer
 * object (W $1FC2, if any) gets part list $0E8B. Leaves A, X and the flags
 * as the original. */
void kaw_input_mode(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t mode = wram_get(s, W_POINTER_MODE);
  if (mode == 2) {
    c->a = 2;
    nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);
  } else if ((dp_get(s, DP_JOY) & 0x000F) == 1) {
    uint16_t seen = wram_get(s, W_MOUSE_SEEN);
    if (seen == 5) {
      c->a = 1;
      wram_set(s, W_POINTER_MODE, 1);
      nat_setp(s, FLAG_C, true); nat_nz16(s, 1);
    } else {
      nat_setp(s, FLAG_C, seen >= 5);                    /* cmp #$0005 */
      c->a = (uint16_t)(seen + 1);
      wram_set(s, W_MOUSE_SEEN, c->a);
      nat_nz16(s, c->a);
    }
  } else {
    wram_set(s, W_MOUSE_SEEN, 0);
    uint16_t m = nat_r16(s, ((uint32_t)c->db << 16) | 0x1FC2);   /* the mouse pointer object */
    c->x = m;
    nat_setp(s, FLAG_C, m == 0xFFFF);                    /* cpx #$ffff */
    if (m != 0xFFFF) obj_set(s, m, OBJ_PARTS, 0x0E8B);
    wram_set(s, W_POINTER_MODE, 0);
    c->a = 0;
    nat_nz16(s, 0);
  }
  nat_rtl(s);
}
