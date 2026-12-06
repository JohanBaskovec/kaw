/*
 * Glue between translated pieces: the calls, jumps and returns left between
 * them.
 *
 * Many translated routines are reached by a short piece of the original that
 * only calls or jumps: `jsr X : rtl` wrappers that let other banks call a
 * routine, `jsl X : rts` the other way round, a `jsr` to a routine that waits
 * for frames, the `rts` / `rtl` / `plp : rts` after a call, a `jmp` or `bra`
 * back into a loop. Each is listed below with its target and runs as a
 * native: a call pushes the return address the original would and hands the
 * call over (the callee may wait for frames, so it isn't called from C), a
 * jump goes on at its target, a return returns. Verify mode checks each: the
 * stack one or more bytes deeper at a call's target (snes_set_native_frame),
 * the return with the byte a php left above it.
 */
#include "kaw_game.h"
#include "kaw_util.h"

typedef enum { G_JSR, G_JSL, G_JMP, G_RTS, G_RTL, G_PLP_RTS, G_PLP_RTL, G_PHP } GlueKind;
typedef struct { uint32_t at; GlueKind kind; uint32_t to; } Glue;

static const Glue glue[] = {
  /* jsr X : rtl (the rtl below) */
  { 0x04BD60, G_JSR, 0x04BD64 },   /* the mouse's motion */
  { 0x04BF55, G_JSR, 0x04BF5B },   /* a unit of a type */
  { 0x04C7DA, G_JSR, 0x04C636 },   /* a unit's type assigned */
  { 0x0DEAEA, G_JSR, 0x0DEAEE },   /* a level's graphics */
  { 0x0E935C, G_JSR, 0x0EE231 },
  { 0x0E939A, G_JSR, 0x0EBCF1 },
  { 0x0E93A6, G_JSR, 0x0E93AA },   /* the pause */
  { 0x0EBF7D, G_JSR, 0x0EBD56 },   /* a new object */
  { 0x0EC001, G_JSR, 0x0EC005 },   /* a sound command */
  { 0x0EEEE9, G_JSR, 0x0EE4D8 },   /* a scene */
  { 0x0EFCF0, G_JSR, 0x0EFCF4 },
  { 0x04C7DD, G_RTL, 0 }, { 0x04BD63, G_RTL, 0 }, { 0x04BF58, G_RTL, 0 }, { 0x0DEAED, G_RTL, 0 }, { 0x0E935F, G_RTL, 0 },
  { 0x0E939D, G_RTL, 0 }, { 0x0E93A9, G_RTL, 0 }, { 0x0EBF80, G_RTL, 0 }, { 0x0EC004, G_RTL, 0 },
  { 0x0EEEEC, G_RTL, 0 }, { 0x0EFCF3, G_RTL, 0 },
  /* level loading: the decompressors to VRAM wait for frames */
  { 0x0DE3E1, G_JSR, 0x0DF70D }, { 0x0DE428, G_JSR, 0x0DF70D }, { 0x0DEB35, G_JSR, 0x0DF70D },
  { 0x0DE447, G_JSR, 0x0DF781 }, { 0x0DEB0A, G_JSR, 0x0DF781 }, { 0x0DEB1C, G_JSR, 0x0DF781 },
  { 0x0DE44A, G_RTL, 0 },
  { 0x0DF70D, G_PHP, 0x0DF70E }, { 0x0DF781, G_PHP, 0x0DF782 },   /* (their php; the rest is native) */
  { 0x0DF765, G_PLP_RTS, 0 },
  /* jsl X, going on at a native after it */
  { 0x04BE37, G_JSL, 0x0E9302 },   /* a unit action (the mouse) */
  { 0x04C4A6, G_JSL, 0x0E9302 },   /* a unit action (the joypad) */
  { 0x04C352, G_JSL, 0x0E93A6 },   /* the pause */
  { 0x0DEC2E, G_JSL, 0x0DEAEA },   /* the text screen's graphics */
  { 0x0EE927, G_JSL, 0x0DF12E },   /* the menus: texts, */
  { 0x0EE92B, G_JSL, 0x04C111 },   /* then the input mode (the menu loop) */
  { 0x0E8170, G_JSL, 0x04B3F5 },   /* the main flow, the last level won: the end screen, */
  { 0x0E8174, G_JSL, 0x01FE97 },   /* the level, */
  { 0x0E8178, G_JSL, 0x0DE1B9 },
  { 0x0E817C, G_JMP, 0x0E8081 },   /* (and on) */
  { 0x0E8169, G_JSL, 0x01FE97 }, { 0x0E816D, G_JMP, 0x0E8081 },   /* (after 0E:8155) */
  /* a level won (mainloop.c, 0E:80C0): the end screen; the password screen's level, its loading, the level */
  { 0x0E80CE, G_JSL, 0x04B353 }, { 0x0E80F8, G_JSL, 0x0DE1B9 }, { 0x0E80FC, G_JSL, 0x0DF0E3 }, { 0x0E8100, G_JSL, 0x01FE97 },
  { 0x0E8104, G_JMP, 0x0E8081 }, { 0x0E8111, G_JMP, 0x0E80D2 }, { 0x0E8118, G_JMP, 0x0E80D2 },
  { 0x0E811B, G_JSL, 0x04B37A }, { 0x0E811F, G_JSL, 0x0EE3A8 }, { 0x0E8128, G_JSL, 0x0DF0E3 },
  { 0x0E812C, G_JSL, 0x01FE97 }, { 0x0E8130, G_JMP, 0x0E806A },
  /* the other outcomes (00:8572): 5's screen; 3's first level, its loading; 4, 6, 7: the menus */
  { 0x0E8133, G_JSL, 0x04B38A },
  { 0x0E8184, G_JSL, 0x01FE97 }, { 0x0E8188, G_JSL, 0x0DE1B9 }, { 0x0E81A5, G_JMP, 0x0E806A },
  /* jsl X : rts */
  { 0x0EDA19, G_JSL, 0x0DF7F0 }, { 0x0EDC96, G_JSL, 0x0DF8F7 }, { 0x0EE078, G_JSL, 0x0DF9AB },
  { 0x0EDA1D, G_RTS, 0 }, { 0x0EDC9A, G_RTS, 0 }, { 0x0EE07C, G_RTS, 0 },
  /* jumps */
  { 0x0E8F7D, G_JMP, 0x0E8F9E }, { 0x0EC1BD, G_JMP, 0x0EC22E }, { 0x0EC1F9, G_JMP, 0x0EC22E },
  { 0x0ED2B8, G_JMP, 0x0EB309 },   /* (turning at an edge) */
  { 0x0EE971, G_JMP, 0x0EE92B },   /* bra: the menu loop */
  { 0x0E93F1, G_JMP, 0x0E93DF },   /* bra: the pause's fade-in */
  { 0x04C248, G_JMP, 0x04C24D },   /* bra */
  { 0x04BE3B, G_JMP, 0x04BE4A },   /* bra */
  { 0x0EE087, G_JMP, 0x0E877D }, { 0x0EEFE4, G_JMP, 0x0E877D }, { 0x0EF00B, G_JMP, 0x0E877D },   /* the object loop */
  /* returns */
  { 0x04BF35, G_RTS, 0 }, { 0x04C3C2, G_RTS, 0 }, { 0x04C48C, G_RTS, 0 }, { 0x0E8F9E, G_RTS, 0 },
  { 0x0E9272, G_RTS, 0 }, { 0x0E93F3, G_RTS, 0 }, { 0x0EC22E, G_RTS, 0 }, { 0x0ECDB4, G_RTS, 0 },
  { 0x0EE593, G_RTS, 0 }, { 0x04B4CA, G_RTS, 0 },
  { 0x04BE70, G_RTL, 0 }, { 0x0E9331, G_RTL, 0 }, { 0x0EE973, G_RTL, 0 }, { 0x0EC10A, G_RTL, 0 }, { 0x0EE445, G_RTL, 0 },
  { 0x0EC105, G_PLP_RTS, 0 }, { 0x04C24D, G_PLP_RTL, 0 }, { 0x04C2F1, G_PLP_RTL, 0 },
};
enum { NGLUE = sizeof glue / sizeof glue[0] };

static void plp(Snes *s) {
  Cpu *c = &s->cpu;
  c->p = nat_pull8(s);
  if (c->p & FLAG_X) { c->x &= 0xFF; c->y &= 0xFF; }
}

static void glue_run(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t at = ((uint32_t)c->pb << 16) | c->pc;
  const Glue *g = NULL;
  for (int i = 0; i < NGLUE; i++) if (glue[i].at == at) { g = &glue[i]; break; }
  if (!g) return;
  switch (g->kind) {
  case G_JSR: {
    uint16_t ret = (uint16_t)(c->pc + 2);
    nat_push8(s, (uint8_t)(ret >> 8)); nat_push8(s, (uint8_t)ret);
    jump_to(s, g->to);
    break;
  }
  case G_JSL: {
    uint16_t ret = (uint16_t)(c->pc + 3);
    nat_push8(s, c->pb); nat_push8(s, (uint8_t)(ret >> 8)); nat_push8(s, (uint8_t)ret);
    jump_to(s, g->to);
    break;
  }
  case G_JMP: jump_to(s, g->to); break;
  case G_RTS: nat_rts(s); break;
  case G_RTL: nat_rtl(s); break;
  case G_PLP_RTS: plp(s); nat_rts(s); break;
  case G_PLP_RTL: plp(s); nat_rtl(s); break;
  case G_PHP: nat_push8(s, c->p); jump_to(s, g->to); break;
  }
}

/* ---- small pieces with a test or two ---- */

/* 0E:E254: no free entry: A = $FFFF, rts */
static void none_ffff(Snes *s) { s->cpu.a = 0xFFFF; nat_nz16(s, 0xFFFF); nat_rts(s); }
/* 0E:E26F: X = 0, then the free group search (0E:E272) */
static void group_alloc_x0(Snes *s) { s->cpu.x = 0; nat_nz16(s, 0); jump_to(s, 0x0EE272); }
/* 0E:E07D (an object state): count $1E down; under 0, 0E:E081: the object
 * freed (0E:8FF9 with Y = 01:0114, a jsr handed over) and the object loop */
static void countdown_free(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t a = (uint16_t)(c->d + 0x1E + c->x);
  uint16_t v = (uint16_t)(nat_r16(s, a) - 1);
  nat_w16(s, a, v); nat_nz16(s, v);
  jump_to(s, (v & 0x8000) ? 0x0EE081 : 0x0EE087);
}
static void countdown_free_call(Snes *s) {
  Cpu *c = &s->cpu;
  c->y = nat_r16(s, ((uint32_t)c->db << 16) | 0x0114); nat_nz16(s, c->y);
  nat_push8(s, 0xE0); nat_push8(s, 0x86);
  jump_to(s, 0x0E8FF9);
}
/* The original Sounds screen's buttons (handlers of the button objects,
 * ending at the object loop, 0E:877D): the tune (7F:65ED) and the effect
 * (7F:65EF) one up or down (0..13, round), Game Music on / off (7F:65E7 ^
 * 1), Surround (7F:65E9 ^ $80); then the texts again (0D:F12E, handed over:
 * it returns to the next native, which plays the effect after the effect's
 * buttons); Play: the tune (0D:FC21 + 4 x tune to port 0) or the effect
 * (0D:FBD0 + 4 x effect, masked by 7F:65E9's low byte, through 0E:C09E with
 * Y = $AA) */
static void sounds_texts(Snes *s, uint16_t last) {         /* jsl $0df12e (last: its last byte) */
  nat_push8(s, 0x0E); nat_push8(s, (uint8_t)(last >> 8)); nat_push8(s, (uint8_t)last);
  jump_to(s, 0x0DF12E);
}
static void sounds_up(Snes *s, uint32_t var, uint16_t last, bool past) {   /* past: bcc (14 and more round), else bne (14) */
  Cpu *c = &s->cpu;
  c->a = (uint16_t)(nat_r16(s, var) + 1);
  nat_setp(s, FLAG_C, c->a >= 0x0E); nat_nz16(s, (uint16_t)(c->a - 0x0E));
  if (past ? c->a >= 0x0E : c->a == 0x0E) { c->a = 0; nat_nz16(s, 0); }
  nat_w16(s, var, c->a);
  sounds_texts(s, last);
}
static void sounds_down(Snes *s, uint32_t var, uint16_t last) {
  Cpu *c = &s->cpu;
  c->a = (uint16_t)(nat_r16(s, var) - 1); nat_nz16(s, c->a);
  if (c->a & 0x8000) { c->a = 0x000D; nat_nz16(s, c->a); }
  nat_w16(s, var, c->a);
  sounds_texts(s, last);
}
static void sounds_toggle(Snes *s, uint32_t var, uint16_t bit, uint16_t last) {
  Cpu *c = &s->cpu;
  c->a = (uint16_t)(nat_r16(s, var) ^ bit); nat_nz16(s, c->a);
  nat_w16(s, var, c->a);
  sounds_texts(s, last);
}
static void sounds_music(Snes *s) { sounds_up(s, 0x7F65ED, 0xEFE3, false); }          /* 0E:EFCF */
static void sounds_music_down(Snes *s) { sounds_down(s, 0x7F65ED, 0xEFF8); }   /* 0E:EFE7 */
static void sounds_effect_up(Snes *s) { sounds_up(s, 0x7F65EF, 0xEFB6, true); }      /* 0E:EFA2 */
static void sounds_effect_down(Snes *s) { sounds_down(s, 0x7F65EF, 0xEFCB); }  /* 0E:EFBA */
static void sounds_game_music(Snes *s) { sounds_toggle(s, 0x7F65E7, 0x0001, 0xF00A); }   /* 0E:EFFC */
static void sounds_surround(Snes *s) { sounds_toggle(s, 0x7F65E9, 0x0080, 0xF01C); }     /* 0E:F00E */
/* 0E:F020 (also 0E:EFB7, EFCC: jmp $f020) */
static void sounds_play_effect(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t n = nat_r16(s, 0x7F65EF);
  nat_setp(s, FLAG_C, n & 0x4000);                           /* (asl ; asl) */
  c->x = (uint16_t)(n << 2);
  c->a = (uint16_t)(nat_r16(s, 0x0DFBD0 + c->x) & nat_r16(s, 0x7F65E9) & 0x00FF);
  c->x = c->a;
  c->p |= FLAG_M;                                            /* sep #$20 */
  c->y = 0x00AA; nat_nz16(s, c->y);
  nat_call_long(s, 0x0EC09E);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  jump_to(s, 0x0E877D);
}
/* 0E:F041 */
static void sounds_play_music(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t n = nat_r16(s, 0x7F65ED);
  nat_setp(s, FLAG_C, n & 0x4000);                           /* (asl ; asl) */
  c->x = (uint16_t)(n << 2);
  c->a = (uint16_t)(nat_r16(s, 0x0DFC21 + c->x) & 0x00FF); nat_nz16(s, c->a);
  nat_w8(s, 0x002140, (uint8_t)c->a);
  jump_to(s, 0x0E877D);
}
static void sounds_back(Snes *s) { jump_to(s, 0x0E877D); }   /* 0E:EFE4, EFF9, F00B, F01D: jmp $877d */

/* 0E:E940 (the menu loop, leaving): the fade out (04:B331, handed over),
 * then 0E:E947: HDMA off, on to the next screen: jmp (7F:6603) through dp
 * $08 (verified by instruction count, 4) */
static void menu_leave(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0; nat_nz16(s, 0);
  nat_push8(s, 0x0E); nat_push8(s, 0xE9); nat_push8(s, 0x46);
  jump_to(s, 0x04B331);
}
static void menu_next_screen(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w8(s, ((uint32_t)c->db << 16) | 0x420C, 0);
  c->a = nat_r16(s, 0x7F6603); nat_nz16(s, c->a);
  dp_set(s, 0x08, c->a);
  c->pc = c->a;
}
/* 0E:EA8A: jmp ($0008) (verified by instruction count, 1) */
static void jmp_dp08(Snes *s) { s->cpu.pc = dp_get(s, 0x08); }
/* 0E:EA8D (the menu script, from 0E:EF9A): 7F:65F5 = 0, the script
 * position from 7F:6601, then 0E:EA9C */
static void menu_script_start(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w16(s, 0x7F65F5, 0);
  c->a = nat_r16(s, 0x7F6601); nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, c->a);
  jump_to(s, 0x0EEA9C);
}
/* 04:BE4A (the mouse, after a unit action): bit 1 of 00:1FBB set goes on
 * at 04:BE55, else the rtl (04:BE70) */
static void mouse_after_action(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = (uint16_t)(nat_r16(s, ((uint32_t)c->db << 16) | 0x1FBB) & 2); nat_nz16(s, c->a);
  jump_to(s, c->a ? 0x04BE55 : 0x04BE70);
}
/* 04:BE55: unless dp $D2 is set, 7F:646F = 2, dp $21 = 5 and the parts
 * of the object at $0126 become $0158 (the mouse pointer's picture); then
 * the rtl (04:BE70) */
static void mouse_after_action_set(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = dp_get(s, 0xD2); nat_nz16(s, c->a);
  if (!c->a) {
    nat_w16(s, 0x7F646F, 0x0002);
    dp_set(s, 0x21, 0x0005);
    c->x = nat_r16(s, ((uint32_t)c->db << 16) | 0x0126);
    c->a = 0x0158; nat_nz16(s, c->a);
    obj_set(s, c->x, OBJ_PARTS, 0x0158);
  }
  jump_to(s, 0x04BE70);
}
/* 0E:8155 (a level won, 7F:6569 = A not 0): when it reaches 100 it loses
 * 100 and 7F:6567 is cleared, then 01:FE97 and the level again
 * (0E:8169, glue); else the new game (0E:804E) */
static void main_hundred(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t v = (uint16_t)(c->a - 100);
  nat_setp(s, FLAG_C, c->a >= 100);
  nat_setp(s, FLAG_V, ((c->a ^ 100) & (c->a ^ v) & 0x8000) != 0);
  c->a = v; nat_nz16(s, v);
  if (v & 0x8000) { jump_to(s, 0x0E804E); return; }
  nat_w16(s, 0x7F6569, v);
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6567, 0);
  jump_to(s, 0x0E8169);
}
/* 0D:E407 (the level's map decompressed; kaw-headless and the saves hook
 * here): the level's graphics (0D:EAEE, a jsr handed over) */
static void load_gfx(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_push8(s, 0xE4); nat_push8(s, 0x0B);
  jump_to(s, 0x0DEAEE);
}
/* 0D:E467: the VBlank count cleared, then the wait (0D:E469) */
static void fade_wait(Snes *s) { dp_set(s, DP_VBLANK_COUNT, 0); jump_to(s, 0x0DE469); }
/* 04:B4B7 (jsr): the frame script $0762 (04:B517, a jsr handed over; the
 * rts after it, 04:B4CA, is glue) */
static void frame_script_0762(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_w16(s, 0x7F6575, 0x0762);
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6577, 0);
  nat_push8(s, 0xB4); nat_push8(s, 0xC9);
  jump_to(s, 0x04B517);
}

void kaw_glue_install(Snes *s) {
  for (int i = 0; i < NGLUE; i++) {
    const Glue *g = &glue[i];
    switch (g->kind) {
    case G_RTS: snes_set_native(s, g->at, glue_run, "glue_rts", SNES_NATIVE_RTS); break;
    case G_RTL: snes_set_native(s, g->at, glue_run, "glue_rtl", SNES_NATIVE_RTL); break;
    case G_PLP_RTS: snes_set_native(s, g->at, glue_run, "glue_plp_rts", SNES_NATIVE_RTS); snes_set_native_frame(s, g->at, 1); break;
    case G_PLP_RTL: snes_set_native(s, g->at, glue_run, "glue_plp_rtl", SNES_NATIVE_RTL); snes_set_native_frame(s, g->at, 1); break;
    default: {
      static const char *names[] = { "glue_jsr", "glue_jsl", "glue_jmp", "", "", "", "", "glue_php" };
      static const int frames[] = { -2, -3, 0, 0, 0, 0, 0, -1 };
      snes_set_native_jump(s, g->at, glue_run, names[g->kind], 0, &g->to, 1);
      if (frames[g->kind]) snes_set_native_frame(s, g->at, frames[g->kind]);
    }
    }
  }
  static const uint32_t to_e272[] = { 0x0EE272 },
                        cd[] = { 0x0EE081, 0x0EE087 }, to_8ff9[] = { 0x0E8FF9 }, to_df12e[] = { 0x0DF12E },
                        to_b331[] = { 0x04B331 }, to_ea9c[] = { 0x0EEA9C }, mouse[] = { 0x04BE55, 0x04BE70 },
                        to_eaee[] = { 0x0DEAEE }, to_e469[] = { 0x0DE469 }, to_b517[] = { 0x04B517 };
  snes_set_native(s, 0x0EE254, none_ffff, "none_ffff", SNES_NATIVE_RTS);
  snes_set_native_jump(s, 0x0EE26F, group_alloc_x0, "group_alloc_x0", 0, to_e272, 1);
  snes_set_native_jump(s, 0x0EE07D, countdown_free, "countdown_free", 0, cd, 2);
  snes_set_native_jump(s, 0x0EE081, countdown_free_call, "countdown_free_call", 0, to_8ff9, 1);
  snes_set_native_frame(s, 0x0EE081, -2);
  {
    static const struct { uint32_t at; SnesNativeFn fn; const char *name; } snd[] = {
      { 0x0EEFCF, sounds_music, "sounds_music" }, { 0x0EEFE7, sounds_music_down, "sounds_music_down" },
      { 0x0EEFA2, sounds_effect_up, "sounds_effect_up" }, { 0x0EEFBA, sounds_effect_down, "sounds_effect_down" },
      { 0x0EEFFC, sounds_game_music, "sounds_game_music" }, { 0x0EF00E, sounds_surround, "sounds_surround" } };
    for (int i = 0; i < 6; i++) {
      snes_set_native_jump(s, snd[i].at, snd[i].fn, snd[i].name, 0, to_df12e, 1);
      snes_set_native_frame(s, snd[i].at, -3);
    }
    static const uint32_t to_877d[] = { 0x0E877D };
    static const uint32_t play[] = { 0x0EF020, 0x0EEFB7, 0x0EEFCC }, back[] = { 0x0EEFE4, 0x0EEFF9, 0x0EF00B, 0x0EF01D };
    for (int i = 0; i < 3; i++) snes_set_native_jump(s, play[i], sounds_play_effect, "sounds_play_effect", 0, to_877d, 1);
    snes_set_native_jump(s, 0x0EF041, sounds_play_music, "sounds_play_music", 0, to_877d, 1);
    for (int i = 0; i < 4; i++) snes_set_native_jump(s, back[i], sounds_back, "sounds_back", 0, to_877d, 1);
  }
  snes_set_native_jump(s, 0x0EE940, menu_leave, "menu_leave", 0, to_b331, 1);
  static const uint32_t to_be70[] = { 0x04BE70 }, hundred[] = { 0x0E804E, 0x0E8169 };
  snes_set_native_jump(s, 0x04BE55, mouse_after_action_set, "mouse_after_action_set", 0, to_be70, 1);
  snes_set_native_jump(s, 0x0E8155, main_hundred, "main_hundred", 0, hundred, 2);
  snes_set_native_frame(s, 0x0EE940, -3);
  snes_set_native_steps(s, 0x0EE947, menu_next_screen, "menu_next_screen", 0, 4);
  snes_set_native_steps(s, 0x0EEA8A, jmp_dp08, "jmp_dp08", 0, 1);
  snes_set_native_jump(s, 0x0EEA8D, menu_script_start, "menu_script_start", 0, to_ea9c, 1);
  snes_set_native_jump(s, 0x04BE4A, mouse_after_action, "mouse_after_action", 0, mouse, 2);
  snes_set_native_jump(s, 0x0DE407, load_gfx, "load_gfx", 0, to_eaee, 1);
  snes_set_native_frame(s, 0x0DE407, -2);
  snes_set_native_jump(s, 0x0DE467, fade_wait, "fade_wait", 0, to_e469, 1);
  snes_set_native_jump(s, 0x04B4B7, frame_script_0762, "frame_script_0762", 0, to_b517, 1);
  snes_set_native_frame(s, 0x04B4B7, -2);
}
