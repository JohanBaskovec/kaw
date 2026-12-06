/*
 * The VBlank (NMI) handler's uploads (bank 00), as plain C.
 *
 * VBlank enters at 00:801E (save registers, DB = 0), then jumps to the
 * handler in dp $00: in a level 00:8045, which goes on to the one in dp $02
 * (00:80DB) or, every other frame, to 00:82D0. Both end at 00:802E (wait for
 * the joypad auto-read, read joypad 1 into dp $F6, count the frame in dp
 * $AA, restore registers, rti), which stays original: its wait needs
 * emulated time to pass.
 *
 * The natives here write the hardware registers in the same order as the
 * original, so the DMA transfers and their timing are the same (the core
 * charges DMA time on the write to $420B). The widescreen layer watches two
 * points (00:80E2, 00:827D); the natives run those hooks at the same points.
 * Registers at the exits are dead (00:802E and the jmp ($0090) targets load
 * before use; rti restores everything), except the M/X bits, which are left
 * as the original leaves them.
 */
#include "kaw_util.h"

static void w8(Snes *s, uint16_t a, uint8_t v) { nat_w8(s, a, v); }       /* bank 00 (DB = 0) */
static void w16(Snes *s, uint16_t a, uint16_t v) { nat_w16(s, a, v); }   /* low byte, then high */
static uint8_t dp8(Snes *s, int off) { return nat_r8(s, (uint16_t)(s->cpu.d + off)); }
static void set_dp8(Snes *s, int off, uint8_t v) { nat_w8(s, (uint16_t)(s->cpu.d + off), v); }

static void set_mx(Snes *s, bool m8, bool x8) {
  s->cpu.p = (uint8_t)((s->cpu.p & ~(FLAG_M | FLAG_X)) | (m8 ? FLAG_M : 0) | (x8 ? FLAG_X : 0));
}

/* one DMA on channel 0: mode, B-bus register, source, size, start */
static void dma0(Snes *s, uint8_t mode, uint8_t bbad, uint32_t src, uint16_t size) {
  w8(s, 0x4300, mode);
  w8(s, 0x4301, bbad);
  w16(s, 0x4302, (uint16_t)src);
  w8(s, 0x4304, (uint8_t)(src >> 16));
  w16(s, 0x4305, size);
  w8(s, 0x420B, 0x01);
}

/* 00:84B3: the HDMA table at 7F:65CF that opens BG3's window on levels $15
 * and $0B (two lines of entries: count, then dp $EA, the window's edges),
 * from the layer's vertical scroll (DB $012A): the window starts $48 lines
 * above it ($0715) and ends $A8 below ($0717). Each part longer than 127
 * lines is split in two halves (DB $0713); a $60-line part closes the first
 * one. The table ends with a 1-line entry of 0 and a 0 count. */
static void bg3_window(Snes *s) {
  uint16_t x = 0;
#define T8(off, v) nat_w8(s, (0x7F65CF + (off) + x) & 0xFFFFFF, (uint8_t)(v))
#define T16(off, v) nat_w16(s, (0x7F65CF + (off) + x) & 0xFFFFFF, (uint16_t)(v))
  uint16_t top = nat_adc16(s, db_get(s, 0x012A), (uint16_t)~0x0048, true);   /* sec ; sbc #$48 */
  db_set(s, 0x0715, top);
  uint16_t bot = nat_adc16(s, top, 0x00A8, false);             /* (its V goes on) */
  db_set(s, 0x0717, bot);
  nat_setp(s, FLAG_C, top >= 2);
  if (top >= 2 && !((top - 2) & 0x8000)) {                     /* (bcc / bmi after cmp #2) */
    uint16_t half = top >> 1;
    db_set(s, 0x0713, half);
    nat_setp(s, FLAG_C, half >= 0x0080);
    if (half < 0x0080) {
      T8(0, half);
      T8(3, (uint8_t)top - (uint8_t)half);
      T16(1, 0); T16(4, 0);
      x = nat_adc16(s, x, 0x0006, false);
      T8(0, 0x60); T8(3, 0x60);
      uint16_t ea = dp_get(s, 0xEA);
      T16(1, ea); T16(4, ea);
      x = nat_adc16(s, x, 0x0006, false);
    }
  } else {                                                     /* 8524 */
    nat_setp(s, FLAG_C, bot >= 2);
    if (bot >= 2 && !((bot - 2) & 0x8000)) {
      uint16_t half = bot >> 1;
      db_set(s, 0x0713, half);
      T8(0, half);
      T8(3, (uint8_t)bot - (uint8_t)half);
      uint16_t ea = dp_get(s, 0xEA);
      T16(1, ea); T16(4, ea);
      x = nat_adc16(s, x, 0x0006, false);
    }
  }
  T8(0, 0x01); T16(1, 0); T8(3, 0);                            /* 8558 */
  s->cpu.a = 0;                                                /* (A, X and the flags as the */
  s->cpu.x = x;                                                /* original leaves them) */
  nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);       /* lda #$00 (8-bit) */
  set_mx(s, true, false);
#undef T8
#undef T16
}

/* 00:84B3 as a native (jsl from 00:8446 and 04:D2FB, the level's start) */
void kaw_bg3_window(Snes *s) {
  bg3_window(s);
  nat_rtl(s);
}

/* 00:8406: BG3 on levels $15 / $0B (the caller checks the level and W
 * $0799): dp $EA, the window's horizontal edges (left byte, right byte),
 * from the layer's horizontal scroll (DB $0128): on screen from x = $0128
 * (or until $0128 + $C0 when negative), then the window table (00:84B3)
 * and BG3's scroll (both offsets inverted, the vertical one + $48), mode 1. */
static void bg3_level(Snes *s) {
  uint16_t h = nat_r16(s, 0x0128), ea;
  if (h & 0x8000) {
    uint16_t e = (uint16_t)(h + 0x00C0);
    ea = (e & 0x8000) ? 0 : (uint16_t)((e & 0x00FF) << 8);
  } else {
    ea = h >= 0x0100 ? 0 : (uint16_t)((h & 0x00FF) | 0xFF00);
  }
  dp_set(s, 0xEA, ea);
  bg3_window(s);
  h = nat_r16(s, 0x0128) ^ 0x00FF;
  w8(s, 0x2111, (uint8_t)h); w8(s, 0x2111, (uint8_t)(h >> 8));
  uint16_t v = (uint16_t)((nat_r16(s, 0x012A) ^ 0x00FF) + 0x0048);
  w8(s, 0x2112, (uint8_t)v); w8(s, 0x2112, (uint8_t)(v >> 8));
  w8(s, 0x2105, 0x01);
}

/* 00:8478 (jsr from 00:80DB): the parallax layer's scroll, a quarter of the
 * camera's (y - $38), kept in DB $0128 / $012A and written to BG3HOFS /
 * BG3VOFS; not in the two levels with their own BG3 ($15, $0B). */
static void parallax_scroll(Snes *s) {
  uint16_t level = dp_get(s, DP_LEVEL);
  if (level == 0x15 || level == 0x0B) return;
  uint16_t h = (uint16_t)(dp_get(s, DP_CAMERA_X) >> 2), v = (uint16_t)((dp_get(s, DP_CAMERA_Y) >> 2) - 0x38);
  w16(s, 0x0128, h);
  w16(s, 0x012A, v);
  w8(s, 0x2111, (uint8_t)h); w8(s, 0x2111, (uint8_t)(h >> 8));
  w8(s, 0x2112, (uint8_t)v); w8(s, 0x2112, (uint8_t)(v >> 8));
}

static void vblank_sprites(Snes *s) {
  Cpu *c = &s->cpu;
  w8(s, 0x4300, 0x00);                               /* sprite table -> OAM */
  w8(s, 0x4301, 0x04);
  w16(s, 0x4302, W_SPRITES);
  w8(s, 0x4304, 0x00);
  w16(s, 0x4305, 0x0220);
  w8(s, 0x2102, 0x00);
  uint8_t order = (nat_r8(s, 0x213E) & 0xC0) ? (uint8_t)(nat_r8(s, 0x7E0000 + W_DRAW_ORDER) ^ 1) : 0;
  nat_w8(s, 0x7E0000 + W_DRAW_ORDER, order);
  w8(s, 0x420B, 0x01);
  set_dp8(s, 0x8E, 0);
  set_dp8(s, 0x8C, 0);
  w8(s, 0x2100, dp8(s, DP_BRIGHTNESS));
  c->x = dp_get(s, 0x77);
  c->a = nat_r16(s, 0x02DE8E + c->x);
  dp_set(s, 0x6E, c->a);
  set_mx(s, false, false);
  jump_to(s, 0x00802E);
}

/* 00:80DB (VBlank, second part, in a level): when a new frame is ready (dp
 * $8C), the level layer's visible rows go to BG2's tilemap at VRAM $7C00:
 * 23 rows of 64 bytes from 7E:(dp $B6), a map row ($200) apart, with the
 * scroll offsets for HDMA (dp $92, $65) and the parallax layer (00:8406,
 * 00:8478); then (00:827D) the sprite table to OAM, the frame parity in
 * W_DRAW_ORDER (from STAT77), the brightness, and dp $6E from 02:DE8E. */
void kaw_vblank_level(Snes *s) {
  Cpu *c = &s->cpu;
  if (dp8(s, 0x8C)) {
    nat_exec_hooks(s, 0x0080E2);                     /* (widescreen: the map as uploaded) */
    set_dp8(s, 0x92, (uint8_t)((dp8(s, DP_MAP_SCROLL_X) & 7) - 4));
    set_dp8(s, 0x65, (uint8_t)(dp8(s, DP_MAP_SCROLL_Y) & 7));
    /* 00:8406: BG3 for the two levels with their own ($15, $0B) */
    uint16_t level = dp_get(s, DP_LEVEL);
    if (wram_get(s, W_LEVEL_FLAG) && (level == 0x15 || level == 0x0B)) bg3_level(s);
    parallax_scroll(s);
    set_mx(s, true, false);
    w16(s, 0x2116, 0x7C00);                          /* VRAM address */
    w8(s, 0x2115, 0x80);
    w8(s, 0x4300, 0x01);
    w8(s, 0x4301, 0x18);
    w8(s, 0x4304, 0x7E);
    for (int row = 0; row < 23; row++) {
      w16(s, 0x4305, 0x0040);
      w16(s, 0x4302, dp_get(s, 0xB6));
      w8(s, 0x420B, 0x01);
      set_dp8(s, 0xB7, (uint8_t)(dp8(s, 0xB7) + 2)); /* next map row (inc $b7 twice) */
    }
    c->y = 0x0040;
  }
  nat_exec_hooks(s, 0x00827D);                       /* (widescreen: the sprites as uploaded) */
  vblank_sprites(s);
}

/* 00:827D (VBlank, jumped to from 00:8074; the level handler runs it
 * inline): the sprite table to OAM, the frame parity in W_DRAW_ORDER (from
 * STAT77), the brightness, dp $6E from 02:DE8E; then the common end. The
 * exec hooks at 827D run on the dispatch. */
void kaw_vblank_sprites(Snes *s) { vblank_sprites(s); }

/* 00:8074 (VBlank, first frame of a level): 2 KB from 7E:F368 to VRAM
 * $7800, the next frames' handler (dp $02) $80DB, then 00:827D */
void kaw_vblank_level_first(Snes *s) {
  set_mx(s, true, false);
  w16(s, 0x2116, 0x7800);
  w8(s, 0x2115, 0x80);
  w8(s, 0x4300, 0x01);
  w8(s, 0x4301, 0x18);
  w8(s, 0x4304, 0x7E);
  w16(s, 0x4305, 0x0800);
  w16(s, 0x4302, 0xF368);
  w8(s, 0x420B, 0x01);
  dp_set(s, 0x02, 0x80DB);
  s->cpu.a = (uint16_t)((s->cpu.a & 0xFF00) | 0x01); s->cpu.x = 0x80DB;
  jump_to(s, 0x00827D);
}

/* 00:82D0 (VBlank, every other frame in a level): when the frame timer
 * (DB $0110) is at 4, 1 KB from 7F:(dp $87) to VRAM $0000 (animated
 * graphics, 0E:82CE steps the source); else, when W $079B asks, $540 bytes
 * from (W $079D, bank W $079F) to VRAM $6C00. Then the handler in dp $90
 * (jmp ($0090) at 00:8344). */
void kaw_vblank_stream(Snes *s) {
  Cpu *c = &s->cpu;
  set_mx(s, true, false);
  bool timer4 = nat_r8(s, 0x0110) == 4;
  if (timer4) {
    w8(s, 0x2115, 0x80);
    w8(s, 0x4300, 0x01);
    w8(s, 0x4301, 0x18);
    c->x = dp_get(s, 0x87);
    w16(s, 0x4302, c->x);
    w8(s, 0x4304, 0x7F);
    w16(s, 0x4305, 0x0400);
    w16(s, 0x2116, 0x0000);
    w8(s, 0x420B, 0x01);
    c->x = 0;
  }
  if (nat_r8(s, 0x079B) && !timer4) {
    w8(s, 0x4300, 0x01);
    w16(s, 0x2116, 0x6C00);
    w8(s, 0x4301, 0x18);
    w8(s, 0x4304, nat_r8(s, 0x079F));
    w16(s, 0x4302, nat_r16(s, 0x079D));
    w16(s, 0x4305, 0x0540);
    w8(s, 0x420B, 0x01);
    w16(s, 0x079B, 0x0000);
    c->x = 0; c->y = 0x0540;
  }
  jump_to(s, 0x008344);
}

/* 00:83A9 (dp $90 handler): the status bar: $100 bytes from 7F:(dp $1B) to
 * VRAM $7A80 and the unit counters' tiles (7F:5EC3, $40 bytes) to $7B60. */
void kaw_vblank_hud(Snes *s) {
  w16(s, 0x2116, 0x7A80);
  w8(s, 0x2115, 0x80);
  w8(s, 0x4300, 0x01);
  w8(s, 0x4301, 0x18);
  w8(s, 0x4304, 0x7F);
  w16(s, 0x4305, 0x0100);
  w16(s, 0x4302, dp_get(s, 0x1B));
  w8(s, 0x420B, 0x01);
  w16(s, 0x2116, 0x7B60);
  w8(s, 0x2115, 0x80);
  dma0(s, 0x01, 0x18, 0x7F5EC3, 0x0040);
  dp_set(s, 0x90, 0x802E);
  set_mx(s, true, false);
  jump_to(s, 0x00802E);
}

/* 00:8347 (dp $90 handler): one upload from bank 03 (dp $25 source, $27
 * size, $29 VRAM address). */
void kaw_vblank_upload03(Snes *s) {
  w8(s, 0x2115, 0x80);
  w8(s, 0x4300, 0x01);
  w8(s, 0x4301, 0x18);
  w16(s, 0x4302, dp_get(s, 0x25));
  w8(s, 0x4304, 0x03);
  w16(s, 0x4305, dp_get(s, 0x27));
  w16(s, 0x2116, dp_get(s, 0x29));
  w8(s, 0x420B, 0x01);
  dp_set(s, 0x90, 0x802E);
  set_mx(s, true, false);
  jump_to(s, 0x00802E);
}

/* 00:8377 (dp $90 handler): 2 KB from (dp $17, bank $19) to VRAM $6000. */
void kaw_vblank_upload6000(Snes *s) {
  w8(s, 0x2115, 0x80);
  w8(s, 0x4300, 0x01);
  w8(s, 0x4301, 0x18);
  w16(s, 0x4302, dp_get(s, 0x17));
  w8(s, 0x4304, dp8(s, 0x19));
  w16(s, 0x4305, 0x0800);
  w16(s, 0x2116, 0x6000);
  w8(s, 0x420B, 0x01);
  dp_set(s, 0x90, 0x802E);
  set_mx(s, true, false);
  jump_to(s, 0x00802E);
}

/* ---- the NMI handler's fixed parts (00:801E, 00:8045, 00:8038) ---- */

static void push16(Snes *s, uint16_t v) { nat_push8(s, v >> 8); nat_push8(s, v & 0xFF); }
static uint16_t pull16(Snes *s) { uint16_t lo = nat_pull8(s); return (uint16_t)(lo | nat_pull8(s) << 8); }

/* 00:801E (NMI vector): save A, X, Y, D, DB (16-bit), DB = 0, then the
 * first VBlank part (jmp ($0000)). Verified by instruction count (11). */
void kaw_nmi_entry(Snes *s) {
  Cpu *c = &s->cpu;
  set_mx(s, false, false);                                 /* rep #$30 */
  push16(s, c->a); push16(s, c->x); push16(s, c->y); push16(s, c->d);
  nat_push8(s, c->db);
  set_mx(s, true, false);                                  /* sep #$20 */
  c->a &= 0xFF00;                                          /* lda #$00 ; pha ; plb */
  nat_push8(s, 0);
  c->db = nat_pull8(s);                                    /* (0, unless the stack is off RAM: seen when forced) */
  nat_nz8(s, c->db);
  c->pc = nat_r16(s, 0x000000);                            /* jmp ($0000) */
}

/* 00:8045 (first VBlank part in a level): when the main code is behind (dp
 * $AA not 0) only the streaming uploads (00:82D0), else the second part
 * (jmp ($0002)). Verified by instruction count (4). */
void kaw_nmi_level(Snes *s) {
  Cpu *c = &s->cpu;
  set_mx(s, true, false);                                  /* sep #$20 */
  uint8_t v = dp8(s, DP_VBLANK_COUNT);
  c->a = (uint16_t)((c->a & 0xFF00) | v);
  nat_nz8(s, v);
  c->pc = v ? 0x82D0 : nat_r16(s, 0x000002);
}

/* 00:8038 (the NMI handler's end, after the joypad auto-read wait):
 * DP_JOY = joypad 1, DP_VBLANK_COUNT += 1, registers back, rti. Verified by
 * instruction count (9). */
void kaw_nmi_exit(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, 0x004218);
  dp_set(s, DP_JOY, c->a);
  dp_set(s, DP_VBLANK_COUNT, (uint16_t)(dp_get(s, DP_VBLANK_COUNT) + 1));
  c->db = nat_pull8(s);
  c->d = pull16(s);
  c->y = pull16(s);
  c->x = pull16(s);
  c->a = pull16(s);
  c->p = nat_pull8(s);                                     /* rti */
  if (c->p & FLAG_X) { c->x &= 0xFF; c->y &= 0xFF; }
  c->pc = pull16(s);
  c->pb = nat_pull8(s);
}

/* 00:802E: rep #$30, then the joypad auto-read wait (00:8030, original) */
void kaw_nmi_end(Snes *s) { set_mx(s, false, false); s->cpu.pc = 0x8030; }

/* 00:8344: jmp ($0090), the VBlank job after the streaming uploads */
void kaw_vblank_job(Snes *s) { s->cpu.pc = nat_r16(s, 0x000090); }

/* 00:80A7 (VBlank, second part, on the text screens and menus): the
 * brightness (dp $96), and when a transfer is queued (dp $8C) a DMA to VRAM
 * of 00:0114 bytes from (dp $17..$19), at the VRAM address already set;
 * then the common end (00:802E) */
void kaw_vblank_text(Snes *s) {
  Cpu *c = &s->cpu;
  set_mx(s, true, false);
  w8(s, 0x2100, dp8(s, 0x96));
  if (dp8(s, 0x8C)) {
    w8(s, 0x2115, 0x80);
    w8(s, 0x4300, 0x01);
    w8(s, 0x4301, 0x18);
    c->x = (uint16_t)(dp8(s, 0x17) | (dp8(s, 0x18) << 8));
    w16(s, 0x4302, c->x);
    w8(s, 0x4304, dp8(s, 0x19));
    c->x = nat_r16(s, 0x000114);
    w16(s, 0x4305, c->x);
    w8(s, 0x420B, 0x01);
    set_dp8(s, 0x8C, 0);
    c->a = (uint16_t)((c->a & 0xFF00) | 0x01);
  }
  jump_to(s, 0x00802E);
}

/* 00:8051 (the VBlank handler's second part on screens with nothing to
 * upload): the brightness (dp $96), then the joypad auto-read wait (00:805A,
 * original: it waits for emulated time) */
void kaw_vblank_plain(Snes *s) {
  Cpu *c = &s->cpu;
  set_mx(s, true, (c->p & FLAG_X) != 0);                     /* sep #$20 */
  uint8_t v = dp8(s, 0x96);
  c->a = (uint16_t)((c->a & 0xFF00) | v); nat_nz8(s, v);
  w8(s, 0x2100, v);
  c->p &= (uint8_t)~FLAG_M;                                  /* rep #$20 */
  c->pc = 0x805A;
}
/* 00:8062 (after the wait): joypad 1 to dp $F6, then the common end */
void kaw_vblank_plain_end(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, ((uint32_t)c->db << 16) | 0x4218); nat_nz16(s, c->a);
  dp_set(s, 0xF6, c->a);
  c->pc = 0x802E;
}
/* 00:806A (the level's first VBlank): BG3's vertical scroll 0, then
 * 00:8074 */
void kaw_vblank_level_start(Snes *s) {
  set_mx(s, true, false);                                    /* sep #$20 : rep #$10 */
  w8(s, 0x2112, 0); w8(s, 0x2112, 0);
  s->cpu.pc = 0x8074;
}

/* 00:8030, 00:805A (the NMI handler): `lda $4212 : and #1 : bne *`, the
 * wait for the joypad auto-read. Like the frame waits (mainloop.c): each pass
 * lets the original's time pass, the busy flag read at the cycle the
 * original reads it (30 master cycles into the pass), up to the end of the
 * scanline; then it leaves at the loop, or past it once the read is done.
 * Under verify one pass, and only the last is verified (the guard). */
enum { JOY_READ_AT = 30, JOY_PASS = 82, JOY_LAST = 76 };      /* master cycles: slow ROM, fast I/O */
void kaw_joy_wait(Snes *s) {
  Cpu *c = &s->cpu;
  bool once = s->native_mode == SNES_NATIVE_VERIFY;
  uint64_t deadline = s->line_start + MASTER_PER_LINE;
  for (;;) {
    nat_charge(s, JOY_READ_AT);
    bool busy = s->master < s->autojoy_busy_until;
    nat_charge(s, (busy ? JOY_PASS : JOY_LAST) - JOY_READ_AT);
    c->a = busy; nat_nz16(s, c->a);
    s->mdr = 0xF8;                                           /* (the last byte fetched: bne's operand) */
    if (!busy) { c->pc = (uint16_t)(c->pc + 8); return; }
    if (once || s->master >= deadline) return;
  }
}
bool kaw_joy_wait_last(Snes *s) {
  return s->native_mode != SNES_NATIVE_VERIFY || s->master + JOY_READ_AT >= s->autojoy_busy_until;
}
